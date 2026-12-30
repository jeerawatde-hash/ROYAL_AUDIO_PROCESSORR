#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <vector>

// Lock-free stereo ring buffer feeding one mixer input device into the main output callback
class MixerInputRing final : public juce::AudioIODeviceCallback
{
public:
    static constexpr int capacity = 16384;

    MixerInputRing()
    {
        ringL.assign(static_cast<size_t>(capacity), 0.0f);
        ringR.assign(static_cast<size_t>(capacity), 0.0f);
    }

    void audioDeviceAboutToStart(juce::AudioIODevice*) override
    {
        reset();
    }

    void audioDeviceStopped() override
    {
        reset();
    }

    void audioDeviceIOCallbackWithContext(
        const float* const* in, int nIn,
        float* const* /*out*/, int /*nOut*/, int n,
        const juce::AudioIODeviceCallbackContext&) override
    {
        juce::ScopedNoDenormals noDenormals;
        if (n <= 0 || in == nullptr || nIn <= 0 || in[0] == nullptr)
            return;

        const float* srcL = in[0];
        const float* srcR = (nIn > 1 && in[1] != nullptr) ? in[1] : srcL;

        int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
        fifo.prepareToWrite(n, start1, size1, start2, size2);
        if (size1 > 0)
        {
            juce::FloatVectorOperations::copy(ringL.data() + start1, srcL, size1);
            juce::FloatVectorOperations::copy(ringR.data() + start1, srcR, size1);
        }
        if (size2 > 0)
        {
            juce::FloatVectorOperations::copy(ringL.data() + start2, srcL + size1, size2);
            juce::FloatVectorOperations::copy(ringR.data() + start2, srcR + size1, size2);
        }
        fifo.finishedWrite(size1 + size2);
    }

    // Called only on the main output audio thread (lock-free, zero allocations)
    void pullSamples(float* dstL, float* dstR, int n) noexcept
    {
        // Clock-drift guard: trim excess latency if ring buffer grows beyond ~170ms @ 48kHz
        const int ready = fifo.getNumReady();
        if (ready > 8192)
        {
            const int drop = ready - 2048;
            int dStart1 = 0, dSize1 = 0, dStart2 = 0, dSize2 = 0;
            fifo.prepareToRead(drop, dStart1, dSize1, dStart2, dSize2);
            fifo.finishedRead(dSize1 + dSize2);
        }

        int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
        fifo.prepareToRead(n, start1, size1, start2, size2);
        if (size1 > 0)
        {
            juce::FloatVectorOperations::copy(dstL, ringL.data() + start1, size1);
            juce::FloatVectorOperations::copy(dstR, ringR.data() + start1, size1);
        }
        if (size2 > 0)
        {
            juce::FloatVectorOperations::copy(dstL + size1, ringL.data() + start2, size2);
            juce::FloatVectorOperations::copy(dstR + size1, ringR.data() + start2, size2);
        }
        const int got = size1 + size2;
        fifo.finishedRead(got);

        if (got < n)
        {
            juce::FloatVectorOperations::clear(dstL + got, n - got);
            juce::FloatVectorOperations::clear(dstR + got, n - got);
        }
    }

    void reset() noexcept
    {
        fifo.reset();
    }

private:
    juce::AbstractFifo fifo { capacity };
    std::vector<float> ringL;
    std::vector<float> ringR;
};

class RoyalAudioEngine final : public juce::AudioIODeviceCallback
{
public:
    static constexpr int channelCount = 3; // 0 = YOUTUBE, 1 = MIC, 2 = LINE IN
    static constexpr int bandCount = 31;
    static constexpr int spectrumBins = 512;

    enum ChannelId
    {
        YouTube = 0,
        Mic = 1,
        LineIn = 2
    };

    enum Parameter
    {
        GateThreshold, CompressorThreshold, CompressorRatio, ReverbMix,
        DelayMix, DelayTimeMs, StereoWidth, ExciterAmount, LimiterCeiling, ReverbSize,
        DelayFeedback, DelayFilterHz, DelayDuck, ReverbPreDelayMs, ReverbDamp, DelayPingPong,
        ParameterCount
    };

