#include "MainComponent.h"
#include <cmath>
#include <complex>

namespace
{
const char* effectNames[] = {
    "NOISE GATE (dB)", "COMP THRESH (dB)", "COMP RATIO",
    "REVERB MIX", "DELAY MIX", "DELAY TIME (ms)",
    "STEREO WIDTH", "EXCITER", "LIMITER CEILING (dB)", "REVERB SIZE"
};
const double ranges[][3] = {
    { -90.0, -20.0, 1.0 }, { -60.0, 0.0, 0.5 }, { 1.0, 20.0, 0.1 },
    { 0.0, 0.8, 0.01 },    { 0.0, 0.8, 0.01 },  { 50.0, 1000.0, 1.0 },
    { 0.0, 2.0, 0.01 },    { 0.0, 1.0, 0.01 },  { -12.0, -0.1, 0.1 }, { 0.05, 0.95, 0.01 }
};
const double defaults[] = {
    -90.0, -18.0, 1.0, 0.0, 0.0, 250.0, 1.0, 0.0, -1.0, 0.35
};
constexpr double twoPi = 6.28318530717958647692;

double bell(double hz, double centre, double width, double amount)
{
    const double x = std::log2(hz / centre) / width;
    return amount * std::exp(-0.5 * x * x);
}

// Compute |H(e^jw)|^2 for a 6-element normalized biquad {b0, b1, b2, a0, a1, a2}
double biquadMagSq(const std::array<float, 6>& c, double omega)
{
    const double cos1 = std::cos(omega);
    const double sin1 = std::sin(omega);
    const double cos2 = std::cos(2.0 * omega);
    const double sin2 = std::sin(2.0 * omega);

    const double numR = c[0] + c[1] * cos1 + c[2] * cos2;
    const double numI = -(c[1] * sin1 + c[2] * sin2);
    const double denR = c[3] + c[4] * cos1 + c[5] * cos2;
    const double denI = -(c[4] * sin1 + c[5] * sin2);

    const double num = numR * numR + numI * numI;
    const double den = std::max(1.0e-18, denR * denR + denI * denI);
    return num / den;
}

juce::Image createTrayIconImage()
{
    juce::Image img(juce::Image::ARGB, 32, 32, true);
    juce::Graphics g(img);
    g.setColour(juce::Colour(0xff0284c7));
    g.fillRoundedRectangle(1.0f, 1.0f, 30.0f, 30.0f, 7.0f);
    g.setColour(juce::Colours::white);
    g.setFont(juce::Font(juce::FontOptions(20.0f, juce::Font::bold)));
    g.drawText("R", 0, 0, 32, 32, juce::Justification::centred);
    return img;
}

class RoyalTrayIcon final : public juce::SystemTrayIconComponent
{
public:
    RoyalTrayIcon(std::function<void()> onShow,
                  std::function<void()> onToggleBypass,
                  std::function<void()> onOpenRemote,
                  std::function<void()> onQuit)
        : showFn(std::move(onShow)),
          bypassFn(std::move(onToggleBypass)),
          remoteFn(std::move(onOpenRemote)),
          quitFn(std::move(onQuit))
    {
        const auto img = createTrayIconImage();
        setIconImage(img, img);
        setIconTooltip("ROYAL AUDIO PROCESSOR");
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            menu.addItem(1, "Show ROYAL AUDIO");
            menu.addItem(2, "Toggle Bypass");
            menu.addItem(3, "Mobile Remote (QR)");
            menu.addSeparator();
            menu.addItem(4, "Quit");
            menu.showMenuAsync(juce::PopupMenu::Options(), [this](int result)
            {
                if (result == 1 && showFn) showFn();
                else if (result == 2 && bypassFn) bypassFn();
                else if (result == 3 && remoteFn) remoteFn();
                else if (result == 4 && quitFn) quitFn();
            });
        }
        else if (showFn)
        {
            showFn();
        }
    }

private:
    std::function<void()> showFn, bypassFn, remoteFn, quitFn;
};

class RemoteQrPopup final : public juce::Component
{
public:
    explicit RemoteQrPopup(const juce::String& remoteUrl)
        : url(remoteUrl), qr(SimpleQrCode::encode(remoteUrl.toStdString()))
    {
        setSize(380, 465);

        titleLabel.setText("MOBILE REMOTE (SCAN QR)", juce::dontSendNotification);
        titleLabel.setFont(juce::Font(juce::FontOptions(17.0f, juce::Font::bold)));
        titleLabel.setJustificationType(juce::Justification::centred);
        titleLabel.setColour(juce::Label::textColourId, juce::Colour(0xfff8fafc));
        addAndMakeVisible(titleLabel);

        urlBox.setText(url, juce::dontSendNotification);
        urlBox.setReadOnly(true);
        urlBox.setJustification(juce::Justification::centred);
        urlBox.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff0f172a));
        urlBox.setColour(juce::TextEditor::textColourId, juce::Colour(0xff38bdf8));
        urlBox.setColour(juce::TextEditor::outlineColourId, juce::Colour(0xff334155));
        addAndMakeVisible(urlBox);

        copyBtn.setButtonText("COPY URL");
        copyBtn.onClick = [this]
        {
            juce::SystemClipboard::copyTextToClipboard(url);
            copyBtn.setButtonText("COPIED!");
        };
        addAndMakeVisible(copyBtn);

        hintLabel.setText(
            "Connect phone to the same Wi-Fi, then scan with Camera.\n"
            "Allow Windows Firewall (Private network) if prompted.",
            juce::dontSendNotification);
        hintLabel.setFont(juce::Font(juce::FontOptions(12.0f)));
        hintLabel.setJustificationType(juce::Justification::centred);
        hintLabel.setColour(juce::Label::textColourId, juce::Colour(0xff94a3b8));
        addAndMakeVisible(hintLabel);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff111827));

        const int boxSize = 280;
        const int bx = (getWidth() - boxSize) / 2;
        const int by = 52;

        g.setColour(juce::Colours::white);
        g.fillRoundedRectangle(static_cast<float>(bx), static_cast<float>(by),
                               static_cast<float>(boxSize), static_cast<float>(boxSize), 10.0f);

        if (qr.size <= 0)
            return;

        const int quiet = 4;
        const int totalModules = qr.size + quiet * 2;
        const float cell = static_cast<float>(boxSize) / static_cast<float>(totalModules);

        g.setColour(juce::Colours::black);
        for (int y = 0; y < qr.size; ++y)
        {
            for (int x = 0; x < qr.size; ++x)
            {
                if (qr.get(x, y))
                {
                    const float rx = static_cast<float>(bx) + static_cast<float>(x + quiet) * cell;
                    const float ry = static_cast<float>(by) + static_cast<float>(y + quiet) * cell;
                    g.fillRect(rx, ry, cell + 0.35f, cell + 0.35f);
                }
            }
        }
    }

    void resized() override
    {
        titleLabel.setBounds(16, 12, getWidth() - 32, 30);
        urlBox.setBounds(24, 348, getWidth() - 48, 28);
        copyBtn.setBounds((getWidth() - 120) / 2, 384, 120, 30);
        hintLabel.setBounds(20, 420, getWidth() - 40, 38);
    }

private:
    juce::String url;
    SimpleQrCode qr;
    juce::Label titleLabel, hintLabel;
    juce::TextEditor urlBox;
    juce::TextButton copyBtn;
};
} // namespace

