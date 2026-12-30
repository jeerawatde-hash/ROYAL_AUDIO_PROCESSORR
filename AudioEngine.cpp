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
const char* kChannelNames[RoyalAudioEngine::channelCount] = {
    "YOUTUBE", "MIC", "LINE IN"
};
constexpr float pi = 3.14159265358979323846f;
} // namespace

RoyalAudioEngine::RoyalAudioEngine()
{
    for (auto& s : spectrum)
        s.store(0.0f, std::memory_order_relaxed);
    for (auto& t : multibandThreshDb)
        t.store(-18.0f, std::memory_order_relaxed);
    for (auto& w : imagerWidths)
        w.store(1.0f, std::memory_order_relaxed);
    xoverHz[0].store(180.0f, std::memory_order_relaxed);
    xoverHz[1].store(3500.0f, std::memory_order_relaxed);

    const float defaults[ParameterCount] = {
        -90.0f, -18.0f, 1.0f, 0.0f, 0.0f, 250.0f, 1.0f, 0.0f, -1.0f, 0.35f,
        0.22f, 6500.0f, 0.0f, 15.0f, 0.55f, 0.0f
    };

    for (int c = 0; c < channelCount; ++c)
    {
        auto& ch = channels[static_cast<size_t>(c)];
        ch.volumeDb.store(0.0f, std::memory_order_relaxed);
        ch.muted.store(false, std::memory_order_relaxed);
        ch.peak.store(0.0f, std::memory_order_relaxed);
        ch.hpfHz.store(c == Mic ? 80.0f : 20.0f, std::memory_order_relaxed);
        ch.lpfHz.store(20000.0f, std::memory_order_relaxed);
        ch.coeffsDirty.store(true, std::memory_order_relaxed);

        for (auto& g : ch.bandGains)
            g.store(0.0f, std::memory_order_relaxed);
        for (int i = 0; i < ParameterCount; ++i)
            ch.params[static_cast<size_t>(i)].store(defaults[i], std::memory_order_relaxed);
        for (int i = 0; i < FxModuleCount; ++i)
            ch.fxEnabled[static_cast<size_t>(i)].store(true, std::memory_order_relaxed);

        ch.reverbParams.roomSize = 0.35f;
        ch.reverbParams.damping = 0.66f;
        ch.reverbParams.wetLevel = 0.0f;
        ch.reverbParams.dryLevel = 1.0f;
        ch.reverbParams.width = 1.0f;
        ch.reverb.setParameters(ch.reverbParams);
    }
}

const std::array<float, RoyalAudioEngine::bandCount>& RoyalAudioEngine::getFrequencies() noexcept
{
    return kBandFrequencies;
}

const char* RoyalAudioEngine::getChannelName(int ch) noexcept
{
    return (ch >= 0 && ch < channelCount) ? kChannelNames[ch] : "CH";
}

MixerInputRing& RoyalAudioEngine::getInputRing(int ch) noexcept
{
    return inputRings[static_cast<size_t>(juce::jlimit(0, channelCount - 1, ch))];
}

void RoyalAudioEngine::resetInputRing(int ch) noexcept
{
    if (ch >= 0 && ch < channelCount)
        inputRings[static_cast<size_t>(ch)].reset();
}

void RoyalAudioEngine::setActiveEditChannel(int ch) noexcept
{
    activeEditChannel.store(juce::jlimit(0, channelCount - 1, ch), std::memory_order_relaxed);
}

int RoyalAudioEngine::getActiveEditChannel() const noexcept
{
    return activeEditChannel.load(std::memory_order_relaxed);
}

void RoyalAudioEngine::audioDeviceAboutToStart(juce::AudioIODevice* device)
{
    sampleRate = (device != nullptr && device->getCurrentSampleRate() > 0.0)
                     ? device->getCurrentSampleRate()
                     : 48000.0;
    activeSampleRate.store(sampleRate, std::memory_order_relaxed);

    const auto block = static_cast<juce::uint32>(
        device != nullptr ? juce::jmax(1, device->getCurrentBufferSizeSamples()) : 480);
    const size_t scratchSize = juce::jmax(static_cast<size_t>(4096), static_cast<size_t>(block) * 2);
    scratchL.assign(scratchSize, 0.0f);
    scratchR.assign(scratchSize, 0.0f);

    const juce::dsp::ProcessSpec spec { sampleRate, block, 1 };
    const auto maxDelay = static_cast<size_t>(sampleRate * 2.0) + 2;

    for (int c = 0; c < channelCount; ++c)
    {
        auto& ch = channels[static_cast<size_t>(c)];
        for (int s = 0; s < 2; ++s)
        {
            for (auto& f : ch.filters[static_cast<size_t>(s)])
            {
                f.reset();
                f.prepare(spec);
            }
            ch.hpfFilters[static_cast<size_t>(s)].reset();
            ch.hpfFilters[static_cast<size_t>(s)].prepare(spec);
            ch.lpfFilters[static_cast<size_t>(s)].reset();
            ch.lpfFilters[static_cast<size_t>(s)].prepare(spec);
            ch.bassCutFilters[static_cast<size_t>(s)].reset();
            ch.bassCutFilters[static_cast<size_t>(s)].prepare(spec);
        }
        const size_t maxPre = static_cast<size_t>(sampleRate * 0.15) + 16;
        ch.delayL.assign(maxDelay, 0.0f);
        ch.delayR.assign(maxDelay, 0.0f);
        ch.delayLpState = { 0.0f, 0.0f };
        ch.delayDuckEnv = 0.0f;
        ch.revPreL.assign(maxPre, 0.0f);
        ch.revPreR.assign(maxPre, 0.0f);
        ch.revPreWrite = 0;
        updateChannelCoefficients(c);
        ch.coeffsDirty.store(false, std::memory_order_release);
    }

    for (int s = 0; s < 2; ++s)
    {
        for (int st = 0; st < 2; ++st)
        {
            subsonicFilters[static_cast<size_t>(s)][static_cast<size_t>(st)].reset();
            subsonicFilters[static_cast<size_t>(s)][static_cast<size_t>(st)].prepare(spec);
            mbLowLp[static_cast<size_t>(s)][static_cast<size_t>(st)].reset();
            mbLowLp[static_cast<size_t>(s)][static_cast<size_t>(st)].prepare(spec);
            mbLowHp[static_cast<size_t>(s)][static_cast<size_t>(st)].reset();
            mbLowHp[static_cast<size_t>(s)][static_cast<size_t>(st)].prepare(spec);
            mbHighLp[static_cast<size_t>(s)][static_cast<size_t>(st)].reset();
            mbHighLp[static_cast<size_t>(s)][static_cast<size_t>(st)].prepare(spec);
            mbHighHp[static_cast<size_t>(s)][static_cast<size_t>(st)].reset();
            mbHighHp[static_cast<size_t>(s)][static_cast<size_t>(st)].prepare(spec);
        }
    }

    updateSubsonicCoefficients();
    subsonicDirty.store(false, std::memory_order_release);
    updateCrossoverCoefficients();
    clearProcessingStateOnAudioThread();
    resetStateRequested.store(false, std::memory_order_release);
}

void RoyalAudioEngine::audioDeviceStopped()
{
    clearProcessingStateOnAudioThread();
}

