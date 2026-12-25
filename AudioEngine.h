#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <vector>

class RoyalAudioEngine final : public juce::AudioIODeviceCallback
{
public:
    static constexpr int bandCount = 31;
    static constexpr int spectrumBins = 512;

    enum Parameter
    {
        GateThreshold, CompressorThreshold, CompressorRatio, ReverbMix,
        DelayMix, DelayTimeMs, StereoWidth, ExciterAmount, LimiterCeiling, ReverbSize,
        ParameterCount
    };

    enum class InputMode
    {
        SystemAudio,
        MicLineInput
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

    void setBandGain(int band, float gainDb) noexcept;
    float getBandGain(int band) const noexcept;
    void resetAllBands() noexcept;

    void setHighPassHz(float hz) noexcept;
    float getHighPassHz() const noexcept;
    void setLowPassHz(float hz) noexcept;
    float getLowPassHz() const noexcept;

    void setInputGain(float gainDb) noexcept;
    float getInputGain() const noexcept;

    void setMasterGain(float gainDb) noexcept;
    float getMasterGain() const noexcept;

    void setBypass(bool shouldBypass) noexcept;
    bool isBypassed() const noexcept;

    void setParameter(Parameter p, float value) noexcept;
    float getParameter(Parameter p) const noexcept;

    void setSpectrumPost(bool post) noexcept;
    bool isSpectrumPost() const noexcept;

    void setAgcEnabled(bool enabled) noexcept;
    bool isAgcEnabled() const noexcept;
    void setAgcTargetDb(float db) noexcept;
    float getAgcTargetDb() const noexcept;
    void setAgcMaxBoostDb(float db) noexcept;
    float getAgcMaxBoostDb() const noexcept;
    float getAgcCurrentGainDb() const noexcept;

    void setMultibandEnabled(bool enabled) noexcept;
    bool isMultibandEnabled() const noexcept;
    void setMultibandThreshDb(int band, float db) noexcept; // 0=Low, 1=Mid, 2=High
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

private:
    static constexpr int fftOrder = 10;
    static constexpr int fftSize = 1 << fftOrder;

    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window {
        fftSize, juce::dsp::WindowingFunction<float>::hann, false
    };

    std::array<float, fftSize * 2> fftData {};
    std::array<float, fftSize * 2> fftWork {};
    std::array<std::atomic<float>, spectrumBins> spectrum {};

    std::atomic<bool> coefficientsDirty { true };
    std::atomic<bool> resetStateRequested { false };
    std::atomic<float> inputGainDb { 0.0f };
    std::atomic<float> masterGainDb { 0.0f };
    std::atomic<float> highPassHz { 20.0f };
    std::atomic<float> lowPassHz { 20000.0f };
    std::atomic<bool> bypass { false };
    std::atomic<bool> postSpectrum { false };
    std::atomic<bool> agcEnabled { false };
    std::atomic<float> agcTargetDb { -14.0f };
    std::atomic<float> agcMaxBoostDb { 6.0f };
    std::atomic<float> agcCurrentGainDb { 0.0f };
    std::atomic<bool> multibandEnabled { false };
    std::array<std::atomic<float>, 3> multibandThreshDb {};
    std::atomic<float> limiterGainReductionDb { 0.0f };
    std::atomic<float> peakL { 0.0f };
    std::atomic<float> peakR { 0.0f };
    std::atomic<bool> clipL { false };
    std::atomic<bool> clipR { false };
    std::atomic<double> activeSampleRate { 48000.0 };

    std::array<std::atomic<float>, bandCount> bandGains {};
    std::array<std::atomic<float>, ParameterCount> parameters {};
    std::array<std::array<juce::dsp::IIR::Filter<float>, bandCount>, 2> filters;
    std::array<juce::dsp::IIR::Filter<float>, 2> hpfFilters;
    std::array<juce::dsp::IIR::Filter<float>, 2> lpfFilters;

    // 3-band Linkwitz-Riley 4th-order crossover filters (180 Hz / 3500 Hz)
    std::array<std::array<juce::dsp::IIR::Filter<float>, 2>, 2> mbLowLp;   // [ch][stage]
    std::array<std::array<juce::dsp::IIR::Filter<float>, 2>, 2> mbLowHp;   // [ch][stage]
    std::array<std::array<juce::dsp::IIR::Filter<float>, 2>, 2> mbHighLp;  // [ch][stage]
    std::array<std::array<juce::dsp::IIR::Filter<float>, 2>, 2> mbHighHp;  // [ch][stage]
    std::array<float, 3> mbEnv { 0.0f, 0.0f, 0.0f };
    std::array<float, 3> mbGain { 1.0f, 1.0f, 1.0f };
    float agcRmsSq = 0.0f;
    float agcGain = 1.0f;

    juce::Reverb reverb;
    juce::Reverb::Parameters reverbParameters;
    double sampleRate = 48000.0;
    int fftWritePosition = 0;

    std::vector<float> delayL, delayR;
    size_t delayWrite = 0;
    std::array<float, 2> gateEnvelope { 0.0f, 0.0f };
    std::array<float, 2> compEnvelope { 0.0f, 0.0f };
    float limiterGain = 1.0f;
    std::array<float, 2> exciterLow { 0.0f, 0.0f };

    void updateFilterCoefficients() noexcept;
    void clearProcessingStateOnAudioThread() noexcept;
    void pushSpectrumSample(float sample) noexcept;
};