MainComponent::MainComponent()
{
    setSize(1380, 1044);
    setWantsKeyboardFocus(true);

    juce::PropertiesFile::Options options;
    options.applicationName = "ROYAL_AUDIO_PROCESSOR";
    options.filenameSuffix = "settings";
    options.folderName = "ROYAL_AUDIO";
    options.osxLibrarySubFolder = "Application Support";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    appProperties.setStorageParameters(options);

    // Start safely with default output only until restore or user switches mode.
    const auto error = deviceManager.initialiseWithDefaultDevices(0, 2);
    deviceManager.addAudioCallback(&engine);

    title.setText("ROYAL AUDIO PROCESSOR", juce::dontSendNotification);
    title.setFont(juce::Font(juce::FontOptions(24.0f, juce::Font::bold)));
    title.setColour(juce::Label::textColourId, juce::Colour(0xfff8fafc));
    addAndMakeVisible(title);

    addAndMakeVisible(status);

    for (auto* b : {
             &deviceButton, &remoteButton, &trayButton, &delPresetButton,
             &saveButton, &loadButton, &abButton, &copyAbButton, &undoButton,
             &flatButton, &bypassButton,
             &systemAudioButton, &micLineButton,
             &preSpecButton, &postSpecButton, &agcButton, &mbButton })
    {
        b->addListener(this);
        addAndMakeVisible(b);
    }

    delPresetButton.setTooltip("Delete selected user .rapreset file");
    trayButton.setTooltip("Hide to System Tray (audio keeps running)");
    abButton.setTooltip("Toggle A/B compare (shortcut: A)");
    copyAbButton.setTooltip("Copy current slot to the other slot");
    undoButton.setTooltip("Undo last reset / preset / load (Ctrl+Z)");
    bypassButton.setTooltip("Toggle Bypass (Space or B)");

    presetBox.onChange = [this]
    {
        if (restoring)
            return;
        const int id = presetBox.getSelectedId();
        if (id >= userPresetIdBase)
        {
            const size_t idx = static_cast<size_t>(id - userPresetIdBase);
            if (idx < userPresetFiles.size())
                loadPresetFromFile(userPresetFiles[idx], false);
        }
        else if (id >= 1 && id <= builtinPresetCount)
        {
            applyPreset(id);
        }
        delPresetButton.setEnabled(id >= userPresetIdBase);
    };
    addAndMakeVisible(presetBox);
    refreshPresetDropdown(1);

    modeLabel.setText("MODE", juce::dontSendNotification);
    modeLabel.setColour(juce::Label::textColourId, juce::Colours::lightgrey);
    addAndMakeVisible(modeLabel);

    auto setupTopSlider = [this](juce::Label& lbl, const char* text, juce::Slider& sl,
                                 double lo, double hi, double step, double def,
                                 const char* suffix, int boxW)
    {
        lbl.setText(text, juce::dontSendNotification);
        lbl.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
        lbl.setColour(juce::Label::textColourId, juce::Colours::lightgrey);
        addAndMakeVisible(lbl);

        sl.setSliderStyle(juce::Slider::LinearHorizontal);
        sl.setTextBoxStyle(juce::Slider::TextBoxRight, false, boxW, 24);
        sl.setRange(lo, hi, step);
        sl.setValue(def, juce::dontSendNotification);
        sl.setDoubleClickReturnValue(true, def);
        sl.setTextValueSuffix(suffix);
        sl.setColour(juce::Slider::thumbColourId, juce::Colour(0xff38bdf8));
        sl.setColour(juce::Slider::textBoxTextColourId, juce::Colours::white);
        sl.addListener(this);
        addAndMakeVisible(sl);
    };

    setupTopSlider(inputGainLabel, "INPUT", inputGain, -12.0, 12.0, 0.1, 0.0, " dB", 58);
    setupTopSlider(masterLabel, "MASTER", masterGain, -24.0, 12.0, 0.1, -6.0, " dB", 62);
    setupTopSlider(hpfLabel, "HPF", hpfSlider, 20.0, 200.0, 1.0, 20.0, " Hz", 58);
    setupTopSlider(lpfLabel, "LPF", lpfSlider, 4000.0, 20000.0, 50.0, 20000.0, " Hz", 66);

    hpfSlider.setTooltip("Subsonic High-Pass Filter (20 Hz = OFF)");
    lpfSlider.setTooltip("Low-Pass Air Filter (20000 Hz = OFF)");
    engine.setMasterGain(-6.0f);
    engine.setInputGain(0.0f);
    engine.setHighPassHz(20.0f);
    engine.setLowPassHz(20000.0f);

    setupTopSlider(agcTargetLabel, "TARGET", agcTargetSlider, -24.0, -6.0, 0.5, -14.0, " dB", 58);
    setupTopSlider(agcBoostLabel, "MAX BOOST", agcBoostSlider, 0.0, 12.0, 0.5, 6.0, " dB", 56);
    setupTopSlider(mbLowLabel, "LOW <180", mbLowSlider, -36.0, 0.0, 0.5, -18.0, " dB", 58);
    setupTopSlider(mbMidLabel, "MID", mbMidSlider, -36.0, 0.0, 0.5, -18.0, " dB", 58);
    setupTopSlider(mbHighLabel, "HIGH >3.5k", mbHighSlider, -36.0, 0.0, 0.5, -18.0, " dB", 58);
    agcButton.setTooltip("Auto-Leveler (AGC) keeps quiet & loud YouTube songs balanced");
    mbButton.setTooltip("3-Band Multiband Compressor balances Low/Mid/High independently");

    eqTitle.setText("31-BAND GRAPHIC EQUALIZER  |  +/-12 dB  |  ISO Q 4.318  |  COMBINED RESPONSE CURVE",
                    juce::dontSendNotification);
    eqTitle.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(eqTitle);

    const auto& freqs = RoyalAudioEngine::getFrequencies();
    const juce::Font small(juce::FontOptions(10.5f));
    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
    {
        auto& s = bands[static_cast<size_t>(i)];
        s.setSliderStyle(juce::Slider::LinearVertical);
        s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 44, 18);
        s.setRange(-12.0, 12.0, 0.1);
        s.setValue(0.0, juce::dontSendNotification);
        s.setDoubleClickReturnValue(true, 0.0);
        s.setColour(juce::Slider::thumbColourId, juce::Colour(0xff38bdf8));
        s.setColour(juce::Slider::trackColourId, juce::Colour(0x6638bdf8));
        s.setColour(juce::Slider::backgroundColourId, juce::Colour(0x44334155));
        s.setColour(juce::Slider::textBoxTextColourId, juce::Colours::white);
        s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.addListener(this);
        addAndMakeVisible(s);

        auto& l = bandLabels[static_cast<size_t>(i)];
        l.setText(formatFrequency(freqs[static_cast<size_t>(i)]), juce::dontSendNotification);
        l.setFont(small);
        l.setJustificationType(juce::Justification::centred);
        l.setColour(juce::Label::textColourId, juce::Colour(0xff94a3b8));
        addAndMakeVisible(l);
    }

    effectsTitle.setText("AUDIO EFFECTS  |  GATE | COMPRESSOR | REVERB | DELAY | WIDTH | EXCITER | LIMITER",
                         juce::dontSendNotification);
    effectsTitle.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(effectsTitle);

    const juce::Font effFont(juce::FontOptions(11.0f));
    for (int i = 0; i < effectCount; ++i)
    {
        auto& l = effectLabels[static_cast<size_t>(i)];
        l.setText(effectNames[i], juce::dontSendNotification);
        l.setColour(juce::Label::textColourId, juce::Colour(0xffcbd5e1));
        l.setFont(effFont);
        addAndMakeVisible(l);

        auto& s = effectSliders[static_cast<size_t>(i)];
        s.setSliderStyle(juce::Slider::LinearHorizontal);
        s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 58, 20);
        s.setRange(ranges[i][0], ranges[i][1], ranges[i][2]);
        s.setValue(defaults[i], juce::dontSendNotification);
        s.setDoubleClickReturnValue(true, defaults[i]);
        s.addListener(this);
        s.setColour(juce::Slider::thumbColourId, juce::Colour(0xff38bdf8));
        s.setColour(juce::Slider::textBoxTextColourId, juce::Colours::white);
        addAndMakeVisible(s);

        engine.setParameter(static_cast<RoyalAudioEngine::Parameter>(i), static_cast<float>(defaults[i]));
    }

    spectrumTitle.setText("LIVE SPECTRUM", juce::dontSendNotification);
    spectrumTitle.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(spectrumTitle);

    meterTitle.setText("OUTPUT L / R  (CLICK CLIP RESET)", juce::dontSendNotification);
    meterTitle.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
    meterTitle.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(meterTitle);

    if (error.isNotEmpty())
    {
        statusNotice = "AUDIO DEVICE: " + error;
        statusIsError = true;
    }

    restoreSettings();
    slotA = captureSnapshot();
    slotB = slotA;
    slotAActive = true;
    updateAbButtons();
    updateModeButtonStyles();
    updateSpectrumButtonStyles();
    updateDynamicsButtonStyles();
    updateEqCurve();
    updateStatusLabel();

    remoteServer = std::make_unique<RoyalRemoteServer>(RoyalRemoteServer::Callbacks {
        [this] { return buildRemoteStateJson(); },
        [this](const juce::String& k, const juce::String& v) { handleRemoteCommand(k, v); }
    });

    trayIcon = std::make_unique<RoyalTrayIcon>(
        [this] { restoreFromTray(); },
        [this] { buttonClicked(&bypassButton); },
        [this] { showRemoteQrDialog(); },
        [] { juce::JUCEApplicationBase::quit(); });

    startTimerHz(20);
}

MainComponent::~MainComponent()
{
    trayIcon.reset();
    if (remoteServer != nullptr)
        remoteServer->stopServer();
    saveSettings();
    stopTimer();
    deviceManager.removeAudioCallback(&engine);
    deviceManager.closeAudioDevice();
}

juce::File MainComponent::getPresetFolder()
{
    auto folder = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                      .getChildFile("ROYAL_AUDIO_PRESETS");
    folder.createDirectory();
    return folder;
}

bool MainComponent::isSystemAudioDeviceName(const juce::String& name)
{
    const auto lower = name.toLowerCase();
    return lower.contains("cable output")
           || lower.contains("vb-audio")
           || lower.contains("stereo mix")
           || lower.contains("voicemeeter")
           || lower.contains("what u hear")
           || lower.contains("loopback")
           || lower.contains("wave out mix")
           || lower.contains("blackhole");
}

void MainComponent::switchInputMode(RoyalAudioEngine::InputMode mode)
{
    currentMode = mode;
    updateModeButtonStyles();
    engine.requestStateReset();

    auto* deviceType = deviceManager.getCurrentDeviceTypeObject();
    juce::StringArray inputs;
    if (deviceType != nullptr)
    {
        deviceType->scanForDevices();
        inputs = deviceType->getDeviceNames(true);
    }

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    deviceManager.getAudioDeviceSetup(setup);
    setup.useDefaultOutputChannels = true;
    setup.useDefaultInputChannels = true;
    if (setup.bufferSize < 480)
        setup.bufferSize = 1024;

    juce::String chosenInput;
    if (mode == RoyalAudioEngine::InputMode::SystemAudio)
    {
        for (const auto& dev : inputs)
        {
            if (isSystemAudioDeviceName(dev))
            {
                chosenInput = dev;
                break;
            }
        }

        if (chosenInput.isEmpty())
        {
            setup.inputDeviceName = "";
            deviceManager.setAudioDeviceSetup(setup, true);
            showStatusNotice(
                "MODE: YOUTUBE / SYSTEM  |  No loopback device found (install VB-CABLE or select in AUDIO DEVICES)",
                true, 160);
            saveSettings();
            return;
        }
    }
    else
    {
        for (const auto& dev : inputs)
        {
            if (!isSystemAudioDeviceName(dev))
            {
                chosenInput = dev;
                break;
            }
        }

        if (chosenInput.isEmpty())
        {
            setup.inputDeviceName = "";
            deviceManager.setAudioDeviceSetup(setup, true);
            showStatusNotice("MODE: MIC / LINE IN  |  No microphone/line-in device found", true, 160);
            saveSettings();
            return;
        }
    }

    setup.inputDeviceName = chosenInput;
    const auto err = deviceManager.setAudioDeviceSetup(setup, true);
    if (err.isNotEmpty())
    {
        showStatusNotice("AUDIO ERROR: " + err, true, 160);
    }
    else
    {
        statusNotice.clear();
        statusIsError = false;
        statusNoticeTicks = 0;
        updateStatusLabel();
    }
    saveSettings();
}

