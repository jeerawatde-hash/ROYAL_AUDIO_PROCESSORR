#pragma once
#include <JuceHeader.h>
#include "AudioEngine.h"

class MainComponent final : public juce::Component,
                            private juce::Timer,
                            private juce::Slider::Listener,
                            private juce::Button::Listener
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void sliderValueChanged(juce::Slider*) override;
    void sliderDragEnded(juce::Slider*) override;
    void buttonClicked(juce::Button*) override;
    void showAudioSettings();
    void applyPreset(int presetId);
    void switchInputMode(RoyalAudioEngine::InputMode mode);
    void updateModeButtonStyles();
    void updateStatusLabel();
    void saveSettings();
    void restoreSettings();

    static bool isSystemAudioDeviceName(const juce::String& name);
    static juce::String formatFrequency(float hz);

    juce::AudioDeviceManager deviceManager;
    RoyalAudioEngine engine;
    juce::ApplicationProperties appProperties;

    juce::Label title, status, modeLabel, masterLabel, inputGainLabel, eqTitle, effectsTitle, spectrumTitle;
    juce::TextButton systemAudioButton { "YOUTUBE / SYSTEM" };
    juce::TextButton micLineButton { "MIC / LINE IN" };
    juce::TextButton deviceButton { "AUDIO DEVICES" };
    juce::TextButton saveButton { "SAVE" };
    juce::TextButton flatButton { "FLAT (0 dB)" };
    juce::TextButton bypassButton { "BYPASS: OFF" };
    juce::ComboBox presetBox;

    juce::Slider masterGain, inputGain;
    std::array<juce::Slider, RoyalAudioEngine::bandCount> bands;
    std::array<juce::Label, RoyalAudioEngine::bandCount> bandLabels;

    static constexpr int effectCount = 9;
    std::array<juce::Slider, effectCount> effectSliders;
    std::array<juce::Label, effectCount> effectLabels;
    std::array<float, RoyalAudioEngine::spectrumBins> spectrumData {};

    RoyalAudioEngine::InputMode currentMode = RoyalAudioEngine::InputMode::SystemAudio;
    juce::String statusNotice;
    bool statusIsError = false;
    bool bypassEnabled = false;
    bool restoring = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
