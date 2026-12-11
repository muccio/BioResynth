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
      processor(p)
{
    setSize(860, 500);
    setResizable(false, false);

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
        ensurePolling();
        repaint();
    };

    addAndMakeVisible(playBtn);
    playBtn.onClick = [this]()
    {
        processor.triggerTestNote();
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
    if (processor.isAnalyzing() || processor.isCapturing())
        startTimerHz(20);
}

BioResynthAudioProcessorEditor::~BioResynthAudioProcessorEditor()
{
    stopTimer();
}

void BioResynthAudioProcessorEditor::ensurePolling()
{
    if (!isTimerRunning())
        startTimerHz(20);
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
                                         ensurePolling();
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
    {
        processor.loadAudioFile(juce::File(files[0]));
        ensurePolling();
    }
    repaint();
}

void BioResynthAudioProcessorEditor::timerCallback()
{
    const bool busy = processor.isAnalyzing() || processor.isCapturing();
    const uint32_t gen = processor.getPresetBuffer().getGeneration();

    if (processor.isCapturing())
    {
        const int pct = static_cast<int>(std::round(processor.getCaptureProgress() * 100.0f));
        statusLabel.setText("Capturing 3s audio input... " + juce::String(pct) + "%", juce::dontSendNotification);
        captureBtn.setButtonText("Stop");
    }
    else
    {
        captureBtn.setButtonText("Capture 3s");
        statusLabel.setText(processor.getStatusText(), juce::dontSendNotification);
    }

    if (gen != lastGeneration || busy)
    {
        lastGeneration = gen;
        repaint(displayBounds);
    }

    if (!busy)
        stopTimer();
}

void BioResynthAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(kBgDark);

    // Top bar background
    auto topBar = getLocalBounds().removeFromTop(48).reduced(10, 6);
    g.setColour(kPanelDark);
    g.fillRoundedRectangle(topBar.toFloat(), 6.0f);

    // Middle display panel
    g.setColour(kPanelDark);
    g.fillRoundedRectangle(displayBounds.toFloat(), 8.0f);
    g.setColour(dragHover ? kAccentAmber : juce::Colour::fromRGB(40, 56, 64));
    g.drawRoundedRectangle(displayBounds.toFloat(), 8.0f, dragHover ? 2.0f : 1.0f);

    const auto& preset = processor.getPresetBuffer().getActive();
    auto inner = displayBounds.reduced(14, 10);

    // Readout strip
    auto readoutRow = inner.removeFromTop(24);
    g.setFont(juce::FontOptions(13.0f));
    g.setColour(kTextBright);
    const juce::String readout =
        "f0: " + juce::String(preset.baseFreqHz, 1) + " Hz   |   "
        "Pulse: " + juce::String(preset.pulseRateHz, 1) + " Hz   |   "
        "Sub-AM: " + juce::String(preset.subAmDepth * 100.0f, 0) + "%   |   "
        "Noise Slope: " + juce::String(preset.noiseSlopeDb, 1) + " dB/oct";
    g.drawText(readout, readoutRow, juce::Justification::centredLeft);

    g.setColour(kTextMuted);
    g.drawText("Drop WAV/AIFF/FLAC here", readoutRow, juce::Justification::centredRight);

    inner.removeFromTop(6);
    auto leftPane = inner.removeFromLeft(inner.getWidth() / 2 - 8);
    inner.removeFromLeft(16);
    auto rightPane = inner;

    // Left pane: Hilbert Pulse Shape (frame 0 narrow + frame 1 wide)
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

    // Bottom panel background
    auto bottomPanel = getLocalBounds().withTop(displayBounds.getBottom() + 8).reduced(10, 6);
    g.setColour(kPanelDark);
    g.fillRoundedRectangle(bottomPanel.toFloat(), 8.0f);
}

void BioResynthAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();

    // Top bar
    auto topBar = area.removeFromTop(48).reduced(18, 11);
    juce::FlexBox topFlex;
    topFlex.alignItems = juce::FlexBox::AlignItems::center;
    topFlex.items.add(juce::FlexItem(loadFileBtn).withWidth(86.0f).withHeight(26.0f).withMargin({ 0, 8, 0, 0 }));
    topFlex.items.add(juce::FlexItem(captureBtn).withWidth(92.0f).withHeight(26.0f).withMargin({ 0, 8, 0, 0 }));
    topFlex.items.add(juce::FlexItem(playBtn).withWidth(62.0f).withHeight(26.0f).withMargin({ 0, 12, 0, 0 }));
    topFlex.items.add(juce::FlexItem(statusLabel).withFlex(1.0f).withHeight(26.0f).withMargin({ 0, 12, 0, 0 }));
    topFlex.items.add(juce::FlexItem(autoMidiBtn).withWidth(96.0f).withHeight(26.0f));
    topFlex.performLayout(topBar);

    // Middle display
    displayBounds = area.removeFromTop(214).reduced(10, 4);

    // Bottom panel: 8 macros + 4 secondary slots
    auto bottom = area.reduced(18, 12);
    auto macroArea = bottom.removeFromTop(148);

    // Layout 8 macro knobs cleanly
    const int colW = macroArea.getWidth() / 8;
    for (int i = 0; i < 8; ++i)
    {
        auto cell = macroArea.withX(macroArea.getX() + i * colW).withWidth(colW).reduced(3, 2);
        macroKnobs[static_cast<size_t>(i)].label.setBounds(cell.removeFromTop(18));
        macroKnobs[static_cast<size_t>(i)].slider.setBounds(cell);
    }

    bottom.removeFromTop(8);
    auto secArea = bottom.removeFromTop(44);
    const int secW = secArea.getWidth() / 4;
    for (int i = 0; i < 3; ++i)
    {
        auto cell = secArea.withX(secArea.getX() + i * secW).withWidth(secW).reduced(6, 2);
        secondarySliders[static_cast<size_t>(i)].label.setBounds(cell.removeFromTop(16));
        secondarySliders[static_cast<size_t>(i)].slider.setBounds(cell);
    }
    auto irCell = secArea.withX(secArea.getX() + 3 * secW).withWidth(secW).reduced(14, 8);
    loadIrBtn.setBounds(irCell);
}
