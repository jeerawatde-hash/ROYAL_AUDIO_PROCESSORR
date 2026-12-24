#include "MainComponent.h"
#include <cmath>

namespace
{
const char* effectNames[] = {
    "NOISE GATE (dB)", "COMP THRESH (dB)", "COMP RATIO",
    "REVERB MIX", "DELAY MIX", "DELAY TIME (ms)",
    "STEREO WIDTH", "EXCITER", "LIMITER CEILING (dB)"
};
const double ranges[][3] = {
    { -90.0, -20.0, 1.0 }, { -60.0, 0.0, 0.5 }, { 1.0, 20.0, 0.1 },
    { 0.0, 0.8, 0.01 },    { 0.0, 0.8, 0.01 },  { 50.0, 1000.0, 1.0 },
    { 0.0, 2.0, 0.01 },    { 0.0, 1.0, 0.01 },  { -12.0, -0.1, 0.1 }
};
const double defaults[] = {
    -90.0, -18.0, 1.0, 0.0, 0.0, 250.0, 1.0, 0.0, -1.0
};

double bell(double hz, double centre, double width, double amount)
{
    const double x = std::log2(hz / centre) / width;
    return amount * std::exp(-0.5 * x * x);
}
} // namespace

MainComponent::MainComponent()
{
    setSize(1360, 960);

    juce::PropertiesFile::Options options;
    options.applicationName = "ROYAL_AUDIO_PROCESSOR";
    options.filenameSuffix = "settings";
    options.folderName = "ROYAL_AUDIO";
    options.osxLibrarySubFolder = "Application Support";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    appProperties.setStorageParameters(options);

    // Start safely with default output only (no mic auto-open) until restore or user switches mode.
    const auto error = deviceManager.initialiseWithDefaultDevices(0, 2);
    deviceManager.addAudioCallback(&engine);

    title.setText("ROYAL AUDIO PROCESSOR", juce::dontSendNotification);
    title.setFont(juce::Font(juce::FontOptions(28.0f, juce::Font::bold)));
    title.setColour(juce::Label::textColourId, juce::Colour(0xfff8fafc));
    addAndMakeVisible(title);

    addAndMakeVisible(status);

    for (auto* b : { &systemAudioButton, &micLineButton, &deviceButton, &saveButton, &loadButton, &flatButton, &bypassButton })
    {
        b->addListener(this);
        addAndMakeVisible(b);
    }

    presetBox.addItem("CUSTOM", 1);
    presetBox.addItem("BASS BOOST", 2);
    presetBox.addItem("VOCAL / SPEECH", 3);
    presetBox.addItem("POP", 4);
    presetBox.addItem("ROCK", 5);
    presetBox.addItem("JAZZ", 6);
    presetBox.addItem("CLASSICAL", 7);
    presetBox.addItem("MOVIE / SURROUND", 8);
    presetBox.addItem("KARAOKE", 9);
    presetBox.setSelectedId(1, juce::dontSendNotification);
    presetBox.onChange = [this] { if (!restoring) applyPreset(presetBox.getSelectedId()); };
    addAndMakeVisible(presetBox);

    modeLabel.setText("MODE", juce::dontSendNotification);
    modeLabel.setColour(juce::Label::textColourId, juce::Colours::lightgrey);
    addAndMakeVisible(modeLabel);

    masterLabel.setText("MASTER OUTPUT", juce::dontSendNotification);
    masterLabel.setColour(juce::Label::textColourId, juce::Colours::lightgrey);
    addAndMakeVisible(masterLabel);

    masterGain.setSliderStyle(juce::Slider::LinearHorizontal);
    masterGain.setTextBoxStyle(juce::Slider::TextBoxRight, false, 70, 24);
    masterGain.setRange(-24.0, 12.0, 0.1);
    masterGain.setValue(-6.0, juce::dontSendNotification);
    masterGain.setDoubleClickReturnValue(true, -6.0);
    masterGain.setTextValueSuffix(" dB");
    masterGain.addListener(this);
    engine.setMasterGain(-6.0f);
    addAndMakeVisible(masterGain);

    inputGainLabel.setText("INPUT TRIM", juce::dontSendNotification);
    inputGainLabel.setColour(juce::Label::textColourId, juce::Colours::lightgrey);
    addAndMakeVisible(inputGainLabel);

    inputGain.setSliderStyle(juce::Slider::LinearHorizontal);
    inputGain.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 24);
    inputGain.setRange(-12.0, 12.0, 0.1);
    inputGain.setValue(0.0, juce::dontSendNotification);
    inputGain.setDoubleClickReturnValue(true, 0.0);
    inputGain.setTextValueSuffix(" dB");
    inputGain.addListener(this);
    engine.setInputGain(0.0f);
    addAndMakeVisible(inputGain);

    eqTitle.setText("31-BAND GRAPHIC EQUALIZER  |  +/-12 dB  |  ISO Q 4.318", juce::dontSendNotification);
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

    spectrumTitle.setText("LIVE INPUT SPECTRUM", juce::dontSendNotification);
    spectrumTitle.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(spectrumTitle);

    if (error.isNotEmpty())
    {
        statusNotice = "AUDIO DEVICE: " + error;
        statusIsError = true;
    }

    restoreSettings();
    updateModeButtonStyles();
    updateStatusLabel();
    startTimerHz(20);
}

