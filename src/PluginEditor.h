#pragma once

#include "PluginProcessor.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <array>
#include <memory>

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
    void ensurePolling();
    void openAudioFileChooser(bool isIr);

    BioResynthAudioProcessor& processor;
    uint32_t lastGeneration = 0;
    bool dragHover = false;

    juce::TextButton loadFileBtn{ "Load File" };
    juce::TextButton captureBtn{ "Capture 3s" };
    juce::TextButton playBtn{ "Play" };
    juce::ToggleButton autoMidiBtn{ "Auto-Trig" };
    juce::Label statusLabel;
    juce::TextButton loadIrBtn{ "Load IR" };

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

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BioResynthAudioProcessorEditor)
};
