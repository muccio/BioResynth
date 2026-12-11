#include "PluginProcessor.h"
#include "PluginEditor.h"

BioResynthAudioProcessor::BioResynthAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMETERS", createParameterLayout()),
      analyzer(presetBuffer)
{
    pBodySize = apvts.getRawParameterValue("bodySize");
    pTemperature = apvts.getRawParameterValue("temperature");
    pChaos = apvts.getRawParameterValue("chaos");
    pPulseWidth = apvts.getRawParameterValue("pulseWidth");
    pNoiseMix = apvts.getRawParameterValue("noiseMix");
    pChorusDensity = apvts.getRawParameterValue("chorusDensity");
    pDistance = apvts.getRawParameterValue("distance");
    pReverbMix = apvts.getRawParameterValue("reverbMix");
    pAutoTrigger = apvts.getRawParameterValue("autoTrigger");
    pChance = apvts.getRawParameterValue("chance");
    pPulseFmDepth = apvts.getRawParameterValue("pulseFmDepth");
    pOutputGainDb = apvts.getRawParameterValue("outputGainDb");

    analyzer.setOnComplete([this](const juce::String& msg)
    {
        setStatusText(msg);
    });
}

BioResynthAudioProcessor::~BioResynthAudioProcessor()
{
    cancelPendingUpdate();
}

juce::AudioProcessorValueTreeState::ParameterLayout BioResynthAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    auto addNorm = [&](const juce::String& id, const juce::String& name, float defVal)
    {
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ id, 1 }, name,
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), defVal));
    };

    addNorm("bodySize", "Body Size", 0.50f);
    addNorm("temperature", "Temperature", 0.50f);
    addNorm("chaos", "Chaos", 0.25f);
    addNorm("pulseWidth", "Pulse Width", 0.50f);
    addNorm("noiseMix", "Noise Mix", 0.20f);
    addNorm("chorusDensity", "Chorus Density", 0.35f);
    addNorm("distance", "Distance", 0.25f);
    addNorm("reverbMix", "Reverb Mix", 0.22f);

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "autoTrigger", 1 }, "Auto Trigger", false));

    addNorm("chance", "Chance", 0.65f);
    addNorm("pulseFmDepth", "Pulse FM Depth", 0.35f);

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "outputGainDb", 1 }, "Output Gain",
        juce::NormalisableRange<float>(-24.0f, 12.0f, 0.1f), 0.0f));

    return { params.begin(), params.end() };
}

void BioResynthAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    captureTargetSamples = static_cast<int>(std::round(currentSampleRate * 3.0));
    captureBuffer.assign(static_cast<size_t>(std::max(1, captureTargetSamples)), 0.0f);
    captureWritten.store(0, std::memory_order_release);
    captureArmed.store(false, std::memory_order_release);
    captureReady.store(false, std::memory_order_release);

    keyboardState.reset();
    engine.prepare(currentSampleRate, samplesPerBlock);
}

void BioResynthAudioProcessor::releaseResources()
{
    keyboardState.reset();
}

bool BioResynthAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& outSet = layouts.getMainOutputChannelSet();
    if (outSet != juce::AudioChannelSet::mono() && outSet != juce::AudioChannelSet::stereo())
        return false;

    const auto& inSet = layouts.getMainInputChannelSet();
    if (!inSet.isDisabled()
        && inSet != juce::AudioChannelSet::mono()
        && inSet != juce::AudioChannelSet::stereo())
        return false;

    return true;
}

void BioResynthAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int totalIn = getTotalNumInputChannels();
    const int totalOut = getTotalNumOutputChannels();
    const int bufCh = buffer.getNumChannels();

    // Capture 3s mono input before clearing output buffer
    if (captureArmed.load(std::memory_order_acquire) && totalIn > 0 && bufCh > 0 && !captureBuffer.empty())
    {
        int written = captureWritten.load(std::memory_order_relaxed);
        const int remaining = std::max(0, captureTargetSamples - written);
        const int toCopy = std::min(numSamples, remaining);
        const int inCh = std::min(totalIn, bufCh);
        const float invIn = 1.0f / static_cast<float>(std::max(1, inCh));

        for (int i = 0; i < toCopy; ++i)
        {
            float mono = 0.0f;
            for (int ch = 0; ch < inCh; ++ch)
                mono += buffer.getReadPointer(ch)[i];
            captureBuffer[static_cast<size_t>(written + i)] = mono * invIn;
        }

        written += toCopy;
        captureWritten.store(written, std::memory_order_release);

        if (written >= captureTargetSamples)
        {
            captureArmed.store(false, std::memory_order_release);
            captureReady.store(true, std::memory_order_release);
            triggerAsyncUpdate();
        }
    }

    for (int ch = 0; ch < std::max(totalOut, bufCh); ++ch)
        if (ch < bufCh)
            buffer.clear(ch, 0, numSamples);

    // Merge UI / computer-keyboard notes with incoming DAW / hardware MIDI notes
    keyboardState.processNextMidiBuffer(midiMessages, 0, numSamples, true);

    bio::SynthParams params;
    params.bodySize = pBodySize->load(std::memory_order_relaxed);
    params.temperature = pTemperature->load(std::memory_order_relaxed);
    params.chaos = pChaos->load(std::memory_order_relaxed);
    params.pulseWidth = pPulseWidth->load(std::memory_order_relaxed);
    params.noiseMix = pNoiseMix->load(std::memory_order_relaxed);
    params.chorusDensity = pChorusDensity->load(std::memory_order_relaxed);
    params.distance = pDistance->load(std::memory_order_relaxed);
    params.reverbMix = pReverbMix->load(std::memory_order_relaxed);
    params.autoTrigger = pAutoTrigger->load(std::memory_order_relaxed) > 0.5f;
    params.chance = pChance->load(std::memory_order_relaxed);
    params.pulseFmDepth = pPulseFmDepth->load(std::memory_order_relaxed);
    params.outputGainDb = pOutputGainDb->load(std::memory_order_relaxed);

    engine.process(buffer, midiMessages, presetBuffer, params);
}

