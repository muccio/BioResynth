#pragma once

#include "AnalysisData.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <juce_events/juce_events.h>
#include <atomic>
#include <functional>
#include <vector>

namespace bio
{

class AudioAnalyzer : private juce::Thread
{
public:
    explicit AudioAnalyzer(AnalysisPresetBuffer& targetBuffer);
    ~AudioAnalyzer() override;

    void setOnComplete(std::function<void(const juce::String&)> cb);
    void analyzeFile(const juce::File& file);
    void analyzeBuffer(std::vector<float>&& monoSamples, double sampleRate, const juce::String& label);

    bool isBusy() const noexcept { return busy.load(std::memory_order_acquire); }

private:
    void run() override;
    bool loadAudioFile(const juce::File& file, std::vector<float>& outMono, double& outSampleRate);
    void runPipeline(const std::vector<float>& mono, double sampleRate, AnalysisPreset& out);

    AnalysisPresetBuffer& presetBuffer;
    juce::AudioFormatManager formatManager;

    juce::CriticalSection jobLock;
    juce::File pendingFile;
    std::vector<float> pendingSamples;
    double pendingSampleRate = 44100.0;
    juce::String pendingLabel;
    bool pendingIsFile = false;

    std::atomic<bool> busy{ false };
    std::function<void(const juce::String&)> onComplete;
};

} // namespace bio
