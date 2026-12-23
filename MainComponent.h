#pragma once
#include <JuceHeader.h>
#include "AudioEngine.h"

class MainComponent final : public juce::Component, private juce::Timer,
    private juce::Slider::Listener, private juce::Button::Listener
{
public:
    MainComponent();
    ~MainComponent() override;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    void timerCallback() override;
    void sliderValueChanged(juce::Slider*) override;
    void buttonClicked(juce::Button*) override;
    void showAudioSettings();
    static juce::String formatFrequency(float hz);

    juce::AudioDeviceManager deviceManager;
    RoyalAudioEngine engine;
    juce::Label title,status,masterLabel,eqTitle,effectsTitle,spectrumTitle;
    juce::TextButton deviceButton{"AUDIO DEVICES"},flatButton{"FLAT (0 dB)"},bypassButton{"BYPASS: OFF"};
    juce::Slider masterGain;
    std::array<juce::Slider,RoyalAudioEngine::bandCount> bands;
    std::array<juce::Label,RoyalAudioEngine::bandCount> bandLabels;
    static constexpr int effectCount=9;
    std::array<juce::Slider,effectCount> effectSliders;
    std::array<juce::Label,effectCount> effectLabels;
    std::array<float,RoyalAudioEngine::spectrumBins> spectrumData{};
    bool bypassEnabled=false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
