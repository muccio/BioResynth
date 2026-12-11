#include "PluginEditor.h"
#include <cmath>

namespace
{
const juce::Colour kBgDark      = juce::Colour::fromRGB(14, 19, 22);
const juce::Colour kPanelDark   = juce::Colour::fromRGB(22, 30, 35);
const juce::Colour kAccentTeal  = juce::Colour::fromRGB(72, 214, 178);
const juce::Colour kAccentAmber = juce::Colour::fromRGB(235, 178, 76);
const juce::Colour kTextMuted   = juce::Colour::fromRGB(150, 172, 180);
const juce::Colour kTextBright  = juce::Colour::fromRGB(226, 238, 240);
} // namespace

BioResynthAudioProcessorEditor::BioResynthAudioProcessorEditor(BioResynthAudioProcessor& p)
    : AudioProcessorEditor(&p),
      processor(p),
      midiKeyboard(p.getKeyboardState(), juce::MidiKeyboardComponent::horizontalKeyboard)
{
    setSize(860, 565);
    setResizable(false, false);
    setWantsKeyboardFocus(true);

    auto& lf = getLookAndFeel();
    lf.setColour(juce::Slider::rotarySliderFillColourId, kAccentTeal);
    lf.setColour(juce::Slider::rotarySliderOutlineColourId, juce::Colour::fromRGB(42, 56, 64));
    lf.setColour(juce::Slider::thumbColourId, kAccentAmber);
    lf.setColour(juce::Slider::trackColourId, kAccentTeal);
    lf.setColour(juce::Slider::backgroundColourId, juce::Colour::fromRGB(38, 48, 54));
    lf.setColour(juce::TextButton::buttonColourId, juce::Colour::fromRGB(32, 44, 52));
    lf.setColour(juce::TextButton::textColourOffId, kTextBright);
    lf.setColour(juce::ToggleButton::tickColourId, kAccentTeal);
    lf.setColour(juce::ToggleButton::textColourId, kTextBright);

    addAndMakeVisible(loadFileBtn);
    loadFileBtn.onClick = [this]() { openAudioFileChooser(false); };

    addAndMakeVisible(captureBtn);
    captureBtn.onClick = [this]()
    {
        processor.toggleCapture();
        statusLabel.setText(processor.getStatusText(), juce::dontSendNotification);
        repaint();
    };

    addAndMakeVisible(playBtn);
    playBtn.setColour(juce::TextButton::buttonColourId, juce::Colour::fromRGB(28, 68, 62));
    playBtn.onClick = [this]()
    {
        processor.triggerTestNote();
        midiKeyboard.grabKeyboardFocus();
    };

    addAndMakeVisible(autoMidiBtn);
    autoTriggerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getAPVTS(), "autoTrigger", autoMidiBtn);

    addAndMakeVisible(statusLabel);
    statusLabel.setColour(juce::Label::textColourId, kTextMuted);
    statusLabel.setJustificationType(juce::Justification::centredLeft);
    statusLabel.setText(processor.getStatusText(), juce::dontSendNotification);

    addAndMakeVisible(loadIrBtn);
    loadIrBtn.onClick = [this]() { openAudioFileChooser(true); };

    // Configure 5-octave keyboard (C1..C6, MIDI 36..96) with C3 = MIDI 60 as Middle C & QWERTY 'A' key = C3
    midiKeyboard.setAvailableRange(36, 96);
    midiKeyboard.setOctaveForMiddleC(3);
    midiKeyboard.setKeyPressBaseOctave(5);
    midiKeyboard.setKeyWidth(22.5f);
    midiKeyboard.setScrollButtonsVisible(false);
    midiKeyboard.setColour(juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour::fromRGB(205, 218, 222));
    midiKeyboard.setColour(juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour::fromRGB(24, 32, 37));
    midiKeyboard.setColour(juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour::fromRGB(54, 70, 78));
    midiKeyboard.setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, kAccentTeal.withAlpha(0.35f));
    midiKeyboard.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, kAccentTeal.withAlpha(0.85f));
    midiKeyboard.setColour(juce::MidiKeyboardComponent::textLabelColourId, juce::Colour::fromRGB(30, 42, 48));
    addAndMakeVisible(midiKeyboard);

    struct ParamSpec { const char* id; const char* title; };
    constexpr ParamSpec kMacros[8] = {
        { "bodySize", "Body Size" },
        { "temperature", "Temperature" },
        { "chaos", "Chaos" },
        { "pulseWidth", "Pulse Width" },
        { "noiseMix", "Noise Mix" },
        { "chorusDensity", "Chorus" },
        { "distance", "Distance" },
        { "reverbMix", "Reverb" }
    };

    for (size_t i = 0; i < macroKnobs.size(); ++i)
    {
        auto& k = macroKnobs[i];
        k.slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 58, 16);
        k.slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        k.slider.setColour(juce::Slider::textBoxTextColourId, kTextMuted);
        addAndMakeVisible(k.slider);

        k.label.setText(kMacros[i].title, juce::dontSendNotification);
        k.label.setJustificationType(juce::Justification::centred);
        k.label.setColour(juce::Label::textColourId, kTextBright);
        k.label.setFont(juce::FontOptions(12.5f));
        addAndMakeVisible(k.label);

        k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor.getAPVTS(), kMacros[i].id, k.slider);
    }

    constexpr ParamSpec kSecondary[3] = {
        { "chance", "Auto Chance" },
        { "pulseFmDepth", "Pulse FM" },
        { "outputGainDb", "Output (dB)" }
    };

    for (size_t i = 0; i < secondarySliders.size(); ++i)
    {
        auto& s = secondarySliders[i];
        s.slider.setSliderStyle(juce::Slider::LinearHorizontal);
        s.slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 18);
        s.slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.slider.setColour(juce::Slider::textBoxTextColourId, kTextMuted);
        addAndMakeVisible(s.slider);

        s.label.setText(kSecondary[i].title, juce::dontSendNotification);
        s.label.setJustificationType(juce::Justification::centredLeft);
        s.label.setColour(juce::Label::textColourId, kTextMuted);
        s.label.setFont(juce::FontOptions(11.5f));
        addAndMakeVisible(s.label);

        s.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor.getAPVTS(), kSecondary[i].id, s.slider);
    }

    lastGeneration = processor.getPresetBuffer().getGeneration();
    startTimerHz(20);
}

