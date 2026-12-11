#pragma once

#include "AnalysisData.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace bio
{

struct SynthParams
{
    float bodySize = 0.5f;
    float temperature = 0.5f;
    float chaos = 0.25f;
    float pulseWidth = 0.5f;
    float noiseMix = 0.2f;
    float chorusDensity = 0.35f;
    float distance = 0.25f;
    float reverbMix = 0.22f;
    bool autoTrigger = false;
    float chance = 0.65f;
    float pulseFmDepth = 0.35f;
    float outputGainDb = -3.0f;
};

class BioSynthEngine
{
public:
    static constexpr int kWaveTableSize = 1024;
    static constexpr int kMaxDelaySamples = 8192;
    static constexpr int kChorusTaps = 6;
    static constexpr int kMaxVoices = 8;
    static constexpr int kRootMidiNoteC3 = 60; // Standard MIDI Middle C = C3 (1:1 original analyzed sound)

    void prepare(double newSampleRate, int maxBlockSize)
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
        invSampleRate = 1.0 / sampleRate;

        const auto safeBlock = static_cast<juce::uint32>(std::max(64, maxBlockSize));
        juce::dsp::ProcessSpec monoSpec{ sampleRate, safeBlock, 1 };
        juce::dsp::ProcessSpec stereoSpec{ sampleRate, safeBlock, 2 };

        coreSvf.prepare(monoSpec);
        coreSvf.setType(juce::dsp::StateVariableTPTFilterType::lowpass);
        coreSvf.setResonance(0.85f);

        for (auto& f : formantFilters)
        {
            f.prepare(monoSpec);
            f.setType(juce::dsp::StateVariableTPTFilterType::bandpass);
            f.setResonance(3.0f);
        }

        distanceLpL.prepare(monoSpec);
        distanceLpR.prepare(monoSpec);
        distanceLpL.setType(juce::dsp::StateVariableTPTFilterType::lowpass);
        distanceLpR.setType(juce::dsp::StateVariableTPTFilterType::lowpass);

        reverb.prepare(stereoSpec);
        convolution.prepare(stereoSpec);

        dryWetBuf.setSize(2, static_cast<int>(safeBlock) * 4, false, true, true);
        delayLine.fill(0.0f);
        delayWritePos = 0;

        resetState();
        cachedGeneration = 0;
    }

    void resetState() noexcept
    {
        for (auto& v : voices)
            v = Voice{};
        voiceCounter = 0;
        sustainPedalDown = false;
        pitchBendSemitones = 0.0f;
        driftState = 0.0f;
        jitterState = 0.0f;
        tiltState = 0.0f;
        autoCooldownSamples = 0;
        auditionRemainingSamples = 0;
        dropletActive = false;
        dropletEnv = 0.0f;
        dropletPhase = 0.0;
        coreSvf.reset();
        for (auto& f : formantFilters)
            f.reset();
        distanceLpL.reset();
        distanceLpR.reset();
        reverb.reset();
    }

    void loadImpulseResponse(const juce::File& file)
    {
        if (file.existsAsFile())
        {
            convolution.loadImpulseResponse(file,
                                            juce::dsp::Convolution::Stereo::yes,
                                            juce::dsp::Convolution::Trim::yes,
                                            0);
            irLoaded.store(true, std::memory_order_release);
        }
    }

    void triggerTestNote() noexcept
    {
        testTriggerPending.store(true, std::memory_order_release);
    }

    float getOutputPeak() const noexcept
    {
        return lastOutputPeak.load(std::memory_order_relaxed);
    }

    int getLastActiveMidiNote() const noexcept
    {
        return lastMidiNote.load(std::memory_order_relaxed);
    }

    void process(juce::AudioBuffer<float>& buffer,
                 const juce::MidiBuffer& midi,
                 const AnalysisPresetBuffer& presetBuf,
                 const SynthParams& params) noexcept
    {
        const int numSamples = buffer.getNumSamples();
        const int numChannels = buffer.getNumChannels();
        if (numSamples <= 0 || numChannels <= 0)
            return;

        const uint32_t gen = presetBuf.getGeneration();
        const AnalysisPreset& preset = presetBuf.getActive();
        if (gen != cachedGeneration)
        {
            rebuildWaveTable(preset);
            cachedGeneration = gen;
        }

        // Neutral center (0.50) reproduces 1:1 original analyzed f0, pulseRateHz, and macroDurationSec on C3 (MIDI 60)
        const float nyquistSafe = static_cast<float>(sampleRate) * 0.45f;
        const float bodyScale = std::pow(2.0f, 1.0f - 2.0f * params.bodySize);
        const float tempScale = std::pow(2.0f, (params.temperature - 0.5f) * 1.6f);
        const float baseF0 = std::clamp(preset.baseFreqHz * bodyScale, 30.0f, std::min(4500.0f, nyquistSafe * 0.5f));
        const float basePulseHz = std::clamp(preset.pulseRateHz * std::sqrt(bodyScale) * tempScale, 2.5f, 320.0f);
        const float macroDur = std::clamp(preset.macroDurationSec / std::max(0.25f, bodyScale), 0.10f, 8.0f);
        const float macroIncBase = static_cast<float>(invSampleRate / static_cast<double>(macroDur));

        if (testTriggerPending.exchange(false, std::memory_order_acq_rel))
        {
            noteOn(kRootMidiNoteC3, 0.9f, true);
            auditionRemainingSamples = std::max(static_cast<int>(sampleRate * 0.35),
                                                static_cast<int>(macroDur * static_cast<float>(sampleRate)));
        }

        const float subDepth = std::clamp(preset.subAmDepth * (0.4f + 1.4f * params.chaos), 0.0f, 1.0f);
        const float drive = 1.0f + 3.2f * params.chaos;
        const float driftCoeff = static_cast<float>(1.0 - std::exp(-2.0 * 3.14159265358979323846 * 3.2 * invSampleRate));
        const float jitterCoeff = static_cast<float>(1.0 - std::exp(-2.0 * 3.14159265358979323846 * 45.0 * invSampleRate));
        const float attackCoeff = static_cast<float>(1.0 - std::exp(-1.0 / (0.004 * sampleRate)));
        const float releaseCoeff = static_cast<float>(std::exp(-1.0 / (0.065 * sampleRate)));
        const float tiltAlpha = std::clamp(0.5f + (preset.noiseSlopeDb / 24.0f), 0.08f, 0.92f);

        coreSvf.setCutoffFrequency(std::clamp(baseF0 * (4.0f + 8.0f * (1.0f - params.distance)), 250.0f, std::min(16500.0f, nyquistSafe)));
        for (int i = 0; i < 3; ++i)
            formantFilters[static_cast<size_t>(i)].setCutoffFrequency(
                std::clamp(preset.formantHz[static_cast<size_t>(i)] * std::sqrt(bodyScale), 180.0f, std::min(11000.0f, nyquistSafe)));

        const float distCutoff = std::clamp(18000.0f * std::pow(0.06f, params.distance), 650.0f, std::min(18000.0f, nyquistSafe));
        distanceLpL.setCutoffFrequency(distCutoff);
        distanceLpR.setCutoffFrequency(distCutoff);

        juce::dsp::Reverb::Parameters revParams;
        revParams.roomSize = std::clamp(0.35f + 0.55f * params.distance, 0.0f, 1.0f);
        revParams.damping = std::clamp(0.25f + 0.6f * params.distance, 0.0f, 1.0f);
        revParams.width = std::clamp(1.0f - 0.55f * params.distance, 0.1f, 1.0f);
        revParams.wetLevel = 1.0f;
        revParams.dryLevel = 0.0f;
        reverb.setParameters(revParams);

        const float outputGain = std::pow(10.0f, params.outputGainDb / 20.0f);
        const float width = std::clamp(1.0f - 0.65f * params.distance, 0.15f, 1.0f);
        const float effectiveNoiseMix = std::clamp(0.30f * preset.noiseMix + 0.85f * params.noiseMix, 0.0f, 1.0f);

        auto midiIt = midi.cbegin();
        const auto midiEnd = midi.cend();

        float* outL = buffer.getWritePointer(0);
        float* outR = numChannels > 1 ? buffer.getWritePointer(1) : nullptr;

        constexpr float kTapMs[kChorusTaps] = { 6.5f, 11.2f, 17.8f, 23.4f, 31.1f, 39.7f };
        constexpr float kTapPan[kChorusTaps] = { -0.85f, 0.82f, -0.52f, 0.55f, -0.25f, 0.28f };
        constexpr float kTapRate[kChorusTaps] = { 0.41f, 0.53f, 0.67f, 0.79f, 0.91f, 1.07f };

        for (int s = 0; s < numSamples; ++s)
        {
            while (midiIt != midiEnd && ((*midiIt).samplePosition <= s || s == numSamples - 1))
            {
                handleMidiMessage((*midiIt).getMessage());
                ++midiIt;
            }

            if (auditionRemainingSamples > 0)
            {
                --auditionRemainingSamples;
                if (auditionRemainingSamples == 0)
                    releaseAuditionVoices();
            }

            bool anyHeld = false;
            bool anyActive = false;
            for (const auto& v : voices)
            {
                anyHeld = anyHeld || v.held;
                anyActive = anyActive || v.active;
            }

            // Optional generative Auto-Trigger mode (fires C3 phrase when no MIDI notes are held)
            if (params.autoTrigger && !anyHeld && !anyActive)
            {
                if (autoCooldownSamples <= 0)
                {
                    const float intervalSec = 1.0f / std::clamp(preset.onsetDensityHz * tempScale, 0.25f, 18.0f);
                    autoCooldownSamples = std::max(64, static_cast<int>(intervalSec * static_cast<float>(sampleRate) * (0.45f + 0.85f * nextUniform())));
                    if (nextUniform() <= params.chance)
                    {
                        noteOn(kRootMidiNoteC3, 0.85f, true);
                        auditionRemainingSamples = std::max(128, static_cast<int>(macroDur * static_cast<float>(sampleRate)));
                    }
                }
                else
                {
                    --autoCooldownSamples;
                }
            }

            // Organic synchronized drift (keeps pitch & pulse rate phase-locked)
            const float white = nextNoise();
            driftState += (white - driftState) * driftCoeff;
            jitterState += (nextNoise() - jitterState) * jitterCoeff;
            const float syncDrift = 1.0f + driftState * (0.03f + 0.14f * params.chaos);
            const float bendMult = std::pow(2.0f, pitchBendSemitones / 12.0f);

            float tonalSum = 0.0f;
            float totalVoiceEnv = 0.0f;
            int activeCount = 0;

            for (auto& v : voices)
            {
                if (!v.active)
                    continue;

                if (v.held || v.sustained)
                    v.envLevel += (1.0f - v.envLevel) * attackCoeff;
                else
                {
                    v.envLevel *= releaseCoeff;
                    if (v.envLevel < 1.0e-4f)
                    {
                        v.envLevel = 0.0f;
                        v.active = false;
                        continue;
                    }
                }

                ++activeCount;

                const float macroPos = static_cast<float>(std::clamp(v.macroPhase, 0.0, 1.0));
                const float rawMacroAmp = lookupCurve(preset.macroAmpCurve, macroPos);
                const float macroPitchMod = lookupCurve(preset.macroPitchCurve, macroPos);

                v.macroPhase += static_cast<double>(macroIncBase * syncDrift);
                if (v.macroPhase >= 1.0)
                    v.macroPhase -= std::floor(v.macroPhase); // seamless phrase loop while key is held

                // Scale pulse rate moderately with pitch transposition so C3 is exact 1:1 and higher notes articulate naturally
                const float notePulseScale = std::clamp(std::sqrt(v.pitchRatio), 0.5f, 2.5f);
                const float pPos = static_cast<float>(v.pulsePhase);
                const float pNarrow = lookupPulse(preset.pulseAmpTable[0], pPos);
                const float pWide = lookupPulse(preset.pulseAmpTable[1], pPos);
                const float pulseAmp = pNarrow + (pWide - pNarrow) * params.pulseWidth;
                const float pulseFm = lookupPulse(preset.pulseFreqTable, pPos) * params.pulseFmDepth;

                const float instPulseHz = std::clamp(basePulseHz * notePulseScale * syncDrift, 1.5f, 450.0f);
                v.pulsePhase += static_cast<double>(instPulseHz) * invSampleRate;
                if (v.pulsePhase >= 1.0)
                    v.pulsePhase -= std::floor(v.pulsePhase);

                const float pitchMult = v.pitchRatio * bendMult * std::pow(2.0f, macroPitchMod + pulseFm) * syncDrift;
                const float instF0 = std::clamp(baseF0 * pitchMult, 20.0f, nyquistSafe);

                v.oscPhase += static_cast<double>(instF0) * invSampleRate;
                if (v.oscPhase >= 1.0)
                    v.oscPhase -= std::floor(v.oscPhase);

                v.subPhase += static_cast<double>(instF0 * 0.5f) * invSampleRate;
                if (v.subPhase >= 1.0)
                    v.subPhase -= std::floor(v.subPhase);

                float jitterPhase = static_cast<float>(v.oscPhase) + jitterState * 0.06f * params.chaos;
                jitterPhase -= std::floor(jitterPhase);
                const float wave = lookupWaveTable(jitterPhase);
                const float subMod = 1.0f - subDepth * (0.5f - 0.5f * std::sin(6.28318530717958647692f * static_cast<float>(v.subPhase)));

                const float macroShape = 0.30f + 0.70f * rawMacroAmp;
                const float pulseShape = 0.18f + 0.82f * pulseAmp;
                const float voiceAmp = v.envLevel * v.velocity * macroShape * pulseShape;

                tonalSum += wave * subMod * voiceAmp;
                totalVoiceEnv += voiceAmp;
            }

            // Soft-clipping + resonant SVF on summed tonal core
            if (activeCount > 1)
                tonalSum /= std::sqrt(static_cast<float>(activeCount));
            float tonal = (activeCount > 0) ? coreSvf.processSample(0, std::tanh(tonalSum * drive)) : 0.0f;

            // Formant-filtered noise modulated by active voice envelope (silent when idle)
            float formantNoise = 0.0f;
            const float noiseEnv = std::clamp(totalVoiceEnv, 0.0f, 1.2f);
            if (noiseEnv > 1.0e-4f && effectiveNoiseMix > 0.001f)
            {
                const float nRaw = nextNoise();
                tiltState = tiltState * (1.0f - tiltAlpha) + nRaw * tiltAlpha;
                const float tilted = (preset.noiseSlopeDb < 0.0f) ? tiltState : (nRaw - 0.5f * tiltState);
                for (int f = 0; f < 3; ++f)
                    formantNoise += formantFilters[static_cast<size_t>(f)].processSample(0, tilted);
                formantNoise *= 0.38f * noiseEnv;
            }

            // Stochastic droplet chirp (only during active playback or auto-trigger)
            if (!dropletActive && params.chaos > 0.05f && (activeCount > 0 || params.autoTrigger))
            {
                const float prob = static_cast<float>(invSampleRate) * preset.onsetDensityHz * (0.15f + 1.1f * params.chaos);
                if (nextUniform() < prob)
                {
                    dropletActive = true;
                    dropletFreq = std::clamp(baseF0 * (1.8f + 2.4f * nextUniform()), 350.0f, std::min(5500.0f, nyquistSafe));
                    dropletEnv = 0.28f * (0.3f + 0.7f * params.chaos);
                    dropletPhase = 0.0;
                }
            }
            float dropletSample = 0.0f;
            if (dropletActive)
            {
                dropletSample = std::sin(6.28318530717958647692f * static_cast<float>(dropletPhase)) * dropletEnv;
                dropletPhase += static_cast<double>(dropletFreq) * invSampleRate;
                dropletFreq = std::min(dropletFreq * (1.0f + static_cast<float>(12.0 * invSampleRate)), nyquistSafe);
                dropletEnv *= std::exp(static_cast<float>(-48.0 * invSampleRate));
                if (dropletEnv < 1.0e-4f)
                    dropletActive = false;
            }

            const float monoVoice = tonal * (1.0f - 0.45f * effectiveNoiseMix)
                                  + formantNoise * effectiveNoiseMix
                                  + dropletSample;

            // 6-tap stacking chorus with Haas stereo spread
            delayLine[static_cast<size_t>(delayWritePos)] = monoVoice;
            float sumL = monoVoice;
            float sumR = monoVoice;

            if (params.chorusDensity > 0.001f)
            {
                const float tapGain = (params.chorusDensity / static_cast<float>(kChorusTaps)) * 1.35f;
                for (int t = 0; t < kChorusTaps; ++t)
                {
                    chorusLfo[static_cast<size_t>(t)] += static_cast<double>(kTapRate[t]) * invSampleRate;
                    if (chorusLfo[static_cast<size_t>(t)] >= 1.0)
                        chorusLfo[static_cast<size_t>(t)] -= 1.0;

                    const float modMs = 1.6f * std::sin(6.28318530717958647692f * static_cast<float>(chorusLfo[static_cast<size_t>(t)]));
                    const float delaySamp = std::clamp((kTapMs[t] + modMs) * 0.001f * static_cast<float>(sampleRate),
                                                       1.0f,
                                                       static_cast<float>(kMaxDelaySamples - 2));
                    float readPos = static_cast<float>(delayWritePos) - delaySamp;
                    if (readPos < 0.0f)
                        readPos += static_cast<float>(kMaxDelaySamples);

                    const int i0 = static_cast<int>(readPos) & (kMaxDelaySamples - 1);
                    const int i1 = (i0 + 1) & (kMaxDelaySamples - 1);
                    const float frac = readPos - std::floor(readPos);
                    const float tapVal = delayLine[static_cast<size_t>(i0)] * (1.0f - frac)
                                       + delayLine[static_cast<size_t>(i1)] * frac;

                    const float panL = 0.5f * (1.0f - kTapPan[t]);
                    const float panR = 0.5f * (1.0f + kTapPan[t]);
                    sumL += tapVal * tapGain * panL;
                    sumR += tapVal * tapGain * panR;
                }
            }
            delayWritePos = (delayWritePos + 1) & (kMaxDelaySamples - 1);

            // Distance damping & stereo width narrowing
            sumL = distanceLpL.processSample(0, sumL);
            sumR = distanceLpR.processSample(0, sumR);
            const float mid = 0.5f * (sumL + sumR);
            const float side = 0.5f * (sumL - sumR) * width;

            outL[s] = mid + side;
            if (outR != nullptr)
                outR[s] = mid - side;
        }

        // Reverb / optional Convolution send coupled with distance
        float blockPeak = 0.0f;
        const float wetAmount = std::clamp(params.reverbMix + 0.35f * params.distance, 0.0f, 0.92f);
        if (wetAmount > 0.001f && dryWetBuf.getNumSamples() >= numSamples)
        {
            dryWetBuf.copyFrom(0, 0, buffer, 0, 0, numSamples);
            dryWetBuf.copyFrom(1, 0, buffer, numChannels > 1 ? 1 : 0, 0, numSamples);

            juce::dsp::AudioBlock<float> wetBlock(dryWetBuf.getArrayOfWritePointers(), 2, static_cast<size_t>(numSamples));
            juce::dsp::ProcessContextReplacing<float> ctx(wetBlock);
            if (irLoaded.load(std::memory_order_acquire))
                convolution.process(ctx);
            else
                reverb.process(ctx);

            const float dryScale = (1.0f - 0.50f * wetAmount) * outputGain;
            const float wetScale = wetAmount * outputGain;
            const float* wL = dryWetBuf.getReadPointer(0);
            const float* wR = dryWetBuf.getReadPointer(1);

            for (int s = 0; s < numSamples; ++s)
            {
                const float yL = std::tanh(outL[s] * dryScale + wL[s] * wetScale);
                outL[s] = std::isfinite(yL) ? yL : 0.0f;
                blockPeak = std::max(blockPeak, std::abs(outL[s]));
                if (outR != nullptr)
                {
                    const float yR = std::tanh(outR[s] * dryScale + wR[s] * wetScale);
                    outR[s] = std::isfinite(yR) ? yR : 0.0f;
                    blockPeak = std::max(blockPeak, std::abs(outR[s]));
                }
            }
        }
        else
        {
            for (int s = 0; s < numSamples; ++s)
            {
                const float yL = std::tanh(outL[s] * outputGain);
                outL[s] = std::isfinite(yL) ? yL : 0.0f;
                blockPeak = std::max(blockPeak, std::abs(outL[s]));
                if (outR != nullptr)
                {
                    const float yR = std::tanh(outR[s] * outputGain);
                    outR[s] = std::isfinite(yR) ? yR : 0.0f;
                    blockPeak = std::max(blockPeak, std::abs(outR[s]));
                }
            }
        }

        const float prevPeak = lastOutputPeak.load(std::memory_order_relaxed);
        lastOutputPeak.store(std::max(blockPeak, prevPeak * 0.85f), std::memory_order_relaxed);
    }

private:
    struct Voice
    {
        bool active = false;
        bool held = false;
        bool sustained = false;
        bool isAudition = false;
        int midiNote = kRootMidiNoteC3;
        float velocity = 1.0f;
        float pitchRatio = 1.0f;
        float envLevel = 0.0f;
        double oscPhase = 0.0;
        double subPhase = 0.0;
        double pulsePhase = 0.0;
        double macroPhase = 0.0;
        uint64_t age = 0;
    };

    void handleMidiMessage(const juce::MidiMessage& msg) noexcept
    {
        if (msg.isNoteOn())
        {
            const float vel = std::clamp(static_cast<float>(msg.getFloatVelocity()), 0.15f, 1.0f);
            noteOn(msg.getNoteNumber(), vel, false);
        }
        else if (msg.isNoteOff())
        {
            noteOff(msg.getNoteNumber());
        }
        else if (msg.isPitchWheel())
        {
            const int pw = msg.getPitchWheelValue();
            pitchBendSemitones = (static_cast<float>(pw - 8192) / 8192.0f) * 2.0f;
        }
        else if (msg.isSustainPedalOn())
        {
            sustainPedalDown = true;
        }
        else if (msg.isSustainPedalOff())
        {
            sustainPedalDown = false;
            for (auto& v : voices)
                if (!v.held)
                    v.sustained = false;
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            sustainPedalDown = false;
            for (auto& v : voices)
            {
                v.held = false;
                v.sustained = false;
            }
        }
    }

    void noteOn(int midiNote, float velocity, bool audition) noexcept
    {
        Voice* chosen = nullptr;

        // 1. Retrigger same note if already active
        for (auto& v : voices)
        {
            if (v.active && v.midiNote == midiNote)
            {
                chosen = &v;
                break;
            }
        }
        // 2. Find free voice
        if (chosen == nullptr)
        {
            for (auto& v : voices)
            {
                if (!v.active)
                {
                    chosen = &v;
                    break;
                }
            }
        }
        // 3. Steal oldest releasing voice, or oldest held voice
        if (chosen == nullptr)
        {
            for (auto& v : voices)
                if (!v.held && (chosen == nullptr || v.age < chosen->age))
                    chosen = &v;
            if (chosen == nullptr)
            {
                chosen = &voices[0];
                for (auto& v : voices)
                    if (v.age < chosen->age)
                        chosen = &v;
            }
        }

        chosen->active = true;
        chosen->held = true;
        chosen->sustained = false;
        chosen->isAudition = audition;
        chosen->midiNote = midiNote;
        chosen->velocity = 0.35f + 0.65f * velocity;
        // Chromatic transposition referenced to C3 (MIDI Note 60 = 1.0x original analyzed sound)
        chosen->pitchRatio = std::pow(2.0f, static_cast<float>(midiNote - kRootMidiNoteC3) / 12.0f);
        chosen->macroPhase = 0.0;
        chosen->pulsePhase = 0.0;
        chosen->age = ++voiceCounter;

        lastMidiNote.store(midiNote, std::memory_order_relaxed);
    }

    void noteOff(int midiNote) noexcept
    {
        for (auto& v : voices)
        {
            if (v.active && v.held && v.midiNote == midiNote)
            {
                v.held = false;
                v.sustained = sustainPedalDown;
            }
        }
    }

    void releaseAuditionVoices() noexcept
    {
        for (auto& v : voices)
        {
            if (v.active && v.isAudition)
            {
                v.held = false;
                v.isAudition = false;
            }
        }
    }

    void rebuildWaveTable(const AnalysisPreset& preset) noexcept
    {
        constexpr float twoPi = 6.28318530717958647692f;
        float peak = 1.0e-6f;
        for (int i = 0; i < kWaveTableSize; ++i)
        {
            const float phase = static_cast<float>(i) / static_cast<float>(kWaveTableSize);
            float sum = 0.0f;
            for (int h = 0; h < AnalysisPreset::kNumHarmonics; ++h)
                sum += preset.harmonicAmps[static_cast<size_t>(h)] * std::sin(twoPi * static_cast<float>(h + 1) * phase);
            waveTable[static_cast<size_t>(i)] = sum;
            peak = std::max(peak, std::abs(sum));
        }
        const float inv = 1.0f / peak;
        for (float& v : waveTable)
            v *= inv;
    }

    float lookupWaveTable(float phase01) const noexcept
    {
        const float idxF = phase01 * static_cast<float>(kWaveTableSize);
        const int i0 = static_cast<int>(idxF) & (kWaveTableSize - 1);
        const int i1 = (i0 + 1) & (kWaveTableSize - 1);
        const float frac = idxF - std::floor(idxF);
        return waveTable[static_cast<size_t>(i0)] * (1.0f - frac)
             + waveTable[static_cast<size_t>(i1)] * frac;
    }

    static float lookupPulse(const std::array<float, AnalysisPreset::kPulseTableSize>& tbl, float phase01) noexcept
    {
        const float idxF = phase01 * static_cast<float>(AnalysisPreset::kPulseTableSize);
        const int i0 = static_cast<int>(idxF) & (AnalysisPreset::kPulseTableSize - 1);
        const int i1 = (i0 + 1) & (AnalysisPreset::kPulseTableSize - 1);
        const float frac = idxF - std::floor(idxF);
        return tbl[static_cast<size_t>(i0)] * (1.0f - frac)
             + tbl[static_cast<size_t>(i1)] * frac;
    }

    static float lookupCurve(const std::array<float, AnalysisPreset::kMacroCurveSize>& curve, float pos01) noexcept
    {
        const float clamped = std::clamp(pos01, 0.0f, 1.0f) * static_cast<float>(AnalysisPreset::kMacroCurveSize - 1);
        const int i0 = std::min(AnalysisPreset::kMacroCurveSize - 2, static_cast<int>(clamped));
        const float frac = clamped - static_cast<float>(i0);
        return curve[static_cast<size_t>(i0)] * (1.0f - frac)
             + curve[static_cast<size_t>(i0 + 1)] * frac;
    }

    uint32_t nextRng() noexcept
    {
        rngState ^= rngState << 13;
        rngState ^= rngState >> 17;
        rngState ^= rngState << 5;
        return rngState;
    }

    float nextUniform() noexcept
    {
        return static_cast<float>(nextRng() & 0x00FFFFFFu) / 16777216.0f;
    }

    float nextNoise() noexcept
    {
        return nextUniform() * 2.0f - 1.0f;
    }

    double sampleRate = 44100.0;
    double invSampleRate = 1.0 / 44100.0;
    uint32_t cachedGeneration = 0;
    uint32_t rngState = 0x13579BDFu;

    std::array<Voice, kMaxVoices> voices{};
    uint64_t voiceCounter = 0;
    bool sustainPedalDown = false;
    float pitchBendSemitones = 0.0f;

    std::array<float, kWaveTableSize> waveTable{};
    std::array<float, kMaxDelaySamples> delayLine{};
    std::array<double, kChorusTaps> chorusLfo{ 0.0, 0.17, 0.33, 0.51, 0.68, 0.84 };
    int delayWritePos = 0;

    float driftState = 0.0f;
    float jitterState = 0.0f;
    float tiltState = 0.0f;

    int autoCooldownSamples = 0;
    int auditionRemainingSamples = 0;
    bool dropletActive = false;
    float dropletFreq = 1200.0f;
    float dropletEnv = 0.0f;
    double dropletPhase = 0.0;

    juce::dsp::StateVariableTPTFilter<float> coreSvf;
    std::array<juce::dsp::StateVariableTPTFilter<float>, 3> formantFilters;
    juce::dsp::StateVariableTPTFilter<float> distanceLpL;
    juce::dsp::StateVariableTPTFilter<float> distanceLpR;
    juce::dsp::Reverb reverb;
    juce::dsp::Convolution convolution;
    std::atomic<bool> irLoaded{ false };
    std::atomic<bool> testTriggerPending{ false };
    std::atomic<float> lastOutputPeak{ 0.0f };
    std::atomic<int> lastMidiNote{ -1 };
    juce::AudioBuffer<float> dryWetBuf;
};

} // namespace bio