void MainComponent::updateModeButtonStyles()
{
    const bool isSys = (currentMode == RoyalAudioEngine::InputMode::SystemAudio);
    const auto activeBg = juce::Colour(0xff0284c7);
    const auto activeTxt = juce::Colours::white;
    const auto idleBg = juce::Colour(0xff1e293b);
    const auto idleTxt = juce::Colour(0xffcbd5e1);

    systemAudioButton.setColour(juce::TextButton::buttonColourId, isSys ? activeBg : idleBg);
    systemAudioButton.setColour(juce::TextButton::textColourOffId, isSys ? activeTxt : idleTxt);
    micLineButton.setColour(juce::TextButton::buttonColourId, !isSys ? activeBg : idleBg);
    micLineButton.setColour(juce::TextButton::textColourOffId, !isSys ? activeTxt : idleTxt);
}

void MainComponent::updateSpectrumButtonStyles()
{
    const bool isPost = engine.isSpectrumPost();
    const auto activeBg = juce::Colour(0xff0284c7);
    const auto idleBg = juce::Colour(0xff1e293b);
    preSpecButton.setColour(juce::TextButton::buttonColourId, !isPost ? activeBg : idleBg);
    postSpecButton.setColour(juce::TextButton::buttonColourId, isPost ? activeBg : idleBg);
}

void MainComponent::updateDynamicsButtonStyles()
{
    const bool agcOn = engine.isAgcEnabled();
    const bool mbOn = engine.isMultibandEnabled();
    agcButton.setButtonText(agcOn ? "AGC: ON" : "AGC: OFF");
    mbButton.setButtonText(mbOn ? "3-BAND: ON" : "3-BAND: OFF");
    agcButton.setColour(juce::TextButton::buttonColourId,
                        agcOn ? juce::Colour(0xff059669) : juce::Colour(0xff1e293b));
    mbButton.setColour(juce::TextButton::buttonColourId,
                       mbOn ? juce::Colour(0xff0284c7) : juce::Colour(0xff1e293b));
}

void MainComponent::updateAbButtons()
{
    abButton.setButtonText(slotAActive ? "A/B: A" : "A/B: B");
    abButton.setColour(juce::TextButton::buttonColourId,
                       slotAActive ? juce::Colour(0xff0369a1) : juce::Colour(0xff7c3aed));
    copyAbButton.setButtonText(slotAActive ? "A>B" : "B>A");
    undoButton.setEnabled(hasUndo);
}

void MainComponent::showStatusNotice(const juce::String& message, bool isError, int displayTicks)
{
    statusNotice = message;
    statusIsError = isError;
    statusNoticeTicks = displayTicks;
    updateStatusLabel();
}

void MainComponent::updateStatusLabel()
{
    if (statusNotice.isNotEmpty())
    {
        status.setColour(juce::Label::textColourId,
                         statusIsError ? juce::Colour(0xfffca5a5) : juce::Colour(0xff86efac));
        status.setText(statusNotice, juce::dontSendNotification);
        return;
    }

    auto* dev = deviceManager.getCurrentAudioDevice();
    if (dev == nullptr)
    {
        status.setColour(juce::Label::textColourId, juce::Colour(0xfffca5a5));
        status.setText("AUDIO DEVICE: NOT OPEN  |  Click AUDIO DEVICES to configure", juce::dontSendNotification);
        return;
    }

    const auto setup = deviceManager.getAudioDeviceSetup();
    const juce::String modeStr = (currentMode == RoyalAudioEngine::InputMode::SystemAudio)
                                     ? "YOUTUBE / SYSTEM"
                                     : "MIC / LINE IN";
    const juce::String inStr = setup.inputDeviceName.isNotEmpty() ? setup.inputDeviceName : "<< none >>";
    const juce::String outStr = setup.outputDeviceName.isNotEmpty() ? setup.outputDeviceName : "<< none >>";
    const int sr = static_cast<int>(dev->getCurrentSampleRate());
    const int buf = dev->getCurrentBufferSizeSamples();
    const float grDb = engine.getLimiterGainReductionDb();

    juce::String text = "READY  |  " + modeStr + "  |  IN: " + inStr + "  ->  OUT: " + outStr
                        + "  |  " + juce::String(sr) + " Hz / " + juce::String(buf) + " smp";
    if (engine.isAgcEnabled())
    {
        const float agcDb = engine.getAgcCurrentGainDb();
        text += "  |  AGC: " + juce::String(agcDb >= 0.0f ? "+" : "") + juce::String(agcDb, 1) + " dB";
    }
    if (grDb < -0.2f)
        text += "  |  LIMITER GR: " + juce::String(grDb, 1) + " dB";

    status.setColour(juce::Label::textColourId, juce::Colour(0xff86efac));
    status.setText(text, juce::dontSendNotification);
}

void MainComponent::updateEqCurve()
{
    const double sr = engine.getCurrentSampleRate() > 0.0 ? engine.getCurrentSampleRate() : 48000.0;
    const auto& freqs = RoyalAudioEngine::getFrequencies();
    constexpr float q = 4.318f;

    std::array<std::array<float, 6>, RoyalAudioEngine::bandCount> coeffs;
    for (int b = 0; b < RoyalAudioEngine::bandCount; ++b)
    {
        const double f = juce::jlimit(10.0, sr * 0.45, static_cast<double>(freqs[static_cast<size_t>(b)]));
        const float gainDb = static_cast<float>(bands[static_cast<size_t>(b)].getValue());
        coeffs[static_cast<size_t>(b)] = juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter(
            sr, static_cast<float>(f), q, juce::Decibels::decibelsToGain(gainDb));
    }

    const float hpfVal = static_cast<float>(hpfSlider.getValue());
    const float lpfVal = static_cast<float>(lpfSlider.getValue());
    const bool hpfOn = (hpfVal > 20.5f);
    const bool lpfOn = (lpfVal < 19950.0f);
    const auto hpfCoeff = juce::dsp::IIR::ArrayCoefficients<float>::makeHighPass(sr, hpfVal, 0.7071f);
    const auto lpfCoeff = juce::dsp::IIR::ArrayCoefficients<float>::makeLowPass(sr, lpfVal, 0.7071f);

    const double logMin = std::log10(20.0);
    const double logMax = std::log10(20000.0);
    const int nPts = static_cast<int>(eqCurveDb.size());

    for (int i = 0; i < nPts; ++i)
    {
        const double t = static_cast<double>(i) / static_cast<double>(nPts - 1);
        const double freq = std::pow(10.0, logMin + t * (logMax - logMin));
        const double omega = twoPi * freq / sr;

        double magSq = 1.0;
        if (hpfOn)
            magSq *= biquadMagSq(hpfCoeff, omega);
        if (lpfOn)
            magSq *= biquadMagSq(lpfCoeff, omega);
        for (int b = 0; b < RoyalAudioEngine::bandCount; ++b)
            magSq *= biquadMagSq(coeffs[static_cast<size_t>(b)], omega);

        const double db = 10.0 * std::log10(std::max(1.0e-6, magSq));
        eqCurveDb[static_cast<size_t>(i)] = juce::jlimit(-14.0f, 14.0f, static_cast<float>(db));
    }

    repaint(18, 155, getWidth() - 36, 390);
}

juce::String MainComponent::formatFrequency(float hz)
{
    if (hz >= 1000.0f)
    {
        const float k = hz / 1000.0f;
        return juce::String(k, std::abs(k - std::round(k)) < 0.05f ? 0 : 1) + "k";
    }
    return juce::String(hz, std::abs(hz - std::round(hz)) < 0.05f ? 0 : 1);
}

MainComponent::Snapshot MainComponent::captureSnapshot() const
{
    Snapshot s;
    s.masterGain = masterGain.getValue();
    s.inputGain = inputGain.getValue();
    s.hpfHz = hpfSlider.getValue();
    s.lpfHz = lpfSlider.getValue();
    s.bypass = bypassEnabled;
    s.agcEnabled = engine.isAgcEnabled();
    s.agcTargetDb = agcTargetSlider.getValue();
    s.agcMaxBoostDb = agcBoostSlider.getValue();
    s.multibandEnabled = engine.isMultibandEnabled();
    s.mbThreshDb = { mbLowSlider.getValue(), mbMidSlider.getValue(), mbHighSlider.getValue() };
    s.presetId = presetBox.getSelectedId();
    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
        s.bands[static_cast<size_t>(i)] = bands[static_cast<size_t>(i)].getValue();
    for (int i = 0; i < effectCount; ++i)
        s.effects[static_cast<size_t>(i)] = effectSliders[static_cast<size_t>(i)].getValue();
    return s;
}

void MainComponent::pushUndo()
{
    undoSnapshot = captureSnapshot();
    hasUndo = true;
    updateAbButtons();
}

