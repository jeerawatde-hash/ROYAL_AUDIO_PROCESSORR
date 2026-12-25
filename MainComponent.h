#pragma once
#include <JuceHeader.h>
#include "AudioEngine.h"
#include "RemoteServer.h"
#include <memory>
#include <vector>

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
    void mouseDown(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    static constexpr int effectCount = 10;
    static constexpr int builtinPresetCount = 9; // IDs 1..9 (1=CUSTOM, 2..9=built-in)
    static constexpr int userPresetIdBase = 100; // IDs 100+ = .rapreset files on disk

    struct Snapshot
    {
        double masterGain = -6.0;
        double inputGain = 0.0;
        double hpfHz = 20.0;
        double lpfHz = 20000.0;
        bool bypass = false;
        bool agcEnabled = false;
        double agcTargetDb = -14.0;
        double agcMaxBoostDb = 6.0;
        bool multibandEnabled = false;
        std::array<double, 3> mbThreshDb { -18.0, -18.0, -18.0 };
        int presetId = 1;
        std::array<double, RoyalAudioEngine::bandCount> bands {};
        std::array<double, effectCount> effects {};
    };

    void timerCallback() override;
    void sliderValueChanged(juce::Slider*) override;
    void sliderDragEnded(juce::Slider*) override;
    void buttonClicked(juce::Button*) override;

    void showAudioSettings();
    void showRemoteQrDialog();
    juce::String buildRemoteStateJson() const;
    void handleRemoteCommand(const juce::String& key, const juce::String& value);

    void applyPreset(int presetId);
    void refreshPresetDropdown(int selectId = -1);
    void deleteSelectedUserPreset();
    void savePresetFile();
    void loadPresetFile();
    void loadPresetFromFile(const juce::File& file, bool updateDropdown);

    Snapshot captureSnapshot() const;
    void applySnapshot(const Snapshot& snap, bool pushUndoFirst);
    void pushUndo();
    void performUndo();
    void toggleAbSlot();
    void copyAbSlot();
    void updateAbButtons();

    void switchInputMode(RoyalAudioEngine::InputMode mode);
    void updateModeButtonStyles();
    void updateSpectrumButtonStyles();
    void updateDynamicsButtonStyles();
    void updateStatusLabel();
    void showStatusNotice(const juce::String& message, bool isError = false, int displayTicks = 80);

    void updateEqCurve();
    void hideToTray();
    void restoreFromTray();

    void saveSettings();
    void restoreSettings();

    static juce::File getPresetFolder();
    static bool isSystemAudioDeviceName(const juce::String& name);
    static juce::String formatFrequency(float hz);

    juce::AudioDeviceManager deviceManager;
    RoyalAudioEngine engine;
    juce::ApplicationProperties appProperties;
    std::unique_ptr<juce::FileChooser> presetChooser;
    std::unique_ptr<RoyalRemoteServer> remoteServer;
    std::unique_ptr<juce::SystemTrayIconComponent> trayIcon;

    juce::Label title, status, modeLabel, masterLabel, inputGainLabel, hpfLabel, lpfLabel;
    juce::Label eqTitle, effectsTitle, spectrumTitle, meterTitle;

    juce::TextButton deviceButton { "AUDIO DEVICES" };
    juce::TextButton remoteButton { "REMOTE QR" };
    juce::TextButton trayButton { "TRAY" };
    juce::ComboBox presetBox;
    juce::TextButton delPresetButton { "DEL" };
    juce::TextButton saveButton { "SAVE" };
    juce::TextButton loadButton { "LOAD" };
    juce::TextButton abButton { "A/B: A" };
    juce::TextButton copyAbButton { "A>B" };
    juce::TextButton undoButton { "UNDO" };
    juce::TextButton flatButton { "FLAT" };
    juce::TextButton bypassButton { "BYPASS: OFF" };

    juce::TextButton systemAudioButton { "YOUTUBE / SYSTEM" };
    juce::TextButton micLineButton { "MIC / LINE IN" };
    juce::TextButton preSpecButton { "PRE" };
    juce::TextButton postSpecButton { "POST" };
    juce::TextButton agcButton { "AGC: OFF" };
    juce::TextButton mbButton { "3-BAND: OFF" };
    juce::Label agcTargetLabel, agcBoostLabel, mbLowLabel, mbMidLabel, mbHighLabel;
    juce::Slider agcTargetSlider, agcBoostSlider, mbLowSlider, mbMidSlider, mbHighSlider;

    juce::Slider masterGain, inputGain, hpfSlider, lpfSlider;
    std::array<juce::Slider, RoyalAudioEngine::bandCount> bands;
    std::array<juce::Label, RoyalAudioEngine::bandCount> bandLabels;
    std::array<juce::Slider, effectCount> effectSliders;
    std::array<juce::Label, effectCount> effectLabels;

    std::array<float, RoyalAudioEngine::spectrumBins> spectrumData {};
    std::array<float, 180> eqCurveDb {};
    std::vector<juce::File> userPresetFiles;

    Snapshot slotA, slotB, undoSnapshot;
    bool slotAActive = true;
    bool hasUndo = false;

    float meterL = 0.0f;
    float meterR = 0.0f;
    float meterHoldL = 0.0f;
    float meterHoldR = 0.0f;
    int holdTicksL = 0;
    int holdTicksR = 0;
    juce::Rectangle<int> meterPanelBounds;

    RoyalAudioEngine::InputMode currentMode = RoyalAudioEngine::InputMode::SystemAudio;
    juce::String statusNotice;
    bool statusIsError = false;
    int statusNoticeTicks = 0;
    bool bypassEnabled = false;
    bool restoring = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