    enum FxModule
    {
        FxGate = 0, FxComp, FxReverb, FxDelay, FxWidth, FxExciter, FxLimiter, FxModuleCount
    };

    RoyalAudioEngine();

    void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;
    void audioDeviceIOCallbackWithContext(
        const float* const* inputChannelData,
        int numInputChannels,
        float* const* outputChannelData,
        int numOutputChannels,
        int numSamples,
        const juce::AudioIODeviceCallbackContext& context) override;

    // Input ring buffer accessors for each mixer channel
    MixerInputRing& getInputRing(int ch) noexcept;
    void resetInputRing(int ch) noexcept;

    // Active channel being edited by UI EQ / Effects panels
    void setActiveEditChannel(int ch) noexcept;
    int getActiveEditChannel() const noexcept;

    // Per-channel controls
    void setChannelVolumeDb(int ch, float db) noexcept;
    float getChannelVolumeDb(int ch) const noexcept;
    void setChannelMuted(int ch, bool muted) noexcept;
    bool isChannelMuted(int ch) const noexcept;
    float consumeChannelPeak(int ch) noexcept;

    void setChannelBandGain(int ch, int band, float gainDb) noexcept;
    float getChannelBandGain(int ch, int band) const noexcept;
    void resetChannelBands(int ch) noexcept;

    void setChannelHighPassHz(int ch, float hz) noexcept;
    float getChannelHighPassHz(int ch) const noexcept;
    void setChannelLowPassHz(int ch, float hz) noexcept;
    float getChannelLowPassHz(int ch) const noexcept;

    void setChannelParameter(int ch, Parameter p, float value) noexcept;
    float getChannelParameter(int ch, Parameter p) const noexcept;

    // Convenience wrappers operating on currently selected edit channel
    void setBandGain(int band, float gainDb) noexcept;
    float getBandGain(int band) const noexcept;
    void resetAllBands() noexcept;
    void setHighPassHz(float hz) noexcept;
    float getHighPassHz() const noexcept;
    void setLowPassHz(float hz) noexcept;
    float getLowPassHz() const noexcept;
    void setParameter(Parameter p, float value) noexcept;
    float getParameter(Parameter p) const noexcept;

    // Master & Output Bus controls
    void setOutputVolumeDb(float gainDb) noexcept;
    float getOutputVolumeDb() const noexcept;
    void setMasterGain(float gainDb) noexcept;
    float getMasterGain() const noexcept;
    void setLimiterCeilingDb(float db) noexcept;
    float getLimiterCeilingDb() const noexcept;

    void setBypass(bool shouldBypass) noexcept;
    bool isBypassed() const noexcept;

    void setSpectrumPost(bool post) noexcept;
    bool isSpectrumPost() const noexcept;

    void setChannelFxEnabled(int ch, int fxIdx, bool enabled) noexcept;
    bool isChannelFxEnabled(int ch, int fxIdx) const noexcept;

    void setImagerWidth(int band, float w) noexcept;
    float getImagerWidth(int band) const noexcept;
    void setMultibandRatio(float r) noexcept;
    float getMultibandRatio() const noexcept;
    void setMultibandAttackMs(float ms) noexcept;
    float getMultibandAttackMs() const noexcept;
    void setMultibandReleaseMs(float ms) noexcept;
    float getMultibandReleaseMs() const noexcept;
    void setCrossoverHz(int idx, float hz) noexcept;
    float getCrossoverHz(int idx) const noexcept;
    float getShortTermLufs() const noexcept;

    void setChannelBassCutEnabled(int ch, bool enabled) noexcept;
    bool isChannelBassCutEnabled(int ch) const noexcept;
    void setChannelBassCutFreqHz(int ch, float hz) noexcept;
    float getChannelBassCutFreqHz(int ch) const noexcept;
    void setChannelBassCutDb(int ch, float db) noexcept;
    float getChannelBassCutDb(int ch) const noexcept;
    void setChannelBassCutQ(int ch, float q) noexcept;
    float getChannelBassCutQ(int ch) const noexcept;