void MainComponent::applySnapshot(const Snapshot& s, bool pushUndoFirst)
{
    if (pushUndoFirst)
        pushUndo();

    restoring = true;
    masterGain.setValue(juce::jlimit(-24.0, 12.0, s.masterGain), juce::dontSendNotification);
    inputGain.setValue(juce::jlimit(-12.0, 12.0, s.inputGain), juce::dontSendNotification);
    hpfSlider.setValue(juce::jlimit(20.0, 200.0, s.hpfHz), juce::dontSendNotification);
    lpfSlider.setValue(juce::jlimit(4000.0, 20000.0, s.lpfHz), juce::dontSendNotification);
    engine.setMasterGain(static_cast<float>(masterGain.getValue()));
    engine.setInputGain(static_cast<float>(inputGain.getValue()));
    engine.setHighPassHz(static_cast<float>(hpfSlider.getValue()));
    engine.setLowPassHz(static_cast<float>(lpfSlider.getValue()));

    bypassEnabled = s.bypass;
    engine.setBypass(bypassEnabled);
    bypassButton.setButtonText(bypassEnabled ? "BYPASS: ON" : "BYPASS: OFF");
    engine.setAgcEnabled(s.agcEnabled);
    agcTargetSlider.setValue(juce::jlimit(-24.0, -6.0, s.agcTargetDb), juce::dontSendNotification);
    agcBoostSlider.setValue(juce::jlimit(0.0, 12.0, s.agcMaxBoostDb), juce::dontSendNotification);
    engine.setAgcTargetDb(static_cast<float>(agcTargetSlider.getValue()));
    engine.setAgcMaxBoostDb(static_cast<float>(agcBoostSlider.getValue()));
    engine.setMultibandEnabled(s.multibandEnabled);
    mbLowSlider.setValue(juce::jlimit(-36.0, 0.0, s.mbThreshDb[0]), juce::dontSendNotification);
    mbMidSlider.setValue(juce::jlimit(-36.0, 0.0, s.mbThreshDb[1]), juce::dontSendNotification);
    mbHighSlider.setValue(juce::jlimit(-36.0, 0.0, s.mbThreshDb[2]), juce::dontSendNotification);
    engine.setMultibandThreshDb(0, static_cast<float>(mbLowSlider.getValue()));
    engine.setMultibandThreshDb(1, static_cast<float>(mbMidSlider.getValue()));
    engine.setMultibandThreshDb(2, static_cast<float>(mbHighSlider.getValue()));
    updateDynamicsButtonStyles();

    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
    {
        const double v = juce::jlimit(-12.0, 12.0, s.bands[static_cast<size_t>(i)]);
        bands[static_cast<size_t>(i)].setValue(v, juce::dontSendNotification);
        engine.setBandGain(i, static_cast<float>(v));
    }
    for (int i = 0; i < effectCount; ++i)
    {
        const double v = juce::jlimit(ranges[i][0], ranges[i][1], s.effects[static_cast<size_t>(i)]);
        effectSliders[static_cast<size_t>(i)].setValue(v, juce::dontSendNotification);
        engine.setParameter(static_cast<RoyalAudioEngine::Parameter>(i), static_cast<float>(v));
    }

    if (s.presetId > 0)
        presetBox.setSelectedId(s.presetId, juce::dontSendNotification);
    delPresetButton.setEnabled(presetBox.getSelectedId() >= userPresetIdBase);
    restoring = false;

    updateEqCurve();
    saveSettings();
}

void MainComponent::performUndo()
{
    if (!hasUndo)
    {
        showStatusNotice("NOTHING TO UNDO", false, 40);
        return;
    }
    const Snapshot prev = undoSnapshot;
    hasUndo = false;
    applySnapshot(prev, false);
    updateAbButtons();
    showStatusNotice("UNDO RESTORED", false, 50);
}

void MainComponent::toggleAbSlot()
{
    if (slotAActive)
    {
        slotA = captureSnapshot();
        slotAActive = false;
        applySnapshot(slotB, false);
        showStatusNotice("COMPARE: SWITCHED TO SLOT B", false, 45);
    }
    else
    {
        slotB = captureSnapshot();
        slotAActive = true;
        applySnapshot(slotA, false);
        showStatusNotice("COMPARE: SWITCHED TO SLOT A", false, 45);
    }
    updateAbButtons();
}

void MainComponent::copyAbSlot()
{
    if (slotAActive)
    {
        slotB = captureSnapshot();
        showStatusNotice("COPIED SLOT A -> SLOT B", false, 45);
    }
    else
    {
        slotA = captureSnapshot();
        showStatusNotice("COPIED SLOT B -> SLOT A", false, 45);
    }
}

void MainComponent::refreshPresetDropdown(int selectId)
{
    const bool prevRestoring = restoring;
    restoring = true;

    const int currentId = (selectId > 0) ? selectId : presetBox.getSelectedId();
    presetBox.clear(juce::dontSendNotification);

    presetBox.addItem("CUSTOM", 1);
    presetBox.addItem("BASS BOOST", 2);
    presetBox.addItem("VOCAL / SPEECH", 3);
    presetBox.addItem("POP", 4);
    presetBox.addItem("ROCK", 5);
    presetBox.addItem("JAZZ", 6);
    presetBox.addItem("CLASSICAL", 7);
    presetBox.addItem("MOVIE / SURROUND", 8);
    presetBox.addItem("KARAOKE", 9);

    userPresetFiles.clear();
    const auto folder = getPresetFolder();
    juce::Array<juce::File> files;
    folder.findChildFiles(files, juce::File::findFiles, false, "*.rapreset");
    files.sort();

    if (!files.isEmpty())
    {
        presetBox.addSeparator();
        for (int i = 0; i < files.size(); ++i)
        {
            userPresetFiles.push_back(files[i]);
            presetBox.addItem("* " + files[i].getFileNameWithoutExtension(), userPresetIdBase + i);
        }
    }

    if (presetBox.indexOfItemId(currentId) >= 0)
        presetBox.setSelectedId(currentId, juce::dontSendNotification);
    else
        presetBox.setSelectedId(1, juce::dontSendNotification);

    delPresetButton.setEnabled(presetBox.getSelectedId() >= userPresetIdBase);
    restoring = prevRestoring;
}

void MainComponent::deleteSelectedUserPreset()
{
    const int id = presetBox.getSelectedId();
    if (id < userPresetIdBase)
        return;

    const size_t idx = static_cast<size_t>(id - userPresetIdBase);
    if (idx >= userPresetFiles.size())
        return;

    const auto file = userPresetFiles[idx];
    const auto name = file.getFileName();
    if (file.deleteFile())
    {
        refreshPresetDropdown(1);
        showStatusNotice("DELETED PRESET: " + name, false, 60);
    }
    else
    {
        showStatusNotice("DELETE FAILED: " + name, true, 80);
    }
}

void MainComponent::showAudioSettings()
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned(new juce::AudioDeviceSelectorComponent(deviceManager, 0, 2, 0, 2, false, false, true, false));
    o.dialogTitle = "ROYAL AUDIO DEVICE SETTINGS";
    o.dialogBackgroundColour = juce::Colour(0xff111827);
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

void MainComponent::hideToTray()
{
    if (auto* win = findParentComponentOfClass<juce::DocumentWindow>())
        win->setVisible(false);
}

void MainComponent::restoreFromTray()
{
    if (auto* win = findParentComponentOfClass<juce::DocumentWindow>())
    {
        win->setVisible(true);
        win->setMinimised(false);
        win->toFront(true);
    }
}

void MainComponent::applyPreset(int id)
{
    pushUndo();
    const auto& f = RoyalAudioEngine::getFrequencies();
    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
    {
        const double hz = f[static_cast<size_t>(i)];
        double g = 0.0;
        switch (id)
        {
            case 2: g = bell(hz, 65, 1.25, 5.0) + bell(hz, 120, 1.1, 2.0) - bell(hz, 350, 1.2, 1.0); break;
            case 3: g = bell(hz, 2200, 1.0, 4.0) - bell(hz, 350, 1.0, 2.0) + bell(hz, 6500, 1.2, 1.0); break;
            case 4: g = bell(hz, 90, 1.4, 3.0) + bell(hz, 3500, 1.1, 2.5) + bell(hz, 10000, 1.3, 1.5) - bell(hz, 500, 1.0, 1.0); break;
            case 5: g = bell(hz, 110, 1.3, 4.0) + bell(hz, 2800, 1.0, 3.0) + bell(hz, 9000, 1.3, 2.0) - bell(hz, 450, 1.0, 1.5); break;
            case 6: g = bell(hz, 100, 1.4, 2.0) + bell(hz, 900, 1.3, 1.0) + bell(hz, 5000, 1.4, 1.5); break;
            case 7: g = bell(hz, 80, 1.5, 1.0) + bell(hz, 3000, 1.5, 1.0) + bell(hz, 10000, 1.5, 1.0); break;
            case 8: g = bell(hz, 70, 1.3, 3.0) + bell(hz, 2500, 1.2, 2.0) + bell(hz, 8000, 1.3, 1.5); break;
            case 9: g = bell(hz, 180, 1.2, -2.0) + bell(hz, 2500, 0.9, 4.0) + bell(hz, 7000, 1.2, 1.0); break;
            default: g = 0.0; break;
        }
        g = juce::jlimit(-8.0, 8.0, g);
        bands[static_cast<size_t>(i)].setValue(g, juce::dontSendNotification);
        engine.setBandGain(i, static_cast<float>(g));
    }

    for (int i = 0; i < effectCount; ++i)
        effectSliders[static_cast<size_t>(i)].setValue(defaults[i], juce::dontSendNotification);

    if (id == 8)
    {
        effectSliders[6].setValue(1.18, juce::dontSendNotification);
        effectSliders[3].setValue(0.08, juce::dontSendNotification);
    }
    if (id == 9)
    {
        effectSliders[1].setValue(-24.0, juce::dontSendNotification);
        effectSliders[2].setValue(2.0, juce::dontSendNotification);
    }

    for (int i = 0; i < effectCount; ++i)
        engine.setParameter(static_cast<RoyalAudioEngine::Parameter>(i),
                            static_cast<float>(effectSliders[static_cast<size_t>(i)].getValue()));

    presetBox.setSelectedId(id, juce::dontSendNotification);
    delPresetButton.setEnabled(false);
    updateEqCurve();
    saveSettings();
}

