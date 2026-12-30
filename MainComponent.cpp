#include "MainComponent.h"
#include <cmath>

namespace
{
const char* effectNames[] = {
    "NOISE GATE (dB)", "COMP THRESH (dB)", "COMP RATIO",
    "REVERB MIX", "DELAY MIX", "DELAY TIME (ms)",
    "STEREO WIDTH", "EXCITER", "LIMITER CEILING (dB)", "REVERB SIZE",
    "DLY FEEDBACK", "DLY FILTER (Hz)", "DLY DUCK", "REV PREDELAY (ms)", "REV DAMP"
};
const char* fxPowerNames[] = { "GATE", "COMP", "REV", "DLY", "WIDTH", "EXC", "LIM" };
const double ranges[][3] = {
    { -90.0, -20.0, 1.0 }, { -60.0, 0.0, 0.5 },   { 1.0, 20.0, 0.1 },
    { 0.0, 0.8, 0.01 },    { 0.0, 0.8, 0.01 },    { 50.0, 1000.0, 1.0 },
    { 0.0, 2.0, 0.01 },    { 0.0, 1.0, 0.01 },    { -12.0, -0.1, 0.1 },
    { 0.05, 0.95, 0.01 },  { 0.0, 0.85, 0.01 },   { 1000.0, 12000.0, 50.0 },
    { 0.0, 1.0, 0.01 },    { 0.0, 120.0, 1.0 },   { 0.05, 0.95, 0.01 }
};
const double defaults[] = {
    -90.0, -18.0, 1.0, 0.0, 0.0, 250.0, 1.0, 0.0, -1.0, 0.35,
    0.22, 6500.0, 0.0, 15.0, 0.55
};
constexpr double twoPi = 6.28318530717958647692;

const juce::Colour kChannelColours[RoyalAudioEngine::channelCount] = {
    juce::Colour(0xff0284c7), // YOUTUBE: blue
    juce::Colour(0xff059669), // MIC: emerald
    juce::Colour(0xffd97706)  // LINE IN: amber
};

double bell(double hz, double centre, double width, double amount)
{
    const double x = std::log2(hz / centre) / width;
    return amount * std::exp(-0.5 * x * x);
}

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
        setIconTooltip("ROYAL AUDIO PROCESSOR MIXER");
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
        if (qr.size <= 0) return;
        const int quiet = 4;
        const int totalModules = qr.size + quiet * 2;
        const float cell = static_cast<float>(boxSize) / static_cast<float>(totalModules);
        g.setColour(juce::Colours::black);
        for (int y = 0; y < qr.size; ++y)
            for (int x = 0; x < qr.size; ++x)
                if (qr.get(x, y))
                    g.fillRect(static_cast<float>(bx) + static_cast<float>(x + quiet) * cell,
                               static_cast<float>(by) + static_cast<float>(y + quiet) * cell,
                               cell + 0.35f, cell + 0.35f);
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
    setSize(1380, 1052);
    setWantsKeyboardFocus(true);

    juce::PropertiesFile::Options options;
    options.applicationName = "ROYAL_AUDIO_PROCESSOR";
    options.filenameSuffix = "settings";
    options.folderName = "ROYAL_AUDIO";
    options.osxLibrarySubFolder = "Application Support";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    appProperties.setStorageParameters(options);

    // Primary AudioDeviceManager drives OUTPUT clock only (0 inputs, 2 outputs)
    const auto error = deviceManager.initialiseWithDefaultDevices(0, 2);
    {
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        deviceManager.getAudioDeviceSetup(setup);
        if (setup.bufferSize < 480)
            setup.bufferSize = 480;
        deviceManager.setAudioDeviceSetup(setup, true);
    }
    deviceManager.addAudioCallback(&engine);

    // 3 independent input-only AudioDeviceManagers feeding lock-free ring buffers
    for (int ch = 0; ch < channelCount; ++ch)
        inputManagers[static_cast<size_t>(ch)].addAudioCallback(&engine.getInputRing(ch));

    title.setText("ROYAL AUDIO", juce::dontSendNotification);
    title.setFont(juce::Font(juce::FontOptions(22.0f, juce::Font::bold)));
    title.setColour(juce::Label::textColourId, juce::Colour(0xfff8fafc));
    addAndMakeVisible(title);

    addAndMakeVisible(status);

    for (int ch = 0; ch < channelCount; ++ch)
    {
        eqTabButtons[static_cast<size_t>(ch)].addListener(this);
        addAndMakeVisible(eqTabButtons[static_cast<size_t>(ch)]);
        mixMuteButtons[static_cast<size_t>(ch)].addListener(this);
        addAndMakeVisible(mixMuteButtons[static_cast<size_t>(ch)]);
    }

    for (auto* b : {
             &deviceButton, &remoteButton, &trayButton, &delPresetButton,
             &saveButton, &loadButton, &abButton, &copyAbButton, &undoButton,
             &flatButton, &bypassButton, &scanButton,
             &preSpecButton, &postSpecButton, &subButton, &bassCutButton, &agcButton, &mbButton, &pingPongButton })
    {
        b->addListener(this);
        addAndMakeVisible(b);
    }

    scanButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff0284c7));
    scanButton.setTooltip("Auto-scan Windows audio inputs (VB-CABLE / Mic / USB Line-In)");
    delPresetButton.setTooltip("Delete selected user .rapreset file");
    trayButton.setTooltip("Hide to System Tray (audio keeps running)");
    abButton.setTooltip("Toggle A/B compare for active EQ channel (shortcut: A)");
    copyAbButton.setTooltip("Copy current A/B slot to the other slot");
    undoButton.setTooltip("Undo last reset / preset / load (Ctrl+Z)");
    bypassButton.setTooltip("Toggle Bypass (Space or B)");

    presetBox.onChange = [this]
    {
        if (restoring) return;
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

    auto setupHSlider = [this](juce::Label& lbl, const char* text, juce::Slider& sl,
                               double lo, double hi, double step, double def,
                               const char* suffix, int boxW)
    {
        lbl.setText(text, juce::dontSendNotification);
        lbl.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        lbl.setColour(juce::Label::textColourId, juce::Colours::lightgrey);
        addAndMakeVisible(lbl);

        sl.setSliderStyle(juce::Slider::LinearHorizontal);
        sl.setTextBoxStyle(juce::Slider::TextBoxRight, false, boxW, 22);
        sl.setRange(lo, hi, step);
        sl.setValue(def, juce::dontSendNotification);
        sl.setDoubleClickReturnValue(true, def);
        sl.setTextValueSuffix(suffix);
        sl.setColour(juce::Slider::thumbColourId, juce::Colour(0xff38bdf8));
        sl.setColour(juce::Slider::textBoxTextColourId, juce::Colours::white);
        sl.addListener(this);
        addAndMakeVisible(sl);
    };

    subSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    subSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 22);
    subSlider.setRange(15.0, 60.0, 1.0);
    subSlider.setValue(30.0, juce::dontSendNotification);
    subSlider.setDoubleClickReturnValue(true, 30.0);
    subSlider.setTextValueSuffix(" Hz");
    subSlider.setColour(juce::Slider::thumbColourId, juce::Colour(0xfff59e0b));
    subSlider.setColour(juce::Slider::trackColourId, juce::Colour(0xff334155));
    subSlider.setColour(juce::Slider::textBoxTextColourId, juce::Colour(0xfffde68a));
    subSlider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(0xff0f172a));
    subSlider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colour(0xff475569));
    subSlider.addListener(this);
    addAndMakeVisible(subSlider);

    setupHSlider(hpfLabel, "HPF", hpfSlider, 20.0, 200.0, 1.0, 20.0, " Hz", 54);
    setupHSlider(lpfLabel, "LPF", lpfSlider, 4000.0, 20000.0, 50.0, 20000.0, " Hz", 62);
    setupHSlider(agcTargetLabel, "TARGET", agcTargetSlider, -28.0, -6.0, 0.5, -14.0, " dB", 54);
    setupHSlider(agcBoostLabel, "MAX BOOST", agcBoostSlider, 0.0, 18.0, 0.5, 12.0, " dB", 52);
    setupHSlider(mbLowLabel, "LOW <180", mbLowSlider, -36.0, 0.0, 0.5, -18.0, " dB", 54);
    setupHSlider(mbMidLabel, "MID", mbMidSlider, -36.0, 0.0, 0.5, -18.0, " dB", 54);
    setupHSlider(mbHighLabel, "HIGH >3.5k", mbHighSlider, -36.0, 0.0, 0.5, -18.0, " dB", 54);

    setupHSlider(bassCutFreqLabel, "FREQ", bassCutFreqSlider, 40.0, 180.0, 1.0, 95.0, " Hz", 58);
    setupHSlider(bassCutDbLabel, "CUT", bassCutDbSlider, -18.0, 0.0, 0.1, -3.0, " dB", 58);
    setupHSlider(bassCutQLabel, "SLOPE Q", bassCutQSlider, 0.40, 2.00, 0.05, 0.70, "", 52);
    bassCutFreqSlider.setColour(juce::Slider::thumbColourId, juce::Colour(0xff2dd4bf));
    bassCutDbSlider.setColour(juce::Slider::thumbColourId, juce::Colour(0xff2dd4bf));
    bassCutQSlider.setColour(juce::Slider::thumbColourId, juce::Colour(0xff2dd4bf));

    for (int i = 0; i < fxModCount; ++i)
    {
        auto& pb = fxPowerButtons[static_cast<size_t>(i)];
        pb.setButtonText(fxPowerNames[i]);
        pb.addListener(this);
        addAndMakeVisible(pb);
    }

    setupHSlider(imgLabels[0], "IMG L", imgSliders[0], 0.0, 2.0, 0.05, 1.0, "", 42);
    setupHSlider(imgLabels[1], "M", imgSliders[1], 0.0, 2.0, 0.05, 1.0, "", 42);
    setupHSlider(imgLabels[2], "H", imgSliders[2], 0.0, 2.0, 0.05, 1.0, "", 42);
    setupHSlider(mbRatioLabel, "MB RAT", mbRatioSlider, 1.0, 12.0, 0.1, 3.0, "", 42);
    setupHSlider(mbAtkLabel, "ATK", mbAtkSlider, 1.0, 100.0, 1.0, 15.0, "ms", 46);
    setupHSlider(mbRelLabel, "REL", mbRelSlider, 30.0, 600.0, 5.0, 160.0, "ms", 48);
    setupHSlider(xLoLabel, "XLO", xLoSlider, 80.0, 400.0, 5.0, 180.0, "", 44);
    setupHSlider(xHiLabel, "XHI", xHiSlider, 1500.0, 8000.0, 50.0, 3500.0, "", 48);
    for (int i = 0; i < 3; ++i)
        imgSliders[i].setColour(juce::Slider::thumbColourId, juce::Colour(0xffa78bfa));

    setupHSlider(outVolLabel, "OUT VOL", outputVolSlider, -36.0, 12.0, 0.1, 0.0, " dB", 58);
    setupHSlider(masterLabel, "MASTER", masterGain, -24.0, 12.0, 0.1, -3.0, " dB", 58);
    masterGain.setColour(juce::Slider::thumbColourId, juce::Colour(0xfff43f5e));
    outputVolSlider.setColour(juce::Slider::thumbColourId, juce::Colour(0xff22c55e));

    eqTitle.setColour(juce::Label::textColourId, juce::Colours::white);
    eqTitle.setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
    addAndMakeVisible(eqTitle);

    const auto& freqs = RoyalAudioEngine::getFrequencies();
    const juce::Font small(juce::FontOptions(10.0f));
    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
    {
        auto& s = bands[static_cast<size_t>(i)];
        s.setSliderStyle(juce::Slider::LinearVertical);
        s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 42, 16);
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

    effectsTitle.setText("CHANNEL EFFECTS  |  GATE | COMP | REVERB | DELAY | WIDTH | EXCITER | LIMITER (MASTER) | REVERB SIZE",
                         juce::dontSendNotification);
    effectsTitle.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
    effectsTitle.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(effectsTitle);

    const juce::Font effFont(juce::FontOptions(10.5f));
    for (int i = 0; i < effectCount; ++i)
    {
        auto& l = effectLabels[static_cast<size_t>(i)];
        l.setText(effectNames[i], juce::dontSendNotification);
        l.setColour(juce::Label::textColourId, juce::Colour(0xffcbd5e1));
        l.setFont(effFont);
        addAndMakeVisible(l);

        auto& s = effectSliders[static_cast<size_t>(i)];
        s.setSliderStyle(juce::Slider::LinearHorizontal);
        s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 52, 18);
        s.setRange(ranges[i][0], ranges[i][1], ranges[i][2]);
        s.setValue(defaults[i], juce::dontSendNotification);
        s.setDoubleClickReturnValue(true, defaults[i]);
        s.addListener(this);
        s.setColour(juce::Slider::thumbColourId, juce::Colour(0xff38bdf8));
        s.setColour(juce::Slider::textBoxTextColourId, juce::Colours::white);
        addAndMakeVisible(s);
    }

    spectrumTitle.setText("LIVE SPECTRUM", juce::dontSendNotification);
    spectrumTitle.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
    spectrumTitle.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(spectrumTitle);

    meterTitle.setText("OUT L / R  (CLICK RESET)", juce::dontSendNotification);
    meterTitle.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    meterTitle.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(meterTitle);

    mixerTitle.setText("MIXER INPUTS (ALL SIMULTANEOUS)", juce::dontSendNotification);
    mixerTitle.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    mixerTitle.setColour(juce::Label::textColourId, juce::Colour(0xffcbd5e1));
    addAndMakeVisible(mixerTitle);

    // Bottom Mixer channel strips
    for (int ch = 0; ch < channelCount; ++ch)
    {
        auto& lbl = mixChLabels[static_cast<size_t>(ch)];
        lbl.setText(RoyalAudioEngine::getChannelName(ch), juce::dontSendNotification);
        lbl.setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
        lbl.setColour(juce::Label::textColourId, kChannelColours[ch].brighter(0.35f));
        addAndMakeVisible(lbl);

        auto& box = mixDeviceBoxes[static_cast<size_t>(ch)];
        box.onChange = [this, ch]
        {
            if (restoring) return;
            const auto text = mixDeviceBoxes[static_cast<size_t>(ch)].getText();
            if (text == "<< OFF >>" || text.isEmpty())
                openInputDeviceForChannel(ch, "");
            else
                openInputDeviceForChannel(ch, text);
            saveSettings();
        };
        addAndMakeVisible(box);

        auto& vs = mixVolSliders[static_cast<size_t>(ch)];
        vs.setSliderStyle(juce::Slider::LinearHorizontal);
        vs.setTextBoxStyle(juce::Slider::TextBoxRight, false, 56, 22);
        vs.setRange(-36.0, 12.0, 0.1);
        vs.setValue(0.0, juce::dontSendNotification);
        vs.setDoubleClickReturnValue(true, 0.0);
        vs.setTextValueSuffix(" dB");
        vs.setColour(juce::Slider::thumbColourId, kChannelColours[ch]);
        vs.setColour(juce::Slider::textBoxTextColourId, juce::Colours::white);
        vs.addListener(this);
        addAndMakeVisible(vs);

        updateMuteButtonStyle(ch);
    }

    if (error.isNotEmpty())
        showStatusNotice("OUTPUT DEVICE ERROR: " + error, true, 160);

    restoreSettings();
    autoScanAndConnectDevices();

    selectEditChannel(0);
    slotA = captureSnapshot();
    slotB = slotA;
    slotAActive = true;
    updateAbButtons();
    updateSpectrumButtonStyles();
    updateDynamicsButtonStyles();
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

    for (int ch = 0; ch < channelCount; ++ch)
    {
        inputManagers[static_cast<size_t>(ch)].removeAudioCallback(&engine.getInputRing(ch));
        inputManagers[static_cast<size_t>(ch)].closeAudioDevice();
    }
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