void BioResynthAudioProcessor::handleAsyncUpdate()
{
    if (captureReady.exchange(false, std::memory_order_acq_rel))
    {
        setStatusText("Analyzing 3s capture...");
        std::vector<float> copy(captureBuffer.begin(),
                                captureBuffer.begin() + std::min<size_t>(captureBuffer.size(), static_cast<size_t>(captureTargetSamples)));
        analyzer.analyzeBuffer(std::move(copy), currentSampleRate, "3s Capture");
    }
}

void BioResynthAudioProcessor::loadAudioFile(const juce::File& file)
{
    if (!file.existsAsFile())
        return;
    captureArmed.store(false, std::memory_order_release);
    setStatusText("Analyzing " + file.getFileName() + "...");
    analyzer.analyzeFile(file);
}

void BioResynthAudioProcessor::loadImpulseResponse(const juce::File& file)
{
    if (!file.existsAsFile())
        return;
    engine.loadImpulseResponse(file);
    setStatusText("Loaded IR: " + file.getFileName());
}

void BioResynthAudioProcessor::toggleCapture()
{
    if (captureArmed.load(std::memory_order_acquire))
    {
        captureArmed.store(false, std::memory_order_release);
        setStatusText("Capture cancelled");
        return;
    }
    if (getTotalNumInputChannels() <= 0)
    {
        setStatusText("No audio input/sidechain active (enable Sidechain or use Load File)");
        return;
    }
    captureWritten.store(0, std::memory_order_release);
    captureReady.store(false, std::memory_order_release);
    captureArmed.store(true, std::memory_order_release);
    setStatusText("Capturing 3s audio input...");
}

void BioResynthAudioProcessor::triggerTestNote()
{
    engine.triggerTestNote();
}

float BioResynthAudioProcessor::getCaptureProgress() const noexcept
{
    if (captureTargetSamples <= 0)
        return 0.0f;
    return std::clamp(static_cast<float>(captureWritten.load(std::memory_order_acquire))
                          / static_cast<float>(captureTargetSamples),
                      0.0f, 1.0f);
}

juce::String BioResynthAudioProcessor::getStatusText() const
{
    const juce::ScopedLock sl(statusLock);
    return statusText;
}

void BioResynthAudioProcessor::setStatusText(const juce::String& text)
{
    const juce::ScopedLock sl(statusLock);
    statusText = text;
}

void BioResynthAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    auto root = std::make_unique<juce::XmlElement>("BioResynthState");
    root->setAttribute("stateVersion", 2);
    if (auto paramsXml = state.createXml())
        root->addChildElement(paramsXml.release());
    if (auto presetXml = presetBuffer.getActive().toXml())
        root->addChildElement(presetXml.release());
    copyXmlToBinary(*root, destData);
}

void BioResynthAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto root = getXmlFromBinary(data, sizeInBytes))
    {
        if (root->getIntAttribute("stateVersion", 1) < 2)
            return;

        if (auto* paramsXml = root->getChildByName(apvts.state.getType()))
            apvts.replaceState(juce::ValueTree::fromXml(*paramsXml));

        if (auto* presetXml = root->getChildByName("BioAnalysisPreset"))
        {
            bio::AnalysisPreset loaded;
            if (bio::AnalysisPreset::fromXml(*presetXml, loaded))
            {
                presetBuffer.getInactiveForWrite() = loaded;
                presetBuffer.publish();
                setStatusText("Ready (C3 = " + juce::String(loaded.baseFreqHz, 1) + " Hz)");
            }
        }
    }
}

juce::AudioProcessorEditor* BioResynthAudioProcessor::createEditor()
{
    return new BioResynthAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BioResynthAudioProcessor();
}
