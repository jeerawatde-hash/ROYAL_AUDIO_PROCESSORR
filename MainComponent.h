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
    static constexpr int effectCount = 15;
    static constexpr int fxModCount = RoyalAudioEngine::FxModuleCount;
    static constexpr int channelCount = RoyalAudioEngine::channelCount;
    static constexpr int builtinPresetCount = 9;
    static constexpr int userPresetIdBase = 100;

    struct Snapshot
    {
        int activeChannel = 0;
        double hpfHz = 20.0;
        double lpfHz = 20000.0;
        double limiterDb = -1.0;
        bool agcEnabled = false;
        double agcTargetDb = -14.0;
        double agcMaxBoostDb = 6.0;
        bool bassCutEnabled = false;
        double bassCutFreqHz = 95.0;
        double bassCutDb = -3.0;
        double bassCutQ = 0.70;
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

    // Mixer device management (all 3 channels simultaneously!)
    void autoScanAndConnectDevices();
    void populateChannelDeviceBox(int ch, const juce::StringArray& inputDevices, const juce::String& selectName);
    void openInputDeviceForChannel(int ch, const juce::String& deviceName);
    void selectEditChannel(int ch);
    void loadChannelToUi(int ch);
    void updateChannelTabStyles();
    void updateMuteButtonStyle(int ch);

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
    static bool isUsbLineDeviceName(const juce::String& name);
    static juce::String formatFrequency(float hz);

    // Primary output device manager + 3 independent input-only device managers
    juce::AudioDeviceManager deviceManager;
    std::array<juce::AudioDeviceManager, channelCount> inputManagers;
    std::array<juce::String, channelCount> assignedInputNames;
    RoyalAudioEngine engine;
    juce::ApplicationProperties appProperties;
    std::unique_ptr<juce::FileChooser> presetChooser;
    std::unique_ptr<RoyalRemoteServer> remoteServer;
    std::unique_ptr<juce::SystemTrayIconComponent> trayIcon;

    juce::Label title, status, eqTitle, effectsTitle, spectrumTitle, meterTitle;
    juce::Label hpfLabel, lpfLabel, agcTargetLabel, agcBoostLabel, mbLowLabel, mbMidLabel, mbHighLabel;
    juce::Label bassCutFreqLabel, bassCutDbLabel, bassCutQLabel;
    juce::Label mixerTitle, outVolLabel, masterLabel;

    // Top empty-gap EQ page switcher buttons (YOUTUBE / MIC / LINE)
    std::array<juce::TextButton, channelCount> eqTabButtons {
        juce::TextButton { "EQ: YOUTUBE" },
        juce::TextButton { "EQ: MIC" },
        juce::TextButton { "EQ: LINE" }
    };

    // Right header controls
    juce::TextButton deviceButton { "OUT DEV" };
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

    // Bottom Mixer strip controls (below spectrum)
    juce::TextButton scanButton { "SCAN" };
    std::array<juce::Label, channelCount> mixChLabels;
    std::array<juce::ComboBox, channelCount> mixDeviceBoxes;
    std::array<juce::TextButton, channelCount> mixMuteButtons {
        juce::TextButton { "M" },
        juce::TextButton { "M" },
        juce::TextButton { "M" }
    };
    std::array<juce::Slider, channelCount> mixVolSliders;
    std::array<float, channelCount> mixChMeters {};
    juce::Slider outputVolSlider, masterGain;

    // Spectrum / Dynamics / Filter controls
    juce::TextButton preSpecButton { "PRE" };
    juce::TextButton postSpecButton { "POST" };
    juce::TextButton bassCutButton { "BASS CUT: OFF" };
    juce::TextButton subButton { "SUB: OFF" };
    juce::TextButton agcButton { "AGC: OFF" };
    juce::TextButton mbButton { "3-BAND: OFF" };
    juce::Slider subSlider, hpfSlider, lpfSlider;
    juce::Slider bassCutFreqSlider, bassCutDbSlider, bassCutQSlider;
    juce::Slider agcTargetSlider, agcBoostSlider, mbLowSlider, mbMidSlider, mbHighSlider;

    // V2.5.0 Individual Effect Power Buttons + Ping-Pong + Imager / MB Pro Strip
    std::array<juce::TextButton, fxModCount> fxPowerButtons;
    juce::TextButton pingPongButton { "PING-PONG" };
    juce::Label imgLabels[3], mbRatioLabel, mbAtkLabel, mbRelLabel, xLoLabel, xHiLabel;
    juce::Slider imgSliders[3], mbRatioSlider, mbAtkSlider, mbRelSlider, xLoSlider, xHiSlider;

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

    float meterL = 0.0f, meterR = 0.0f;
    float meterHoldL = 0.0f, meterHoldR = 0.0f;
    int holdTicksL = 0, holdTicksR = 0;
    juce::Rectangle<int> meterPanelBounds;

    int activeChannel = 0;
    juce::String statusNotice;
    bool statusIsError = false;
    int statusNoticeTicks = 0;
    bool bypassEnabled = false;
    bool restoring = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