bool MainComponent::isUsbLineDeviceName(const juce::String& name)
{
    const auto lower = name.toLowerCase();
    return lower.contains("usb")
           || lower.contains("essager")
           || lower.contains("line in")
           || lower.contains("line-in")
           || lower.contains("external")
           || lower.contains("aux");
}

void MainComponent::populateChannelDeviceBox(int ch, const juce::StringArray& inputDevices, const juce::String& selectName)
{
    auto& box = mixDeviceBoxes[static_cast<size_t>(ch)];
    const bool prev = restoring;
    restoring = true;
    box.clear(juce::dontSendNotification);
    box.addItem("<< OFF >>", 1);

    int selectId = 1;
    for (int i = 0; i < inputDevices.size(); ++i)
    {
        const int itemId = i + 2;
        box.addItem(inputDevices[i], itemId);
        if (selectName.isNotEmpty() && inputDevices[i] == selectName)
            selectId = itemId;
    }
    box.setSelectedId(selectId, juce::dontSendNotification);
    restoring = prev;
}

void MainComponent::openInputDeviceForChannel(int ch, const juce::String& deviceName)
{
    if (ch < 0 || ch >= channelCount)
        return;

    auto& mgr = inputManagers[static_cast<size_t>(ch)];
    engine.resetInputRing(ch);

    if (deviceName.isEmpty())
    {
        mgr.closeAudioDevice();
        assignedInputNames[static_cast<size_t>(ch)] = "";
        return;
    }

    // Use input-only device setup so primary output clock stays untouched
    juce::AudioDeviceManager::AudioDeviceSetup setup;
    mgr.getAudioDeviceSetup(setup);
    setup.inputDeviceName = deviceName;
    setup.outputDeviceName = "";
    setup.useDefaultInputChannels = true;
    setup.useDefaultOutputChannels = false;
    setup.sampleRate = 48000.0;
    setup.bufferSize = 480;

    juce::String err;
    if (mgr.getCurrentAudioDevice() == nullptr)
        err = mgr.initialise(2, 0, nullptr, false, "", &setup);
    else
        err = mgr.setAudioDeviceSetup(setup, true);

    if (err.isNotEmpty())
    {
        assignedInputNames[static_cast<size_t>(ch)] = "";
        showStatusNotice(juce::String(RoyalAudioEngine::getChannelName(ch)) + " ERROR: " + err, true, 120);
    }
    else
    {
        assignedInputNames[static_cast<size_t>(ch)] = deviceName;
    }
}

void MainComponent::autoScanAndConnectDevices()
{
    auto* devType = deviceManager.getCurrentDeviceTypeObject();
    juce::StringArray inputs;
    if (devType != nullptr)
    {
        devType->scanForDevices();
        inputs = devType->getDeviceNames(true);
    }

    // Keep previously saved device names if they are still present
    std::array<juce::String, channelCount> pick = assignedInputNames;
    for (int ch = 0; ch < channelCount; ++ch)
    {
        if (pick[static_cast<size_t>(ch)].isNotEmpty() && !inputs.contains(pick[static_cast<size_t>(ch)]))
            pick[static_cast<size_t>(ch)] = "";
    }

    // Auto-assign YOUTUBE (loopback / VB-CABLE / Stereo Mix)
    if (pick[RoyalAudioEngine::YouTube].isEmpty())
    {
        for (const auto& d : inputs)
        {
            if (isSystemAudioDeviceName(d))
            {
                pick[RoyalAudioEngine::YouTube] = d;
                break;
            }
        }
    }

    // Auto-assign LINE IN (USB sound card / ESSAGER / Line-In, not already used by YouTube)
    if (pick[RoyalAudioEngine::LineIn].isEmpty())
    {
        for (const auto& d : inputs)
        {
            if (!isSystemAudioDeviceName(d) && isUsbLineDeviceName(d)
                && d != pick[RoyalAudioEngine::Mic])
            {
                pick[RoyalAudioEngine::LineIn] = d;
                break;
            }
        }
    }

    // Auto-assign MIC (first remaining non-loopback mic)
    if (pick[RoyalAudioEngine::Mic].isEmpty())
    {
        for (const auto& d : inputs)
        {
            if (!isSystemAudioDeviceName(d) && d != pick[RoyalAudioEngine::LineIn])
            {
                pick[RoyalAudioEngine::Mic] = d;
                break;
            }
        }
    }

    for (int ch = 0; ch < channelCount; ++ch)
    {
        populateChannelDeviceBox(ch, inputs, pick[static_cast<size_t>(ch)]);
        openInputDeviceForChannel(ch, pick[static_cast<size_t>(ch)]);
    }

    showStatusNotice("AUTO-SCAN COMPLETE  |  " + juce::String(inputs.size()) + " INPUT DEVICES FOUND", false, 80);
}

void MainComponent::selectEditChannel(int ch)
{
    activeChannel = juce::jlimit(0, channelCount - 1, ch);
    engine.setActiveEditChannel(activeChannel);
    loadChannelToUi(activeChannel);
    updateChannelTabStyles();
    updateDynamicsButtonStyles();
    updateEqCurve();
}

void MainComponent::loadChannelToUi(int ch)
{
    restoring = true;

    hpfSlider.setValue(engine.getChannelHighPassHz(ch), juce::dontSendNotification);
    lpfSlider.setValue(engine.getChannelLowPassHz(ch), juce::dontSendNotification);
    bassCutFreqSlider.setValue(engine.getChannelBassCutFreqHz(ch), juce::dontSendNotification);
    bassCutDbSlider.setValue(engine.getChannelBassCutDb(ch), juce::dontSendNotification);
    bassCutQSlider.setValue(engine.getChannelBassCutQ(ch), juce::dontSendNotification);
    agcTargetSlider.setValue(engine.getChannelAgcTargetDb(ch), juce::dontSendNotification);
    agcBoostSlider.setValue(engine.getChannelAgcMaxBoostDb(ch), juce::dontSendNotification);

    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
        bands[static_cast<size_t>(i)].setValue(engine.getChannelBandGain(ch, i), juce::dontSendNotification);

    for (int i = 0; i < effectCount; ++i)
    {
        const auto p = static_cast<RoyalAudioEngine::Parameter>(i);
        effectSliders[static_cast<size_t>(i)].setValue(engine.getChannelParameter(ch, p), juce::dontSendNotification);
    }

    const juce::String chName = RoyalAudioEngine::getChannelName(ch);
    eqTitle.setText("31-BAND EQ  |  ACTIVE CHANNEL: " + chName + "  |  +/-12 dB  |  ISO Q 4.318",
                    juce::dontSendNotification);
    eqTitle.setColour(juce::Label::textColourId, kChannelColours[ch].brighter(0.45f));

    for (auto& s : bands)
        s.setColour(juce::Slider::thumbColourId, kChannelColours[ch].brighter(0.2f));

    restoring = false;
}