    void setChannelAgcEnabled(int ch, bool enabled) noexcept;
    bool isChannelAgcEnabled(int ch) const noexcept;
    void setChannelAgcTargetDb(int ch, float db) noexcept;
    float getChannelAgcTargetDb(int ch) const noexcept;
    void setChannelAgcMaxBoostDb(int ch, float db) noexcept;
    float getChannelAgcMaxBoostDb(int ch) const noexcept;
    float getChannelAgcCurrentGainDb(int ch) const noexcept;

    void setAgcEnabled(bool enabled) noexcept;
    bool isAgcEnabled() const noexcept;
    void setAgcTargetDb(float db) noexcept;
    float getAgcTargetDb() const noexcept;
    void setAgcMaxBoostDb(float db) noexcept;
    float getAgcMaxBoostDb() const noexcept;
    float getAgcCurrentGainDb() const noexcept;

    void setSubsonicEnabled(bool enabled) noexcept;
    bool isSubsonicEnabled() const noexcept;
    void setSubsonicHz(float hz) noexcept;
    float getSubsonicHz() const noexcept;

    void setMultibandEnabled(bool enabled) noexcept;
    bool isMultibandEnabled() const noexcept;
    void setMultibandThreshDb(int band, float db) noexcept;
    float getMultibandThreshDb(int band) const noexcept;

    void consumeOutputPeaks(float& outL, float& outR) noexcept;
    bool isClippedL() const noexcept;
    bool isClippedR() const noexcept;
    void resetClipIndicators() noexcept;

    void requestStateReset() noexcept;
    float getLimiterGainReductionDb() const noexcept;
    double getCurrentSampleRate() const noexcept;

    void getSpectrum(std::array<float, spectrumBins>& destination) const noexcept;
    static const std::array<float, bandCount>& getFrequencies() noexcept;
    static const char* getChannelName(int ch) noexcept;

private:
    struct ChannelDsp
    {
        std::atomic<float> volumeDb { 0.0f };
        std::atomic<bool> muted { false };
        std::atomic<float> peak { 0.0f };
        std::atomic<float> hpfHz { 20.0f };
        std::atomic<float> lpfHz { 20000.0f };
        std::atomic<bool> bassCutEnabled { false };
        std::atomic<float> bassCutFreqHz { 95.0f };
        std::atomic<float> bassCutDb { -3.0f };
        std::atomic<float> bassCutQ { 0.70f };
        std::atomic<bool> coeffsDirty { true };
        std::array<std::atomic<float>, bandCount> bandGains {};
        std::array<std::atomic<float>, ParameterCount> params {};
        std::array<std::atomic<bool>, FxModuleCount> fxEnabled {};

        std::array<std::array<juce::dsp::IIR::Filter<float>, bandCount>, 2> filters;
        std::array<juce::dsp::IIR::Filter<float>, 2> hpfFilters;
        std::array<juce::dsp::IIR::Filter<float>, 2> lpfFilters;
        std::array<juce::dsp::IIR::Filter<float>, 2> bassCutFilters;

        juce::Reverb reverb;
        juce::Reverb::Parameters reverbParams;
        std::vector<float> delayL, delayR;
        size_t delayWrite = 0;
        std::array<float, 2> delayLpState { 0.0f, 0.0f };
        float delayDuckEnv = 0.0f;
        std::vector<float> revPreL, revPreR;
        size_t revPreWrite = 0;
        std::array<float, 2> gateEnv { 0.0f, 0.0f };
        std::array<float, 2> compEnv { 0.0f, 0.0f };
        std::array<float, 2> exciterLow { 0.0f, 0.0f };

