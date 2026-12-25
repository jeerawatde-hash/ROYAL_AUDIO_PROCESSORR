#include "AudioEngine.h"
#include <algorithm>
#include <cmath>

namespace
{
const std::array<float, RoyalAudioEngine::bandCount> kBandFrequencies = {
    20.0f, 25.0f, 31.5f, 40.0f, 50.0f, 63.0f, 80.0f, 100.0f,
    125.0f, 160.0f, 200.0f, 250.0f, 315.0f, 400.0f, 500.0f, 630.0f,
    800.0f, 1000.0f, 1250.0f, 1600.0f, 2000.0f, 2500.0f, 3150.0f, 4000.0f,
    5000.0f, 6300.0f, 8000.0f, 10000.0f, 12500.0f, 16000.0f, 20000.0f
};
constexpr float pi = 3.14159265358979323846f;
} // namespace

RoyalAudioEngine::RoyalAudioEngine()
{
    for (auto& g : bandGains)
        g.store(0.0f, std::memory_order_relaxed);
    for (auto& s : spectrum)
        s.store(0.0f, std::memory_order_relaxed);

    const float defaults[ParameterCount] = {
        -90.0f, -18.0f, 1.0f, 0.0f, 0.0f, 250.0f, 1.0f, 0.0f, -1.0f, 0.35f
    };
    for (int i = 0; i < ParameterCount; ++i)
        parameters[static_cast<size_t>(i)].store(defaults[i], std::memory_order_relaxed);

    for (auto& t : multibandThreshDb)
        t.store(-18.0f, std::memory_order_relaxed);

    reverbParameters.roomSize = 0.5f;
    reverbParameters.damping = 0.5f;
    reverbParameters.wetLevel = 0.0f;
    reverbParameters.dryLevel = 1.0f;
    reverbParameters.width = 1.0f;
    reverb.setParameters(reverbParameters);
}

const std::array<float, RoyalAudioEngine::bandCount>& RoyalAudioEngine::getFrequencies() noexcept
{
    return kBandFrequencies;
}

void RoyalAudioEngine::audioDeviceAboutToStart(juce::AudioIODevice* device)
{
    sampleRate = (device != nullptr && device->getCurrentSampleRate() > 0.0)
                     ? device->getCurrentSampleRate()
                     : 48000.0;
    activeSampleRate.store(sampleRate, std::memory_order_relaxed);

    const auto block = static_cast<juce::uint32>(
        device != nullptr ? juce::jmax(1, device->getCurrentBufferSizeSamples()) : 1024);

    const juce::dsp::ProcessSpec spec { sampleRate, block, 1 };
    for (auto& channel : filters)
    {
        for (auto& f : channel)
        {
            f.reset();
            f.prepare(spec);
        }
    }
    for (int ch = 0; ch < 2; ++ch)
    {
        hpfFilters[static_cast<size_t>(ch)].reset();
        hpfFilters[static_cast<size_t>(ch)].prepare(spec);
        lpfFilters[static_cast<size_t>(ch)].reset();
        lpfFilters[static_cast<size_t>(ch)].prepare(spec);
        for (int st = 0; st < 2; ++st)
        {
            mbLowLp[static_cast<size_t>(ch)][static_cast<size_t>(st)].reset();
            mbLowLp[static_cast<size_t>(ch)][static_cast<size_t>(st)].prepare(spec);
            mbLowHp[static_cast<size_t>(ch)][static_cast<size_t>(st)].reset();
            mbLowHp[static_cast<size_t>(ch)][static_cast<size_t>(st)].prepare(spec);
            mbHighLp[static_cast<size_t>(ch)][static_cast<size_t>(st)].reset();
            mbHighLp[static_cast<size_t>(ch)][static_cast<size_t>(st)].prepare(spec);
            mbHighHp[static_cast<size_t>(ch)][static_cast<size_t>(st)].reset();
            mbHighHp[static_cast<size_t>(ch)][static_cast<size_t>(st)].prepare(spec);
        }
    }

    updateFilterCoefficients();
    coefficientsDirty.store(false, std::memory_order_release);

    const auto maxDelay = static_cast<size_t>(sampleRate * 2.0) + 2;
    delayL.assign(maxDelay, 0.0f);
    delayR.assign(maxDelay, 0.0f);
    clearProcessingStateOnAudioThread();
    resetStateRequested.store(false, std::memory_order_release);
}

void RoyalAudioEngine::audioDeviceStopped()
{
    clearProcessingStateOnAudioThread();
}