void MainComponent::updateChannelTabStyles()
{
    for (int ch = 0; ch < channelCount; ++ch)
    {
        const bool active = (ch == activeChannel);
        auto& btn = eqTabButtons[static_cast<size_t>(ch)];
        btn.setColour(juce::TextButton::buttonColourId, active ? kChannelColours[ch] : juce::Colour(0xff1e293b));
        btn.setColour(juce::TextButton::textColourOffId, active ? juce::Colours::white : juce::Colour(0xffcbd5e1));
    }
}

void MainComponent::updateMuteButtonStyle(int ch)
{
    const bool muted = engine.isChannelMuted(ch);
    auto& b = mixMuteButtons[static_cast<size_t>(ch)];
    b.setColour(juce::TextButton::buttonColourId, muted ? juce::Colour(0xffdc2626) : juce::Colour(0xff1e293b));
    b.setColour(juce::TextButton::textColourOffId, muted ? juce::Colours::white : juce::Colour(0xff94a3b8));
}

void MainComponent::updateSpectrumButtonStyles()
{
    const bool isPost = engine.isSpectrumPost();
    preSpecButton.setColour(juce::TextButton::buttonColourId, !isPost ? juce::Colour(0xff0284c7) : juce::Colour(0xff1e293b));
    postSpecButton.setColour(juce::TextButton::buttonColourId, isPost ? juce::Colour(0xff0284c7) : juce::Colour(0xff1e293b));
}

void MainComponent::updateDynamicsButtonStyles()
{
    static constexpr const char* kShortNames[channelCount] = { "YT", "MIC", "LINE" };
    const bool agcOn = engine.isChannelAgcEnabled(activeChannel);
    const bool isMic = (activeChannel == 1);
    const bool bcOn = !isMic && engine.isChannelBassCutEnabled(activeChannel);
    bassCutButton.setEnabled(!isMic);
    bassCutFreqSlider.setEnabled(!isMic);
    bassCutDbSlider.setEnabled(!isMic);
    bassCutQSlider.setEnabled(!isMic);
    if (isMic)
    {
        bassCutButton.setButtonText("MIC: BASS CUT N/A");
        bassCutButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff0f172a));
    }
    else
    {
        bassCutButton.setButtonText(juce::String(kShortNames[activeChannel]) + (bcOn ? " BASS CUT: ON" : " BASS CUT: OFF"));
        bassCutButton.setColour(juce::TextButton::buttonColourId, bcOn ? juce::Colour(0xff0d9488) : juce::Colour(0xff1e293b));
    }

    const bool subOn = engine.isSubsonicEnabled();
    for (int i = 0; i < fxModCount; ++i)
    {
        const bool on = engine.isChannelFxEnabled(activeChannel, i);
        auto& pb = fxPowerButtons[static_cast<size_t>(i)];
        pb.setColour(juce::TextButton::buttonColourId, on ? juce::Colour(0xff059669) : juce::Colour(0xff334155));
        pb.setColour(juce::TextButton::textColourOffId, on ? juce::Colours::white : juce::Colour(0xff94a3b8));
    }
    const bool ppOn = engine.getChannelParameter(activeChannel, RoyalAudioEngine::DelayPingPong) >= 0.5f;
    pingPongButton.setColour(juce::TextButton::buttonColourId, ppOn ? juce::Colour(0xff7c3aed) : juce::Colour(0xff1e293b));
    pingPongButton.setColour(juce::TextButton::textColourOffId, ppOn ? juce::Colours::white : juce::Colour(0xffcbd5e1));

    const bool mbOn = engine.isMultibandEnabled();
    subButton.setButtonText(subOn ? "SUB: ON" : "SUB: OFF");
    subButton.setColour(juce::TextButton::buttonColourId, subOn ? juce::Colour(0xffd97706) : juce::Colour(0xff1e293b));
    agcButton.setButtonText(juce::String(kShortNames[activeChannel]) + (agcOn ? " AGC: ON" : " AGC: OFF"));
    mbButton.setButtonText(mbOn ? "3-BAND: ON" : "3-BAND: OFF");
    agcButton.setColour(juce::TextButton::buttonColourId, agcOn ? juce::Colour(0xff059669) : juce::Colour(0xff1e293b));
    mbButton.setColour(juce::TextButton::buttonColourId, mbOn ? juce::Colour(0xff0284c7) : juce::Colour(0xff1e293b));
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
        status.setText("OUTPUT DEVICE: NOT OPEN  |  Click OUT DEV to configure", juce::dontSendNotification);
        return;
    }

    const auto setup = deviceManager.getAudioDeviceSetup();
    const juce::String outStr = setup.outputDeviceName.isNotEmpty() ? setup.outputDeviceName : "<< none >>";
    const int sr = static_cast<int>(dev->getCurrentSampleRate());
    const int buf = dev->getCurrentBufferSizeSamples();
    const float grDb = engine.getLimiterGainReductionDb();

    auto chTag = [&](int ch, const char* lbl) -> juce::String
    {
        const bool on = assignedInputNames[static_cast<size_t>(ch)].isNotEmpty() && !engine.isChannelMuted(ch);
        return juce::String(lbl) + ":" + (on ? "ON" : "OFF");
    };

    juce::String text = "MIXER READY  |  "
                        + chTag(0, "YT") + "  " + chTag(1, "MIC") + "  " + chTag(2, "LINE")
                        + "  |  OUT: " + outStr
                        + "  |  " + juce::String(sr) + " Hz / " + juce::String(buf) + " smp"
                        + " (" + juce::String(sr > 0 ? (1000.0 * buf / sr) : 0.0, 1) + " ms)";

    static constexpr const char* kShortAgc[channelCount] = { "YT", "MIC", "LINE" };
    for (int ch = 0; ch < channelCount; ++ch)
    {
        if (engine.isChannelAgcEnabled(ch))
        {
            const float agcDb = engine.getChannelAgcCurrentGainDb(ch);
            text += "  |  AGC[" + juce::String(kShortAgc[ch]) + "]: "
                    + juce::String(agcDb >= 0.0f ? "+" : "") + juce::String(agcDb, 1) + " dB";
        }
    }
    if (engine.isSubsonicEnabled())
        text += "  |  SUB: " + juce::String(juce::roundToInt(engine.getSubsonicHz())) + "Hz";
    for (int ch = 0; ch < channelCount; ++ch)
    {
        if (ch != 1 && engine.isChannelBassCutEnabled(ch))
        {
            text += "  |  BC[" + juce::String(kShortAgc[ch]) + "]: "
                    + juce::String(engine.getChannelBassCutDb(ch), 1) + "dB@"
                    + juce::String(juce::roundToInt(engine.getChannelBassCutFreqHz(ch))) + "Hz";
        }
    }
    if (grDb < -0.2f)
        text += "  |  LIM: " + juce::String(grDb, 1) + " dB";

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
    const bool subOn = engine.isSubsonicEnabled();
    const float subVal = static_cast<float>(subSlider.getValue());
    const auto subCoeff = juce::dsp::IIR::ArrayCoefficients<float>::makeHighPass(sr, subVal, 0.7071f);
    const bool bcOn = (activeChannel != 1 && engine.isChannelBassCutEnabled(activeChannel)
                       && static_cast<float>(bassCutDbSlider.getValue()) < -0.05f);
    const auto bcCoeff = juce::dsp::IIR::ArrayCoefficients<float>::makeLowShelf(
        sr,
        static_cast<float>(bassCutFreqSlider.getValue()),
        static_cast<float>(bassCutQSlider.getValue()),
        juce::Decibels::decibelsToGain(static_cast<float>(bassCutDbSlider.getValue())));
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
        if (subOn) { const double sm = biquadMagSq(subCoeff, omega); magSq *= sm * sm; }
        if (hpfOn) magSq *= biquadMagSq(hpfCoeff, omega);
        if (lpfOn) magSq *= biquadMagSq(lpfCoeff, omega);
        if (bcOn) magSq *= biquadMagSq(bcCoeff, omega);
        for (int b = 0; b < RoyalAudioEngine::bandCount; ++b)
            magSq *= biquadMagSq(coeffs[static_cast<size_t>(b)], omega);

        eqCurveDb[static_cast<size_t>(i)] = juce::jlimit(-14.0f, 14.0f,
                                                         static_cast<float>(10.0 * std::log10(std::max(1.0e-6, magSq))));
    }

    repaint(18, 100, getWidth() - 36, 315);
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
    s.activeChannel = activeChannel;
    s.hpfHz = hpfSlider.getValue();
    s.lpfHz = lpfSlider.getValue();
    s.limiterDb = engine.getLimiterCeilingDb();
    s.agcEnabled = engine.isChannelAgcEnabled(activeChannel);
    s.agcTargetDb = agcTargetSlider.getValue();
    s.agcMaxBoostDb = agcBoostSlider.getValue();
    s.bassCutEnabled = engine.isChannelBassCutEnabled(activeChannel);
    s.bassCutFreqHz = bassCutFreqSlider.getValue();
    s.bassCutDb = bassCutDbSlider.getValue();
    s.bassCutQ = bassCutQSlider.getValue();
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
    if (pushUndoFirst) pushUndo();
    const int ch = activeChannel;
    engine.setChannelHighPassHz(ch, static_cast<float>(s.hpfHz));
    engine.setChannelLowPassHz(ch, static_cast<float>(s.lpfHz));
    engine.setLimiterCeilingDb(static_cast<float>(s.limiterDb));
    engine.setChannelAgcEnabled(ch, s.agcEnabled);
    engine.setChannelAgcTargetDb(ch, static_cast<float>(s.agcTargetDb));
    engine.setChannelAgcMaxBoostDb(ch, static_cast<float>(s.agcMaxBoostDb));
    engine.setChannelBassCutEnabled(ch, s.bassCutEnabled);
    engine.setChannelBassCutFreqHz(ch, static_cast<float>(s.bassCutFreqHz));
    engine.setChannelBassCutDb(ch, static_cast<float>(s.bassCutDb));
    engine.setChannelBassCutQ(ch, static_cast<float>(s.bassCutQ));
    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
        engine.setChannelBandGain(ch, i, static_cast<float>(s.bands[static_cast<size_t>(i)]));
    for (int i = 0; i < effectCount; ++i)
        engine.setChannelParameter(ch, static_cast<RoyalAudioEngine::Parameter>(i),
                                   static_cast<float>(s.effects[static_cast<size_t>(i)]));
    loadChannelToUi(ch);
    updateDynamicsButtonStyles();
    updateEqCurve();
    saveSettings();
}

void MainComponent::performUndo()
{
    if (!hasUndo) { showStatusNotice("NOTHING TO UNDO", false, 40); return; }
    const Snapshot prev = undoSnapshot;
    hasUndo = false;
    applySnapshot(prev, false);
    updateAbButtons();
    showStatusNotice("UNDO RESTORED", false, 50);
}

void MainComponent::toggleAbSlot()
{
    if (slotAActive) { slotA = captureSnapshot(); slotAActive = false; applySnapshot(slotB, false); }
    else             { slotB = captureSnapshot(); slotAActive = true;  applySnapshot(slotA, false); }
    updateAbButtons();
}

void MainComponent::copyAbSlot()
{
    if (slotAActive) { slotB = captureSnapshot(); showStatusNotice("COPIED A -> B", false, 40); }
    else             { slotA = captureSnapshot(); showStatusNotice("COPIED B -> A", false, 40); }
}