MainComponent::~MainComponent()
{
    saveSettings();
    stopTimer();
    deviceManager.removeAudioCallback(&engine);
    deviceManager.closeAudioDevice();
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
    if (deviceType != nullptr)
        deviceType->scanForDevices();

    const juce::StringArray inputDevices = (deviceType != nullptr)
                                               ? deviceType->getDeviceNames(true)
                                               : juce::StringArray {};

    juce::String chosenInput;
    if (mode == RoyalAudioEngine::InputMode::SystemAudio)
    {
        for (const auto& name : inputDevices)
            if (isSystemAudioDeviceName(name)) { chosenInput = name; break; }
    }
    else
    {
        for (const auto& name : inputDevices)
            if (!isSystemAudioDeviceName(name)) { chosenInput = name; break; }
    }

    auto setup = deviceManager.getAudioDeviceSetup();

    // Mutually exclusive: close previous input completely before opening the new one.
    setup.inputDeviceName = {};
    setup.inputChannels.clear();
    setup.useDefaultInputChannels = false;
    deviceManager.setAudioDeviceSetup(setup, true);

    if (chosenInput.isEmpty())
    {
        statusNotice = (mode == RoyalAudioEngine::InputMode::SystemAudio)
                           ? "MODE: YOUTUBE / SYSTEM  |  No loopback device found (install VB-CABLE or enable Stereo Mix)"
                           : "MODE: MIC / LINE IN  |  No microphone/line-in device found";
        statusIsError = true;
        updateStatusLabel();
        return;
    }

    setup.inputDeviceName = chosenInput;
    setup.inputChannels.setRange(0, 2, true);
    setup.useDefaultInputChannels = false;
    // Use a stable 1024-sample buffer by default to prevent dropouts with VB-CABLE / Bluetooth.
    if (setup.bufferSize < 960)
        setup.bufferSize = 1024;

    const auto err = deviceManager.setAudioDeviceSetup(setup, true);
    if (err.isNotEmpty())
    {
        statusNotice = "FAILED TO OPEN " + chosenInput + ": " + err;
        statusIsError = true;
    }
    else
    {
        statusNotice.clear();
        statusIsError = false;
        saveSettings();
    }

    updateStatusLabel();
}