        std::atomic<bool> agcEnabled { false };
        std::atomic<float> agcTargetDb { -14.0f };
        std::atomic<float> agcMaxBoostDb { 12.0f };
        std::atomic<float> agcCurrentGainDb { 0.0f };
        // ITU-R BS.1770 K-Weighting filters (high-shelf + RLB high-pass)
        std::array<juce::dsp::IIR::Filter<float>, 2> agcKwShelf;
        std::array<juce::dsp::IIR::Filter<float>, 2> agcKwHp;
        float agcRmsSq = 0.0f;
        float agcSlowSq = 0.0f;
        int agcSilenceSamples = 0;
        float agcGain = 1.0f;
    };

    static constexpr int fftOrder = 10;
    static constexpr int fftSize = 1 << fftOrder;

    std::array<MixerInputRing, channelCount> inputRings;
    std::array<ChannelDsp, channelCount> channels;
    std::vector<float> scratchL, scratchR;

    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window {
        fftSize, juce::dsp::WindowingFunction<float>::hann, false
    };
    std::array<float, fftSize * 2> fftData {};
    std::array<float, fftSize * 2> fftWork {};
    std::array<std::atomic<float>, spectrumBins> spectrum {};

    std::atomic<int> activeEditChannel { 0 };
    std::atomic<bool> resetStateRequested { false };
    std::atomic<float> outputVolumeDb { 0.0f };
    std::atomic<float> masterGainDb { -3.0f };
    std::atomic<float> limiterCeilingDb { -1.0f };
    std::atomic<bool> bypass { false };
    std::atomic<bool> postSpectrum { true };
    std::atomic<bool> subsonicEnabled { false };
    std::atomic<float> subsonicHz { 30.0f };
    std::atomic<bool> subsonicDirty { true };
    // Per-channel AGC lives inside ChannelDsp
    std::atomic<bool> multibandEnabled { false };
    std::array<std::atomic<float>, 3> multibandThreshDb {};
    std::array<std::atomic<float>, 3> imagerWidths {};
    std::atomic<float> mbRatio { 3.0f };
    std::atomic<float> mbAttackMs { 15.0f };
    std::atomic<float> mbReleaseMs { 160.0f };
    std::array<std::atomic<float>, 2> xoverHz {};
    std::atomic<bool> xoverDirty { true };
    std::atomic<float> shortTermLufs { -60.0f };
    float lufsMeanSq = 0.0f;

    std::atomic<float> limiterGainReductionDb { 0.0f };
    std::atomic<float> peakL { 0.0f };
    std::atomic<float> peakR { 0.0f };
    std::atomic<bool> clipL { false };
    std::atomic<bool> clipR { false };
    std::atomic<double> activeSampleRate { 48000.0 };

    // Master bus Subsonic 24 dB/oct Linkwitz-Riley 4th-order HPF (15-60 Hz)
    std::array<std::array<juce::dsp::IIR::Filter<float>, 2>, 2> subsonicFilters;
    void updateSubsonicCoefficients() noexcept;

    // Master bus 3-band Linkwitz-Riley 4th-order crossover (180 Hz / 3500 Hz)
    std::array<std::array<juce::dsp::IIR::Filter<float>, 2>, 2> mbLowLp;
    std::array<std::array<juce::dsp::IIR::Filter<float>, 2>, 2> mbLowHp;
    std::array<std::array<juce::dsp::IIR::Filter<float>, 2>, 2> mbHighLp;
    std::array<std::array<juce::dsp::IIR::Filter<float>, 2>, 2> mbHighHp;
    std::array<float, 3> mbEnv { 0.0f, 0.0f, 0.0f };
    std::array<float, 3> mbGain { 1.0f, 1.0f, 1.0f };
    // Per-channel AGC state lives inside ChannelDsp
    float limiterGain = 1.0f;

    double sampleRate = 48000.0;
    int fftWritePosition = 0;

    void updateChannelCoefficients(int ch) noexcept;
    void updateCrossoverCoefficients() noexcept;
    void clearProcessingStateOnAudioThread() noexcept;
    void pushSpectrumSample(float sample) noexcept;
};