void MainComponent::refreshPresetDropdown(int selectId)
{
    const bool prev = restoring;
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
    juce::Array<juce::File> files;
    getPresetFolder().findChildFiles(files, juce::File::findFiles, false, "*.rapreset");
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

    presetBox.setSelectedId(presetBox.indexOfItemId(currentId) >= 0 ? currentId : 1, juce::dontSendNotification);
    delPresetButton.setEnabled(presetBox.getSelectedId() >= userPresetIdBase);
    restoring = prev;
}

void MainComponent::deleteSelectedUserPreset()
{
    const int id = presetBox.getSelectedId();
    if (id < userPresetIdBase) return;
    const size_t idx = static_cast<size_t>(id - userPresetIdBase);
    if (idx >= userPresetFiles.size()) return;
    const auto file = userPresetFiles[idx];
    if (file.deleteFile()) { refreshPresetDropdown(1); showStatusNotice("DELETED: " + file.getFileName(), false, 60); }
}

void MainComponent::showAudioSettings()
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned(new juce::AudioDeviceSelectorComponent(deviceManager, 0, 0, 0, 2, false, false, true, false));
    o.dialogTitle = "ROYAL AUDIO OUTPUT DEVICE SETTINGS";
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
        engine.setChannelBandGain(activeChannel, i, static_cast<float>(juce::jlimit(-8.0, 8.0, g)));
    }
    loadChannelToUi(activeChannel);
    presetBox.setSelectedId(id, juce::dontSendNotification);
    delPresetButton.setEnabled(false);
    updateEqCurve();
    saveSettings();
}

void MainComponent::saveSettings()
{
    auto* props = appProperties.getUserSettings();
    if (props == nullptr) return;

    juce::XmlElement root("ROYAL_AUDIO_MIXER");
    root.setAttribute("version", 1);
    root.setAttribute("masterGain", masterGain.getValue());
    root.setAttribute("outputVol", outputVolSlider.getValue());
    root.setAttribute("limiterDb", engine.getLimiterCeilingDb());
    root.setAttribute("bypass", bypassEnabled);
    root.setAttribute("postSpectrum", engine.isSpectrumPost());
    root.setAttribute("agcEnabled", engine.isAgcEnabled());
    root.setAttribute("agcTargetDb", agcTargetSlider.getValue());
    root.setAttribute("agcMaxBoostDb", agcBoostSlider.getValue());
    root.setAttribute("subsonicEnabled", engine.isSubsonicEnabled());
    root.setAttribute("subsonicHz", subSlider.getValue());
    root.setAttribute("mbEnabled", engine.isMultibandEnabled());
    root.setAttribute("mbLowDb", mbLowSlider.getValue());
    root.setAttribute("mbMidDb", mbMidSlider.getValue());
    root.setAttribute("mbHighDb", mbHighSlider.getValue());
    root.setAttribute("imgLow", imgSliders[0].getValue());
    root.setAttribute("imgMid", imgSliders[1].getValue());
    root.setAttribute("imgHigh", imgSliders[2].getValue());
    root.setAttribute("mbRatio", mbRatioSlider.getValue());
    root.setAttribute("mbAtk", mbAtkSlider.getValue());
    root.setAttribute("mbRel", mbRelSlider.getValue());
    root.setAttribute("xoverLow", xLoSlider.getValue());
    root.setAttribute("xoverHigh", xHiSlider.getValue());

    juce::AudioDeviceManager::AudioDeviceSetup outSetup;
    deviceManager.getAudioDeviceSetup(outSetup);
    auto* outDev = new juce::XmlElement("OUTPUT_DEVICE");
    outDev->setAttribute("name", outSetup.outputDeviceName);
    outDev->setAttribute("sampleRate", outSetup.sampleRate);
    outDev->setAttribute("bufferSize", outSetup.bufferSize);
    root.addChildElement(outDev);

    for (int ch = 0; ch < channelCount; ++ch)
    {
        auto* cXml = new juce::XmlElement("CHANNEL");
        cXml->setAttribute("index", ch);
        cXml->setAttribute("device", assignedInputNames[static_cast<size_t>(ch)]);
        cXml->setAttribute("volumeDb", engine.getChannelVolumeDb(ch));
        cXml->setAttribute("muted", engine.isChannelMuted(ch));
        cXml->setAttribute("hpfHz", engine.getChannelHighPassHz(ch));
        cXml->setAttribute("lpfHz", engine.getChannelLowPassHz(ch));
        cXml->setAttribute("agcEnabled", engine.isChannelAgcEnabled(ch));
        cXml->setAttribute("agcTargetDb", engine.getChannelAgcTargetDb(ch));
        cXml->setAttribute("agcMaxBoostDb", engine.getChannelAgcMaxBoostDb(ch));
        cXml->setAttribute("bassCutEnabled", engine.isChannelBassCutEnabled(ch));
        cXml->setAttribute("bassCutFreqHz", engine.getChannelBassCutFreqHz(ch));
        cXml->setAttribute("bassCutDb", engine.getChannelBassCutDb(ch));
        cXml->setAttribute("bassCutQ", engine.getChannelBassCutQ(ch));
        cXml->setAttribute("delayPingPong", engine.getChannelParameter(ch, RoyalAudioEngine::DelayPingPong) >= 0.5f);
        for (int m = 0; m < fxModCount; ++m)
            cXml->setAttribute("fxOn" + juce::String(m), engine.isChannelFxEnabled(ch, m));

        auto* eq = new juce::XmlElement("EQ");
        for (int b = 0; b < RoyalAudioEngine::bandCount; ++b)
        {
            auto* band = new juce::XmlElement("BAND");
            band->setAttribute("index", b);
            band->setAttribute("gain", engine.getChannelBandGain(ch, b));
            eq->addChildElement(band);
        }
        cXml->addChildElement(eq);

        auto* fx = new juce::XmlElement("EFFECTS");
        for (int i = 0; i < effectCount; ++i)
        {
            auto* e = new juce::XmlElement("EFFECT");
            e->setAttribute("index", i);
            e->setAttribute("value", engine.getChannelParameter(ch, static_cast<RoyalAudioEngine::Parameter>(i)));
            fx->addChildElement(e);
        }
        cXml->addChildElement(fx);
        root.addChildElement(cXml);
    }

    props->setValue("mixerSettingsXml", root.toString());
    props->saveIfNeeded();
}

void MainComponent::restoreSettings()
{
    auto* props = appProperties.getUserSettings();
    if (props == nullptr) return;

    auto xml = juce::parseXML(props->getValue("mixerSettingsXml"));
    if (!xml || !xml->hasTagName("ROYAL_AUDIO_MIXER")) return;

    restoring = true;
    masterGain.setValue(juce::jlimit(-24.0, 12.0, xml->getDoubleAttribute("masterGain", -3.0)), juce::dontSendNotification);
    outputVolSlider.setValue(juce::jlimit(-36.0, 12.0, xml->getDoubleAttribute("outputVol", 0.0)), juce::dontSendNotification);
    engine.setMasterGain(static_cast<float>(masterGain.getValue()));
    engine.setOutputVolumeDb(static_cast<float>(outputVolSlider.getValue()));
    engine.setLimiterCeilingDb(static_cast<float>(juce::jlimit(-12.0, -0.1, xml->getDoubleAttribute("limiterDb", -1.0))));

    bypassEnabled = xml->getBoolAttribute("bypass", false);
    engine.setBypass(bypassEnabled);
    bypassButton.setButtonText(bypassEnabled ? "BYPASS: ON" : "BYPASS: OFF");
    engine.setSpectrumPost(xml->getBoolAttribute("postSpectrum", true));

    engine.setAgcEnabled(xml->getBoolAttribute("agcEnabled", false));
    agcTargetSlider.setValue(juce::jlimit(-28.0, -6.0, xml->getDoubleAttribute("agcTargetDb", -14.0)), juce::dontSendNotification);
    agcBoostSlider.setValue(juce::jlimit(0.0, 18.0, xml->getDoubleAttribute("agcMaxBoostDb", 12.0)), juce::dontSendNotification);
    engine.setAgcTargetDb(static_cast<float>(agcTargetSlider.getValue()));
    engine.setAgcMaxBoostDb(static_cast<float>(agcBoostSlider.getValue()));

    engine.setSubsonicEnabled(xml->getBoolAttribute("subsonicEnabled", false));
    subSlider.setValue(juce::jlimit(15.0, 60.0, xml->getDoubleAttribute("subsonicHz", 30.0)), juce::dontSendNotification);
    engine.setSubsonicHz(static_cast<float>(subSlider.getValue()));
    engine.setMultibandEnabled(xml->getBoolAttribute("mbEnabled", false));
    mbLowSlider.setValue(juce::jlimit(-36.0, 0.0, xml->getDoubleAttribute("mbLowDb", -18.0)), juce::dontSendNotification);
    mbMidSlider.setValue(juce::jlimit(-36.0, 0.0, xml->getDoubleAttribute("mbMidDb", -18.0)), juce::dontSendNotification);
    mbHighSlider.setValue(juce::jlimit(-36.0, 0.0, xml->getDoubleAttribute("mbHighDb", -18.0)), juce::dontSendNotification);
    engine.setMultibandThreshDb(0, static_cast<float>(mbLowSlider.getValue()));
    engine.setMultibandThreshDb(1, static_cast<float>(mbMidSlider.getValue()));
    engine.setMultibandThreshDb(2, static_cast<float>(mbHighSlider.getValue()));
    imgSliders[0].setValue(juce::jlimit(0.0, 2.0, xml->getDoubleAttribute("imgLow", 1.0)), juce::dontSendNotification);
    imgSliders[1].setValue(juce::jlimit(0.0, 2.0, xml->getDoubleAttribute("imgMid", 1.0)), juce::dontSendNotification);
    imgSliders[2].setValue(juce::jlimit(0.0, 2.0, xml->getDoubleAttribute("imgHigh", 1.0)), juce::dontSendNotification);
    mbRatioSlider.setValue(juce::jlimit(1.0, 12.0, xml->getDoubleAttribute("mbRatio", 3.0)), juce::dontSendNotification);
    mbAtkSlider.setValue(juce::jlimit(1.0, 100.0, xml->getDoubleAttribute("mbAtk", 15.0)), juce::dontSendNotification);
    mbRelSlider.setValue(juce::jlimit(30.0, 600.0, xml->getDoubleAttribute("mbRel", 160.0)), juce::dontSendNotification);
    xLoSlider.setValue(juce::jlimit(80.0, 400.0, xml->getDoubleAttribute("xoverLow", 180.0)), juce::dontSendNotification);
    xHiSlider.setValue(juce::jlimit(1500.0, 8000.0, xml->getDoubleAttribute("xoverHigh", 3500.0)), juce::dontSendNotification);
    for (int i = 0; i < 3; ++i) engine.setImagerWidth(i, static_cast<float>(imgSliders[i].getValue()));
    engine.setMultibandRatio(static_cast<float>(mbRatioSlider.getValue()));
    engine.setMultibandAttackMs(static_cast<float>(mbAtkSlider.getValue()));
    engine.setMultibandReleaseMs(static_cast<float>(mbRelSlider.getValue()));
    engine.setCrossoverHz(0, static_cast<float>(xLoSlider.getValue()));
    engine.setCrossoverHz(1, static_cast<float>(xHiSlider.getValue()));

    if (auto* outDev = xml->getChildByName("OUTPUT_DEVICE"))
    {
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        deviceManager.getAudioDeviceSetup(setup);
        setup.outputDeviceName = outDev->getStringAttribute("name", setup.outputDeviceName);
        setup.sampleRate = outDev->getDoubleAttribute("sampleRate", setup.sampleRate);
        setup.bufferSize = juce::jmax(128, outDev->getIntAttribute("bufferSize", 480));
        deviceManager.setAudioDeviceSetup(setup, true);
    }

    for (auto* cXml = xml->getChildByName("CHANNEL"); cXml != nullptr; cXml = cXml->getNextElementWithTagName("CHANNEL"))
    {
        const int ch = cXml->getIntAttribute("index", -1);
        if (ch < 0 || ch >= channelCount) continue;

        assignedInputNames[static_cast<size_t>(ch)] = cXml->getStringAttribute("device", "");
        const float vol = static_cast<float>(juce::jlimit(-36.0, 12.0, cXml->getDoubleAttribute("volumeDb", 0.0)));
        engine.setChannelVolumeDb(ch, vol);
        mixVolSliders[static_cast<size_t>(ch)].setValue(vol, juce::dontSendNotification);

        engine.setChannelMuted(ch, cXml->getBoolAttribute("muted", false));
        updateMuteButtonStyle(ch);

        engine.setChannelHighPassHz(ch, static_cast<float>(cXml->getDoubleAttribute("hpfHz", ch == 1 ? 80.0 : 20.0)));
        engine.setChannelLowPassHz(ch, static_cast<float>(cXml->getDoubleAttribute("lpfHz", 20000.0)));
        engine.setChannelAgcEnabled(ch, cXml->getBoolAttribute("agcEnabled", xml->getBoolAttribute("agcEnabled", false)));
        engine.setChannelAgcTargetDb(ch, static_cast<float>(juce::jlimit(-28.0, -6.0, cXml->getDoubleAttribute("agcTargetDb", xml->getDoubleAttribute("agcTargetDb", -14.0)))));
        engine.setChannelAgcMaxBoostDb(ch, static_cast<float>(juce::jlimit(0.0, 18.0, cXml->getDoubleAttribute("agcMaxBoostDb", xml->getDoubleAttribute("agcMaxBoostDb", 12.0)))));
        engine.setChannelBassCutEnabled(ch, cXml->getBoolAttribute("bassCutEnabled", false));
        engine.setChannelBassCutFreqHz(ch, static_cast<float>(juce::jlimit(40.0, 180.0, cXml->getDoubleAttribute("bassCutFreqHz", 95.0))));
        engine.setChannelBassCutDb(ch, static_cast<float>(juce::jlimit(-18.0, 0.0, cXml->getDoubleAttribute("bassCutDb", -3.0))));
        engine.setChannelBassCutQ(ch, static_cast<float>(juce::jlimit(0.40, 2.00, cXml->getDoubleAttribute("bassCutQ", 0.70))));
        engine.setChannelParameter(ch, RoyalAudioEngine::DelayPingPong, cXml->getBoolAttribute("delayPingPong", false) ? 1.0f : 0.0f);
        for (int m = 0; m < fxModCount; ++m)
            engine.setChannelFxEnabled(ch, m, cXml->getBoolAttribute("fxOn" + juce::String(m), true));

        if (auto* eq = cXml->getChildByName("EQ"))
            for (auto* b = eq->getFirstChildElement(); b != nullptr; b = b->getNextElement())
                engine.setChannelBandGain(ch, b->getIntAttribute("index", -1),
                                          static_cast<float>(b->getDoubleAttribute("gain", 0.0)));

        if (auto* fx = cXml->getChildByName("EFFECTS"))
            for (auto* e = fx->getFirstChildElement(); e != nullptr; e = e->getNextElement())
            {
                const int idx = e->getIntAttribute("index", -1);
                if (idx >= 0 && idx < effectCount)
                    engine.setChannelParameter(ch, static_cast<RoyalAudioEngine::Parameter>(idx),
                                               static_cast<float>(e->getDoubleAttribute("value", defaults[idx])));
            }
    }
    restoring = false;
}

