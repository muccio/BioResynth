#pragma once

#include "AnalysisData.h"
#include "AudioAnalyzer.h"
#include "BioSynthEngine.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <vector>

class BioResynthAudioProcessor : public juce::AudioProcessor,
                                 public juce::VST3ClientExtensions,
                                 private juce::AsyncUpdater
{
public:
    BioResynthAudioProcessor();
    ~BioResynthAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.5; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return this; }
    bool getPluginHasMainInput() const override { return false; }

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }
    juce::MidiKeyboardState& getKeyboardState() noexcept { return keyboardState; }
    const bio::AnalysisPresetBuffer& getPresetBuffer() const noexcept { return presetBuffer; }

    void loadAudioFile(const juce::File& file);
    void loadImpulseResponse(const juce::File& file);
    void toggleCapture();
    void triggerTestNote();

    bool isAnalyzing() const noexcept { return analyzer.isBusy(); }
    bool isCapturing() const noexcept { return captureArmed.load(std::memory_order_acquire); }
    float getCaptureProgress() const noexcept;
    float getOutputPeak() const noexcept { return engine.getOutputPeak(); }
    int getLastActiveMidiNote() const noexcept { return engine.getLastActiveMidiNote(); }
    juce::String getStatusText() const;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    void handleAsyncUpdate() override;
    void setStatusText(const juce::String& text);

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboardState;
    bio::AnalysisPresetBuffer presetBuffer;
    bio::AudioAnalyzer analyzer;
    bio::BioSynthEngine engine;

    std::atomic<float>* pBodySize = nullptr;
    std::atomic<float>* pTemperature = nullptr;
    std::atomic<float>* pChaos = nullptr;
    std::atomic<float>* pPulseWidth = nullptr;
    std::atomic<float>* pNoiseMix = nullptr;
    std::atomic<float>* pChorusDensity = nullptr;
    std::atomic<float>* pDistance = nullptr;
    std::atomic<float>* pReverbMix = nullptr;
    std::atomic<float>* pAutoTrigger = nullptr;
    std::atomic<float>* pChance = nullptr;
    std::atomic<float>* pPulseFmDepth = nullptr;
    std::atomic<float>* pOutputGainDb = nullptr;

    std::vector<float> captureBuffer;
    double currentSampleRate = 44100.0;
    int captureTargetSamples = 44100 * 3;
    std::atomic<int> captureWritten{ 0 };
    std::atomic<bool> captureArmed{ false };
    std::atomic<bool> captureReady{ false };

    mutable juce::CriticalSection statusLock;
    juce::String statusText{ "Ready (Play C3 for 1:1 Reference)" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BioResynthAudioProcessor)
};
