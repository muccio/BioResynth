#pragma once

#include "PluginProcessor.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <array>
#include <memory>

class BioMidiKeyboard : public juce::MidiKeyboardComponent
{
public:
    BioMidiKeyboard(juce::MidiKeyboardState& state, Orientation orientation)
        : juce::MidiKeyboardComponent(state, orientation)
    {
    }

protected:
    void drawWhiteNote(int midiNoteNumber, juce::Graphics& g, juce::Rectangle<float> area,
                       bool isDown, bool isOver, juce::Colour lineColour, juce::Colour textColour) override
    {
        if (midiNoteNumber == bio::BioSynthEngine::kRootMidiNoteC3 && !isDown)
        {
            g.setColour(juce::Colour::fromRGB(36, 78, 72));
            g.fillRect(area);
            if (isOver)
            {
                g.setColour(findColour(mouseOverKeyOverlayColourId));
                g.fillRect(area);
            }
            g.setColour(lineColour);
            g.drawRect(area, 1.0f);
            g.setColour(juce::Colour::fromRGB(72, 214, 178));
            g.setFont(juce::FontOptions(11.0f));
            g.drawText("C3*", area.reduced(2.0f, 3.0f), juce::Justification::centredBottom, false);
            return;
        }
        juce::MidiKeyboardComponent::drawWhiteNote(midiNoteNumber, g, area, isDown, isOver, lineColour, textColour);
    }
};

class BioResynthAudioProcessorEditor : public juce::AudioProcessorEditor,
                                       public juce::FileDragAndDropTarget,
                                       private juce::Timer
{
public:
    explicit BioResynthAudioProcessorEditor(BioResynthAudioProcessor&);
    ~BioResynthAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override;
    void fileDragExit(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

private:
    void timerCallback() override;
    void openAudioFileChooser(bool isIr);

    BioResynthAudioProcessor& processor;
    uint32_t lastGeneration = 0;
    float displayedPeak = 0.0f;
    bool dragHover = false;

    juce::TextButton loadFileBtn{ "Load File" };
    juce::TextButton captureBtn{ "Capture 3s" };
    juce::TextButton playBtn{ "Play C3" };
    juce::ToggleButton autoMidiBtn{ "Auto-Trig" };
    juce::Label statusLabel;
    juce::TextButton loadIrBtn{ "Load IR" };
    BioMidiKeyboard midiKeyboard;

    struct KnobControl
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    std::array<KnobControl, 8> macroKnobs;
    std::array<KnobControl, 3> secondarySliders;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> autoTriggerAttachment;
    std::unique_ptr<juce::FileChooser> fileChooser;

    juce::Rectangle<int> displayBounds;
    juce::Rectangle<int> meterBounds;
    juce::Rectangle<int> keyboardPanelBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BioResynthAudioProcessorEditor)
};