void MainComponent::savePresetFile()
{
    saveSettings();
    presetChooser = std::make_unique<juce::FileChooser>(
        "Save channel preset", getPresetFolder().getChildFile("My Preset.rapreset"), "*.rapreset");
    presetChooser->launchAsync(
        juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
        [this](const juce::FileChooser& chooser)
        {
            const auto selected = chooser.getResult();
            if (selected == juce::File {}) { showStatusNotice("SAVE CANCELLED", false, 40); presetChooser.reset(); return; }
            auto target = selected.getFileExtension().isEmpty() ? selected.withFileExtension(".rapreset") : selected;

            juce::XmlElement root("ROYAL_AUDIO_SETTINGS");
            root.setAttribute("version", 5);
            root.setAttribute("hpfHz", hpfSlider.getValue());
            root.setAttribute("lpfHz", lpfSlider.getValue());
            root.setAttribute("limiterDb", engine.getLimiterCeilingDb());

            auto* eq = new juce::XmlElement("EQ");
            for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
            {
                auto* band = new juce::XmlElement("BAND");
                band->setAttribute("index", i);
                band->setAttribute("gain", bands[static_cast<size_t>(i)].getValue());
                eq->addChildElement(band);
            }
            root.addChildElement(eq);

            auto* fx = new juce::XmlElement("EFFECTS");
            for (int i = 0; i < effectCount; ++i)
            {
                auto* e = new juce::XmlElement("EFFECT");
                e->setAttribute("index", i);
                e->setAttribute("value", effectSliders[static_cast<size_t>(i)].getValue());
                fx->addChildElement(e);
            }
            root.addChildElement(fx);

            if (target.replaceWithText(root.toString()))
            {
                refreshPresetDropdown();
                showStatusNotice("PRESET SAVED (" + juce::String(RoyalAudioEngine::getChannelName(activeChannel)) + "): " + target.getFileName(), false, 70);
            }
            else
                showStatusNotice("PRESET SAVE FAILED", true, 70);
            presetChooser.reset();
        });
}

void MainComponent::loadPresetFile()
{
    presetChooser = std::make_unique<juce::FileChooser>("Load channel preset", getPresetFolder(), "*.rapreset");
    presetChooser->launchAsync(
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();
            if (file != juce::File {}) loadPresetFromFile(file, true);
            presetChooser.reset();
        });
}

void MainComponent::loadPresetFromFile(const juce::File& file, bool updateDropdown)
{
    auto xml = juce::parseXML(file.loadFileAsString());
    if (!xml || !xml->hasTagName("ROYAL_AUDIO_SETTINGS"))
    {
        showStatusNotice("INVALID PRESET FILE", true, 70);
        return;
    }

    pushUndo();
    const int ch = activeChannel;
    engine.setChannelHighPassHz(ch, static_cast<float>(juce::jlimit(20.0, 200.0, xml->getDoubleAttribute("hpfHz", 20.0))));
    engine.setChannelLowPassHz(ch, static_cast<float>(juce::jlimit(4000.0, 20000.0, xml->getDoubleAttribute("lpfHz", 20000.0))));
    if (xml->hasAttribute("limiterDb"))
        engine.setLimiterCeilingDb(static_cast<float>(juce::jlimit(-12.0, -0.1, xml->getDoubleAttribute("limiterDb", -1.0))));

    if (auto* eq = xml->getChildByName("EQ"))
        for (auto* b = eq->getFirstChildElement(); b != nullptr; b = b->getNextElement())
            engine.setChannelBandGain(ch, b->getIntAttribute("index", -1), static_cast<float>(b->getDoubleAttribute("gain", 0.0)));

    if (auto* fx = xml->getChildByName("EFFECTS"))
        for (auto* e = fx->getFirstChildElement(); e != nullptr; e = e->getNextElement())
        {
            const int idx = e->getIntAttribute("index", -1);
            if (idx >= 0 && idx < effectCount)
                engine.setChannelParameter(ch, static_cast<RoyalAudioEngine::Parameter>(idx),
                                           static_cast<float>(e->getDoubleAttribute("value", defaults[idx])));
        }

    loadChannelToUi(ch);
    updateEqCurve();
    if (updateDropdown) refreshPresetDropdown();
    saveSettings();
    showStatusNotice("LOADED TO " + juce::String(RoyalAudioEngine::getChannelName(ch)) + ": " + file.getFileName(), false, 70);
}