void RoyalAudioEngine::clearProcessingStateOnAudioThread() noexcept
{
    for (int c = 0; c < channelCount; ++c)
    {
        auto& ch = channels[static_cast<size_t>(c)];
        for (int s = 0; s < 2; ++s)
        {
            for (auto& f : ch.filters[static_cast<size_t>(s)])
                f.reset();
            ch.hpfFilters[static_cast<size_t>(s)].reset();
            ch.lpfFilters[static_cast<size_t>(s)].reset();
            ch.bassCutFilters[static_cast<size_t>(s)].reset();
        }
        std::fill(ch.delayL.begin(), ch.delayL.end(), 0.0f);
        std::fill(ch.delayR.begin(), ch.delayR.end(), 0.0f);
        ch.delayWrite = 0;
        ch.delayLpState = { 0.0f, 0.0f };
        ch.delayDuckEnv = 0.0f;
        std::fill(ch.revPreL.begin(), ch.revPreL.end(), 0.0f);
        std::fill(ch.revPreR.begin(), ch.revPreR.end(), 0.0f);
        ch.revPreWrite = 0;
        ch.gateEnv = { 0.0f, 0.0f };
        ch.compEnv = { 0.0f, 0.0f };
        ch.exciterLow = { 0.0f, 0.0f };
        ch.reverb.reset();
        ch.peak.store(0.0f, std::memory_order_relaxed);
        {
            const double fs = juce::jmax(8000.0, currentSampleRate);
            // ITU-R BS.1770-4 Stage 1: High-shelf pre-filter (+4 dB @ 1681.97 Hz)
            const double db = 3.999843853973347;
            const double f0 = 1681.974450955533;
            const double Q = 0.7071752369554196;
            const double K = std::tan(juce::MathConstants<double>::pi * f0 / fs);
            const double Vh = std::pow(10.0, db / 20.0);
            const double Vb = std::pow(Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            auto shelfCoeffs = juce::dsp::IIR::Coefficients<float>::Ptr(new juce::dsp::IIR::Coefficients<float>(
                static_cast<float>((Vh + Vb * K / Q + K * K) / a0),
                static_cast<float>((2.0 * (K * K - Vh)) / a0),
                static_cast<float>((Vh - Vb * K / Q + K * K) / a0),
                1.0f,
                static_cast<float>((2.0 * (K * K - 1.0)) / a0),
                static_cast<float>((1.0 - K / Q + K * K) / a0)));
            // ITU-R BS.1770-4 Stage 2: RLB high-pass weighting (38.135 Hz)
            const double f0hp = 38.13547087602444;
            const double Qhp = 0.5003270373238773;
            const double Khp = std::tan(juce::MathConstants<double>::pi * f0hp / fs);
            const double a0hp = 1.0 + Khp / Qhp + Khp * Khp;
            auto hpCoeffs = juce::dsp::IIR::Coefficients<float>::Ptr(new juce::dsp::IIR::Coefficients<float>(
                1.0f, -2.0f, 1.0f,
                1.0f,
                static_cast<float>((2.0 * (Khp * Khp - 1.0)) / a0hp),
                static_cast<float>((1.0 - Khp / Qhp + Khp * Khp) / a0hp)));
            for (int s = 0; s < 2; ++s)
            {
                ch.agcKwShelf[static_cast<size_t>(s)].coefficients = shelfCoeffs;
                ch.agcKwShelf[static_cast<size_t>(s)].reset();
                ch.agcKwHp[static_cast<size_t>(s)].coefficients = hpCoeffs;
                ch.agcKwHp[static_cast<size_t>(s)].reset();
            }
        }
        ch.agcRmsSq = 0.0f;
        ch.agcSlowSq = 0.0f;
        ch.agcSilenceSamples = 0;
        ch.agcGain = 1.0f;
        ch.agcCurrentGainDb.store(0.0f, std::memory_order_relaxed);
    }

    for (int s = 0; s < 2; ++s)
    {
        for (int st = 0; st < 2; ++st)
        {
            subsonicFilters[static_cast<size_t>(s)][static_cast<size_t>(st)].reset();
            mbLowLp[static_cast<size_t>(s)][static_cast<size_t>(st)].reset();
            mbLowHp[static_cast<size_t>(s)][static_cast<size_t>(st)].reset();
            mbHighLp[static_cast<size_t>(s)][static_cast<size_t>(st)].reset();
            mbHighHp[static_cast<size_t>(s)][static_cast<size_t>(st)].reset();
        }
    }

    mbEnv = { 0.0f, 0.0f, 0.0f };
    mbGain = { 1.0f, 1.0f, 1.0f };
    // Per-channel AGC reset handled in channel loop above
    limiterGain = 1.0f;
    limiterGainReductionDb.store(0.0f, std::memory_order_relaxed);
    lufsMeanSq = 0.0f;
    shortTermLufs.store(-60.0f, std::memory_order_relaxed);
    peakL.store(0.0f, std::memory_order_relaxed);
    peakR.store(0.0f, std::memory_order_relaxed);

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

// --- Per-channel controls ---
void RoyalAudioEngine::setChannelVolumeDb(int ch, float db) noexcept
{
    if (ch >= 0 && ch < channelCount)
        channels[static_cast<size_t>(ch)].volumeDb.store(juce::jlimit(-36.0f, 12.0f, db), std::memory_order_relaxed);
}

float RoyalAudioEngine::getChannelVolumeDb(int ch) const noexcept
{
    return (ch >= 0 && ch < channelCount)
               ? channels[static_cast<size_t>(ch)].volumeDb.load(std::memory_order_relaxed)
               : 0.0f;
}

void RoyalAudioEngine::setChannelMuted(int ch, bool muted) noexcept
{
    if (ch >= 0 && ch < channelCount)
        channels[static_cast<size_t>(ch)].muted.store(muted, std::memory_order_relaxed);
}

bool RoyalAudioEngine::isChannelMuted(int ch) const noexcept
{
    return (ch >= 0 && ch < channelCount)
               ? channels[static_cast<size_t>(ch)].muted.load(std::memory_order_relaxed)
               : false;
}

float RoyalAudioEngine::consumeChannelPeak(int ch) noexcept
{
    return (ch >= 0 && ch < channelCount)
               ? channels[static_cast<size_t>(ch)].peak.exchange(0.0f, std::memory_order_relaxed)
               : 0.0f;
}

void RoyalAudioEngine::setChannelBandGain(int ch, int b, float v) noexcept
{
    if (ch >= 0 && ch < channelCount && b >= 0 && b < bandCount)
    {
        auto& c = channels[static_cast<size_t>(ch)];
        c.bandGains[static_cast<size_t>(b)].store(juce::jlimit(-12.0f, 12.0f, v), std::memory_order_relaxed);
        c.coeffsDirty.store(true, std::memory_order_release);
    }
}

float RoyalAudioEngine::getChannelBandGain(int ch, int b) const noexcept
{
    return (ch >= 0 && ch < channelCount && b >= 0 && b < bandCount)
               ? channels[static_cast<size_t>(ch)].bandGains[static_cast<size_t>(b)].load(std::memory_order_relaxed)
               : 0.0f;
}

void RoyalAudioEngine::resetChannelBands(int ch) noexcept
{
    if (ch >= 0 && ch < channelCount)
    {
        auto& c = channels[static_cast<size_t>(ch)];
        for (auto& g : c.bandGains)
            g.store(0.0f, std::memory_order_relaxed);
        c.coeffsDirty.store(true, std::memory_order_release);
    }
}

void RoyalAudioEngine::setChannelHighPassHz(int ch, float hz) noexcept
{
    if (ch >= 0 && ch < channelCount)
    {
        auto& c = channels[static_cast<size_t>(ch)];
        c.hpfHz.store(juce::jlimit(20.0f, 200.0f, hz), std::memory_order_relaxed);
        c.coeffsDirty.store(true, std::memory_order_release);
    }
}

float RoyalAudioEngine::getChannelHighPassHz(int ch) const noexcept
{
    return (ch >= 0 && ch < channelCount)
               ? channels[static_cast<size_t>(ch)].hpfHz.load(std::memory_order_relaxed)
               : 20.0f;
}

void RoyalAudioEngine::setChannelLowPassHz(int ch, float hz) noexcept
{
    if (ch >= 0 && ch < channelCount)
    {
        auto& c = channels[static_cast<size_t>(ch)];
        c.lpfHz.store(juce::jlimit(4000.0f, 20000.0f, hz), std::memory_order_relaxed);
        c.coeffsDirty.store(true, std::memory_order_release);
    }
}

float RoyalAudioEngine::getChannelLowPassHz(int ch) const noexcept
{
    return (ch >= 0 && ch < channelCount)
               ? channels[static_cast<size_t>(ch)].lpfHz.load(std::memory_order_relaxed)
               : 20000.0f;
}

void RoyalAudioEngine::setChannelParameter(int ch, Parameter p, float v) noexcept
{
    if (ch < 0 || ch >= channelCount || p < 0 || p >= ParameterCount)
        return;

    if (p == LimiterCeiling)
    {
        setLimiterCeilingDb(v);
        return;
    }

    static constexpr float lo[ParameterCount] = { -90.0f, -60.0f, 1.0f, 0.0f, 0.0f, 50.0f, 0.0f, 0.0f, -12.0f, 0.05f };
    static constexpr float hi[ParameterCount] = { -20.0f,   0.0f, 20.0f, 0.8f, 0.8f, 1000.0f, 2.0f, 1.0f, -0.1f, 0.95f };
    channels[static_cast<size_t>(ch)].params[static_cast<size_t>(p)].store(
        juce::jlimit(lo[p], hi[p], v), std::memory_order_relaxed);
}

float RoyalAudioEngine::getChannelParameter(int ch, Parameter p) const noexcept
{
    if (p == LimiterCeiling)
        return getLimiterCeilingDb();
    return (ch >= 0 && ch < channelCount && p >= 0 && p < ParameterCount)
               ? channels[static_cast<size_t>(ch)].params[static_cast<size_t>(p)].load(std::memory_order_relaxed)
               : 0.0f;
}

// --- Active edit channel wrappers ---
void RoyalAudioEngine::setBandGain(int b, float v) noexcept { setChannelBandGain(getActiveEditChannel(), b, v); }
float RoyalAudioEngine::getBandGain(int b) const noexcept { return getChannelBandGain(getActiveEditChannel(), b); }
void RoyalAudioEngine::resetAllBands() noexcept { resetChannelBands(getActiveEditChannel()); }
void RoyalAudioEngine::setHighPassHz(float hz) noexcept { setChannelHighPassHz(getActiveEditChannel(), hz); }
float RoyalAudioEngine::getHighPassHz() const noexcept { return getChannelHighPassHz(getActiveEditChannel()); }
void RoyalAudioEngine::setLowPassHz(float hz) noexcept { setChannelLowPassHz(getActiveEditChannel(), hz); }
float RoyalAudioEngine::getLowPassHz() const noexcept { return getChannelLowPassHz(getActiveEditChannel()); }
void RoyalAudioEngine::setParameter(Parameter p, float v) noexcept { setChannelParameter(getActiveEditChannel(), p, v); }
float RoyalAudioEngine::getParameter(Parameter p) const noexcept { return getChannelParameter(getActiveEditChannel(), p); }

// --- Master & Output Bus ---
void RoyalAudioEngine::setOutputVolumeDb(float v) noexcept { outputVolumeDb.store(juce::jlimit(-36.0f, 12.0f, v), std::memory_order_relaxed); }
float RoyalAudioEngine::getOutputVolumeDb() const noexcept { return outputVolumeDb.load(std::memory_order_relaxed); }
void RoyalAudioEngine::setMasterGain(float v) noexcept { masterGainDb.store(juce::jlimit(-24.0f, 12.0f, v), std::memory_order_relaxed); }
float RoyalAudioEngine::getMasterGain() const noexcept { return masterGainDb.load(std::memory_order_relaxed); }
void RoyalAudioEngine::setLimiterCeilingDb(float db) noexcept { limiterCeilingDb.store(juce::jlimit(-12.0f, -0.1f, db), std::memory_order_relaxed); }
float RoyalAudioEngine::getLimiterCeilingDb() const noexcept { return limiterCeilingDb.load(std::memory_order_relaxed); }
void RoyalAudioEngine::setBypass(bool v) noexcept { bypass.store(v, std::memory_order_relaxed); }
bool RoyalAudioEngine::isBypassed() const noexcept { return bypass.load(std::memory_order_relaxed); }
void RoyalAudioEngine::setSpectrumPost(bool post) noexcept { postSpectrum.store(post, std::memory_order_relaxed); }
bool RoyalAudioEngine::isSpectrumPost() const noexcept { return postSpectrum.load(std::memory_order_relaxed); }

void RoyalAudioEngine::setChannelFxEnabled(int ch, int fxIdx, bool enabled) noexcept
{
    if (ch >= 0 && ch < channelCount && fxIdx >= 0 && fxIdx < FxModuleCount)
        channels[static_cast<size_t>(ch)].fxEnabled[static_cast<size_t>(fxIdx)].store(enabled, std::memory_order_relaxed);
}
bool RoyalAudioEngine::isChannelFxEnabled(int ch, int fxIdx) const noexcept
{
    return (ch >= 0 && ch < channelCount && fxIdx >= 0 && fxIdx < FxModuleCount)
               ? channels[static_cast<size_t>(ch)].fxEnabled[static_cast<size_t>(fxIdx)].load(std::memory_order_relaxed)
               : true;
}
void RoyalAudioEngine::setImagerWidth(int band, float w) noexcept
{
    if (band >= 0 && band < 3)
        imagerWidths[static_cast<size_t>(band)].store(juce::jlimit(0.0f, 2.0f, w), std::memory_order_relaxed);
}
float RoyalAudioEngine::getImagerWidth(int band) const noexcept
{
    return (band >= 0 && band < 3) ? imagerWidths[static_cast<size_t>(band)].load(std::memory_order_relaxed) : 1.0f;
}
void RoyalAudioEngine::setMultibandRatio(float r) noexcept { mbRatio.store(juce::jlimit(1.0f, 12.0f, r), std::memory_order_relaxed); }
float RoyalAudioEngine::getMultibandRatio() const noexcept { return mbRatio.load(std::memory_order_relaxed); }
void RoyalAudioEngine::setMultibandAttackMs(float ms) noexcept { mbAttackMs.store(juce::jlimit(1.0f, 100.0f, ms), std::memory_order_relaxed); }
float RoyalAudioEngine::getMultibandAttackMs() const noexcept { return mbAttackMs.load(std::memory_order_relaxed); }
void RoyalAudioEngine::setMultibandReleaseMs(float ms) noexcept { mbReleaseMs.store(juce::jlimit(30.0f, 600.0f, ms), std::memory_order_relaxed); }
float RoyalAudioEngine::getMultibandReleaseMs() const noexcept { return mbReleaseMs.load(std::memory_order_relaxed); }
void RoyalAudioEngine::setCrossoverHz(int idx, float hz) noexcept
{
    if (idx == 0)
        xoverHz[0].store(juce::jlimit(80.0f, 400.0f, hz), std::memory_order_relaxed);
    else if (idx == 1)
        xoverHz[1].store(juce::jlimit(1500.0f, 8000.0f, hz), std::memory_order_relaxed);
    else
        return;
    xoverDirty.store(true, std::memory_order_release);
}
float RoyalAudioEngine::getCrossoverHz(int idx) const noexcept
{
    return (idx >= 0 && idx < 2) ? xoverHz[static_cast<size_t>(idx)].load(std::memory_order_relaxed) : (idx == 0 ? 180.0f : 3500.0f);
}
float RoyalAudioEngine::getShortTermLufs() const noexcept { return shortTermLufs.load(std::memory_order_relaxed); }

void RoyalAudioEngine::setChannelBassCutEnabled(int ch, bool enabled) noexcept
{
    if (ch < 0 || ch >= channelCount || ch == 1) return; // YOUTUBE & LINE IN only
    auto& c = channels[static_cast<size_t>(ch)];
    c.bassCutEnabled.store(enabled, std::memory_order_relaxed);
    c.coeffsDirty.store(true, std::memory_order_release);
}
bool RoyalAudioEngine::isChannelBassCutEnabled(int ch) const noexcept
{
    if (ch < 0 || ch >= channelCount || ch == 1) return false;
    return channels[static_cast<size_t>(ch)].bassCutEnabled.load(std::memory_order_relaxed);
}
void RoyalAudioEngine::setChannelBassCutFreqHz(int ch, float hz) noexcept
{
    if (ch < 0 || ch >= channelCount || ch == 1) return;
    auto& c = channels[static_cast<size_t>(ch)];
    c.bassCutFreqHz.store(juce::jlimit(40.0f, 180.0f, hz), std::memory_order_relaxed);
    c.coeffsDirty.store(true, std::memory_order_release);
}
float RoyalAudioEngine::getChannelBassCutFreqHz(int ch) const noexcept
{
    return (ch >= 0 && ch < channelCount) ? channels[static_cast<size_t>(ch)].bassCutFreqHz.load(std::memory_order_relaxed) : 95.0f;
}
void RoyalAudioEngine::setChannelBassCutDb(int ch, float db) noexcept
{
    if (ch < 0 || ch >= channelCount || ch == 1) return;
    auto& c = channels[static_cast<size_t>(ch)];
    c.bassCutDb.store(juce::jlimit(-18.0f, 0.0f, db), std::memory_order_relaxed);
    c.coeffsDirty.store(true, std::memory_order_release);
}
float RoyalAudioEngine::getChannelBassCutDb(int ch) const noexcept
{
    return (ch >= 0 && ch < channelCount) ? channels[static_cast<size_t>(ch)].bassCutDb.load(std::memory_order_relaxed) : -3.0f;
}
void RoyalAudioEngine::setChannelBassCutQ(int ch, float q) noexcept
{
    if (ch < 0 || ch >= channelCount || ch == 1) return;
    auto& c = channels[static_cast<size_t>(ch)];
    c.bassCutQ.store(juce::jlimit(0.40f, 2.00f, q), std::memory_order_relaxed);
    c.coeffsDirty.store(true, std::memory_order_release);
}
float RoyalAudioEngine::getChannelBassCutQ(int ch) const noexcept
{
    return (ch >= 0 && ch < channelCount) ? channels[static_cast<size_t>(ch)].bassCutQ.load(std::memory_order_relaxed) : 0.70f;
}

void RoyalAudioEngine::setChannelAgcEnabled(int ch, bool enabled) noexcept
{
    if (ch < 0 || ch >= channelCount) return;
    auto& c = channels[static_cast<size_t>(ch)];
    c.agcEnabled.store(enabled, std::memory_order_relaxed);
    if (!enabled)
        c.agcCurrentGainDb.store(0.0f, std::memory_order_relaxed);
}
bool RoyalAudioEngine::isChannelAgcEnabled(int ch) const noexcept
{
    return (ch >= 0 && ch < channelCount) ? channels[static_cast<size_t>(ch)].agcEnabled.load(std::memory_order_relaxed) : false;
}
void RoyalAudioEngine::setChannelAgcTargetDb(int ch, float db) noexcept
{
    if (ch >= 0 && ch < channelCount)
        channels[static_cast<size_t>(ch)].agcTargetDb.store(juce::jlimit(-28.0f, -6.0f, db), std::memory_order_relaxed);
}
float RoyalAudioEngine::getChannelAgcTargetDb(int ch) const noexcept
{
    return (ch >= 0 && ch < channelCount) ? channels[static_cast<size_t>(ch)].agcTargetDb.load(std::memory_order_relaxed) : -14.0f;
}
void RoyalAudioEngine::setChannelAgcMaxBoostDb(int ch, float db) noexcept
{
    if (ch >= 0 && ch < channelCount)
        channels[static_cast<size_t>(ch)].agcMaxBoostDb.store(juce::jlimit(0.0f, 18.0f, db), std::memory_order_relaxed);
}
float RoyalAudioEngine::getChannelAgcMaxBoostDb(int ch) const noexcept
{
    return (ch >= 0 && ch < channelCount) ? channels[static_cast<size_t>(ch)].agcMaxBoostDb.load(std::memory_order_relaxed) : 12.0f;
}
float RoyalAudioEngine::getChannelAgcCurrentGainDb(int ch) const noexcept
{
    return (ch >= 0 && ch < channelCount) ? channels[static_cast<size_t>(ch)].agcCurrentGainDb.load(std::memory_order_relaxed) : 0.0f;
}

void RoyalAudioEngine::setAgcEnabled(bool enabled) noexcept { setChannelAgcEnabled(activeEditChannel.load(std::memory_order_relaxed), enabled); }
bool RoyalAudioEngine::isAgcEnabled() const noexcept { return isChannelAgcEnabled(activeEditChannel.load(std::memory_order_relaxed)); }
void RoyalAudioEngine::setAgcTargetDb(float db) noexcept { setChannelAgcTargetDb(activeEditChannel.load(std::memory_order_relaxed), db); }
float RoyalAudioEngine::getAgcTargetDb() const noexcept { return getChannelAgcTargetDb(activeEditChannel.load(std::memory_order_relaxed)); }
void RoyalAudioEngine::setAgcMaxBoostDb(float db) noexcept { setChannelAgcMaxBoostDb(activeEditChannel.load(std::memory_order_relaxed), db); }
float RoyalAudioEngine::getAgcMaxBoostDb() const noexcept { return getChannelAgcMaxBoostDb(activeEditChannel.load(std::memory_order_relaxed)); }
float RoyalAudioEngine::getAgcCurrentGainDb() const noexcept { return getChannelAgcCurrentGainDb(activeEditChannel.load(std::memory_order_relaxed)); }

void RoyalAudioEngine::setSubsonicEnabled(bool enabled) noexcept
{
    subsonicEnabled.store(enabled, std::memory_order_relaxed);
    subsonicDirty.store(true, std::memory_order_release);
}
bool RoyalAudioEngine::isSubsonicEnabled() const noexcept { return subsonicEnabled.load(std::memory_order_relaxed); }
void RoyalAudioEngine::setSubsonicHz(float hz) noexcept
{
    subsonicHz.store(juce::jlimit(15.0f, 60.0f, hz), std::memory_order_relaxed);
    subsonicDirty.store(true, std::memory_order_release);
}
float RoyalAudioEngine::getSubsonicHz() const noexcept { return subsonicHz.load(std::memory_order_relaxed); }

void RoyalAudioEngine::updateSubsonicCoefficients() noexcept
{
    const double sr = activeSampleRate.load(std::memory_order_relaxed);
    if (sr <= 1000.0) return;
    const float fc = juce::jlimit(15.0f, static_cast<float>(sr * 0.1), subsonicHz.load(std::memory_order_relaxed));
    auto coeffs = juce::dsp::IIR::Coefficients<float>::makeHighPass(sr, fc, 0.70710678f);
    for (int s = 0; s < 2; ++s)
        for (int st = 0; st < 2; ++st)
            subsonicFilters[static_cast<size_t>(s)][static_cast<size_t>(st)].coefficients = coeffs;
}

void RoyalAudioEngine::setMultibandEnabled(bool enabled) noexcept { multibandEnabled.store(enabled, std::memory_order_relaxed); }
bool RoyalAudioEngine::isMultibandEnabled() const noexcept { return multibandEnabled.load(std::memory_order_relaxed); }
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
bool RoyalAudioEngine::isClippedL() const noexcept { return clipL.load(std::memory_order_relaxed); }
bool RoyalAudioEngine::isClippedR() const noexcept { return clipR.load(std::memory_order_relaxed); }
void RoyalAudioEngine::resetClipIndicators() noexcept
{
    clipL.store(false, std::memory_order_relaxed);
    clipR.store(false, std::memory_order_relaxed);
}
float RoyalAudioEngine::getLimiterGainReductionDb() const noexcept { return limiterGainReductionDb.load(std::memory_order_relaxed); }
double RoyalAudioEngine::getCurrentSampleRate() const noexcept { return activeSampleRate.load(std::memory_order_relaxed); }

void RoyalAudioEngine::updateChannelCoefficients(int chIdx) noexcept
{
    auto& ch = channels[static_cast<size_t>(chIdx)];
    const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    constexpr float q = 4.318f;

    for (int i = 0; i < bandCount; ++i)
    {
        const double f = juce::jlimit(10.0, sr * 0.45, static_cast<double>(kBandFrequencies[static_cast<size_t>(i)]));
        const float gainDb = ch.bandGains[static_cast<size_t>(i)].load(std::memory_order_relaxed);
        const auto coeff = juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter(
            sr, static_cast<float>(f), q, juce::Decibels::decibelsToGain(gainDb));

        for (int s = 0; s < 2; ++s)
        {
            auto& filter = ch.filters[static_cast<size_t>(s)][static_cast<size_t>(i)];
            if (filter.coefficients != nullptr)
                *filter.coefficients = coeff;
        }
    }

    const float hpf = static_cast<float>(juce::jlimit(15.0, sr * 0.4, static_cast<double>(ch.hpfHz.load(std::memory_order_relaxed))));
    const float lpf = static_cast<float>(juce::jlimit(1000.0, sr * 0.45, static_cast<double>(ch.lpfHz.load(std::memory_order_relaxed))));
    const auto hpfCoeff = juce::dsp::IIR::ArrayCoefficients<float>::makeHighPass(sr, hpf, 0.7071f);
    const auto lpfCoeff = juce::dsp::IIR::ArrayCoefficients<float>::makeLowPass(sr, lpf, 0.7071f);
    const float bcFreq = static_cast<float>(juce::jlimit(40.0, sr * 0.2, static_cast<double>(ch.bassCutFreqHz.load(std::memory_order_relaxed))));
    const float bcDb = juce::jlimit(-18.0f, 0.0f, ch.bassCutDb.load(std::memory_order_relaxed));
    const float bcQ = juce::jlimit(0.40f, 2.00f, ch.bassCutQ.load(std::memory_order_relaxed));
    const auto bcCoeff = juce::dsp::IIR::ArrayCoefficients<float>::makeLowShelf(
        sr, bcFreq, bcQ, juce::Decibels::decibelsToGain(bcDb));

    for (int s = 0; s < 2; ++s)
    {
        if (ch.hpfFilters[static_cast<size_t>(s)].coefficients != nullptr)
            *ch.hpfFilters[static_cast<size_t>(s)].coefficients = hpfCoeff;
        if (ch.lpfFilters[static_cast<size_t>(s)].coefficients != nullptr)
            *ch.lpfFilters[static_cast<size_t>(s)].coefficients = lpfCoeff;
        if (ch.bassCutFilters[static_cast<size_t>(s)].coefficients != nullptr)
            *ch.bassCutFilters[static_cast<size_t>(s)].coefficients = bcCoeff;
    }
}

void RoyalAudioEngine::updateCrossoverCoefficients() noexcept
{
    const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    const float xoLow = static_cast<float>(juce::jlimit(60.0, sr * 0.2, static_cast<double>(xoverHz[0].load(std::memory_order_relaxed))));
    const float xoHigh = static_cast<float>(juce::jlimit(800.0, sr * 0.4, static_cast<double>(xoverHz[1].load(std::memory_order_relaxed))));
    const auto lpL = juce::dsp::IIR::ArrayCoefficients<float>::makeLowPass(sr, xoLow, 0.70710678f);
    const auto hpL = juce::dsp::IIR::ArrayCoefficients<float>::makeHighPass(sr, xoLow, 0.70710678f);
    const auto lpH = juce::dsp::IIR::ArrayCoefficients<float>::makeLowPass(sr, xoHigh, 0.70710678f);
    const auto hpH = juce::dsp::IIR::ArrayCoefficients<float>::makeHighPass(sr, xoHigh, 0.70710678f);

    for (int s = 0; s < 2; ++s)
    {
        for (int st = 0; st < 2; ++st)
        {
            if (mbLowLp[static_cast<size_t>(s)][static_cast<size_t>(st)].coefficients != nullptr)
                *mbLowLp[static_cast<size_t>(s)][static_cast<size_t>(st)].coefficients = lpL;
            if (mbLowHp[static_cast<size_t>(s)][static_cast<size_t>(st)].coefficients != nullptr)
                *mbLowHp[static_cast<size_t>(s)][static_cast<size_t>(st)].coefficients = hpL;
            if (mbHighLp[static_cast<size_t>(s)][static_cast<size_t>(st)].coefficients != nullptr)
                *mbHighLp[static_cast<size_t>(s)][static_cast<size_t>(st)].coefficients = lpH;
            if (mbHighHp[static_cast<size_t>(s)][static_cast<size_t>(st)].coefficients != nullptr)
                *mbHighHp[static_cast<size_t>(s)][static_cast<size_t>(st)].coefficients = hpH;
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
    const float* const* /*in*/, int /*nIn*/,
    float* const* out, int nOut, int n,
    const juce::AudioIODeviceCallbackContext&)
{
    juce::ScopedNoDenormals noDenormals;
    if (n <= 0 || out == nullptr || nOut <= 0 || out[0] == nullptr)
        return;

    if (resetStateRequested.exchange(false, std::memory_order_acquire))
        clearProcessingStateOnAudioThread();

    const int safeN = juce::jmin(n, static_cast<int>(scratchL.size()));
    for (int ch = 0; ch < nOut; ++ch)
        if (out[ch] != nullptr)
            juce::FloatVectorOperations::clear(out[ch], n);

    const bool bp = bypass.load(std::memory_order_relaxed);
    const bool usePostSpec = postSpectrum.load(std::memory_order_relaxed);
    const float sr = static_cast<float>(sampleRate > 0.0 ? sampleRate : 48000.0);

    // Precompute smoothing coefficients once per block
    const float gateAtk = std::exp(-1.0f / (0.005f * sr));
    const float gateRel = std::exp(-1.0f / (0.140f * sr));
    const float compAtk = std::exp(-1.0f / (0.012f * sr));
    const float compRel = std::exp(-1.0f / (0.150f * sr));
    const float limRel = std::exp(-1.0f / (0.180f * sr));
    const float exciterCoeff = std::exp(-2.0f * pi * 2500.0f / sr);

    float* mixL = out[0];
    float* mixR = (nOut > 1 && out[1] != nullptr) ? out[1] : out[0];

    // 1. Pull, process, and sum all 3 simultaneous input channels (YOUTUBE + MIC + LINE IN)
    for (int cIdx = 0; cIdx < channelCount; ++cIdx)
    {
        auto& ch = channels[static_cast<size_t>(cIdx)];
        if (ch.coeffsDirty.exchange(false, std::memory_order_acquire))
            updateChannelCoefficients(cIdx);

        inputRings[static_cast<size_t>(cIdx)].pullSamples(scratchL.data(), scratchR.data(), safeN);

        const bool muted = ch.muted.load(std::memory_order_relaxed);
        const float volDb = ch.volumeDb.load(std::memory_order_relaxed);
        const float chGain = muted ? 0.0f : juce::Decibels::decibelsToGain(volDb);

        // Pre-FX peak check per channel
        float chPeak = 0.0f;
        for (int i = 0; i < safeN; ++i)
            chPeak = juce::jmax(chPeak, juce::jmax(std::abs(scratchL[static_cast<size_t>(i)]),
                                                   std::abs(scratchR[static_cast<size_t>(i)])));

        if (muted || chGain <= 1.0e-5f)
            continue;

        // Apply per-channel volume
        if (std::abs(chGain - 1.0f) > 1.0e-4f)
        {
            juce::FloatVectorOperations::multiply(scratchL.data(), chGain, safeN);
            juce::FloatVectorOperations::multiply(scratchR.data(), chGain, safeN);
        }

        if (!usePostSpec && cIdx == activeEditChannel.load(std::memory_order_relaxed))
        {
            for (int i = 0; i < safeN; ++i)
                pushSpectrumSample(0.5f * (scratchL[static_cast<size_t>(i)] + scratchR[static_cast<size_t>(i)]));
        }

        if (!bp)
        {
            const float hpfVal = ch.hpfHz.load(std::memory_order_relaxed);
            const float lpfVal = ch.lpfHz.load(std::memory_order_relaxed);
            const bool hpfOn = (hpfVal > 20.5f);
            const bool lpfOn = (lpfVal < 19950.0f);

            // Per-channel HPF / LPF / 31-band ISO Q 4.318 EQ
            float* ptrs[2] = { scratchL.data(), scratchR.data() };
            for (int s = 0; s < 2; ++s)
            {
                float* p = ptrs[s];
                juce::dsp::AudioBlock<float> block(&p, 1, static_cast<size_t>(safeN));
                juce::dsp::ProcessContextReplacing<float> ctx(block);
                if (hpfOn)
                    ch.hpfFilters[static_cast<size_t>(s)].process(ctx);
                if (lpfOn)
                    ch.lpfFilters[static_cast<size_t>(s)].process(ctx);
                if (cIdx != 1 && ch.bassCutEnabled.load(std::memory_order_relaxed)
                    && ch.bassCutDb.load(std::memory_order_relaxed) < -0.05f)
                    ch.bassCutFilters[static_cast<size_t>(s)].process(ctx);
                for (int b = 0; b < bandCount; ++b)
                    ch.filters[static_cast<size_t>(s)][static_cast<size_t>(b)].process(ctx);
            }

            // Per-channel Effects
            const float gateDb = ch.params[GateThreshold].load(std::memory_order_relaxed);
            const float compThrDb = ch.params[CompressorThreshold].load(std::memory_order_relaxed);
            const float compThr = juce::Decibels::decibelsToGain(compThrDb);
            const float ratio = ch.params[CompressorRatio].load(std::memory_order_relaxed);
            const float revMix = ch.params[ReverbMix].load(std::memory_order_relaxed);
            const float revSize = ch.params[ReverbSize].load(std::memory_order_relaxed);
            const float delMix = ch.params[DelayMix].load(std::memory_order_relaxed);
            const float delayMs = ch.params[DelayTimeMs].load(std::memory_order_relaxed);
            const float width = ch.params[StereoWidth].load(std::memory_order_relaxed);
            const float exciter = ch.params[ExciterAmount].load(std::memory_order_relaxed);
            const float dlyFb = juce::jlimit(0.0f, 0.85f, ch.params[DelayFeedback].load(std::memory_order_relaxed));
            const float dlyCutHz = juce::jlimit(1000.0f, 12000.0f, ch.params[DelayFilterHz].load(std::memory_order_relaxed));
            const float dlyDuck = juce::jlimit(0.0f, 1.0f, ch.params[DelayDuck].load(std::memory_order_relaxed));
            const float revPreMs = juce::jlimit(0.0f, 120.0f, ch.params[ReverbPreDelayMs].load(std::memory_order_relaxed));
            const float revDamp = juce::jlimit(0.05f, 0.95f, ch.params[ReverbDamp].load(std::memory_order_relaxed));
            const bool dlyPingPong = (ch.params[DelayPingPong].load(std::memory_order_relaxed) >= 0.5f);
            const float dlyLpCoeff = std::exp(-2.0f * pi * dlyCutHz / sr);
            const float duckAtk = std::exp(-1.0f / (0.008f * sr));
            const float duckRel = std::exp(-1.0f / (0.280f * sr));
            const float gateThreshold = juce::Decibels::decibelsToGain(gateDb);

            const bool gateOn = ch.fxEnabled[FxGate].load(std::memory_order_relaxed) && (gateDb > -89.0f);
            const bool compOn = ch.fxEnabled[FxComp].load(std::memory_order_relaxed) && (ratio > 1.01f);
            const bool exciterOn = ch.fxEnabled[FxExciter].load(std::memory_order_relaxed) && (exciter > 0.001f);
            const bool widthOn = ch.fxEnabled[FxWidth].load(std::memory_order_relaxed) && (std::abs(width - 1.0f) > 1.0e-3f);
            const bool delayOn = ch.fxEnabled[FxDelay].load(std::memory_order_relaxed) && (!ch.delayL.empty() && delMix > 0.001f);
            const bool revOn = ch.fxEnabled[FxReverb].load(std::memory_order_relaxed) && (revMix > 0.001f);

            const size_t delaySamples = ch.delayL.size() > 1
                ? juce::jlimit(static_cast<size_t>(1), ch.delayL.size() - 1, static_cast<size_t>(sr * delayMs / 1000.0f))
                : static_cast<size_t>(1);

            if (gateOn || compOn || exciterOn || widthOn || delayOn)
            {
                for (int i = 0; i < safeN; ++i)
                {
                    float l = scratchL[static_cast<size_t>(i)];
                    float r = scratchR[static_cast<size_t>(i)];
                    float* sPtr[2] = { &l, &r };

                    if (gateOn || compOn || exciterOn)
                    {
                        for (int s = 0; s < 2; ++s)
                        {
                            float x = *sPtr[s];
                            const float a = std::abs(x);

                            if (gateOn)
                            {
                                ch.gateEnv[static_cast<size_t>(s)] = (a > ch.gateEnv[static_cast<size_t>(s)])
                                    ? gateAtk * ch.gateEnv[static_cast<size_t>(s)] + (1.0f - gateAtk) * a
                                    : gateRel * ch.gateEnv[static_cast<size_t>(s)] + (1.0f - gateRel) * a;
                                const float g = ch.gateEnv[static_cast<size_t>(s)] < gateThreshold
                                    ? juce::jlimit(0.0f, 1.0f, ch.gateEnv[static_cast<size_t>(s)] / juce::jmax(1.0e-6f, gateThreshold))
                                    : 1.0f;
                                x *= g;
                            }

                            if (compOn)
                            {
                                const float ac = std::abs(x);
                                ch.compEnv[static_cast<size_t>(s)] = (ac > ch.compEnv[static_cast<size_t>(s)])
                                    ? compAtk * ch.compEnv[static_cast<size_t>(s)] + (1.0f - compAtk) * ac
                                    : compRel * ch.compEnv[static_cast<size_t>(s)] + (1.0f - compRel) * ac;
                                if (ch.compEnv[static_cast<size_t>(s)] > compThr)
                                {
                                    const float levelDb = juce::Decibels::gainToDecibels(ch.compEnv[static_cast<size_t>(s)]);
                                    const float over = levelDb - compThrDb;
                                    const float red = over - (over / ratio);
                                    x *= juce::Decibels::decibelsToGain(-red);
                                }
                            }

                            if (exciterOn)
                            {
                                ch.exciterLow[static_cast<size_t>(s)] = exciterCoeff * ch.exciterLow[static_cast<size_t>(s)] + (1.0f - exciterCoeff) * x;
                                const float hi = x - ch.exciterLow[static_cast<size_t>(s)];
                                x += exciter * (std::tanh(hi * 2.0f) - hi * 0.5f);
                            }

                            *sPtr[s] = x;
                        }
                    }

                    if (widthOn)
                    {
                        const float mid = (l + r) * 0.5f;
                        const float side = (l - r) * 0.5f;
                        l = mid + side * width;
                        r = mid - side * width;
                    }

                    if (delayOn)
                    {
                        const size_t read = (ch.delayWrite + ch.delayL.size() - delaySamples) % ch.delayL.size();
                        ch.delayLpState[0] = dlyLpCoeff * ch.delayLpState[0] + (1.0f - dlyLpCoeff) * ch.delayL[read];
                        ch.delayLpState[1] = dlyLpCoeff * ch.delayLpState[1] + (1.0f - dlyLpCoeff) * ch.delayR[read];
                        const float dl = ch.delayLpState[0];
                        const float dr = ch.delayLpState[1];

                        if (dlyPingPong)
                        {
                            const float monoIn = 0.5f * (l + r);
                            ch.delayL[ch.delayWrite] = monoIn + dr * dlyFb;
                            ch.delayR[ch.delayWrite] = dl * dlyFb;
                        }
                        else
                        {
                            ch.delayL[ch.delayWrite] = l + dl * dlyFb;
                            ch.delayR[ch.delayWrite] = r + dr * dlyFb;
                        }

                        float wetScale = delMix;
                        if (dlyDuck > 0.001f)
                        {
                            const float inPk = juce::jmax(std::abs(l), std::abs(r));
                            const float dc = (inPk > ch.delayDuckEnv) ? duckAtk : duckRel;
                            ch.delayDuckEnv = dc * ch.delayDuckEnv + (1.0f - dc) * inPk;
                            const float duckAmt = juce::jlimit(0.0f, 1.0f, ch.delayDuckEnv * 4.0f * dlyDuck);
                            wetScale *= (1.0f - duckAmt * 0.85f);
                        }

                        l = l * (1.0f - wetScale) + dl * wetScale;
                        r = r * (1.0f - wetScale) + dr * wetScale;
                        if (++ch.delayWrite >= ch.delayL.size())
                            ch.delayWrite = 0;
                    }

                    scratchL[static_cast<size_t>(i)] = l;
                    scratchR[static_cast<size_t>(i)] = r;
                }
            }

            if (revOn)
            {
                if (!ch.revPreL.empty() && revPreMs > 0.5f)
                {
                    const size_t preSmp = juce::jlimit(static_cast<size_t>(1), ch.revPreL.size() - 1,
                                                       static_cast<size_t>(sr * revPreMs / 1000.0f));
                    for (int i = 0; i < safeN; ++i)
                    {
                        const size_t idx = static_cast<size_t>(i);
                        const float inL = scratchL[idx];
                        const float inR = scratchR[idx];
                        const size_t rIdx = (ch.revPreWrite + ch.revPreL.size() - preSmp) % ch.revPreL.size();
                        scratchL[idx] = ch.revPreL[rIdx];
                        scratchR[idx] = ch.revPreR[rIdx];
                        ch.revPreL[ch.revPreWrite] = inL;
                        ch.revPreR[ch.revPreWrite] = inR;
                        if (++ch.revPreWrite >= ch.revPreL.size())
                            ch.revPreWrite = 0;
                    }
                }
                // JUCE Reverb applies an internal dryScaleFactor of 2.0 (+6 dB),
                // so 0.5f produces true unity (0 dB) dry gain with no drop at 0.00.
                ch.reverbParams.roomSize = revSize;
                ch.reverbParams.damping = revDamp;
                ch.reverbParams.wetLevel = revMix;
                ch.reverbParams.dryLevel = 0.5f * (1.0f - revMix * 0.25f);
                ch.reverb.setParameters(ch.reverbParams);
                ch.reverb.processStereo(scratchL.data(), scratchR.data(), safeN);
            }
        }

        // V2.6 Per-channel True K-Weighted LUFS Auto-Leveler (ITU-R BS.1770)
        // Measures perceived loudness across bass/mid/treble equally, holds gain during
        // inter-track silence, and adapts faster on big song-to-song jumps.
        float postChPeak = 0.0f;
        if (!bp && ch.agcEnabled.load(std::memory_order_relaxed))
        {
            const float targetLufs = ch.agcTargetDb.load(std::memory_order_relaxed);
            const float maxBoostDb = ch.agcMaxBoostDb.load(std::memory_order_relaxed);
            const float maxBoost = juce::Decibels::decibelsToGain(maxBoostDb);
            const float minGain = juce::Decibels::decibelsToGain(-18.0f);

            // Absolute gate: -46 LUFS (silence / pause between songs)
            constexpr float gateLufs = -46.0f;
            const int holdLimitSamples = static_cast<int>(sr * 15.0f);

            const float fastCoeff = std::exp(-1.0f / (0.350f * sr));
            const float slowCoeff = std::exp(-1.0f / (1.800f * sr));
            // Dual-speed tracking coefficients
            const float downFastCoeff = std::exp(-1.0f / (0.220f * sr));
            const float upFastCoeff   = std::exp(-1.0f / (0.550f * sr));
            const float downSlowCoeff = std::exp(-1.0f / (0.800f * sr));
            const float upSlowCoeff   = std::exp(-1.0f / (1.800f * sr));
            const float idleRelaxCoeff = std::exp(-1.0f / (8.000f * sr));

            for (int i = 0; i < safeN; ++i)
            {
                const float l = scratchL[static_cast<size_t>(i)];
                const float r = scratchR[static_cast<size_t>(i)];

                // K-weighting sidechain (BS.1770-4)
                const float kl = ch.agcKwHp[0].processSample(ch.agcKwShelf[0].processSample(l));
                const float kr = ch.agcKwHp[1].processSample(ch.agcKwShelf[1].processSample(r));
                const float kwPwr = 0.5f * (kl * kl + kr * kr);

                ch.agcRmsSq = fastCoeff * ch.agcRmsSq + (1.0f - fastCoeff) * kwPwr;
                ch.agcSlowSq = slowCoeff * ch.agcSlowSq + (1.0f - slowCoeff) * kwPwr;

                const float fastLufs = -0.691f + 10.0f * std::log10(ch.agcRmsSq + 1.0e-12f);
                const float slowLufs = -0.691f + 10.0f * std::log10(ch.agcSlowSq + 1.0e-12f);

                float desiredGain = ch.agcGain;
                float coeff = 1.0f;

                if (fastLufs > gateLufs)
                {
                    ch.agcSilenceSamples = 0;
                    // Blend fast and slow loudness for fast song transitions + smooth steadiness
                    const float effLufs = (std::abs(fastLufs - slowLufs) > 5.0f) ? fastLufs
                                                                                  : (0.45f * fastLufs + 0.55f * slowLufs);
                    const float errDb = targetLufs - effLufs;
                    const float clampedDb = juce::jlimit(-18.0f, maxBoostDb, errDb);
                    desiredGain = juce::jlimit(minGain, maxBoost, juce::Decibels::decibelsToGain(clampedDb));

                    const bool isBigJump = (std::abs(desiredGain - ch.agcGain) > 0.35f * juce::jmax(ch.agcGain, 0.25f));
                    if (desiredGain < ch.agcGain)
                        coeff = isBigJump ? downFastCoeff : downSlowCoeff;
                    else
                        coeff = isBigJump ? upFastCoeff : upSlowCoeff;
                }
                else
                {
                    // Silence hold: keep gain steady between tracks, relax slowly only after long silence
                    if (ch.agcSilenceSamples < holdLimitSamples)
                    {
                        ++ch.agcSilenceSamples;
                        desiredGain = ch.agcGain;
                        coeff = 1.0f;
                    }
                    else
                    {
                        desiredGain = 1.0f;
                        coeff = idleRelaxCoeff;
                    }
                }

                ch.agcGain = coeff * ch.agcGain + (1.0f - coeff) * desiredGain;

                // Instant peak safety guard so boosting quiet intros never clips harshly
                const float samplePeak = juce::jmax(std::abs(l), std::abs(r));
                const float applyGain = (samplePeak * ch.agcGain > 0.98f && samplePeak > 1.0e-5f)
                                        ? (0.98f / samplePeak)
                                        : ch.agcGain;

                const float ol = l * applyGain;
                const float orr = r * applyGain;
                scratchL[static_cast<size_t>(i)] = ol;
                scratchR[static_cast<size_t>(i)] = orr;
                postChPeak = juce::jmax(postChPeak, std::abs(ol), std::abs(orr));
            }
            ch.agcCurrentGainDb.store(juce::Decibels::gainToDecibels(ch.agcGain, -24.0f), std::memory_order_relaxed);
        }
        else
        {
            ch.agcGain = 0.995f * ch.agcGain + 0.005f;
            ch.agcCurrentGainDb.store(0.0f, std::memory_order_relaxed);
            postChPeak = chPeak;
        }

        const float prevChPeak = ch.peak.load(std::memory_order_relaxed);
        const float scaledPeak = postChPeak * chGain;
        if (scaledPeak > prevChPeak)
            ch.peak.store(scaledPeak, std::memory_order_relaxed);

        // Sum processed channel into Master mix bus
        juce::FloatVectorOperations::add(mixL, scratchL.data(), safeN);
        if (mixR != mixL)
            juce::FloatVectorOperations::add(mixR, scratchR.data(), safeN);
    }

    // 2. Master Bus: Subsonic LR4 24dB/oct -> 3-Band Multiband Comp -> Master Vol -> Output Vol -> Smooth Limiter
    if (!bp)
    {
        if (subsonicDirty.exchange(false, std::memory_order_acq_rel))
            updateSubsonicCoefficients();

        if (subsonicEnabled.load(std::memory_order_relaxed))
        {
            for (int i = 0; i < n; ++i)
            {
                float l = mixL[i];
                l = subsonicFilters[0][0].processSample(l);
                l = subsonicFilters[0][1].processSample(l);
                mixL[i] = l;
                if (mixR != mixL)
                {
                    float r = mixR[i];
                    r = subsonicFilters[1][0].processSample(r);
                    r = subsonicFilters[1][1].processSample(r);
                    mixR[i] = r;
                }
            }
        }

        if (xoverDirty.exchange(false, std::memory_order_acq_rel))
            updateCrossoverCoefficients();

        const bool mbOn = multibandEnabled.load(std::memory_order_relaxed);
        const std::array<float, 3> imgW = {
            imagerWidths[0].load(std::memory_order_relaxed),
            imagerWidths[1].load(std::memory_order_relaxed),
            imagerWidths[2].load(std::memory_order_relaxed)
        };
        const bool imgOn = (std::abs(imgW[0] - 1.0f) > 0.01f
                            || std::abs(imgW[1] - 1.0f) > 0.01f
                            || std::abs(imgW[2] - 1.0f) > 0.01f);

        if (mbOn || imgOn)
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
            const float userRatio = juce::jlimit(1.0f, 12.0f, mbRatio.load(std::memory_order_relaxed));
            const float userAtkS = juce::jlimit(0.001f, 0.100f, mbAttackMs.load(std::memory_order_relaxed) * 0.001f);
            const float userRelS = juce::jlimit(0.030f, 0.600f, mbReleaseMs.load(std::memory_order_relaxed) * 0.001f);
            const std::array<float, 3> atk = {
                std::exp(-1.0f / (userAtkS * 1.25f * sr)),
                std::exp(-1.0f / (userAtkS * sr)),
                std::exp(-1.0f / (userAtkS * 0.70f * sr))
            };
            const std::array<float, 3> rel = {
                std::exp(-1.0f / (userRelS * 1.15f * sr)),
                std::exp(-1.0f / (userRelS * sr)),
                std::exp(-1.0f / (userRelS * 0.80f * sr))
            };

            for (int i = 0; i < n; ++i)
            {
                const float inL = mixL[i];
                const float inR = mixR[i];
                float bandL[3] {};
                float bandR[3] {};

                for (int s = 0; s < 2; ++s)
                {
                    const float x = (s == 0) ? inL : inR;
                    const size_t si = static_cast<size_t>(s);
                    float lo = mbLowLp[si][0].processSample(x);
                    lo = mbLowLp[si][1].processSample(lo);
                    float rest = mbLowHp[si][0].processSample(x);
                    rest = mbLowHp[si][1].processSample(rest);
                    float mid = mbHighLp[si][0].processSample(rest);
                    mid = mbHighLp[si][1].processSample(mid);
                    float hi = mbHighHp[si][0].processSample(rest);
                    hi = mbHighHp[si][1].processSample(hi);
                    if (s == 0) { bandL[0] = lo; bandL[1] = mid; bandL[2] = hi; }
                    else        { bandR[0] = lo; bandR[1] = mid; bandR[2] = hi; }
                }

                float sumL = 0.0f, sumR = 0.0f;
                for (int b = 0; b < 3; ++b)
                {
                    const size_t bi = static_cast<size_t>(b);
                    float bl = bandL[b];
                    float br = bandR[b];

                    if (mbOn)
                    {
                        const float peak = juce::jmax(std::abs(bl), std::abs(br));
                        const float c = (peak > mbEnv[bi]) ? atk[bi] : rel[bi];
                        mbEnv[bi] = c * mbEnv[bi] + (1.0f - c) * peak;

                        float targetG = 1.0f;
                        if (mbEnv[bi] > thrLin[bi])
                        {
                            const float envDb = juce::Decibels::gainToDecibels(mbEnv[bi], -60.0f);
                            const float over = envDb - thrDb[bi];
                            const float redDb = over - (over / userRatio);
                            targetG = juce::Decibels::decibelsToGain(-redDb);
                        }
                        mbGain[bi] = 0.90f * mbGain[bi] + 0.10f * targetG;
                        bl *= mbGain[bi];
                        br *= mbGain[bi];
                    }

                    if (imgOn && std::abs(imgW[bi] - 1.0f) > 0.01f)
                    {
                        const float m = 0.5f * (bl + br);
                        const float sd = 0.5f * (bl - br) * imgW[bi];
                        bl = m + sd;
                        br = m - sd;
                    }

                    sumL += bl;
                    sumR += br;
                }
                mixL[i] = sumL;
                if (mixR != mixL)
                    mixR[i] = sumR;
            }
        }
    }

    const float totalOutGain = juce::Decibels::decibelsToGain(masterGainDb.load(std::memory_order_relaxed))
                               * juce::Decibels::decibelsToGain(outputVolumeDb.load(std::memory_order_relaxed));
    const float limit = juce::Decibels::decibelsToGain(limiterCeilingDb.load(std::memory_order_relaxed));

    float blockMinGain = 1.0f;
    float blkL = 0.0f;
    float blkR = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        float l = mixL[i] * totalOutGain;
        float r = mixR[i] * totalOutGain;

        if (std::abs(l) >= 0.999f) clipL.store(true, std::memory_order_relaxed);
        if (std::abs(r) >= 0.999f) clipR.store(true, std::memory_order_relaxed);

        if (!bp && channels[static_cast<size_t>(activeEditChannel.load(std::memory_order_relaxed))].fxEnabled[FxLimiter].load(std::memory_order_relaxed))
        {
            const float peak = juce::jmax(std::abs(l), std::abs(r));
            const float target = peak > limit ? limit / juce::jmax(peak, 1.0e-9f) : 1.0f;
            limiterGain = (target < limiterGain)
                              ? target
                              : limRel * limiterGain + (1.0f - limRel) * target;
            if (limiterGain < blockMinGain)
                blockMinGain = limiterGain;

            l = juce::jlimit(-limit, limit, l * limiterGain);
            r = juce::jlimit(-limit, limit, r * limiterGain);
        }

        l = std::isfinite(l) ? l : 0.0f;
        r = std::isfinite(r) ? r : 0.0f;
        mixL[i] = l;
        if (mixR != mixL)
            mixR[i] = r;

        blkL = juce::jmax(blkL, std::abs(l));
        blkR = juce::jmax(blkR, std::abs(r));
        const float pwr = 0.5f * (l * l + r * r);
        lufsMeanSq = 0.99993f * lufsMeanSq + 0.00007f * pwr;
    }
    const float lufsVal = (lufsMeanSq > 1.0e-7f) ? (-0.691f + 10.0f * std::log10(lufsMeanSq)) : -60.0f;
    shortTermLufs.store(juce::jlimit(-60.0f, 0.0f, lufsVal), std::memory_order_relaxed);

    const float grDb = (!bp && blockMinGain < 0.9999f)
                           ? juce::Decibels::gainToDecibels(blockMinGain, -60.0f)
                           : 0.0f;
    limiterGainReductionDb.store(grDb, std::memory_order_relaxed);

    if (blkL > peakL.load(std::memory_order_relaxed)) peakL.store(blkL, std::memory_order_relaxed);
    if (blkR > peakR.load(std::memory_order_relaxed)) peakR.store(blkR, std::memory_order_relaxed);

    if (usePostSpec)
    {
        for (int i = 0; i < n; ++i)
            pushSpectrumSample(0.5f * (mixL[i] + mixR[i]));
    }
}