void RoyalAudioEngine::clearProcessingStateOnAudioThread() noexcept
{
    for (auto& c : filters)
        for (auto& f : c)
            f.reset();
    for (int ch = 0; ch < 2; ++ch)
    {
        hpfFilters[static_cast<size_t>(ch)].reset();
        lpfFilters[static_cast<size_t>(ch)].reset();
        for (int st = 0; st < 2; ++st)
        {
            mbLowLp[static_cast<size_t>(ch)][static_cast<size_t>(st)].reset();
            mbLowHp[static_cast<size_t>(ch)][static_cast<size_t>(st)].reset();
            mbHighLp[static_cast<size_t>(ch)][static_cast<size_t>(st)].reset();
            mbHighHp[static_cast<size_t>(ch)][static_cast<size_t>(st)].reset();
        }
    }
    mbEnv = { 0.0f, 0.0f, 0.0f };
    mbGain = { 1.0f, 1.0f, 1.0f };
    agcRmsSq = 0.0f;
    agcGain = 1.0f;
    agcCurrentGainDb.store(0.0f, std::memory_order_relaxed);

    std::fill(delayL.begin(), delayL.end(), 0.0f);
    std::fill(delayR.begin(), delayR.end(), 0.0f);
    delayWrite = 0;

    gateEnvelope = { 0.0f, 0.0f };
    compEnvelope = { 0.0f, 0.0f };
    limiterGain = 1.0f;
    limiterGainReductionDb.store(0.0f, std::memory_order_relaxed);
    peakL.store(0.0f, std::memory_order_relaxed);
    peakR.store(0.0f, std::memory_order_relaxed);
    exciterLow = { 0.0f, 0.0f };
    reverb.reset();

    fftWritePosition = 0;
    fftData.fill(0.0f);
    fftWork.fill(0.0f);
    for (auto& s : spectrum)
        s.store(0.0f, std::memory_order_relaxed);
}

void RoyalAudioEngine::requestStateReset() noexcept
{
    resetStateRequested.store(true, std::memory_order_release);
}

void RoyalAudioEngine::setBandGain(int b, float v) noexcept
{
    if (b >= 0 && b < bandCount)
    {
        bandGains[static_cast<size_t>(b)].store(juce::jlimit(-12.0f, 12.0f, v), std::memory_order_relaxed);
        coefficientsDirty.store(true, std::memory_order_release);
    }
}

float RoyalAudioEngine::getBandGain(int b) const noexcept
{
    return (b >= 0 && b < bandCount)
               ? bandGains[static_cast<size_t>(b)].load(std::memory_order_relaxed)
               : 0.0f;
}

void RoyalAudioEngine::resetAllBands() noexcept
{
    for (auto& g : bandGains)
        g.store(0.0f, std::memory_order_relaxed);
    coefficientsDirty.store(true, std::memory_order_release);
}

void RoyalAudioEngine::setHighPassHz(float hz) noexcept
{
    highPassHz.store(juce::jlimit(20.0f, 200.0f, hz), std::memory_order_relaxed);
    coefficientsDirty.store(true, std::memory_order_release);
}