void MainComponent::showRemoteQrDialog()
{
    if (remoteServer == nullptr) return;
    if (!remoteServer->isRunning() && !remoteServer->startServer())
    {
        showStatusNotice("REMOTE SERVER FAILED: PORT 8080-8090 UNAVAILABLE", true, 100);
        return;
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
    obj->setProperty("activeCh", activeChannel);
    obj->setProperty("mode", activeChannel == 1 ? "mic" : "sys");
    obj->setProperty("master", masterGain.getValue());
    obj->setProperty("outVol", outputVolSlider.getValue());
    obj->setProperty("input", engine.getChannelVolumeDb(activeChannel));
    obj->setProperty("subOn", engine.isSubsonicEnabled());
    obj->setProperty("subHz", subSlider.getValue());
    obj->setProperty("bcOn", engine.isChannelBassCutEnabled(activeChannel));
    obj->setProperty("bcFreq", bassCutFreqSlider.getValue());
    obj->setProperty("bcDb", bassCutDbSlider.getValue());
    obj->setProperty("bcQ", bassCutQSlider.getValue());
    obj->setProperty("lufs", engine.getShortTermLufs());
    obj->setProperty("grDb", engine.getLimiterGainReductionDb());
    obj->setProperty("pingPong", engine.getChannelParameter(activeChannel, RoyalAudioEngine::DelayPingPong) >= 0.5f);
    juce::Array<juce::var> fxOnArr;
    for (int i = 0; i < fxModCount; ++i)
        fxOnArr.add(engine.isChannelFxEnabled(activeChannel, i));
    obj->setProperty("fxOn", fxOnArr);
    obj->setProperty("hpf", hpfSlider.getValue());
    obj->setProperty("lpf", lpfSlider.getValue());
    obj->setProperty("agcOn", engine.isChannelAgcEnabled(activeChannel));
    obj->setProperty("agcTarget", agcTargetSlider.getValue());
    obj->setProperty("agcBoost", agcBoostSlider.getValue());
    obj->setProperty("agcGainDb", engine.getChannelAgcCurrentGainDb(activeChannel));
    obj->setProperty("mbOn", engine.isMultibandEnabled());
    obj->setProperty("bypass", bypassEnabled);
    obj->setProperty("preset", presetBox.getSelectedId());
    obj->setProperty("status", status.getText());

    juce::Array<juce::var> chVolArr, chMuteArr;
    for (int ch = 0; ch < channelCount; ++ch)
    {
        chVolArr.add(engine.getChannelVolumeDb(ch));
        chMuteArr.add(engine.isChannelMuted(ch));
    }
    obj->setProperty("chVol", chVolArr);
    obj->setProperty("chMute", chMuteArr);

    juce::Array<juce::var> mbArr;
    mbArr.add(mbLowSlider.getValue());
    mbArr.add(mbMidSlider.getValue());
    mbArr.add(mbHighSlider.getValue());
    obj->setProperty("mb", mbArr);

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
    if (key == "ch") { selectEditChannel(juce::jlimit(0, channelCount - 1, value.getIntValue())); return; }
    if (key == "mode") { selectEditChannel(value == "mic" ? 1 : 0); return; }
    if (key == "master") { masterGain.setValue(juce::jlimit(-24.0, 12.0, value.getDoubleValue()), juce::sendNotificationSync); return; }
    if (key == "outvol") { outputVolSlider.setValue(juce::jlimit(-36.0, 12.0, value.getDoubleValue()), juce::sendNotificationSync); return; }
    if (key == "input") { mixVolSliders[static_cast<size_t>(activeChannel)].setValue(juce::jlimit(-36.0, 12.0, value.getDoubleValue()), juce::sendNotificationSync); return; }
    if (key.startsWith("chvol"))
    {
        const int ch = key.substring(5).getIntValue();
        if (ch >= 0 && ch < channelCount)
            mixVolSliders[static_cast<size_t>(ch)].setValue(juce::jlimit(-36.0, 12.0, value.getDoubleValue()), juce::sendNotificationSync);
        return;
    }
    if (key.startsWith("mute"))
    {
        const int ch = key.substring(4).getIntValue();
        if (ch >= 0 && ch < channelCount)
        {
            engine.setChannelMuted(ch, value == "1" || value == "true");
            updateMuteButtonStyle(ch);
            saveSettings();
        }
        return;
    }
    if (key == "subon")
    {
        engine.setSubsonicEnabled(value == "1" || value == "true");
        updateDynamicsButtonStyles();
        updateEqCurve();
        saveSettings();
        return;
    }
    if (key == "subhz") { subSlider.setValue(juce::jlimit(15.0, 60.0, value.getDoubleValue()), juce::sendNotificationSync); return; }
    if (key == "bcon")
    {
        engine.setChannelBassCutEnabled(activeChannel, value == "1" || value == "true");
        updateDynamicsButtonStyles();
        updateEqCurve();
        saveSettings();
        return;
    }
    if (key == "bcfreq") { bassCutFreqSlider.setValue(juce::jlimit(40.0, 180.0, value.getDoubleValue()), juce::sendNotificationSync); return; }
    if (key == "bcdb") { bassCutDbSlider.setValue(juce::jlimit(-18.0, 0.0, value.getDoubleValue()), juce::sendNotificationSync); return; }
    if (key == "bcq") { bassCutQSlider.setValue(juce::jlimit(0.40, 2.00, value.getDoubleValue()), juce::sendNotificationSync); return; }
    if (key == "pp")
    {
        engine.setChannelParameter(activeChannel, RoyalAudioEngine::DelayPingPong, (value == "1" || value == "true") ? 1.0f : 0.0f);
        updateDynamicsButtonStyles();
        saveSettings();
        return;
    }
    if (key.startsWith("fxon"))
    {
        const int idx = key.substring(4).getIntValue();
        if (idx >= 0 && idx < fxModCount)
        {
            engine.setChannelFxEnabled(activeChannel, idx, value == "1" || value == "true");
            updateDynamicsButtonStyles();
            saveSettings();
        }
        return;
    }
    if (key == "hpf") { hpfSlider.setValue(juce::jlimit(20.0, 200.0, value.getDoubleValue()), juce::sendNotificationSync); return; }
    if (key == "lpf") { lpfSlider.setValue(juce::jlimit(4000.0, 20000.0, value.getDoubleValue()), juce::sendNotificationSync); return; }
    if (key == "agc")
    {
        engine.setChannelAgcEnabled(activeChannel, value == "1" || value == "true");
        updateDynamicsButtonStyles();
        saveSettings();
        return;
    }
    if (key == "agctarget") { agcTargetSlider.setValue(juce::jlimit(-28.0, -6.0, value.getDoubleValue()), juce::sendNotificationSync); return; }
    if (key == "agcboost") { agcBoostSlider.setValue(juce::jlimit(0.0, 18.0, value.getDoubleValue()), juce::sendNotificationSync); return; }
    if (key == "mb")
    {
        engine.setMultibandEnabled(value == "1" || value == "true");
        updateDynamicsButtonStyles();
        saveSettings();
        return;
    }
    if (key == "mb0") { mbLowSlider.setValue(juce::jlimit(-36.0, 0.0, value.getDoubleValue()), juce::sendNotificationSync); return; }
    if (key == "mb1") { mbMidSlider.setValue(juce::jlimit(-36.0, 0.0, value.getDoubleValue()), juce::sendNotificationSync); return; }
    if (key == "mb2") { mbHighSlider.setValue(juce::jlimit(-36.0, 0.0, value.getDoubleValue()), juce::sendNotificationSync); return; }
    if (key == "bypass")
    {
        bypassEnabled = (value == "1" || value == "true");
        engine.setBypass(bypassEnabled);
        bypassButton.setButtonText(bypassEnabled ? "BYPASS: ON" : "BYPASS: OFF");
        saveSettings();
        return;
    }
    if (key == "flat") { buttonClicked(&flatButton); return; }
    if (key == "save") { saveSettings(); showStatusNotice("SAVED FROM REMOTE", false, 50); return; }
    if (key == "preset") { applyPreset(juce::jlimit(1, 9, value.getIntValue())); return; }
    if (key.startsWith("fx"))
    {
        const int idx = key.substring(2).getIntValue();
        if (idx >= 0 && idx < effectCount)
            effectSliders[static_cast<size_t>(idx)].setValue(juce::jlimit(ranges[idx][0], ranges[idx][1], value.getDoubleValue()), juce::sendNotificationSync);
        return;
    }
    if (key.startsWith("band"))
    {
        const int idx = key.substring(4).getIntValue();
        if (idx >= 0 && idx < RoyalAudioEngine::bandCount)
            bands[static_cast<size_t>(idx)].setValue(juce::jlimit(-12.0, 12.0, value.getDoubleValue()), juce::sendNotificationSync);
    }
}

void MainComponent::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff0b1120));

    auto panel = [&](float x, float y, float w, float h)
    {
        g.setColour(juce::Colour(0xff172033));
        g.fillRoundedRectangle(x, y, w, h, 9.0f);
        g.setColour(juce::Colour(0xff334155));
        g.drawRoundedRectangle(x, y, w, h, 9.0f, 1.0f);
    };

    const float pw = static_cast<float>(getWidth() - 32);
    panel(16.0f, 68.0f, pw, 344.0f);  // EQ Panel
    panel(16.0f, 418.0f, pw, 170.0f); // Effects 5x3 Panel + Power Buttons
    panel(16.0f, 594.0f, pw, 42.0f);  // AGC + 3-Band Strip
    panel(16.0f, 642.0f, pw, 40.0f);  // Precision Bass Cut (YT / LINE IN only)
    panel(16.0f, 688.0f, pw, 40.0f);  // Multi-Band Imager & 3-Band Pro Strip

    // Interactive EQ Curve behind sliders
    {
        const float cx = 32.0f;
        const float cy = 114.0f;
        const float cw = static_cast<float>(getWidth() - 64);
        const float ch = 248.0f;
        const float midY = cy + ch * 0.5f;

        g.setColour(juce::Colour(0x2894a3b8));
        g.drawHorizontalLine(static_cast<int>(cy + ch * 0.25f), cx, cx + cw);
        g.drawHorizontalLine(static_cast<int>(cy + ch * 0.75f), cx, cx + cw);
        g.setColour(juce::Colour(0x55cbd5e1));
        g.drawHorizontalLine(static_cast<int>(midY), cx, cx + cw);

        juce::Path strokePath, fillPath;
        const int nPts = static_cast<int>(eqCurveDb.size());
        for (int i = 0; i < nPts; ++i)
        {
            const float px = cx + (static_cast<float>(i) / static_cast<float>(nPts - 1)) * cw;
            const float normDb = juce::jlimit(-1.0f, 1.0f, eqCurveDb[static_cast<size_t>(i)] / 12.0f);
            const float py = midY - normDb * (ch * 0.45f);
            if (i == 0) { strokePath.startNewSubPath(px, py); fillPath.startNewSubPath(px, midY); fillPath.lineTo(px, py); }
            else        { strokePath.lineTo(px, py); fillPath.lineTo(px, py); }
        }
        fillPath.lineTo(cx + cw, midY);
        fillPath.closeSubPath();

        g.setColour(kChannelColours[activeChannel].withAlpha(0.16f));
        g.fillPath(fillPath);
        g.setColour(kChannelColours[activeChannel].brighter(0.35f).withAlpha(0.75f));
        g.strokePath(strokePath, juce::PathStrokeType(2.0f));
    }

    // Spectrum (left) + Output L/R Meter (right)
    const int meterW = 260;
    const int specY = 756;
    const int specH = 132;
    const int specW = getWidth() - 32 - meterW - 10;
    panel(16.0f, static_cast<float>(specY), static_cast<float>(specW), static_cast<float>(specH));
    panel(static_cast<float>(16 + specW + 10), static_cast<float>(specY), static_cast<float>(meterW), static_cast<float>(specH));

    // Draw Live Spectrum
    const float sx = 24.0f, sy = static_cast<float>(specY + 8), sw = static_cast<float>(specW - 16), sh = static_cast<float>(specH - 16);
    const float bw = sw / static_cast<float>(spectrumData.size());
    g.setColour(engine.isSpectrumPost() ? juce::Colour(0xff22d3ee) : juce::Colour(0xff38bdf8));
    for (size_t i = 0; i < spectrumData.size(); ++i)
    {
        const float bh = juce::jlimit(0.0f, sh, spectrumData[i] * sh);
        if (bh > 0.5f)
            g.fillRect(sx + static_cast<float>(i) * bw, sy + sh - bh, juce::jmax(1.0f, bw - 0.5f), bh);
    }

    // Output L/R Peak Meters
    const int mx = 16 + specW + 10;
    meterPanelBounds = juce::Rectangle<int>(mx, specY, meterW, specH);
    auto drawOutMeter = [&](int x, const char* lbl, float valLin, float holdLin, bool clipped)
    {
        const int barW = 46, clipH = 16, barTop = specY + 28, barH = specH - 52;
        g.setColour(clipped ? juce::Colour(0xffef4444) : juce::Colour(0xff1e293b));
        g.fillRoundedRectangle(static_cast<float>(x), static_cast<float>(specY + 8), static_cast<float>(barW), static_cast<float>(clipH), 3.0f);
        g.setColour(clipped ? juce::Colours::white : juce::Colour(0xff64748b));
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.drawText("CLIP", x, specY + 8, barW, clipH, juce::Justification::centred);

        g.setColour(juce::Colour(0xff0f172a));
        g.fillRoundedRectangle(static_cast<float>(x), static_cast<float>(barTop), static_cast<float>(barW), static_cast<float>(barH), 4.0f);

        const float db = juce::Decibels::gainToDecibels(valLin, -60.0f);
        const float fillH = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f) * static_cast<float>(barH);
        juce::ColourGradient grad(juce::Colour(0xff22c55e), static_cast<float>(x), static_cast<float>(barTop + barH),
                                  juce::Colour(0xffef4444), static_cast<float>(x), static_cast<float>(barTop), false);
        grad.addColour(0.72, juce::Colour(0xffeab308));
        g.setGradientFill(grad);
        if (fillH > 1.0f)
            g.fillRoundedRectangle(static_cast<float>(x + 3), static_cast<float>(barTop + barH) - fillH, static_cast<float>(barW - 6), fillH, 2.0f);

        const float hDb = juce::Decibels::gainToDecibels(holdLin, -60.0f);
        const float hNorm = juce::jlimit(0.0f, 1.0f, (hDb + 60.0f) / 60.0f);
        if (hNorm > 0.01f)
        {
            g.setColour(juce::Colours::white);
            g.fillRect(static_cast<float>(x + 2), static_cast<float>(barTop + barH) - hNorm * static_cast<float>(barH) - 1.0f, static_cast<float>(barW - 4), 2.0f);
        }

        g.setColour(juce::Colour(0xffcbd5e1));
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.drawText(juce::String(lbl) + " " + (db <= -59.5f ? "-inf" : juce::String(db, 1)), x - 12, barTop + barH + 3, barW + 24, 16, juce::Justification::centred);
    };
    drawOutMeter(mx + 14, "L", meterL, meterHoldL, engine.isClippedL());
    drawOutMeter(mx + 70, "R", meterR, meterHoldR, engine.isClippedR());

    // Orange Gain Reduction (GR) Bar + Live Short-Term LUFS Readout
    {
        const int gx = mx + 132, barW = 34, barTop = specY + 28, barH = specH - 52;
        const float grDb = juce::jlimit(-24.0f, 0.0f, engine.getLimiterGainReductionDb());
        g.setColour(juce::Colour(0xff1e293b));
        g.fillRoundedRectangle(static_cast<float>(gx), static_cast<float>(specY + 8), static_cast<float>(barW), 16.0f, 3.0f);
        g.setColour(juce::Colour(0xfff59e0b));
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.drawText("GR", gx, specY + 8, barW, 16, juce::Justification::centred);
        g.setColour(juce::Colour(0xff0f172a));
        g.fillRoundedRectangle(static_cast<float>(gx), static_cast<float>(barTop), static_cast<float>(barW), static_cast<float>(barH), 4.0f);
        const float grNorm = juce::jlimit(0.0f, 1.0f, std::abs(grDb) / 18.0f);
        if (grNorm > 0.01f)
        {
            g.setColour(juce::Colour(0xfff97316));
            g.fillRoundedRectangle(static_cast<float>(gx + 3), static_cast<float>(barTop),
                                   static_cast<float>(barW - 6), grNorm * static_cast<float>(barH), 2.0f);
        }
        g.setColour(juce::Colour(0xfffde68a));
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.drawText(juce::String(grDb, 1), gx - 6, barTop + barH + 3, barW + 12, 16, juce::Justification::centred);

        const float lufs = engine.getShortTermLufs();
        const int lx = mx + 174, lw = meterW - 186;
        g.setColour(juce::Colour(0xff0f172a));
        g.fillRoundedRectangle(static_cast<float>(lx), static_cast<float>(specY + 28), static_cast<float>(lw), 66.0f, 6.0f);
        g.setColour(juce::Colour(0xff334155));
        g.drawRoundedRectangle(static_cast<float>(lx), static_cast<float>(specY + 28), static_cast<float>(lw), 66.0f, 6.0f, 1.0f);
        g.setColour(juce::Colour(0xff94a3b8));
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.drawText("LUFS", lx, specY + 34, lw, 14, juce::Justification::centred);
        g.setColour(lufs > -10.0f ? juce::Colour(0xfff87171) : juce::Colour(0xff38bdf8));
        g.setFont(juce::Font(juce::FontOptions(17.0f, juce::Font::bold)));
        g.drawText(lufs <= -59.0f ? "-inf" : juce::String(lufs, 1), lx, specY + 52, lw, 30, juce::Justification::centred);
    }

    // Bottom Mixer Panel (BELOW Spectrum!)
    panel(16.0f, 896.0f, pw, 144.0f);

    // Draw live channel signal bars inside each input channel strip
    for (int ch = 0; ch < channelCount; ++ch)
    {
        const auto b = mixVolSliders[static_cast<size_t>(ch)].getBounds();
        const int barX = b.getX();
        const int barY = b.getBottom() + 6;
        const int barW = b.getWidth() - 6;
        g.setColour(juce::Colour(0xff0f172a));
        g.fillRoundedRectangle(static_cast<float>(barX), static_cast<float>(barY), static_cast<float>(barW), 8.0f, 3.0f);
        const float db = juce::Decibels::gainToDecibels(mixChMeters[static_cast<size_t>(ch)], -60.0f);
        const float fill = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f) * static_cast<float>(barW);
        if (fill > 1.0f && !engine.isChannelMuted(ch))
        {
            g.setColour(kChannelColours[ch].brighter(0.3f));
            g.fillRoundedRectangle(static_cast<float>(barX), static_cast<float>(barY), fill, 8.0f, 3.0f);
        }
    }
}