BioResynthAudioProcessorEditor::~BioResynthAudioProcessorEditor()
{
    stopTimer();
}

void BioResynthAudioProcessorEditor::openAudioFileChooser(bool isIr)
{
    const auto title = isIr ? "Load Impulse Response (WAV/AIFF/FLAC)" : "Load Bioacoustic Sample (WAV/AIFF/FLAC)";
    fileChooser = std::make_unique<juce::FileChooser>(title, juce::File{}, "*.wav;*.aiff;*.aif;*.flac");
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [this, isIr](const juce::FileChooser& fc)
                             {
                                 const auto file = fc.getResult();
                                 if (file.existsAsFile())
                                 {
                                     if (isIr)
                                     {
                                         processor.loadImpulseResponse(file);
                                         statusLabel.setText(processor.getStatusText(), juce::dontSendNotification);
                                     }
                                     else
                                     {
                                         processor.loadAudioFile(file);
                                     }
                                 }
                             });
}

bool BioResynthAudioProcessorEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
    {
        const auto ext = juce::File(f).getFileExtension().toLowerCase();
        if (ext == ".wav" || ext == ".aiff" || ext == ".aif" || ext == ".flac")
            return true;
    }
    return false;
}

void BioResynthAudioProcessorEditor::fileDragEnter(const juce::StringArray&, int, int)
{
    dragHover = true;
    repaint();
}

void BioResynthAudioProcessorEditor::fileDragExit(const juce::StringArray&)
{
    dragHover = false;
    repaint();
}

void BioResynthAudioProcessorEditor::filesDropped(const juce::StringArray& files, int, int)
{
    dragHover = false;
    if (!files.isEmpty())
        processor.loadAudioFile(juce::File(files[0]));
    repaint();
}

void BioResynthAudioProcessorEditor::timerCallback()
{
    const uint32_t gen = processor.getPresetBuffer().getGeneration();

    if (processor.isCapturing())
    {
        const int pct = static_cast<int>(std::round(processor.getCaptureProgress() * 100.0f));
        statusLabel.setText("Capturing 3s audio input... " + juce::String(pct) + "%", juce::dontSendNotification);
        captureBtn.setButtonText("Stop");
    }
    else
    {
        if (captureBtn.getButtonText() != "Capture 3s")
            captureBtn.setButtonText("Capture 3s");
        const auto currentStatus = processor.getStatusText();
        if (statusLabel.getText() != currentStatus)
            statusLabel.setText(currentStatus, juce::dontSendNotification);
    }

    if (gen != lastGeneration)
    {
        lastGeneration = gen;
        repaint(displayBounds);
    }

    const float newPeak = std::clamp(processor.getOutputPeak(), 0.0f, 1.0f);
    if (std::abs(newPeak - displayedPeak) > 0.005f)
    {
        displayedPeak = newPeak;
        repaint(meterBounds);
    }
}

void BioResynthAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(kBgDark);

    // Top bar background
    auto topBar = getLocalBounds().removeFromTop(48).reduced(10, 6);
    g.setColour(kPanelDark);
    g.fillRoundedRectangle(topBar.toFloat(), 6.0f);

    // Output level meter pill in top bar
    g.setColour(juce::Colour::fromRGB(14, 19, 22));
    g.fillRoundedRectangle(meterBounds.toFloat(), 4.0f);
    if (displayedPeak > 0.002f)
    {
        auto fill = meterBounds.reduced(2, 2);
        fill.setWidth(static_cast<int>(std::round(static_cast<float>(fill.getWidth()) * std::sqrt(displayedPeak))));
        g.setColour(kAccentTeal);
        g.fillRoundedRectangle(fill.toFloat(), 3.0f);
    }

    // Middle display panel
    g.setColour(kPanelDark);
    g.fillRoundedRectangle(displayBounds.toFloat(), 8.0f);
    g.setColour(dragHover ? kAccentAmber : juce::Colour::fromRGB(40, 56, 64));
    g.drawRoundedRectangle(displayBounds.toFloat(), 8.0f, dragHover ? 2.0f : 1.0f);

    const auto& preset = processor.getPresetBuffer().getActive();
    auto inner = displayBounds.reduced(14, 10);

    // Readout strip
    auto readoutRow = inner.removeFromTop(22);
    g.setFont(juce::FontOptions(12.5f));
    g.setColour(kTextBright);
    const juce::String readout =
        "Root C3 = " + juce::String(preset.baseFreqHz, 1) + " Hz   |   "
        "Pulse: " + juce::String(preset.pulseRateHz, 1) + " Hz   |   "
        "Sub-AM: " + juce::String(preset.subAmDepth * 100.0f, 0) + "%   |   "
        "Slope: " + juce::String(preset.noiseSlopeDb, 1) + " dB/oct";
    g.drawText(readout, readoutRow, juce::Justification::centredLeft);

    g.setColour(kTextMuted);
    g.drawText("Drop WAV/AIFF/FLAC | MIDI & Keys A-K (C3*)", readoutRow, juce::Justification::centredRight);

    inner.removeFromTop(6);
    auto leftPane = inner.removeFromLeft(inner.getWidth() / 2 - 8);
    inner.removeFromLeft(16);
    auto rightPane = inner;

    // Left pane: Hilbert Pulse Shape
    g.setColour(juce::Colour::fromRGB(16, 22, 26));
    g.fillRoundedRectangle(leftPane.toFloat(), 5.0f);
    g.setColour(kTextMuted);
    g.setFont(juce::FontOptions(11.5f));
    g.drawText("Hilbert Pulse Envelope (Early / Late)", leftPane.reduced(8, 4), juce::Justification::topLeft);

    auto waveArea = leftPane.reduced(10, 22);
    auto drawPulseCurve = [&](const std::array<float, bio::AnalysisPreset::kPulseTableSize>& tbl,
                              juce::Colour col, float thickness)
    {
        juce::Path path;
        for (int i = 0; i < bio::AnalysisPreset::kPulseTableSize; ++i)
        {
            const float x = waveArea.getX() + (static_cast<float>(i) / static_cast<float>(bio::AnalysisPreset::kPulseTableSize - 1)) * waveArea.getWidth();
            const float y = waveArea.getBottom() - std::clamp(tbl[static_cast<size_t>(i)], 0.0f, 1.0f) * waveArea.getHeight();
            if (i == 0)
                path.startNewSubPath(x, y);
            else
                path.lineTo(x, y);
        }
        g.setColour(col);
        g.strokePath(path, juce::PathStrokeType(thickness));
    };
    drawPulseCurve(preset.pulseAmpTable[1], kAccentAmber.withAlpha(0.65f), 1.5f);
    drawPulseCurve(preset.pulseAmpTable[0], kAccentTeal, 2.0f);

    // Right pane: 16 Harmonic Spectrum Bars
    g.setColour(juce::Colour::fromRGB(16, 22, 26));
    g.fillRoundedRectangle(rightPane.toFloat(), 5.0f);
    g.setColour(kTextMuted);
    g.drawText("Harmonic Spectrum (H1-H16)", rightPane.reduced(8, 4), juce::Justification::topLeft);

    auto barArea = rightPane.reduced(10, 22);
    const float slotW = static_cast<float>(barArea.getWidth()) / static_cast<float>(bio::AnalysisPreset::kNumHarmonics);
    for (int h = 0; h < bio::AnalysisPreset::kNumHarmonics; ++h)
    {
        const float amp = std::clamp(preset.harmonicAmps[static_cast<size_t>(h)], 0.0f, 1.0f);
        const float bh = std::max(2.0f, amp * static_cast<float>(barArea.getHeight()));
        const float bx = static_cast<float>(barArea.getX()) + static_cast<float>(h) * slotW + 2.0f;
        const float by = static_cast<float>(barArea.getBottom()) - bh;
        g.setColour(kAccentTeal.interpolatedWith(kAccentAmber, static_cast<float>(h) / 15.0f));
        g.fillRoundedRectangle(bx, by, std::max(4.0f, slotW - 5.0f), bh, 2.0f);
    }

    // Controls panel background
    auto controlsPanel = juce::Rectangle<int>(10, displayBounds.getBottom() + 6, getWidth() - 20, keyboardPanelBounds.getY() - displayBounds.getBottom() - 12);
    g.setColour(kPanelDark);
    g.fillRoundedRectangle(controlsPanel.toFloat(), 8.0f);

    // Keyboard panel background
    g.setColour(kPanelDark);
    g.fillRoundedRectangle(keyboardPanelBounds.toFloat(), 8.0f);
}

void BioResynthAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();

    // Top bar
    auto topBar = area.removeFromTop(48).reduced(18, 11);
    auto rightTop = topBar.removeFromRight(170);
    autoMidiBtn.setBounds(rightTop.removeFromRight(92));
    rightTop.removeFromRight(8);
    meterBounds = rightTop.reduced(0, 6);

    juce::FlexBox topFlex;
    topFlex.alignItems = juce::FlexBox::AlignItems::center;
    topFlex.items.add(juce::FlexItem(loadFileBtn).withWidth(84.0f).withHeight(26.0f).withMargin({ 0, 6, 0, 0 }));
    topFlex.items.add(juce::FlexItem(captureBtn).withWidth(90.0f).withHeight(26.0f).withMargin({ 0, 6, 0, 0 }));
    topFlex.items.add(juce::FlexItem(playBtn).withWidth(70.0f).withHeight(26.0f).withMargin({ 0, 10, 0, 0 }));
    topFlex.items.add(juce::FlexItem(statusLabel).withFlex(1.0f).withHeight(26.0f).withMargin({ 0, 8, 0, 0 }));
    topFlex.performLayout(topBar);

    // Middle display
    displayBounds = area.removeFromTop(200).reduced(10, 4);

    // Bottom keyboard strip
    keyboardPanelBounds = area.removeFromBottom(74).reduced(10, 4);
    midiKeyboard.setBounds(keyboardPanelBounds.reduced(8, 6));

    // Middle-bottom panel: 8 macro knobs + 4 secondary slots
    auto bottom = area.reduced(18, 10);
    auto macroArea = bottom.removeFromTop(144);
    const int colW = macroArea.getWidth() / 8;
    for (int i = 0; i < 8; ++i)
    {
        auto cell = macroArea.withX(macroArea.getX() + i * colW).withWidth(colW).reduced(3, 2);
        macroKnobs[static_cast<size_t>(i)].label.setBounds(cell.removeFromTop(18));
        macroKnobs[static_cast<size_t>(i)].slider.setBounds(cell);
    }

    bottom.removeFromTop(6);
    auto secArea = bottom.removeFromTop(42);
    const int secW = secArea.getWidth() / 4;
    for (int i = 0; i < 3; ++i)
    {
        auto cell = secArea.withX(secArea.getX() + i * secW).withWidth(secW).reduced(6, 2);
        secondarySliders[static_cast<size_t>(i)].label.setBounds(cell.removeFromTop(16));
        secondarySliders[static_cast<size_t>(i)].slider.setBounds(cell);
    }
    auto irCell = secArea.withX(secArea.getX() + 3 * secW).withWidth(secW).reduced(14, 7);
    loadIrBtn.setBounds(irCell);
}