void MainComponent::updateModeButtonStyles()
{
    const bool isSys = (currentMode == RoyalAudioEngine::InputMode::SystemAudio);
    const juce::Colour activeBg(0xff0284c7);
    const juce::Colour inactiveBg(0xff1e293b);

    systemAudioButton.setColour(juce::TextButton::buttonColourId, isSys ? activeBg : inactiveBg);
    systemAudioButton.setColour(juce::TextButton::textColourOffId, isSys ? juce::Colours::white : juce::Colour(0xff94a3b8));

    micLineButton.setColour(juce::TextButton::buttonColourId, !isSys ? activeBg : inactiveBg);
    micLineButton.setColour(juce::TextButton::textColourOffId, !isSys ? juce::Colours::white : juce::Colour(0xff94a3b8));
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
    if (grDb < -0.2f)
        text += "  |  LIMITER GR: " + juce::String(grDb, 1) + " dB";

    status.setColour(juce::Label::textColourId, juce::Colour(0xff86efac));
    status.setText(text, juce::dontSendNotification);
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

void MainComponent::showAudioSettings()
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned(new juce::AudioDeviceSelectorComponent(
        deviceManager, 0, 2, 0, 2, false, false, true, false));
    o.dialogTitle = "ROYAL AUDIO DEVICE SETTINGS";
    o.dialogBackgroundColour = juce::Colour(0xff111827);
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

void MainComponent::applyPreset(int id)
{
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
    saveSettings();
}

void MainComponent::saveSettings()
{
    auto* props = appProperties.getUserSettings();
    if (props == nullptr)
        return;

    juce::XmlElement root("ROYAL_AUDIO_SETTINGS");
    root.setAttribute("version", 3);
    root.setAttribute("masterGain", masterGain.getValue());
    root.setAttribute("inputGain", inputGain.getValue());
    root.setAttribute("bypass", bypassEnabled);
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
    {
        switchInputMode(RoyalAudioEngine::InputMode::SystemAudio);
        return;
    }

    restoring = true;
    masterGain.setValue(xml->getDoubleAttribute("masterGain", -6.0), juce::dontSendNotification);
    inputGain.setValue(xml->getDoubleAttribute("inputGain", 0.0), juce::dontSendNotification);
    engine.setMasterGain(static_cast<float>(masterGain.getValue()));
    engine.setInputGain(static_cast<float>(inputGain.getValue()));

    bypassEnabled = xml->getBoolAttribute("bypass", false);
    engine.setBypass(bypassEnabled);
    bypassButton.setButtonText(bypassEnabled ? "BYPASS: ON" : "BYPASS: OFF");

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

    presetBox.setSelectedId(xml->getIntAttribute("preset", 1), juce::dontSendNotification);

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
}

void MainComponent::showStatusNotice(const juce::String& message, bool isError, int displayTicks)
{
    statusNotice = message;
    statusIsError = isError;
    statusNoticeTicks = displayTicks;
    updateStatusLabel();
}

void MainComponent::savePresetFile()
{
    saveSettings();

    const auto folder = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                            .getChildFile("ROYAL_AUDIO_PRESETS");
    folder.createDirectory();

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
            root.setAttribute("version", 3);
            root.setAttribute("masterGain", masterGain.getValue());
            root.setAttribute("inputGain", inputGain.getValue());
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
                showStatusNotice("PRESET SAVE FAILED: CANNOT WRITE FILE", true, 80);
            else
                showStatusNotice("PRESET SAVED: " + target.getFileName(), false, 80);

            presetChooser.reset();
        });
}

void MainComponent::loadPresetFile()
{
    const auto folder = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                            .getChildFile("ROYAL_AUDIO_PRESETS");
    folder.createDirectory();

    presetChooser = std::make_unique<juce::FileChooser>(
        "Load ROYAL AUDIO preset", folder, "*.rapreset");

    presetChooser->launchAsync(
        juce::FileBrowserComponent::openMode
            | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();
            if (file == juce::File {})
            {
                showStatusNotice("PRESET LOAD CANCELLED", false, 50);
                presetChooser.reset();
                return;
            }

            auto xml = juce::parseXML(file.loadFileAsString());
            if (!xml || !xml->hasTagName("ROYAL_AUDIO_SETTINGS"))
            {
                showStatusNotice("PRESET LOAD FAILED: INVALID PRESET FILE", true, 80);
                presetChooser.reset();
                return;
            }

            // Apply only sound parameters so active audio device and buffer stay untouched.
            restoring = true;

            const double loadedMaster = juce::jlimit(-24.0, 12.0, xml->getDoubleAttribute("masterGain", masterGain.getValue()));
            const double loadedInput  = juce::jlimit(-12.0, 12.0, xml->getDoubleAttribute("inputGain", inputGain.getValue()));
            masterGain.setValue(loadedMaster, juce::dontSendNotification);
            inputGain.setValue(loadedInput, juce::dontSendNotification);
            engine.setMasterGain(static_cast<float>(loadedMaster));
            engine.setInputGain(static_cast<float>(loadedInput));

            bypassEnabled = xml->getBoolAttribute("bypass", false);
            engine.setBypass(bypassEnabled);
            bypassButton.setButtonText(bypassEnabled ? "BYPASS: ON" : "BYPASS: OFF");

            presetBox.setSelectedId(xml->getIntAttribute("preset", 1), juce::dontSendNotification);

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
            saveSettings();
            showStatusNotice("PRESET LOADED: " + file.getFileName(), false, 80);
            presetChooser.reset();
        });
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
    panel(18.0f, 94.0f, pw, 455.0f);
    panel(18.0f, 565.0f, pw, 185.0f);

    const float x = 30.0f;
    const float y = 786.0f;
    const float w = static_cast<float>(getWidth() - 60);
    const float h = static_cast<float>(juce::jmax(80, getHeight() - 806));
    panel(x, y, w, h);

    const float bw = w / static_cast<float>(spectrumData.size());
    const float ih = h - 20.0f;
    g.setColour(juce::Colour(0xff38bdf8));

    for (size_t i = 0; i < spectrumData.size(); ++i)
    {
        const float bh = juce::jlimit(0.0f, ih, spectrumData[i] * ih);
        if (bh > 0.5f)
            g.fillRect(x + static_cast<float>(i) * bw, y + h - 10.0f - bh, juce::jmax(1.0f, bw - 0.5f), bh);
    }
}

