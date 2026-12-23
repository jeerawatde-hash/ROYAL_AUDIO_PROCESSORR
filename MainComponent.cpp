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
} // namespace

MainComponent::MainComponent()
{
    setSize(1360, 960);

    const auto error = deviceManager.initialiseWithDefaultDevices(2, 2);
    deviceManager.addAudioCallback(&engine);

    title.setText("ROYAL AUDIO PROCESSOR", juce::dontSendNotification);
    title.setFont(juce::Font(juce::FontOptions(28.0f, juce::Font::bold)));
    title.setColour(juce::Label::textColourId, juce::Colour(0xfff8fafc));
    addAndMakeVisible(title);

    status.setText(error.isEmpty() ? "AUDIO ENGINE READY" : "AUDIO DEVICE: " + error,
                   juce::dontSendNotification);
    status.setColour(juce::Label::textColourId,
                     error.isEmpty() ? juce::Colour(0xff86efac) : juce::Colour(0xfffca5a5));
    addAndMakeVisible(status);

    for (auto* b : { &deviceButton, &flatButton, &bypassButton })
    {
        b->addListener(this);
        addAndMakeVisible(b);
    }

    masterLabel.setText("MASTER OUTPUT", juce::dontSendNotification);
    masterLabel.setColour(juce::Label::textColourId, juce::Colours::lightgrey);
    addAndMakeVisible(masterLabel);

    masterGain.setSliderStyle(juce::Slider::LinearHorizontal);
    masterGain.setTextBoxStyle(juce::Slider::TextBoxRight, false, 72, 24);
    masterGain.setRange(-24.0, 12.0, 0.1);
    masterGain.setValue(0.0, juce::dontSendNotification);
    masterGain.setDoubleClickReturnValue(true, 0.0);
    masterGain.setTextValueSuffix(" dB");
    masterGain.addListener(this);
    addAndMakeVisible(masterGain);

    eqTitle.setText("31-BAND GRAPHIC EQUALIZER  |  +/-12 dB", juce::dontSendNotification);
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

    effectsTitle.setText("AUDIO EFFECTS  |  GATE • COMPRESSOR • REVERB • DELAY • WIDTH • EXCITER • LIMITER",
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

    startTimerHz(24);
}

MainComponent::~MainComponent()
{
    stopTimer();
    deviceManager.removeAudioCallback(&engine);
    deviceManager.closeAudioDevice();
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
    title.setBounds(24, 12, 540, 48);

    int rx = getWidth() - 20;
    bypassButton.setBounds(rx - 110, 20, 110, 36); rx -= 118;
    flatButton.setBounds(rx - 104, 20, 104, 36);   rx -= 112;
    deviceButton.setBounds(rx - 140, 20, 140, 36);

    status.setBounds(25, 65, getWidth() - 50, 22);
    masterLabel.setBounds(28, 103, 140, 24);
    masterGain.setBounds(170, 101, 390, 28);
    eqTitle.setBounds(28, 140, 600, 24);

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

    const bool hasDevice = (deviceManager.getCurrentAudioDevice() != nullptr);
    if (hasDevice && !status.getText().startsWith("AUDIO ENGINE READY"))
    {
        status.setText("AUDIO ENGINE READY", juce::dontSendNotification);
        status.setColour(juce::Label::textColourId, juce::Colour(0xff86efac));
    }

    repaint(24, 782, getWidth() - 48, juce::jmax(80, getHeight() - 796));
}

void MainComponent::sliderValueChanged(juce::Slider* s)
{
    if (s == &masterGain)
    {
        engine.setMasterGain(static_cast<float>(s->getValue()));
        return;
    }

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

void MainComponent::buttonClicked(juce::Button* b)
{
    if (b == &deviceButton)
    {
        showAudioSettings();
    }
    else if (b == &flatButton)
    {
        engine.resetAllBands();
        for (auto& s : bands)
            s.setValue(0.0, juce::dontSendNotification);
    }
    else if (b == &bypassButton)
    {
        bypassEnabled = !bypassEnabled;
        engine.setBypass(bypassEnabled);
        bypassButton.setButtonText(bypassEnabled ? "BYPASS: ON" : "BYPASS: OFF");
    }
}