void MainComponent::resized()
{
    // Header bar: Title + EQ Page Switchers in empty top space + right utility toolbar
    title.setBounds(18, 8, 162, 34);

    // Top empty-gap EQ page switchers (YOUTUBE / MIC / LINE)
    int tx = 186;
    const int by = 10;
    const int bh = 30;
    eqTabButtons[0].setBounds(tx, by, 102, bh); tx += 106;
    eqTabButtons[1].setBounds(tx, by, 76, bh);  tx += 80;
    eqTabButtons[2].setBounds(tx, by, 78, bh);

    int rx = getWidth() - 16;
    bypassButton.setBounds(rx - 86, by, 86, bh);    rx -= 90;
    flatButton.setBounds(rx - 48, by, 48, bh);      rx -= 52;
    undoButton.setBounds(rx - 50, by, 50, bh);      rx -= 54;
    copyAbButton.setBounds(rx - 40, by, 40, bh);    rx -= 44;
    abButton.setBounds(rx - 50, by, 50, bh);        rx -= 54;
    loadButton.setBounds(rx - 48, by, 48, bh);      rx -= 52;
    saveButton.setBounds(rx - 48, by, 48, bh);      rx -= 52;
    delPresetButton.setBounds(rx - 38, by, 38, bh); rx -= 42;
    presetBox.setBounds(rx - 142, by, 142, bh);     rx -= 146;
    trayButton.setBounds(rx - 46, by, 46, bh);      rx -= 50;
    remoteButton.setBounds(rx - 78, by, 78, bh);    rx -= 82;
    deviceButton.setBounds(rx - 72, by, 72, bh);

    status.setBounds(20, 44, getWidth() - 40, 20);

    // EQ panel top row: active channel label + SUBSONIC (24dB/oct LR4) + HPF + LPF
    eqTitle.setBounds(26, 75, 500, 24);
    subButton.setBounds(getWidth() - 728, 76, 76, 22);
    subSlider.setBounds(getWidth() - 646, 76, 168, 22);
    hpfLabel.setBounds(getWidth() - 468, 76, 28, 22);
    hpfSlider.setBounds(getWidth() - 438, 76, 162, 22);
    lpfLabel.setBounds(getWidth() - 266, 76, 28, 22);
    lpfSlider.setBounds(getWidth() - 236, 76, 210, 22);

    const int left = 22, top = 104, total = getWidth() - 44;
    const int cell = total / RoyalAudioEngine::bandCount;
    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
    {
        const int x = left + i * cell;
        const int w = juce::jmax(25, cell - 1);
        bands[static_cast<size_t>(i)].setBounds(x, top, w, 282);
        bandLabels[static_cast<size_t>(i)].setBounds(x, top + 284, w, 16);
    }

    // Effects 5x3 grid + Individual Module Power Buttons + Ping-Pong
    effectsTitle.setBounds(26, 424, 340, 20);
    int px = getWidth() - 26 - (fxModCount * 54) - 86;
    for (int i = 0; i < fxModCount; ++i)
    {
        fxPowerButtons[static_cast<size_t>(i)].setBounds(px, 422, 50, 22);
        px += 54;
    }
    pingPongButton.setBounds(px + 2, 422, 84, 22);

    const int cols = 5, cw = (getWidth() - 62) / cols;
    for (int i = 0; i < effectCount; ++i)
    {
        const int row = i / cols, col = i % cols;
        const int x = 26 + col * cw, y = 448 + row * 46;
        effectLabels[static_cast<size_t>(i)].setBounds(x, y, cw, 15);
        effectSliders[static_cast<size_t>(i)].setBounds(x, y + 16, cw - 12, 24);
    }

    // AGC & 3-Band strip (y=594..636)
    int dx = 26;
    const int dy = 602;
    agcButton.setBounds(dx, dy, 96, 26);         dx += 104;
    agcTargetLabel.setBounds(dx, dy + 2, 50, 22); dx += 50;
    agcTargetSlider.setBounds(dx, dy + 1, 128, 24); dx += 136;
    agcBoostLabel.setBounds(dx, dy + 2, 72, 22); dx += 72;
    agcBoostSlider.setBounds(dx, dy + 1, 122, 24); dx += 138;
    mbButton.setBounds(dx, dy, 92, 26);          dx += 100;
    mbLowLabel.setBounds(dx, dy + 2, 60, 22);    dx += 60;
    mbLowSlider.setBounds(dx, dy + 1, 144, 24);  dx += 152;
    mbMidLabel.setBounds(dx, dy + 2, 28, 22);    dx += 28;
    mbMidSlider.setBounds(dx, dy + 1, 144, 24);  dx += 152;
    mbHighLabel.setBounds(dx, dy + 2, 66, 22);   dx += 66;
    mbHighSlider.setBounds(dx, dy + 1, juce::jmax(110, getWidth() - 28 - dx), 24);

    // Precision Bass Cut Strip (YOUTUBE & LINE IN only: y=642..682)
    int bx = 26;
    const int bcy = 649;
    bassCutButton.setBounds(bx, bcy, 150, 26);          bx += 160;
    bassCutFreqLabel.setBounds(bx, bcy + 2, 40, 22);    bx += 42;
    bassCutFreqSlider.setBounds(bx, bcy + 1, 290, 24);  bx += 304;
    bassCutDbLabel.setBounds(bx, bcy + 2, 32, 22);      bx += 34;
    bassCutDbSlider.setBounds(bx, bcy + 1, 310, 24);    bx += 324;
    bassCutQLabel.setBounds(bx, bcy + 2, 60, 22);       bx += 62;
    bassCutQSlider.setBounds(bx, bcy + 1, juce::jmax(160, getWidth() - 28 - bx), 24);

    // Multi-Band Imager & 3-Band Pro Strip (y=688..728)
    int ix = 26;
    const int iy = 696;
    imgLabels[0].setBounds(ix, iy + 2, 44, 22);  ix += 44;
    imgSliders[0].setBounds(ix, iy + 1, 118, 24); ix += 124;
    imgLabels[1].setBounds(ix, iy + 2, 18, 22);  ix += 18;
    imgSliders[1].setBounds(ix, iy + 1, 118, 24); ix += 124;
    imgLabels[2].setBounds(ix, iy + 2, 18, 22);  ix += 18;
    imgSliders[2].setBounds(ix, iy + 1, 118, 24); ix += 130;
    mbRatioLabel.setBounds(ix, iy + 2, 52, 22);  ix += 52;
    mbRatioSlider.setBounds(ix, iy + 1, 116, 24); ix += 122;
    mbAtkLabel.setBounds(ix, iy + 2, 32, 22);    ix += 32;
    mbAtkSlider.setBounds(ix, iy + 1, 120, 24);  ix += 126;
    mbRelLabel.setBounds(ix, iy + 2, 30, 22);    ix += 30;
    mbRelSlider.setBounds(ix, iy + 1, 122, 24);  ix += 128;
    xLoLabel.setBounds(ix, iy + 2, 30, 22);      ix += 30;
    xLoSlider.setBounds(ix, iy + 1, 114, 24);    ix += 120;
    xHiLabel.setBounds(ix, iy + 2, 28, 22);      ix += 28;
    xHiSlider.setBounds(ix, iy + 1, juce::jmax(100, getWidth() - 28 - ix), 24);

    // Spectrum + Output L/R/GR/LUFS Meter titles
    const int meterW = 260;
    const int specW = getWidth() - 32 - meterW - 10;
    spectrumTitle.setBounds(22, 732, 114, 22);
    preSpecButton.setBounds(138, 732, 50, 22);
    postSpecButton.setBounds(192, 732, 54, 22);
    meterTitle.setBounds(16 + specW + 12, 732, meterW, 22);

    // Bottom Mixer Strip (BELOW Spectrum: y=896..1040)
    mixerTitle.setBounds(26, 902, 280, 18);
    scanButton.setBounds(26, 930, 82, 92);

    const int chStartX = 122;
    const int outBlockW = 290;
    const int chAreaW = getWidth() - chStartX - outBlockW - 28;
    const int chW = chAreaW / channelCount;

    for (int ch = 0; ch < channelCount; ++ch)
    {
        const int x = chStartX + ch * chW;
        const int w = chW - 14;
        mixChLabels[static_cast<size_t>(ch)].setBounds(x, 926, w - 38, 22);
        mixMuteButtons[static_cast<size_t>(ch)].setBounds(x + w - 34, 926, 32, 22);
        mixDeviceBoxes[static_cast<size_t>(ch)].setBounds(x, 952, w, 24);
        mixVolSliders[static_cast<size_t>(ch)].setBounds(x, 982, w, 26);
    }

    // Output Volume + Master Volume on right side of Mixer strip
    const int ox = getWidth() - outBlockW - 24;
    outVolLabel.setBounds(ox, 938, 62, 24);
    outputVolSlider.setBounds(ox + 64, 938, outBlockW - 64, 26);
    masterLabel.setBounds(ox, 980, 62, 24);
    masterGain.setBounds(ox + 64, 980, outBlockW - 64, 26);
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
        buttonClicked(&bypassButton); return true;
    }
    if (key.getTextCharacter() == '1') { selectEditChannel(0); return true; }
    if (key.getTextCharacter() == '2') { selectEditChannel(1); return true; }
    if (key.getTextCharacter() == '3') { selectEditChannel(2); return true; }
    if (key == juce::KeyPress('z', juce::ModifierKeys::ctrlModifier, 0)) { performUndo(); return true; }
    if (key == juce::KeyPress('s', juce::ModifierKeys::ctrlModifier, 0)) { savePresetFile(); return true; }
    if (key == juce::KeyPress('o', juce::ModifierKeys::ctrlModifier, 0)) { loadPresetFile(); return true; }
    if (key.getTextCharacter() == 'a' || key.getTextCharacter() == 'A') { toggleAbSlot(); return true; }
    if (key.getTextCharacter() == 'r' || key.getTextCharacter() == 'R') { showRemoteQrDialog(); return true; }
    return false;
}