void MainComponent::resized()
{
    title.setBounds(24, 12, 430, 48);

    int rx = getWidth() - 20;
    bypassButton.setBounds(rx - 102, 20, 102, 36); rx -= 108;
    flatButton.setBounds(rx - 92, 20, 92, 36);    rx -= 98;
    loadButton.setBounds(rx - 104, 20, 104, 36);  rx -= 110;
    saveButton.setBounds(rx - 104, 20, 104, 36);  rx -= 110;
    presetBox.setBounds(rx - 142, 20, 142, 36);   rx -= 148;
    deviceButton.setBounds(rx - 120, 20, 120, 36);

    status.setBounds(25, 65, getWidth() - 50, 22);

    modeLabel.setBounds(28, 103, 52, 24);
    systemAudioButton.setBounds(82, 100, 165, 30);
    micLineButton.setBounds(255, 100, 125, 30);

    inputGainLabel.setBounds(410, 103, 86, 24);
    inputGain.setBounds(498, 101, 240, 28);

    masterLabel.setBounds(765, 103, 122, 24);
    masterGain.setBounds(888, 101, 290, 28);

    eqTitle.setBounds(28, 140, 620, 24);

    const int left = 24;
    const int top = 166;
    const int total = getWidth() - 48;
    const int cell = total / RoyalAudioEngine::bandCount;
    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
    {
        const int x = left + i * cell;
        const int w = juce::jmax(25, cell - 1);
        bands[static_cast<size_t>(i)].setBounds(x, top, w, 340);
        bandLabels[static_cast<size_t>(i)].setBounds(x, top + 342, w, 20);
    }

    effectsTitle.setBounds(28, 570, getWidth() - 56, 22);
    const int cols = 3;
    const int cw = (getWidth() - 70) / cols;
    for (int i = 0; i < effectCount; ++i)
    {
        const int row = i / cols;
        const int col = i % cols;
        const int x = 28 + col * cw;
        const int y = 596 + row * 48;
        effectLabels[static_cast<size_t>(i)].setBounds(x, y, cw, 16);
        effectSliders[static_cast<size_t>(i)].setBounds(x, y + 15, cw - 12, 27);
    }

    spectrumTitle.setBounds(28, 760, 300, 22);
}

void MainComponent::timerCallback()
{
    engine.getSpectrum(spectrumData);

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

    repaint(24, 782, getWidth() - 48, juce::jmax(80, getHeight() - 796));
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

    presetBox.setSelectedId(1, juce::dontSendNotification);
    for (int i = 0; i < RoyalAudioEngine::bandCount; ++i)
    {
        if (s == &bands[static_cast<size_t>(i)])
        {
            engine.setBandGain(i, static_cast<float>(s->getValue()));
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
    {
        switchInputMode(RoyalAudioEngine::InputMode::SystemAudio);
    }
    else if (b == &micLineButton)
    {
        switchInputMode(RoyalAudioEngine::InputMode::MicLineInput);
    }
    else if (b == &deviceButton)
    {
        showAudioSettings();
    }
    else if (b == &saveButton)
    {
        savePresetFile();
    }
    else if (b == &loadButton)
    {
        loadPresetFile();
    }
    else if (b == &flatButton)
    {
        engine.resetAllBands();
        for (auto& s : bands)
            s.setValue(0.0, juce::dontSendNotification);
        presetBox.setSelectedId(1, juce::dontSendNotification);
        saveSettings();
    }
    else if (b == &bypassButton)
    {
        bypassEnabled = !bypassEnabled;
        engine.setBypass(bypassEnabled);
        bypassButton.setButtonText(bypassEnabled ? "BYPASS: ON" : "BYPASS: OFF");
        saveSettings();
    }
}