void MainComponent::saveSettings()
{
    auto* props = appProperties.getUserSettings();
    if (props == nullptr)
        return;

    juce::XmlElement root("ROYAL_AUDIO_SETTINGS");
    root.setAttribute("version", 4);
    root.setAttribute("masterGain", masterGain.getValue());
    root.setAttribute("inputGain", inputGain.getValue());
    root.setAttribute("hpfHz", hpfSlider.getValue());
    root.setAttribute("lpfHz", lpfSlider.getValue());
    root.setAttribute("agcEnabled", engine.isAgcEnabled());
    root.setAttribute("agcTargetDb", agcTargetSlider.getValue());
    root.setAttribute("agcMaxBoostDb", agcBoostSlider.getValue());
    root.setAttribute("mbEnabled", engine.isMultibandEnabled());
    root.setAttribute("mbLowDb", mbLowSlider.getValue());
    root.setAttribute("mbMidDb", mbMidSlider.getValue());
    root.setAttribute("mbHighDb", mbHighSlider.getValue());
    root.setAttribute("bypass", bypassEnabled);
    root.setAttribute("postSpectrum", engine.isSpectrumPost());
    root.setAttribute("preset", presetBox.getSelectedId());
    root.setAttribute("inputMode", currentMode == RoyalAudioEngine::InputMode::SystemAudio ? "system" : "mic");

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    deviceManager.getAudioDeviceSetup(setup);
    auto* device = new juce::XmlElement("DEVICE");
    device->setAttribute("inputName", setup.inputDeviceName);
    device->setAttribute("outputName", setup.outputDeviceName);
    device->setAttribute("sampleRate", setup.sampleRate);
    device->setAttribute("bufferSize", setup.bufferSize);
    root.addChildElement(device);

    auto* eq = new juce::XmlElement("EQ");
    root.addChildElement(eq);
    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
    {
        auto* band = new juce::XmlElement("BAND");
        band->setAttribute("index", i);
        band->setAttribute("gain", bands[static_cast<size_t>(i)].getValue());
        eq->addChildElement(band);
    }

    auto* fx = new juce::XmlElement("EFFECTS");
    root.addChildElement(fx);
    for (int i = 0; i < effectCount; ++i)
    {
        auto* effect = new juce::XmlElement("EFFECT");
        effect->setAttribute("index", i);
        effect->setAttribute("value", effectSliders[static_cast<size_t>(i)].getValue());
        fx->addChildElement(effect);
    }

    props->setValue("settingsXml", root.toString());
    props->saveIfNeeded();
}

void MainComponent::restoreSettings()
{
    auto* props = appProperties.getUserSettings();
    if (props == nullptr)
        return;

    auto xml = juce::parseXML(props->getValue("settingsXml"));
    if (!xml || !xml->hasTagName("ROYAL_AUDIO_SETTINGS"))
        return;

    restoring = true;

    masterGain.setValue(juce::jlimit(-24.0, 12.0, xml->getDoubleAttribute("masterGain", -6.0)), juce::dontSendNotification);
    inputGain.setValue(juce::jlimit(-12.0, 12.0, xml->getDoubleAttribute("inputGain", 0.0)), juce::dontSendNotification);
    hpfSlider.setValue(juce::jlimit(20.0, 200.0, xml->getDoubleAttribute("hpfHz", 20.0)), juce::dontSendNotification);
    lpfSlider.setValue(juce::jlimit(4000.0, 20000.0, xml->getDoubleAttribute("lpfHz", 20000.0)), juce::dontSendNotification);

    engine.setMasterGain(static_cast<float>(masterGain.getValue()));
    engine.setInputGain(static_cast<float>(inputGain.getValue()));
    engine.setHighPassHz(static_cast<float>(hpfSlider.getValue()));
    engine.setLowPassHz(static_cast<float>(lpfSlider.getValue()));

    engine.setAgcEnabled(xml->getBoolAttribute("agcEnabled", false));
    agcTargetSlider.setValue(juce::jlimit(-24.0, -6.0, xml->getDoubleAttribute("agcTargetDb", -14.0)), juce::dontSendNotification);
    agcBoostSlider.setValue(juce::jlimit(0.0, 12.0, xml->getDoubleAttribute("agcMaxBoostDb", 6.0)), juce::dontSendNotification);
    engine.setAgcTargetDb(static_cast<float>(agcTargetSlider.getValue()));
    engine.setAgcMaxBoostDb(static_cast<float>(agcBoostSlider.getValue()));
    engine.setMultibandEnabled(xml->getBoolAttribute("mbEnabled", false));
    mbLowSlider.setValue(juce::jlimit(-36.0, 0.0, xml->getDoubleAttribute("mbLowDb", -18.0)), juce::dontSendNotification);
    mbMidSlider.setValue(juce::jlimit(-36.0, 0.0, xml->getDoubleAttribute("mbMidDb", -18.0)), juce::dontSendNotification);
    mbHighSlider.setValue(juce::jlimit(-36.0, 0.0, xml->getDoubleAttribute("mbHighDb", -18.0)), juce::dontSendNotification);
    engine.setMultibandThreshDb(0, static_cast<float>(mbLowSlider.getValue()));
    engine.setMultibandThreshDb(1, static_cast<float>(mbMidSlider.getValue()));
    engine.setMultibandThreshDb(2, static_cast<float>(mbHighSlider.getValue()));
    updateDynamicsButtonStyles();

    bypassEnabled = xml->getBoolAttribute("bypass", false);
    engine.setBypass(bypassEnabled);
    bypassButton.setButtonText(bypassEnabled ? "BYPASS: ON" : "BYPASS: OFF");

    engine.setSpectrumPost(xml->getBoolAttribute("postSpectrum", false));

    const auto modeAttr = xml->getStringAttribute("inputMode", "system");
    currentMode = (modeAttr == "mic")
                      ? RoyalAudioEngine::InputMode::MicLineInput
                      : RoyalAudioEngine::InputMode::SystemAudio;

    if (auto* device = xml->getChildByName("DEVICE"))
    {
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        deviceManager.getAudioDeviceSetup(setup);
        setup.inputDeviceName = device->getStringAttribute("inputName", setup.inputDeviceName);
        setup.outputDeviceName = device->getStringAttribute("outputName", setup.outputDeviceName);
        setup.sampleRate = device->getDoubleAttribute("sampleRate", setup.sampleRate);
        const int savedBuf = device->getIntAttribute("bufferSize", 1024);
        setup.bufferSize = savedBuf >= 480 ? savedBuf : 1024;
        deviceManager.setAudioDeviceSetup(setup, true);
    }
    else
    {
        switchInputMode(currentMode);
    }

    if (auto* eq = xml->getChildByName("EQ"))
    {
        for (auto* band = eq->getFirstChildElement(); band != nullptr; band = band->getNextElement())
        {
            const int i = band->getIntAttribute("index", -1);
            if (i >= 0 && i < RoyalAudioEngine::bandCount)
            {
                const double v = juce::jlimit(-12.0, 12.0, band->getDoubleAttribute("gain", 0.0));
                bands[static_cast<size_t>(i)].setValue(v, juce::dontSendNotification);
                engine.setBandGain(i, static_cast<float>(v));
            }
        }
    }

    if (auto* fx = xml->getChildByName("EFFECTS"))
    {
        for (auto* effect = fx->getFirstChildElement(); effect != nullptr; effect = effect->getNextElement())
        {
            const int i = effect->getIntAttribute("index", -1);
            if (i >= 0 && i < effectCount)
            {
                const double v = juce::jlimit(ranges[i][0], ranges[i][1], effect->getDoubleAttribute("value", defaults[i]));
                effectSliders[static_cast<size_t>(i)].setValue(v, juce::dontSendNotification);
                engine.setParameter(static_cast<RoyalAudioEngine::Parameter>(i), static_cast<float>(v));
            }
        }
    }

    const int savedPreset = xml->getIntAttribute("preset", 1);
    if (presetBox.indexOfItemId(savedPreset) >= 0)
        presetBox.setSelectedId(savedPreset, juce::dontSendNotification);
    else
        presetBox.setSelectedId(1, juce::dontSendNotification);
    delPresetButton.setEnabled(presetBox.getSelectedId() >= userPresetIdBase);

    restoring = false;
}

void MainComponent::savePresetFile()
{
    saveSettings();
    const auto folder = getPresetFolder();

    presetChooser = std::make_unique<juce::FileChooser>(
        "Save ROYAL AUDIO preset", folder.getChildFile("My Preset.rapreset"), "*.rapreset");

    presetChooser->launchAsync(
        juce::FileBrowserComponent::saveMode
            | juce::FileBrowserComponent::canSelectFiles
            | juce::FileBrowserComponent::warnAboutOverwriting,
        [this](const juce::FileChooser& chooser)
        {
            const auto selected = chooser.getResult();
            if (selected == juce::File {})
            {
                showStatusNotice("PRESET SAVE CANCELLED", false, 50);
                presetChooser.reset();
                return;
            }

            auto target = selected;
            if (target.getFileExtension().isEmpty())
                target = target.withFileExtension(".rapreset");

            juce::XmlElement root("ROYAL_AUDIO_SETTINGS");
            root.setAttribute("version", 4);
            root.setAttribute("masterGain", masterGain.getValue());
            root.setAttribute("inputGain", inputGain.getValue());
            root.setAttribute("hpfHz", hpfSlider.getValue());
            root.setAttribute("lpfHz", lpfSlider.getValue());
            root.setAttribute("agcEnabled", engine.isAgcEnabled());
            root.setAttribute("agcTargetDb", agcTargetSlider.getValue());
            root.setAttribute("agcMaxBoostDb", agcBoostSlider.getValue());
            root.setAttribute("mbEnabled", engine.isMultibandEnabled());
            root.setAttribute("mbLowDb", mbLowSlider.getValue());
            root.setAttribute("mbMidDb", mbMidSlider.getValue());
            root.setAttribute("mbHighDb", mbHighSlider.getValue());
            root.setAttribute("bypass", bypassEnabled);
            root.setAttribute("preset", presetBox.getSelectedId());

            auto* eq = new juce::XmlElement("EQ");
            root.addChildElement(eq);
            for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
            {
                auto* band = new juce::XmlElement("BAND");
                band->setAttribute("index", i);
                band->setAttribute("gain", bands[static_cast<size_t>(i)].getValue());
                eq->addChildElement(band);
            }

            auto* fx = new juce::XmlElement("EFFECTS");
            root.addChildElement(fx);
            for (int i = 0; i < effectCount; ++i)
            {
                auto* effect = new juce::XmlElement("EFFECT");
                effect->setAttribute("index", i);
                effect->setAttribute("value", effectSliders[static_cast<size_t>(i)].getValue());
                fx->addChildElement(effect);
            }

            if (!target.replaceWithText(root.toString()))
            {
                showStatusNotice("PRESET SAVE FAILED: CANNOT WRITE FILE", true, 80);
            }
            else
            {
                refreshPresetDropdown();
                for (size_t i = 0; i < userPresetFiles.size(); ++i)
                {
                    if (userPresetFiles[i] == target)
                    {
                        presetBox.setSelectedId(userPresetIdBase + static_cast<int>(i), juce::dontSendNotification);
                        delPresetButton.setEnabled(true);
                        break;
                    }
                }
                showStatusNotice("PRESET SAVED: " + target.getFileName(), false, 80);
            }

            presetChooser.reset();
        });
}