float RoyalAudioEngine::getHighPassHz() const noexcept
{
    return highPassHz.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::setLowPassHz(float hz) noexcept
{
    lowPassHz.store(juce::jlimit(4000.0f, 20000.0f, hz), std::memory_order_relaxed);
    coefficientsDirty.store(true, std::memory_order_release);
}

float RoyalAudioEngine::getLowPassHz() const noexcept
{
    return lowPassHz.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::setInputGain(float v) noexcept
{
    inputGainDb.store(juce::jlimit(-12.0f, 12.0f, v), std::memory_order_relaxed);
}

float RoyalAudioEngine::getInputGain() const noexcept
{
    return inputGainDb.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::setMasterGain(float v) noexcept
{
    masterGainDb.store(juce::jlimit(-24.0f, 12.0f, v), std::memory_order_relaxed);
}

float RoyalAudioEngine::getMasterGain() const noexcept
{
    return masterGainDb.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::setBypass(bool v) noexcept
{
    bypass.store(v, std::memory_order_relaxed);
}

bool RoyalAudioEngine::isBypassed() const noexcept
{
    return bypass.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::setParameter(Parameter p, float v) noexcept
{
    if (p < 0 || p >= ParameterCount)
        return;

    static constexpr float lo[ParameterCount] = { -90.0f, -60.0f, 1.0f, 0.0f, 0.0f, 50.0f, 0.0f, 0.0f, -12.0f, 0.05f };
    static constexpr float hi[ParameterCount] = { -20.0f,   0.0f, 20.0f, 0.8f, 0.8f, 1000.0f, 2.0f, 1.0f, -0.1f, 0.95f };
    parameters[static_cast<size_t>(p)].store(juce::jlimit(lo[p], hi[p], v), std::memory_order_relaxed);
}

float RoyalAudioEngine::getParameter(Parameter p) const noexcept
{
    return (p >= 0 && p < ParameterCount)
               ? parameters[static_cast<size_t>(p)].load(std::memory_order_relaxed)
               : 0.0f;
}

void RoyalAudioEngine::setSpectrumPost(bool post) noexcept
{
    postSpectrum.store(post, std::memory_order_relaxed);
}

bool RoyalAudioEngine::isSpectrumPost() const noexcept
{
    return postSpectrum.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::setAgcEnabled(bool enabled) noexcept
{
    agcEnabled.store(enabled, std::memory_order_relaxed);
    if (!enabled)
        agcCurrentGainDb.store(0.0f, std::memory_order_relaxed);
}

bool RoyalAudioEngine::isAgcEnabled() const noexcept
{
    return agcEnabled.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::setAgcTargetDb(float db) noexcept
{
    agcTargetDb.store(juce::jlimit(-24.0f, -6.0f, db), std::memory_order_relaxed);
}

float RoyalAudioEngine::getAgcTargetDb() const noexcept
{
    return agcTargetDb.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::setAgcMaxBoostDb(float db) noexcept
{
    agcMaxBoostDb.store(juce::jlimit(0.0f, 12.0f, db), std::memory_order_relaxed);
}

float RoyalAudioEngine::getAgcMaxBoostDb() const noexcept
{
    return agcMaxBoostDb.load(std::memory_order_relaxed);
}

float RoyalAudioEngine::getAgcCurrentGainDb() const noexcept
{
    return agcCurrentGainDb.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::setMultibandEnabled(bool enabled) noexcept
{
    multibandEnabled.store(enabled, std::memory_order_relaxed);
}

bool RoyalAudioEngine::isMultibandEnabled() const noexcept
{
    return multibandEnabled.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::setMultibandThreshDb(int band, float db) noexcept
{
    if (band >= 0 && band < 3)
        multibandThreshDb[static_cast<size_t>(band)].store(juce::jlimit(-36.0f, 0.0f, db), std::memory_order_relaxed);
}

float RoyalAudioEngine::getMultibandThreshDb(int band) const noexcept
{
    return (band >= 0 && band < 3)
               ? multibandThreshDb[static_cast<size_t>(band)].load(std::memory_order_relaxed)
               : -18.0f;
}

void RoyalAudioEngine::consumeOutputPeaks(float& outL, float& outR) noexcept
{
    outL = peakL.exchange(0.0f, std::memory_order_relaxed);
    outR = peakR.exchange(0.0f, std::memory_order_relaxed);
}

bool RoyalAudioEngine::isClippedL() const noexcept
{
    return clipL.load(std::memory_order_relaxed);
}

bool RoyalAudioEngine::isClippedR() const noexcept
{
    return clipR.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::resetClipIndicators() noexcept
{
    clipL.store(false, std::memory_order_relaxed);
    clipR.store(false, std::memory_order_relaxed);
}

float RoyalAudioEngine::getLimiterGainReductionDb() const noexcept
{
    return limiterGainReductionDb.load(std::memory_order_relaxed);
}

double RoyalAudioEngine::getCurrentSampleRate() const noexcept
{
    return activeSampleRate.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::updateFilterCoefficients() noexcept
{
    const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    constexpr float q = 4.318f;

    for (int i = 0; i < bandCount; ++i)
    {
        const double f = juce::jlimit(10.0, sr * 0.45, static_cast<double>(kBandFrequencies[static_cast<size_t>(i)]));
        const float gainDb = bandGains[static_cast<size_t>(i)].load(std::memory_order_relaxed);
        const auto coeff = juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter(
            sr, static_cast<float>(f), q, juce::Decibels::decibelsToGain(gainDb));

        for (int ch = 0; ch < 2; ++ch)
        {
            auto& filter = filters[static_cast<size_t>(ch)][static_cast<size_t>(i)];
            if (filter.coefficients != nullptr)
                *filter.coefficients = coeff;
        }
    }

    const float hpf = static_cast<float>(juce::jlimit(15.0, sr * 0.4, static_cast<double>(highPassHz.load(std::memory_order_relaxed))));
    const float lpf = static_cast<float>(juce::jlimit(1000.0, sr * 0.45, static_cast<double>(lowPassHz.load(std::memory_order_relaxed))));
    const auto hpfCoeff = juce::dsp::IIR::ArrayCoefficients<float>::makeHighPass(sr, hpf, 0.7071f);
    const auto lpfCoeff = juce::dsp::IIR::ArrayCoefficients<float>::makeLowPass(sr, lpf, 0.7071f);

    for (int ch = 0; ch < 2; ++ch)
    {
        if (hpfFilters[static_cast<size_t>(ch)].coefficients != nullptr)
            *hpfFilters[static_cast<size_t>(ch)].coefficients = hpfCoeff;
        if (lpfFilters[static_cast<size_t>(ch)].coefficients != nullptr)
            *lpfFilters[static_cast<size_t>(ch)].coefficients = lpfCoeff;
    }

    // Linkwitz-Riley 4th-order crossover (two cascaded Q=0.7071 Butterworth stages)
    const float xoLow = static_cast<float>(juce::jlimit(60.0, sr * 0.2, 180.0));
    const float xoHigh = static_cast<float>(juce::jlimit(800.0, sr * 0.4, 3500.0));
    const auto lpL = juce::dsp::IIR::ArrayCoefficients<float>::makeLowPass(sr, xoLow, 0.70710678f);
    const auto hpL = juce::dsp::IIR::ArrayCoefficients<float>::makeHighPass(sr, xoLow, 0.70710678f);
    const auto lpH = juce::dsp::IIR::ArrayCoefficients<float>::makeLowPass(sr, xoHigh, 0.70710678f);
    const auto hpH = juce::dsp::IIR::ArrayCoefficients<float>::makeHighPass(sr, xoHigh, 0.70710678f);

    for (int ch = 0; ch < 2; ++ch)
    {
        for (int st = 0; st < 2; ++st)
        {
            if (mbLowLp[static_cast<size_t>(ch)][static_cast<size_t>(st)].coefficients != nullptr)
                *mbLowLp[static_cast<size_t>(ch)][static_cast<size_t>(st)].coefficients = lpL;
            if (mbLowHp[static_cast<size_t>(ch)][static_cast<size_t>(st)].coefficients != nullptr)
                *mbLowHp[static_cast<size_t>(ch)][static_cast<size_t>(st)].coefficients = hpL;
            if (mbHighLp[static_cast<size_t>(ch)][static_cast<size_t>(st)].coefficients != nullptr)
                *mbHighLp[static_cast<size_t>(ch)][static_cast<size_t>(st)].coefficients = lpH;
            if (mbHighHp[static_cast<size_t>(ch)][static_cast<size_t>(st)].coefficients != nullptr)
                *mbHighHp[static_cast<size_t>(ch)][static_cast<size_t>(st)].coefficients = hpH;
        }
    }
}

void RoyalAudioEngine::pushSpectrumSample(float x) noexcept
{
    fftData[static_cast<size_t>(fftWritePosition)] = x;
    if (++fftWritePosition >= fftSize)
    {
        fftWritePosition = 0;
        std::copy(fftData.begin(), fftData.end(), fftWork.begin());
        window.multiplyWithWindowingTable(fftWork.data(), fftSize);
        fft.performFrequencyOnlyForwardTransform(fftWork.data());

        constexpr float normFactor = 1.0f / static_cast<float>(fftSize / 2);
        for (int i = 0; i < spectrumBins; ++i)
        {
            const float mag = fftWork[static_cast<size_t>(i)] * normFactor;
            const float db = juce::Decibels::gainToDecibels(mag, -72.0f);
            spectrum[static_cast<size_t>(i)].store(
                juce::jlimit(0.0f, 1.0f, (db + 72.0f) / 72.0f),
                std::memory_order_relaxed);
        }
    }
}

void RoyalAudioEngine::getSpectrum(std::array<float, spectrumBins>& d) const noexcept
{
    for (size_t i = 0; i < d.size(); ++i)
        d[i] = spectrum[i].load(std::memory_order_relaxed);
}

void RoyalAudioEngine::audioDeviceIOCallbackWithContext(
    const float* const* in, int nIn,
    float* const* out, int nOut, int n,
    const juce::AudioIODeviceCallbackContext&)
{
    juce::ScopedNoDenormals noDenormals;
    if (n <= 0 || out == nullptr)
        return;

    if (resetStateRequested.exchange(false, std::memory_order_acquire))
        clearProcessingStateOnAudioThread();

    if (coefficientsDirty.exchange(false, std::memory_order_acquire))
        updateFilterCoefficients();

    const bool bp = bypass.load(std::memory_order_relaxed);
    const bool usePostSpec = postSpectrum.load(std::memory_order_relaxed);
    const float sr = static_cast<float>(sampleRate > 0.0 ? sampleRate : 48000.0);

    const float inputGain = juce::Decibels::decibelsToGain(inputGainDb.load(std::memory_order_relaxed));
    const float master = juce::Decibels::decibelsToGain(masterGainDb.load(std::memory_order_relaxed));
    const float hpfVal = highPassHz.load(std::memory_order_relaxed);
    const float lpfVal = lowPassHz.load(std::memory_order_relaxed);
    const bool hpfOn = (hpfVal > 20.5f);
    const bool lpfOn = (lpfVal < 19950.0f);

    const float gateDb = parameters[GateThreshold].load(std::memory_order_relaxed);
    const float compThrDb = parameters[CompressorThreshold].load(std::memory_order_relaxed);
    const float compThr = juce::Decibels::decibelsToGain(compThrDb);
    const float ratio = parameters[CompressorRatio].load(std::memory_order_relaxed);
    const float revMix = parameters[ReverbMix].load(std::memory_order_relaxed);
    const float revSize = parameters[ReverbSize].load(std::memory_order_relaxed);
    const float delMix = parameters[DelayMix].load(std::memory_order_relaxed);
    const float delayMs = parameters[DelayTimeMs].load(std::memory_order_relaxed);
    const float width = parameters[StereoWidth].load(std::memory_order_relaxed);
    const float exciter = parameters[ExciterAmount].load(std::memory_order_relaxed);
    const float limit = juce::Decibels::decibelsToGain(parameters[LimiterCeiling].load(std::memory_order_relaxed));
    const float gateThreshold = juce::Decibels::decibelsToGain(gateDb);

    // Precompute smoothing coefficients once per block (avoids expensive std::exp per sample!)
    const float gateAtk = std::exp(-1.0f / (0.005f * sr));
    const float gateRel = std::exp(-1.0f / (0.140f * sr));
    const float compAtk = std::exp(-1.0f / (0.012f * sr));
    const float compRel = std::exp(-1.0f / (0.150f * sr));
    // Smooth 180 ms limiter release prevents audible pumping / dropouts on bass peaks.
    const float limRel = std::exp(-1.0f / (0.180f * sr));
    const float exciterCoeff = std::exp(-2.0f * pi * 2500.0f / sr);

    const size_t delaySamples = delayL.size() > 1
        ? juce::jlimit(static_cast<size_t>(1), delayL.size() - 1, static_cast<size_t>(sr * delayMs / 1000.0f))
        : static_cast<size_t>(1);

    // 1. Copy input -> output.
    for (int ch = 0; ch < nOut; ++ch)
    {
        float* dst = out[ch];
        if (dst == nullptr)
            continue;
        const int ic = (nIn > 0) ? juce::jmin(ch, nIn - 1) : -1;
        const float* src = (ic >= 0 && in != nullptr && in[ic] != nullptr) ? in[ic] : nullptr;
        if (src != nullptr)
            juce::FloatVectorOperations::copy(dst, src, n);
        else
            juce::FloatVectorOperations::clear(dst, n);
    }

    // Feed PRE-EQ spectrum before any processing
    if (!usePostSpec && nIn > 0 && in != nullptr && in[0] != nullptr)
    {
        const float* inR = (nIn > 1 && in[1] != nullptr) ? in[1] : in[0];
        for (int i = 0; i < n; ++i)
            pushSpectrumSample(0.5f * (in[0][i] + inR[i]));
    }

    if (!bp)
    {
        // 2. Input Trim (before EQ & Effects)
        if (std::abs(inputGain - 1.0f) > 1.0e-4f)
        {
            for (int ch = 0; ch < juce::jmin(2, nOut); ++ch)
                if (out[ch] != nullptr)
                    juce::FloatVectorOperations::multiply(out[ch], inputGain, n);
        }

        // 3. HPF / LPF -> 31-Band Graphic EQ (ISO Q = 4.318)
        for (int ch = 0; ch < juce::jmin(2, nOut); ++ch)
        {
            float* chPtr = out[ch];
            if (chPtr == nullptr)
                continue;
            juce::dsp::AudioBlock<float> block(&chPtr, 1, static_cast<size_t>(n));
            juce::dsp::ProcessContextReplacing<float> ctx(block);
            if (hpfOn)
                hpfFilters[static_cast<size_t>(ch)].process(ctx);
            if (lpfOn)
                lpfFilters[static_cast<size_t>(ch)].process(ctx);
            for (int b = 0; b < bandCount; ++b)
                filters[static_cast<size_t>(ch)][static_cast<size_t>(b)].process(ctx);
        }

        // 3b. Auto-Leveler (AGC) - smooth slow RMS loudness rider
        if (agcEnabled.load(std::memory_order_relaxed))
        {
            const float targetRms = juce::Decibels::decibelsToGain(agcTargetDb.load(std::memory_order_relaxed));
            const float maxBoost = juce::Decibels::decibelsToGain(agcMaxBoostDb.load(std::memory_order_relaxed));
            const float minGain = juce::Decibels::decibelsToGain(-12.0f);
            constexpr float silenceFloorSq = 1.58e-5f; // ~ -48 dBFS

            const float rmsCoeff = std::exp(-1.0f / (0.400f * sr));
            const float gainDownCoeff = std::exp(-1.0f / (0.600f * sr));
            const float gainUpCoeff = std::exp(-1.0f / (2.200f * sr));
            const float idleRelaxCoeff = std::exp(-1.0f / (4.000f * sr));

            for (int i = 0; i < n; ++i)
            {
                const float l = (out[0] != nullptr) ? out[0][i] : 0.0f;
                const float r = (nOut > 1 && out[1] != nullptr) ? out[1][i] : l;
                const float pwr = 0.5f * (l * l + r * r);
                agcRmsSq = rmsCoeff * agcRmsSq + (1.0f - rmsCoeff) * pwr;

                float desiredGain = 1.0f;
                float coeff = idleRelaxCoeff;
                if (agcRmsSq > silenceFloorSq)
                {
                    const float rms = std::sqrt(agcRmsSq);
                    desiredGain = juce::jlimit(minGain, maxBoost, targetRms / juce::jmax(rms, 1.0e-6f));
                    coeff = (desiredGain < agcGain) ? gainDownCoeff : gainUpCoeff;
                }

                agcGain = coeff * agcGain + (1.0f - coeff) * desiredGain;

                if (out[0] != nullptr)
                    out[0][i] = l * agcGain;
                if (nOut > 1 && out[1] != nullptr)
                    out[1][i] = r * agcGain;
            }
            agcCurrentGainDb.store(juce::Decibels::gainToDecibels(agcGain, -24.0f), std::memory_order_relaxed);
        }
        else
        {
            agcGain = 0.995f * agcGain + 0.005f;
            agcCurrentGainDb.store(0.0f, std::memory_order_relaxed);
        }

        // 3c. 3-Band Multiband Compressor (Low <180Hz / Mid 180Hz-3.5kHz / High >3.5kHz)
        if (multibandEnabled.load(std::memory_order_relaxed))
        {
            const std::array<float, 3> thrDb = {
                multibandThreshDb[0].load(std::memory_order_relaxed),
                multibandThreshDb[1].load(std::memory_order_relaxed),
                multibandThreshDb[2].load(std::memory_order_relaxed)
            };
            const std::array<float, 3> thrLin = {
                juce::Decibels::decibelsToGain(thrDb[0]),
                juce::Decibels::decibelsToGain(thrDb[1]),
                juce::Decibels::decibelsToGain(thrDb[2])
            };
            static constexpr std::array<float, 3> ratios = { 3.0f, 2.8f, 2.8f };
            const std::array<float, 3> atk = {
                std::exp(-1.0f / (0.020f * sr)),
                std::exp(-1.0f / (0.010f * sr)),
                std::exp(-1.0f / (0.006f * sr))
            };
            const std::array<float, 3> rel = {
                std::exp(-1.0f / (0.180f * sr)),
                std::exp(-1.0f / (0.130f * sr)),
                std::exp(-1.0f / (0.100f * sr))
            };

            for (int i = 0; i < n; ++i)
            {
                const float inL = (out[0] != nullptr) ? out[0][i] : 0.0f;
                const float inR = (nOut > 1 && out[1] != nullptr) ? out[1][i] : inL;

                float bandL[3] {};
                float bandR[3] {};

                for (int ch = 0; ch < 2; ++ch)
                {
                    const float x = (ch == 0) ? inL : inR;
                    const size_t cIdx = static_cast<size_t>(ch);

                    float lo = mbLowLp[cIdx][0].processSample(x);
                    lo = mbLowLp[cIdx][1].processSample(lo);

                    float rest = mbLowHp[cIdx][0].processSample(x);
                    rest = mbLowHp[cIdx][1].processSample(rest);

                    float mid = mbHighLp[cIdx][0].processSample(rest);
                    mid = mbHighLp[cIdx][1].processSample(mid);

                    float hi = mbHighHp[cIdx][0].processSample(rest);
                    hi = mbHighHp[cIdx][1].processSample(hi);

                    if (ch == 0)
                    {
                        bandL[0] = lo; bandL[1] = mid; bandL[2] = hi;
                    }
                    else
                    {
                        bandR[0] = lo; bandR[1] = mid; bandR[2] = hi;
                    }
                }

                float sumL = 0.0f;
                float sumR = 0.0f;
                for (int b = 0; b < 3; ++b)
                {
                    const size_t bi = static_cast<size_t>(b);
                    const float peak = juce::jmax(std::abs(bandL[b]), std::abs(bandR[b]));
                    const float c = (peak > mbEnv[bi]) ? atk[bi] : rel[bi];
                    mbEnv[bi] = c * mbEnv[bi] + (1.0f - c) * peak;

                    float targetG = 1.0f;
                    if (mbEnv[bi] > thrLin[bi])
                    {
                        const float envDb = juce::Decibels::gainToDecibels(mbEnv[bi], -60.0f);
                        const float over = envDb - thrDb[bi];
                        const float redDb = over - (over / ratios[bi]);
                        targetG = juce::Decibels::decibelsToGain(-redDb);
                    }
                    mbGain[bi] = 0.90f * mbGain[bi] + 0.10f * targetG;

                    sumL += bandL[b] * mbGain[bi];
                    sumR += bandR[b] * mbGain[bi];
                }

                if (out[0] != nullptr)
                    out[0][i] = sumL;
                if (nOut > 1 && out[1] != nullptr)
                    out[1][i] = sumR;
            }
        }

        // 4. Noise Gate -> Compressor -> Exciter -> Stereo Width -> Delay
        const bool gateOn = (gateDb > -89.0f);
        const bool compOn = (ratio > 1.01f);
        const bool exciterOn = (exciter > 0.001f);
        const bool delayOn = (!delayL.empty() && delMix > 0.001f);

        for (int i = 0; i < n; ++i)
        {
            float l = (out[0] != nullptr) ? out[0][i] : 0.0f;
            float r = (nOut > 1 && out[1] != nullptr) ? out[1][i] : l;
            float* s[2] = { &l, &r };

            if (gateOn || compOn || exciterOn)
            {
                for (int ch = 0; ch < 2; ++ch)
                {
                    float x = *s[ch];
                    const float a = std::abs(x);

                    if (gateOn)
                    {
                        gateEnvelope[static_cast<size_t>(ch)] = (a > gateEnvelope[static_cast<size_t>(ch)])
                            ? gateAtk * gateEnvelope[static_cast<size_t>(ch)] + (1.0f - gateAtk) * a
                            : gateRel * gateEnvelope[static_cast<size_t>(ch)] + (1.0f - gateRel) * a;
                        const float g = gateEnvelope[static_cast<size_t>(ch)] < gateThreshold
                            ? juce::jlimit(0.0f, 1.0f, gateEnvelope[static_cast<size_t>(ch)] / juce::jmax(1.0e-6f, gateThreshold))
                            : 1.0f;
                        x *= g;
                    }

                    if (compOn)
                    {
                        const float aComp = std::abs(x);
                        compEnvelope[static_cast<size_t>(ch)] = (aComp > compEnvelope[static_cast<size_t>(ch)])
                            ? compAtk * compEnvelope[static_cast<size_t>(ch)] + (1.0f - compAtk) * aComp
                            : compRel * compEnvelope[static_cast<size_t>(ch)] + (1.0f - compRel) * aComp;
                        if (compEnvelope[static_cast<size_t>(ch)] > compThr)
                        {
                            const float levelDb = juce::Decibels::gainToDecibels(compEnvelope[static_cast<size_t>(ch)]);
                            const float over = levelDb - compThrDb;
                            const float reduction = over - (over / ratio);
                            x *= juce::Decibels::decibelsToGain(-reduction);
                        }
                    }

                    if (exciterOn)
                    {
                        exciterLow[static_cast<size_t>(ch)] = exciterCoeff * exciterLow[static_cast<size_t>(ch)] + (1.0f - exciterCoeff) * x;
                        const float hi = x - exciterLow[static_cast<size_t>(ch)];
                        x += exciter * (std::tanh(hi * 2.0f) - hi * 0.5f);
                    }

                    *s[ch] = x;
                }
            }

            if (std::abs(width - 1.0f) > 1.0e-3f)
            {
                const float mid = (l + r) * 0.5f;
                const float side = (l - r) * 0.5f;
                l = mid + side * width;
                r = mid - side * width;
            }

            if (delayOn)
            {
                const size_t read = (delayWrite + delayL.size() - delaySamples) % delayL.size();
                const float dl = delayL[read];
                const float dr = delayR[read];
                delayL[delayWrite] = l + dl * 0.22f;
                delayR[delayWrite] = r + dr * 0.22f;
                l = l * (1.0f - delMix) + dl * delMix;
                r = r * (1.0f - delMix) + dr * delMix;
                if (++delayWrite >= delayL.size())
                    delayWrite = 0;
            }

            if (out[0] != nullptr)
                out[0][i] = l;
            if (nOut > 1 && out[1] != nullptr)
                out[1][i] = r;
        }

        // 5. Reverb (natural tail after gate/compressor/exciter)
        if (revMix > 0.001f && nOut >= 2 && out[0] != nullptr && out[1] != nullptr)
        {
            reverbParameters.roomSize = revSize;
            reverbParameters.damping = 0.5f + (1.0f - revSize) * 0.25f;
            reverbParameters.wetLevel = revMix;
            reverbParameters.dryLevel = 1.0f - revMix * 0.5f;
            reverb.setParameters(reverbParameters);
            reverb.processStereo(out[0], out[1], n);
        }

        // 6. Master Gain -> Smooth Stereo-Linked Peak Limiter
        float blockMinGain = 1.0f;
        for (int i = 0; i < n; ++i)
        {
            float l = ((out[0] != nullptr) ? out[0][i] : 0.0f) * master;
            float r = ((nOut > 1 && out[1] != nullptr) ? out[1][i] : l) * master;

            if (std::abs(l) >= 0.999f)
                clipL.store(true, std::memory_order_relaxed);
            if (std::abs(r) >= 0.999f)
                clipR.store(true, std::memory_order_relaxed);

            const float peak = juce::jmax(std::abs(l), std::abs(r));
            const float target = peak > limit ? limit / juce::jmax(peak, 1.0e-9f) : 1.0f;

            // Smooth attack & 180ms release eliminates harsh pumping/dropout artifacts.
            limiterGain = (target < limiterGain)
                              ? target
                              : limRel * limiterGain + (1.0f - limRel) * target;

            if (limiterGain < blockMinGain)
                blockMinGain = limiterGain;

            l = juce::jlimit(-limit, limit, l * limiterGain);
            r = juce::jlimit(-limit, limit, r * limiterGain);

            if (out[0] != nullptr)
                out[0][i] = std::isfinite(l) ? l : 0.0f;
            if (nOut > 1 && out[1] != nullptr)
                out[1][i] = std::isfinite(r) ? r : 0.0f;
            for (int ch = 2; ch < nOut; ++ch)
                if (out[ch] != nullptr)
                    out[ch][i] = 0.0f;
        }

        const float grDb = blockMinGain < 0.9999f
                               ? juce::Decibels::gainToDecibels(blockMinGain, -60.0f)
                               : 0.0f;
        limiterGainReductionDb.store(grDb, std::memory_order_relaxed);
    }
    else
    {
        limiterGainReductionDb.store(0.0f, std::memory_order_relaxed);
    }

    // Track output peak meters (L/R)
    float blkL = 0.0f;
    float blkR = 0.0f;
    if (out[0] != nullptr)
    {
        for (int i = 0; i < n; ++i)
            blkL = juce::jmax(blkL, std::abs(out[0][i]));
    }
    if (nOut > 1 && out[1] != nullptr)
    {
        for (int i = 0; i < n; ++i)
            blkR = juce::jmax(blkR, std::abs(out[1][i]));
    }
    else
    {
        blkR = blkL;
    }

    if (bp)
    {
        if (blkL >= 0.999f) clipL.store(true, std::memory_order_relaxed);
        if (blkR >= 0.999f) clipR.store(true, std::memory_order_relaxed);
    }

    const float prevL = peakL.load(std::memory_order_relaxed);
    if (blkL > prevL) peakL.store(blkL, std::memory_order_relaxed);
    const float prevR = peakR.load(std::memory_order_relaxed);
    if (blkR > prevR) peakR.store(blkR, std::memory_order_relaxed);

    // Feed POST-EQ spectrum after all processing
    if (usePostSpec && out[0] != nullptr)
    {
        const float* outR = (nOut > 1 && out[1] != nullptr) ? out[1] : out[0];
        for (int i = 0; i < n; ++i)
            pushSpectrumSample(0.5f * (out[0][i] + outR[i]));
    }
}