void MainComponent::timerCallback()
{
    engine.getSpectrum(spectrumData);

    constexpr float decay = 0.84f;
    for (int ch = 0; ch < channelCount; ++ch)
        mixChMeters[static_cast<size_t>(ch)] = juce::jmax(engine.consumeChannelPeak(ch),
                                                          mixChMeters[static_cast<size_t>(ch)] * decay);

    float blkL = 0.0f, blkR = 0.0f;
    engine.consumeOutputPeaks(blkL, blkR);
    meterL = juce::jmax(blkL, meterL * decay);
    meterR = juce::jmax(blkR, meterR * decay);

    if (meterL >= meterHoldL) { meterHoldL = meterL; holdTicksL = 24; }
    else if (--holdTicksL <= 0) meterHoldL *= 0.92f;
    if (meterR >= meterHoldR) { meterHoldR = meterR; holdTicksR = 24; }
    else if (--holdTicksR <= 0) meterHoldR *= 0.92f;

    if (statusNoticeTicks > 0 && --statusNoticeTicks == 0)
    {
        statusNotice.clear();
        statusIsError = false;
    }
    updateStatusLabel();

    repaint(14, 618, getWidth() - 28, getHeight() - 624);
}

void MainComponent::sliderValueChanged(juce::Slider* s)
{
    if (restoring) return;

    if (s == &masterGain)       { engine.setMasterGain(static_cast<float>(s->getValue())); return; }
    if (s == &outputVolSlider)  { engine.setOutputVolumeDb(static_cast<float>(s->getValue())); return; }
    if (s == &agcTargetSlider)  { engine.setChannelAgcTargetDb(activeChannel, static_cast<float>(s->getValue())); return; }
    if (s == &agcBoostSlider)   { engine.setChannelAgcMaxBoostDb(activeChannel, static_cast<float>(s->getValue())); return; }
    if (s == &mbLowSlider)      { engine.setMultibandThreshDb(0, static_cast<float>(s->getValue())); return; }
    if (s == &mbMidSlider)      { engine.setMultibandThreshDb(1, static_cast<float>(s->getValue())); return; }
    if (s == &mbHighSlider)     { engine.setMultibandThreshDb(2, static_cast<float>(s->getValue())); return; }
    if (s == &subSlider)         { engine.setSubsonicHz(static_cast<float>(s->getValue())); updateEqCurve(); return; }
    if (s == &bassCutFreqSlider) { engine.setChannelBassCutFreqHz(activeChannel, static_cast<float>(s->getValue())); updateEqCurve(); return; }
    if (s == &bassCutDbSlider)   { engine.setChannelBassCutDb(activeChannel, static_cast<float>(s->getValue())); updateEqCurve(); return; }
    if (s == &bassCutQSlider)    { engine.setChannelBassCutQ(activeChannel, static_cast<float>(s->getValue())); updateEqCurve(); return; }
    for (int i = 0; i < 3; ++i)
        if (s == &imgSliders[i]) { engine.setImagerWidth(i, static_cast<float>(s->getValue())); return; }
    if (s == &mbRatioSlider)     { engine.setMultibandRatio(static_cast<float>(s->getValue())); return; }
    if (s == &mbAtkSlider)       { engine.setMultibandAttackMs(static_cast<float>(s->getValue())); return; }
    if (s == &mbRelSlider)       { engine.setMultibandReleaseMs(static_cast<float>(s->getValue())); return; }
    if (s == &xLoSlider)         { engine.setCrossoverHz(0, static_cast<float>(s->getValue())); return; }
    if (s == &xHiSlider)         { engine.setCrossoverHz(1, static_cast<float>(s->getValue())); return; }
    if (s == &hpfSlider)        { engine.setChannelHighPassHz(activeChannel, static_cast<float>(s->getValue())); updateEqCurve(); return; }
    if (s == &lpfSlider)        { engine.setChannelLowPassHz(activeChannel, static_cast<float>(s->getValue())); updateEqCurve(); return; }

    for (int ch = 0; ch < channelCount; ++ch)
        if (s == &mixVolSliders[static_cast<size_t>(ch)])
        {
            engine.setChannelVolumeDb(ch, static_cast<float>(s->getValue()));
            return;
        }

    presetBox.setSelectedId(1, juce::dontSendNotification);
    delPresetButton.setEnabled(false);

    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
        if (s == &bands[static_cast<size_t>(i)])
        {
            engine.setChannelBandGain(activeChannel, i, static_cast<float>(s->getValue()));
            updateEqCurve();
            return;
        }

    for (int i = 0; i < effectCount; ++i)
        if (s == &effectSliders[static_cast<size_t>(i)])
        {
            engine.setChannelParameter(activeChannel, static_cast<RoyalAudioEngine::Parameter>(i),
                                       static_cast<float>(s->getValue()));
            return;
        }
}

void MainComponent::sliderDragEnded(juce::Slider*)
{
    if (!restoring) saveSettings();
}

void MainComponent::buttonClicked(juce::Button* b)
{
    for (int ch = 0; ch < channelCount; ++ch)
    {
        if (b == &eqTabButtons[static_cast<size_t>(ch)]) { selectEditChannel(ch); return; }
        if (b == &mixMuteButtons[static_cast<size_t>(ch)])
        {
            engine.setChannelMuted(ch, !engine.isChannelMuted(ch));
            updateMuteButtonStyle(ch);
            saveSettings();
            return;
        }
    }

    if (b == &scanButton)           autoScanAndConnectDevices();
    else if (b == &deviceButton)    showAudioSettings();
    else if (b == &remoteButton)    showRemoteQrDialog();
    else if (b == &trayButton)      hideToTray();
    else if (b == &delPresetButton) deleteSelectedUserPreset();
    else if (b == &saveButton)      savePresetFile();
    else if (b == &loadButton)      loadPresetFile();
    else if (b == &abButton)        toggleAbSlot();
    else if (b == &copyAbButton)    copyAbSlot();
    else if (b == &undoButton)      performUndo();
    else if (b == &preSpecButton)   { engine.setSpectrumPost(false); updateSpectrumButtonStyles(); saveSettings(); }
    else if (b == &postSpecButton)  { engine.setSpectrumPost(true);  updateSpectrumButtonStyles(); saveSettings(); }
    else if (b == &pingPongButton)
    {
        const bool cur = engine.getChannelParameter(activeChannel, RoyalAudioEngine::DelayPingPong) >= 0.5f;
        engine.setChannelParameter(activeChannel, RoyalAudioEngine::DelayPingPong, cur ? 0.0f : 1.0f);
        updateDynamicsButtonStyles();
        saveSettings();
    }
    else if ([&]() {
        for (int i = 0; i < fxModCount; ++i)
        {
            if (b == &fxPowerButtons[static_cast<size_t>(i)])
            {
                engine.setChannelFxEnabled(activeChannel, i, !engine.isChannelFxEnabled(activeChannel, i));
                updateDynamicsButtonStyles();
                saveSettings();
                return true;
            }
        }
        return false;
    }()) {}
    else if (b == &bassCutButton)
    {
        if (activeChannel != 1)
        {
            engine.setChannelBassCutEnabled(activeChannel, !engine.isChannelBassCutEnabled(activeChannel));
            updateDynamicsButtonStyles();
            updateEqCurve();
            saveSettings();
        }
    }
    else if (b == &subButton)
    {
        engine.setSubsonicEnabled(!engine.isSubsonicEnabled());
        updateDynamicsButtonStyles();
        updateEqCurve();
        saveSettings();
    }
    else if (b == &agcButton)
    {
        engine.setChannelAgcEnabled(activeChannel, !engine.isChannelAgcEnabled(activeChannel));
        updateDynamicsButtonStyles();
        saveSettings();
    }
    else if (b == &mbButton)
    {
        engine.setMultibandEnabled(!engine.isMultibandEnabled());
        updateDynamicsButtonStyles();
        saveSettings();
    }
    else if (b == &flatButton)
    {
        pushUndo();
        engine.resetChannelBands(activeChannel);
        engine.setChannelHighPassHz(activeChannel, activeChannel == 1 ? 80.0f : 20.0f);
        engine.setChannelLowPassHz(activeChannel, 20000.0f);
        loadChannelToUi(activeChannel);
        presetBox.setSelectedId(1, juce::dontSendNotification);
        delPresetButton.setEnabled(false);
        updateEqCurve();
        saveSettings();
        showStatusNotice(juce::String(RoyalAudioEngine::getChannelName(activeChannel)) + " EQ FLAT", false, 50);
    }
    else if (b == &bypassButton)
    {
        bypassEnabled = !bypassEnabled;
        engine.setBypass(bypassEnabled);
        bypassButton.setButtonText(bypassEnabled ? "BYPASS: ON" : "BYPASS: OFF");
        saveSettings();
    }
}