void MainComponent::loadPresetFile()
{
    const auto folder = getPresetFolder();
    presetChooser = std::make_unique<juce::FileChooser>(
        "Load ROYAL AUDIO preset", folder, "*.rapreset");

    presetChooser->launchAsync(
        juce::FileBrowserComponent::openMode
            | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();
            if (file == juce::File {})
                showStatusNotice("PRESET LOAD CANCELLED", false, 50);
            else
                loadPresetFromFile(file, true);
            presetChooser.reset();
        });
}

void MainComponent::loadPresetFromFile(const juce::File& file, bool updateDropdown)
{
    auto xml = juce::parseXML(file.loadFileAsString());
    if (!xml || !xml->hasTagName("ROYAL_AUDIO_SETTINGS"))
    {
        showStatusNotice("PRESET LOAD FAILED: INVALID FILE", true, 80);
        return;
    }

    pushUndo();
    restoring = true;

    const double loadedMaster = juce::jlimit(-24.0, 12.0, xml->getDoubleAttribute("masterGain", masterGain.getValue()));
    const double loadedInput  = juce::jlimit(-12.0, 12.0, xml->getDoubleAttribute("inputGain", inputGain.getValue()));
    const double loadedHpf    = juce::jlimit(20.0, 200.0, xml->getDoubleAttribute("hpfHz", 20.0));
    const double loadedLpf    = juce::jlimit(4000.0, 20000.0, xml->getDoubleAttribute("lpfHz", 20000.0));

    masterGain.setValue(loadedMaster, juce::dontSendNotification);
    inputGain.setValue(loadedInput, juce::dontSendNotification);
    hpfSlider.setValue(loadedHpf, juce::dontSendNotification);
    lpfSlider.setValue(loadedLpf, juce::dontSendNotification);
    engine.setMasterGain(static_cast<float>(loadedMaster));
    engine.setInputGain(static_cast<float>(loadedInput));
    engine.setHighPassHz(static_cast<float>(loadedHpf));
    engine.setLowPassHz(static_cast<float>(loadedLpf));

    engine.setAgcEnabled(xml->getBoolAttribute("agcEnabled", engine.isAgcEnabled()));
    agcTargetSlider.setValue(juce::jlimit(-24.0, -6.0, xml->getDoubleAttribute("agcTargetDb", agcTargetSlider.getValue())), juce::dontSendNotification);
    agcBoostSlider.setValue(juce::jlimit(0.0, 12.0, xml->getDoubleAttribute("agcMaxBoostDb", agcBoostSlider.getValue())), juce::dontSendNotification);
    engine.setAgcTargetDb(static_cast<float>(agcTargetSlider.getValue()));
    engine.setAgcMaxBoostDb(static_cast<float>(agcBoostSlider.getValue()));
    engine.setMultibandEnabled(xml->getBoolAttribute("mbEnabled", engine.isMultibandEnabled()));
    mbLowSlider.setValue(juce::jlimit(-36.0, 0.0, xml->getDoubleAttribute("mbLowDb", mbLowSlider.getValue())), juce::dontSendNotification);
    mbMidSlider.setValue(juce::jlimit(-36.0, 0.0, xml->getDoubleAttribute("mbMidDb", mbMidSlider.getValue())), juce::dontSendNotification);
    mbHighSlider.setValue(juce::jlimit(-36.0, 0.0, xml->getDoubleAttribute("mbHighDb", mbHighSlider.getValue())), juce::dontSendNotification);
    engine.setMultibandThreshDb(0, static_cast<float>(mbLowSlider.getValue()));
    engine.setMultibandThreshDb(1, static_cast<float>(mbMidSlider.getValue()));
    engine.setMultibandThreshDb(2, static_cast<float>(mbHighSlider.getValue()));
    updateDynamicsButtonStyles();

    bypassEnabled = xml->getBoolAttribute("bypass", false);
    engine.setBypass(bypassEnabled);
    bypassButton.setButtonText(bypassEnabled ? "BYPASS: ON" : "BYPASS: OFF");

    if (auto* eq = xml->getChildByName("EQ"))
    {
        for (auto* band = eq->getFirstChildElement(); band != nullptr; band = band->getNextElement())
        {
            const int i = band->getIntAttribute("index", -1);
            if (i >= 0 && i < RoyalAudioEngine::bandCount)
            {
                const double v = juce::jlimit(-12.0, 12.0, band->getDoubleAttribute("gain", 0.0));
                bands[static_cast<size_t>(i)].setValue(v, juce::dontSendNotification);
                engine.setBandGain(i, static_cast<float>(v));
            }
        }
    }

    if (auto* fx = xml->getChildByName("EFFECTS"))
    {
        for (auto* effect = fx->getFirstChildElement(); effect != nullptr; effect = effect->getNextElement())
        {
            const int i = effect->getIntAttribute("index", -1);
            if (i >= 0 && i < effectCount)
            {
                const double v = juce::jlimit(ranges[i][0], ranges[i][1], effect->getDoubleAttribute("value", defaults[i]));
                effectSliders[static_cast<size_t>(i)].setValue(v, juce::dontSendNotification);
                engine.setParameter(static_cast<RoyalAudioEngine::Parameter>(i), static_cast<float>(v));
            }
        }
    }

    restoring = false;

    if (updateDropdown)
    {
        refreshPresetDropdown();
        for (size_t i = 0; i < userPresetFiles.size(); ++i)
        {
            if (userPresetFiles[i] == file)
            {
                presetBox.setSelectedId(userPresetIdBase + static_cast<int>(i), juce::dontSendNotification);
                delPresetButton.setEnabled(true);
                break;
            }
        }
    }

    updateEqCurve();
    saveSettings();
    showStatusNotice("PRESET LOADED: " + file.getFileName(), false, 80);
}

void MainComponent::showRemoteQrDialog()
{
    if (remoteServer == nullptr)
        return;

    if (!remoteServer->isRunning())
    {
        if (!remoteServer->startServer())
        {
            showStatusNotice("REMOTE SERVER FAILED: PORT 8080-8090 UNAVAILABLE", true, 100);
            return;
        }
        showStatusNotice("REMOTE READY: " + remoteServer->getUrl(), false, 100);
    }

    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned(new RemoteQrPopup(remoteServer->getUrl()));
    o.dialogTitle = "ROYAL AUDIO MOBILE REMOTE";
    o.dialogBackgroundColour = juce::Colour(0xff111827);
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

juce::String MainComponent::buildRemoteStateJson() const
{
    auto obj = std::make_unique<juce::DynamicObject>();
    obj->setProperty("mode", currentMode == RoyalAudioEngine::InputMode::SystemAudio ? "sys" : "mic");
    obj->setProperty("master", masterGain.getValue());
    obj->setProperty("input", inputGain.getValue());
    obj->setProperty("hpf", hpfSlider.getValue());
    obj->setProperty("lpf", lpfSlider.getValue());
    obj->setProperty("bypass", bypassEnabled);
    obj->setProperty("preset", presetBox.getSelectedId());
    obj->setProperty("status", status.getText());

    juce::Array<juce::var> fxArr;
    for (int i = 0; i < effectCount; ++i)
        fxArr.add(effectSliders[static_cast<size_t>(i)].getValue());
    obj->setProperty("fx", fxArr);

    juce::Array<juce::var> bandArr;
    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
        bandArr.add(bands[static_cast<size_t>(i)].getValue());
    obj->setProperty("bands", bandArr);

    return juce::JSON::toString(juce::var(obj.release()), true);
}

void MainComponent::handleRemoteCommand(const juce::String& key, const juce::String& value)
{
    if (key == "mode")
    {
        if (value == "mic")
            switchInputMode(RoyalAudioEngine::InputMode::MicLineInput);
        else
            switchInputMode(RoyalAudioEngine::InputMode::SystemAudio);
        return;
    }
    if (key == "master")
    {
        masterGain.setValue(juce::jlimit(-24.0, 12.0, value.getDoubleValue()), juce::sendNotificationSync);
        return;
    }
    if (key == "input")
    {
        inputGain.setValue(juce::jlimit(-12.0, 12.0, value.getDoubleValue()), juce::sendNotificationSync);
        return;
    }
    if (key == "hpf")
    {
        hpfSlider.setValue(juce::jlimit(20.0, 200.0, value.getDoubleValue()), juce::sendNotificationSync);
        return;
    }
    if (key == "lpf")
    {
        lpfSlider.setValue(juce::jlimit(4000.0, 20000.0, value.getDoubleValue()), juce::sendNotificationSync);
        return;
    }
    if (key == "bypass")
    {
        bypassEnabled = (value == "1" || value == "true");
        engine.setBypass(bypassEnabled);
        bypassButton.setButtonText(bypassEnabled ? "BYPASS: ON" : "BYPASS: OFF");
        saveSettings();
        return;
    }
    if (key == "flat")
    {
        buttonClicked(&flatButton);
        return;
    }
    if (key == "save")
    {
        saveSettings();
        showStatusNotice("SETTINGS SAVED FROM MOBILE REMOTE", false, 60);
        return;
    }
    if (key == "preset")
    {
        applyPreset(juce::jlimit(1, 9, value.getIntValue()));
        return;
    }
    if (key == "ab")
    {
        toggleAbSlot();
        return;
    }
    if (key == "agc")
    {
        engine.setAgcEnabled(value == "1" || value == "true");
        updateDynamicsButtonStyles();
        saveSettings();
        return;
    }
    if (key == "mb")
    {
        engine.setMultibandEnabled(value == "1" || value == "true");
        updateDynamicsButtonStyles();
        saveSettings();
        return;
    }
    if (key == "undo")
    {
        performUndo();
        return;
    }
    if (key.startsWith("fx"))
    {
        const int idx = key.substring(2).getIntValue();
        if (idx >= 0 && idx < effectCount)
            effectSliders[static_cast<size_t>(idx)].setValue(
                juce::jlimit(ranges[idx][0], ranges[idx][1], value.getDoubleValue()),
                juce::sendNotificationSync);
        return;
    }
    if (key.startsWith("band"))
    {
        const int idx = key.substring(4).getIntValue();
        if (idx >= 0 && idx < RoyalAudioEngine::bandCount)
            bands[static_cast<size_t>(idx)].setValue(
                juce::jlimit(-12.0, 12.0, value.getDoubleValue()),
                juce::sendNotificationSync);
        return;
    }
}

void MainComponent::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff0b1120));

    auto panel = [&](float x, float y, float w, float h)
    {
        g.setColour(juce::Colour(0xff172033));
        g.fillRoundedRectangle(x, y, w, h, 10.0f);
        g.setColour(juce::Colour(0xff334155));
        g.drawRoundedRectangle(x, y, w, h, 10.0f, 1.0f);
    };

    const float pw = static_cast<float>(getWidth() - 36);
    panel(18.0f, 88.0f, pw, 458.0f);
    panel(18.0f, 554.0f, pw, 186.0f);

    // Draw interactive combined EQ + HPF + LPF response curve behind EQ sliders
    {
        const float cx = 36.0f;
        const float cy = 170.0f;
        const float cw = static_cast<float>(getWidth() - 72);
        const float ch = 310.0f;
        const float midY = cy + ch * 0.5f;

        // Subtle gridlines (+6, 0, -6 dB)
        g.setColour(juce::Colour(0x2894a3b8));
        g.drawHorizontalLine(static_cast<int>(cy + ch * 0.25f), cx, cx + cw);
        g.drawHorizontalLine(static_cast<int>(cy + ch * 0.75f), cx, cx + cw);
        g.setColour(juce::Colour(0x55cbd5e1));
        g.drawHorizontalLine(static_cast<int>(midY), cx, cx + cw);

        juce::Path strokePath;
        juce::Path fillPath;
        const int nPts = static_cast<int>(eqCurveDb.size());
        for (int i = 0; i < nPts; ++i)
        {
            const float px = cx + (static_cast<float>(i) / static_cast<float>(nPts - 1)) * cw;
            const float normDb = juce::jlimit(-1.0f, 1.0f, eqCurveDb[static_cast<size_t>(i)] / 12.0f);
            const float py = midY - normDb * (ch * 0.45f);
            if (i == 0)
            {
                strokePath.startNewSubPath(px, py);
                fillPath.startNewSubPath(px, midY);
                fillPath.lineTo(px, py);
            }
            else
            {
                strokePath.lineTo(px, py);
                fillPath.lineTo(px, py);
            }
        }
        fillPath.lineTo(cx + cw, midY);
        fillPath.closeSubPath();

        g.setColour(juce::Colour(0x2638bdf8));
        g.fillPath(fillPath);
        g.setColour(juce::Colour(0xaa38bdf8));
        g.strokePath(strokePath, juce::PathStrokeType(2.0f));
    }

    // Spectrum panel (left) + Output Meter L/R panel (right)
    // Auto-Leveler (AGC) & 3-Band Multiband Compressor strip
    panel(18.0f, 748.0f, pw, 50.0f);

    const int meterW = 230;
    const int bottomY = 838;
    const int bottomH = juce::jmax(100, getHeight() - bottomY - 16);
    const int specW = getWidth() - 36 - meterW - 12;

    panel(18.0f, static_cast<float>(bottomY), static_cast<float>(specW), static_cast<float>(bottomH));
    panel(static_cast<float>(18 + specW + 12), static_cast<float>(bottomY),
          static_cast<float>(meterW), static_cast<float>(bottomH));

    // Draw Live Spectrum
    const float sx = 28.0f;
    const float sy = static_cast<float>(bottomY + 10);
    const float sw = static_cast<float>(specW - 20);
    const float sh = static_cast<float>(bottomH - 20);
    const float bw = sw / static_cast<float>(spectrumData.size());
    g.setColour(engine.isSpectrumPost() ? juce::Colour(0xff22d3ee) : juce::Colour(0xff38bdf8));
    for (size_t i = 0; i < spectrumData.size(); ++i)
    {
        const float bh = juce::jlimit(0.0f, sh, spectrumData[i] * sh);
        if (bh > 0.5f)
            g.fillRect(sx + static_cast<float>(i) * bw, sy + sh - bh, juce::jmax(1.0f, bw - 0.5f), bh);
    }

    // Draw Output Peak Meters (L / R) + Clip Indicators
    const int mx = 18 + specW + 12;
    meterPanelBounds = juce::Rectangle<int>(mx, bottomY, meterW, bottomH);

    auto drawChannelMeter = [&](int x, const char* label, float valLin, float holdLin, bool clipped)
    {
        const int barW = 46;
        const int clipH = 18;
        const int barTop = bottomY + 34;
        const int barH = juce::jmax(40, bottomH - 64);

        // Clip indicator pill
        g.setColour(clipped ? juce::Colour(0xffef4444) : juce::Colour(0xff1e293b));
        g.fillRoundedRectangle(static_cast<float>(x), static_cast<float>(bottomY + 10),
                               static_cast<float>(barW), static_cast<float>(clipH), 4.0f);
        g.setColour(clipped ? juce::Colours::white : juce::Colour(0xff64748b));
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.drawText("CLIP", x, bottomY + 10, barW, clipH, juce::Justification::centred);

        // Background track
        g.setColour(juce::Colour(0xff0f172a));
        g.fillRoundedRectangle(static_cast<float>(x), static_cast<float>(barTop),
                               static_cast<float>(barW), static_cast<float>(barH), 4.0f);

        const float db = juce::Decibels::gainToDecibels(valLin, -60.0f);
        const float norm = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
        const float fillH = norm * static_cast<float>(barH);

        juce::ColourGradient grad(juce::Colour(0xff22c55e), static_cast<float>(x), static_cast<float>(barTop + barH),
                                  juce::Colour(0xffef4444), static_cast<float>(x), static_cast<float>(barTop), false);
        grad.addColour(0.72, juce::Colour(0xffeab308));
        g.setGradientFill(grad);
        if (fillH > 1.0f)
            g.fillRoundedRectangle(static_cast<float>(x + 3),
                                   static_cast<float>(barTop + barH) - fillH,
                                   static_cast<float>(barW - 6),
                                   fillH, 2.0f);

        // Peak hold line
        const float hDb = juce::Decibels::gainToDecibels(holdLin, -60.0f);
        const float hNorm = juce::jlimit(0.0f, 1.0f, (hDb + 60.0f) / 60.0f);
        if (hNorm > 0.01f)
        {
            const float hy = static_cast<float>(barTop + barH) - hNorm * static_cast<float>(barH);
            g.setColour(juce::Colours::white);
            g.fillRect(static_cast<float>(x + 2), hy - 1.0f, static_cast<float>(barW - 4), 2.0f);
        }

        // dB readout + channel label
        g.setColour(juce::Colour(0xffcbd5e1));
        g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        const juce::String dbText = (db <= -59.5f) ? "-inf" : juce::String(db, 1);
        g.drawText(juce::String(label) + " " + dbText, x - 12, barTop + barH + 5, barW + 24, 18,
                   juce::Justification::centred);
    };

    drawChannelMeter(mx + 42, "L", meterL, meterHoldL, engine.isClippedL());
    drawChannelMeter(mx + meterW - 42 - 46, "R", meterR, meterHoldR, engine.isClippedR());
}

void MainComponent::resized()
{
    title.setBounds(20, 10, 390, 44);

    int rx = getWidth() - 18;
    const int bh = 32;
    const int by = 18;
    bypassButton.setBounds(rx - 86, by, 86, bh);    rx -= 91;
    flatButton.setBounds(rx - 52, by, 52, bh);      rx -= 57;
    undoButton.setBounds(rx - 54, by, 54, bh);      rx -= 59;
    copyAbButton.setBounds(rx - 44, by, 44, bh);    rx -= 49;
    abButton.setBounds(rx - 52, by, 52, bh);        rx -= 57;
    loadButton.setBounds(rx - 52, by, 52, bh);      rx -= 57;
    saveButton.setBounds(rx - 52, by, 52, bh);      rx -= 57;
    delPresetButton.setBounds(rx - 42, by, 42, bh); rx -= 47;
    presetBox.setBounds(rx - 152, by, 152, bh);     rx -= 157;
    trayButton.setBounds(rx - 50, by, 50, bh);      rx -= 55;
    remoteButton.setBounds(rx - 82, by, 82, bh);    rx -= 87;
    deviceButton.setBounds(rx - 104, by, 104, bh);

    status.setBounds(22, 60, getWidth() - 44, 22);

    // Top control strip: MODE + INPUT + MASTER + HPF + LPF
    int lx = 26;
    const int rowY = 96;
    modeLabel.setBounds(lx, rowY + 3, 44, 22);      lx += 46;
    systemAudioButton.setBounds(lx, rowY, 136, 28); lx += 142;
    micLineButton.setBounds(lx, rowY, 102, 28);     lx += 116;

    inputGainLabel.setBounds(lx, rowY + 2, 46, 24); lx += 46;
    inputGain.setBounds(lx, rowY + 1, 150, 26);     lx += 162;

    masterLabel.setBounds(lx, rowY + 2, 54, 24);    lx += 54;
    masterGain.setBounds(lx, rowY + 1, 180, 26);    lx += 192;

    hpfLabel.setBounds(lx, rowY + 2, 32, 24);       lx += 32;
    hpfSlider.setBounds(lx, rowY + 1, 155, 26);     lx += 167;

    lpfLabel.setBounds(lx, rowY + 2, 30, 24);       lx += 30;
    lpfSlider.setBounds(lx, rowY + 1, juce::jmax(130, getWidth() - 28 - lx), 26);

    eqTitle.setBounds(28, 132, 720, 22);

    const int left = 24;
    const int top = 160;
    const int total = getWidth() - 48;
    const int cell = total / RoyalAudioEngine::bandCount;
    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
    {
        const int x = left + i * cell;
        const int w = juce::jmax(25, cell - 1);
        bands[static_cast<size_t>(i)].setBounds(x, top, w, 344);
        bandLabels[static_cast<size_t>(i)].setBounds(x, top + 346, w, 20);
    }

    effectsTitle.setBounds(28, 560, getWidth() - 56, 22);
    const int cols = 5;
    const int cw = (getWidth() - 70) / cols;
    for (int i = 0; i < effectCount; ++i)
    {
        const int row = i / cols;
        const int col = i % cols;
        const int x = 28 + col * cw;
        const int y = 598 + row * 64;
        effectLabels[static_cast<size_t>(i)].setBounds(x, y, cw, 18);
        effectSliders[static_cast<size_t>(i)].setBounds(x, y + 20, cw - 14, 28);
    }

    // Auto-Leveler (AGC) & 3-Band Multiband strip (y=748..798)
    int dx = 28;
    const int dy = 760;
    agcButton.setBounds(dx, dy - 1, 82, 28);       dx += 90;
    agcTargetLabel.setBounds(dx, dy + 1, 56, 24);  dx += 56;
    agcTargetSlider.setBounds(dx, dy, 138, 26);    dx += 146;
    agcBoostLabel.setBounds(dx, dy + 1, 76, 24);   dx += 76;
    agcBoostSlider.setBounds(dx, dy, 132, 26);     dx += 150;

    mbButton.setBounds(dx, dy - 1, 94, 28);        dx += 102;
    mbLowLabel.setBounds(dx, dy + 1, 62, 24);      dx += 62;
    mbLowSlider.setBounds(dx, dy, 148, 26);        dx += 156;
    mbMidLabel.setBounds(dx, dy + 1, 30, 24);      dx += 30;
    mbMidSlider.setBounds(dx, dy, 148, 26);        dx += 156;
    mbHighLabel.setBounds(dx, dy + 1, 68, 24);     dx += 68;
    mbHighSlider.setBounds(dx, dy, juce::jmax(115, getWidth() - 28 - dx), 26);

    const int meterW = 230;
    const int specW = getWidth() - 36 - meterW - 12;
    spectrumTitle.setBounds(24, 810, 120, 24);
    preSpecButton.setBounds(146, 810, 52, 24);
    postSpecButton.setBounds(202, 810, 56, 24);
    meterTitle.setBounds(18 + specW + 14, 810, meterW, 24);
}

void MainComponent::mouseDown(const juce::MouseEvent& e)
{
    if (meterPanelBounds.contains(e.getPosition()))
    {
        engine.resetClipIndicators();
        showStatusNotice("CLIP INDICATORS RESET", false, 35);
    }
}

bool MainComponent::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::spaceKey || key.getTextCharacter() == 'b' || key.getTextCharacter() == 'B')
    {
        buttonClicked(&bypassButton);
        return true;
    }
    if (key == juce::KeyPress('z', juce::ModifierKeys::ctrlModifier, 0))
    {
        performUndo();
        return true;
    }
    if (key == juce::KeyPress('s', juce::ModifierKeys::ctrlModifier, 0))
    {
        savePresetFile();
        return true;
    }
    if (key == juce::KeyPress('o', juce::ModifierKeys::ctrlModifier, 0))
    {
        loadPresetFile();
        return true;
    }
    if (key.getTextCharacter() == 'a' || key.getTextCharacter() == 'A')
    {
        toggleAbSlot();
        return true;
    }
    if (key.getTextCharacter() == 'r' || key.getTextCharacter() == 'R')
    {
        showRemoteQrDialog();
        return true;
    }
    return false;
}

void MainComponent::timerCallback()
{
    engine.getSpectrum(spectrumData);

    // Update smooth output peak meters (L/R)
    float blkL = 0.0f;
    float blkR = 0.0f;
    engine.consumeOutputPeaks(blkL, blkR);

    constexpr float decay = 0.84f;
    meterL = juce::jmax(blkL, meterL * decay);
    meterR = juce::jmax(blkR, meterR * decay);

    if (meterL >= meterHoldL)
    {
        meterHoldL = meterL;
        holdTicksL = 24;
    }
    else if (--holdTicksL <= 0)
    {
        meterHoldL *= 0.92f;
    }

    if (meterR >= meterHoldR)
    {
        meterHoldR = meterR;
        holdTicksR = 24;
    }
    else if (--holdTicksR <= 0)
    {
        meterHoldR *= 0.92f;
    }

    if (statusNoticeTicks > 0)
    {
        if (--statusNoticeTicks == 0)
        {
            statusNotice.clear();
            statusIsError = false;
        }
    }
    else if (deviceManager.getCurrentAudioDevice() != nullptr && statusIsError)
    {
        statusIsError = false;
        statusNotice.clear();
    }
    updateStatusLabel();

    repaint(14, 834, getWidth() - 28, juce::jmax(90, getHeight() - 844));
}

void MainComponent::sliderValueChanged(juce::Slider* s)
{
    if (restoring)
        return;

    if (s == &masterGain)
    {
        engine.setMasterGain(static_cast<float>(s->getValue()));
        return;
    }
    if (s == &inputGain)
    {
        engine.setInputGain(static_cast<float>(s->getValue()));
        return;
    }
    if (s == &hpfSlider)
    {
        engine.setHighPassHz(static_cast<float>(s->getValue()));
        updateEqCurve();
        return;
    }
    if (s == &lpfSlider)
    {
        engine.setLowPassHz(static_cast<float>(s->getValue()));
        updateEqCurve();
        return;
    }
    if (s == &agcTargetSlider)
    {
        engine.setAgcTargetDb(static_cast<float>(s->getValue()));
        return;
    }
    if (s == &agcBoostSlider)
    {
        engine.setAgcMaxBoostDb(static_cast<float>(s->getValue()));
        return;
    }
    if (s == &mbLowSlider)
    {
        engine.setMultibandThreshDb(0, static_cast<float>(s->getValue()));
        return;
    }
    if (s == &mbMidSlider)
    {
        engine.setMultibandThreshDb(1, static_cast<float>(s->getValue()));
        return;
    }
    if (s == &mbHighSlider)
    {
        engine.setMultibandThreshDb(2, static_cast<float>(s->getValue()));
        return;
    }

    presetBox.setSelectedId(1, juce::dontSendNotification);
    delPresetButton.setEnabled(false);

    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
    {
        if (s == &bands[static_cast<size_t>(i)])
        {
            engine.setBandGain(i, static_cast<float>(s->getValue()));
            updateEqCurve();
            return;
        }
    }
    for (int i = 0; i < effectCount; ++i)
    {
        if (s == &effectSliders[static_cast<size_t>(i)])
        {
            engine.setParameter(static_cast<RoyalAudioEngine::Parameter>(i), static_cast<float>(s->getValue()));
            return;
        }
    }
}

void MainComponent::sliderDragEnded(juce::Slider*)
{
    if (!restoring)
        saveSettings();
}

void MainComponent::buttonClicked(juce::Button* b)
{
    if (b == &systemAudioButton)
        switchInputMode(RoyalAudioEngine::InputMode::SystemAudio);
    else if (b == &micLineButton)
        switchInputMode(RoyalAudioEngine::InputMode::MicLineInput);
    else if (b == &deviceButton)
        showAudioSettings();
    else if (b == &remoteButton)
        showRemoteQrDialog();
    else if (b == &trayButton)
        hideToTray();
    else if (b == &delPresetButton)
        deleteSelectedUserPreset();
    else if (b == &saveButton)
        savePresetFile();
    else if (b == &loadButton)
        loadPresetFile();
    else if (b == &abButton)
        toggleAbSlot();
    else if (b == &copyAbButton)
        copyAbSlot();
    else if (b == &undoButton)
        performUndo();
    else if (b == &preSpecButton)
    {
        engine.setSpectrumPost(false);
        updateSpectrumButtonStyles();
        saveSettings();
    }
    else if (b == &agcButton)
    {
        engine.setAgcEnabled(!engine.isAgcEnabled());
        updateDynamicsButtonStyles();
        saveSettings();
        showStatusNotice(engine.isAgcEnabled() ? "AUTO-LEVELER (AGC): ON" : "AUTO-LEVELER (AGC): OFF", false, 50);
    }
    else if (b == &mbButton)
    {
        engine.setMultibandEnabled(!engine.isMultibandEnabled());
        updateDynamicsButtonStyles();
        saveSettings();
        showStatusNotice(engine.isMultibandEnabled() ? "3-BAND MULTIBAND COMP: ON" : "3-BAND MULTIBAND COMP: OFF", false, 50);
    }
    else if (b == &postSpecButton)
    {
        engine.setSpectrumPost(true);
        updateSpectrumButtonStyles();
        saveSettings();
    }
    else if (b == &flatButton)
    {
        pushUndo();
        engine.resetAllBands();
        for (auto& s : bands)
            s.setValue(0.0, juce::dontSendNotification);
        hpfSlider.setValue(20.0, juce::dontSendNotification);
        lpfSlider.setValue(20000.0, juce::dontSendNotification);
        engine.setHighPassHz(20.0f);
        engine.setLowPassHz(20000.0f);
        presetBox.setSelectedId(1, juce::dontSendNotification);
        delPresetButton.setEnabled(false);
        updateEqCurve();
        saveSettings();
        showStatusNotice("EQ RESET TO FLAT (CTRL+Z TO UNDO)", false, 55);
    }
    else if (b == &bypassButton)
    {
        bypassEnabled = !bypassEnabled;
        engine.setBypass(bypassEnabled);
        bypassButton.setButtonText(bypassEnabled ? "BYPASS: ON" : "BYPASS: OFF");
        saveSettings();
    }
}
