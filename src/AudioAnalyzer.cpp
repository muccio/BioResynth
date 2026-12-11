#include "AudioAnalyzer.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numeric>

namespace bio
{

namespace
{
constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

float estimateYinF0(const float* frame, int size, double sampleRate, float minHz, float maxHz)
{
    const int minLag = std::max(2, static_cast<int>(sampleRate / maxHz));
    const int maxLag = std::min(size / 2 - 1, static_cast<int>(sampleRate / minHz));
    if (maxLag <= minLag)
        return 0.0f;

    std::vector<float> diff(static_cast<size_t>(maxLag + 1), 0.0f);
    for (int tau = 1; tau <= maxLag; ++tau)
    {
        float sum = 0.0f;
        const int limit = size - tau;
        for (int i = 0; i < limit; ++i)
        {
            const float d = frame[i] - frame[i + tau];
            sum += d * d;
        }
        diff[static_cast<size_t>(tau)] = sum;
    }

    std::vector<float> cmnd(static_cast<size_t>(maxLag + 1), 1.0f);
    float runningSum = 0.0f;
    for (int tau = 1; tau <= maxLag; ++tau)
    {
        runningSum += diff[static_cast<size_t>(tau)];
        cmnd[static_cast<size_t>(tau)] = (runningSum > 1.0e-12f)
            ? (diff[static_cast<size_t>(tau)] * static_cast<float>(tau) / runningSum)
            : 1.0f;
    }

    int bestTau = -1;
    for (int tau = minLag; tau <= maxLag; ++tau)
    {
        if (cmnd[static_cast<size_t>(tau)] < 0.22f)
        {
            while (tau + 1 <= maxLag && cmnd[static_cast<size_t>(tau + 1)] < cmnd[static_cast<size_t>(tau)])
                ++tau;
            bestTau = tau;
            break;
        }
    }

    if (bestTau < 0)
    {
        float bestVal = 1.0e9f;
        for (int tau = minLag; tau <= maxLag; ++tau)
        {
            if (cmnd[static_cast<size_t>(tau)] < bestVal)
            {
                bestVal = cmnd[static_cast<size_t>(tau)];
                bestTau = tau;
            }
        }
        if (bestVal > 0.65f || bestTau <= 0)
            return 0.0f;
    }

    float refinedTau = static_cast<float>(bestTau);
    if (bestTau > minLag && bestTau < maxLag)
    {
        const float y0 = cmnd[static_cast<size_t>(bestTau - 1)];
        const float y1 = cmnd[static_cast<size_t>(bestTau)];
        const float y2 = cmnd[static_cast<size_t>(bestTau + 1)];
        const float denom = 2.0f * (2.0f * y1 - y2 - y0);
        if (std::abs(denom) > 1.0e-6f)
            refinedTau += std::clamp((y0 - y2) / denom, -0.5f, 0.5f);
    }

    return static_cast<float>(sampleRate / static_cast<double>(refinedTau));
}

float sampleBinEnergy(const std::vector<float>& mag, double sampleRate, int fftSize, float freqHz)
{
    const int center = static_cast<int>(std::round(freqHz * static_cast<float>(fftSize) / static_cast<float>(sampleRate)));
    const int halfN = fftSize / 2;
    if (center <= 0 || center >= halfN)
        return 0.0f;
    float peak = 0.0f;
    for (int k = std::max(1, center - 2); k <= std::min(halfN - 1, center + 2); ++k)
        peak = std::max(peak, mag[static_cast<size_t>(k)]);
    return peak;
}
} // namespace

AudioAnalyzer::AudioAnalyzer(AnalysisPresetBuffer& targetBuffer)
    : juce::Thread("BioResynthAnalyzer"),
      presetBuffer(targetBuffer)
{
    formatManager.registerBasicFormats();
}

AudioAnalyzer::~AudioAnalyzer()
{
    stopThread(3000);
}

void AudioAnalyzer::setOnComplete(std::function<void(const juce::String&)> cb)
{
    onComplete = std::move(cb);
}

void AudioAnalyzer::analyzeFile(const juce::File& file)
{
    stopThread(1500);
    {
        const juce::ScopedLock sl(jobLock);
        pendingFile = file;
        pendingSamples.clear();
        pendingLabel = file.getFileName();
        pendingIsFile = true;
    }
    busy.store(true, std::memory_order_release);
    startThread();
}

void AudioAnalyzer::analyzeBuffer(std::vector<float>&& monoSamples, double sampleRate, const juce::String& label)
{
    stopThread(1500);
    {
        const juce::ScopedLock sl(jobLock);
        pendingFile = juce::File();
        pendingSamples = std::move(monoSamples);
        pendingSampleRate = sampleRate;
        pendingLabel = label;
        pendingIsFile = false;
    }
    busy.store(true, std::memory_order_release);
    startThread();
}

bool AudioAnalyzer::loadAudioFile(const juce::File& file, std::vector<float>& outMono, double& outSampleRate)
{
    std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return false;

    outSampleRate = reader->sampleRate > 0.0 ? reader->sampleRate : 44100.0;
    const int maxSamples = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, static_cast<juce::int64>(outSampleRate * 8.0)));
    const int numCh = static_cast<int>(std::max<unsigned int>(1u, reader->numChannels));

    juce::AudioBuffer<float> buf(numCh, maxSamples);
    if (!reader->read(&buf, 0, maxSamples, 0, true, true))
        return false;

    outMono.assign(static_cast<size_t>(maxSamples), 0.0f);
    const float invCh = 1.0f / static_cast<float>(numCh);
    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* src = buf.getReadPointer(ch);
        for (int i = 0; i < maxSamples; ++i)
            outMono[static_cast<size_t>(i)] += src[i] * invCh;
    }
    return true;
}

void AudioAnalyzer::run()
{
    juce::File file;
    std::vector<float> mono;
    double sr = 44100.0;
    juce::String label;
    bool isFile = false;

    {
        const juce::ScopedLock sl(jobLock);
        file = pendingFile;
        mono = std::move(pendingSamples);
        sr = pendingSampleRate;
        label = pendingLabel;
        isFile = pendingIsFile;
    }

    juce::String status;
    bool ok = true;
    if (isFile)
    {
        ok = loadAudioFile(file, mono, sr);
        if (!ok)
            status = "Failed to load: " + label;
    }

    if (ok && mono.size() < 512)
    {
        ok = false;
        status = "Audio too short";
    }

    if (ok)
    {
        float rawPeak = 0.0f;
        for (float s : mono)
            rawPeak = std::max(rawPeak, std::abs(s));
        if (rawPeak < 1.0e-4f)
        {
            ok = false;
            status = "No audio signal detected (check input/sidechain)";
        }
    }

    if (ok && !threadShouldExit())
    {
        auto& dst = presetBuffer.getInactiveForWrite();
        dst = AnalysisPreset::makeDefault();
        runPipeline(mono, sr, dst);
        dst.sanitize();
        const float rootHz = dst.baseFreqHz;
        presetBuffer.publish();
        status = "Ready (C3 = " + juce::String(rootHz, 1) + " Hz) - " + label;
    }

    busy.store(false, std::memory_order_release);

    if (onComplete)
    {
        auto cb = onComplete;
        juce::MessageManager::callAsync([cb, status]() { cb(status); });
    }
}

void AudioAnalyzer::runPipeline(const std::vector<float>& mono, double sampleRate, AnalysisPreset& out)
{
    const int rawN = static_cast<int>(mono.size());
    float peak = 1.0e-6f;
    for (float s : mono)
        peak = std::max(peak, std::abs(s));

    // Trim leading/trailing silence so playback starts immediately
    const float thresh = peak * 0.05f;
    int firstActive = 0;
    while (firstActive < rawN && std::abs(mono[static_cast<size_t>(firstActive)]) < thresh)
        ++firstActive;
    int lastActive = rawN - 1;
    while (lastActive > firstActive && std::abs(mono[static_cast<size_t>(lastActive)]) < thresh)
        --lastActive;

    const int pad = static_cast<int>(sampleRate * 0.01);
    const int trimStart = std::max(0, firstActive - pad);
    const int trimEnd = std::min(rawN, lastActive + pad + 1);
    const int n = (trimEnd - trimStart >= 512) ? (trimEnd - trimStart) : rawN;
    const int offset = (trimEnd - trimStart >= 512) ? trimStart : 0;

    std::vector<float> x(static_cast<size_t>(n));
    const float invPeak = 1.0f / peak;
    for (int i = 0; i < n; ++i)
        x[static_cast<size_t>(i)] = mono[static_cast<size_t>(offset + i)] * invPeak;

    out.macroDurationSec = std::clamp(static_cast<float>(n) / static_cast<float>(sampleRate), 0.12f, 6.0f);

    // a) Windowed YIN f0 tracking + harmonic spectrum + b) subharmonic ratio
    constexpr int fftOrder = 11;
    constexpr int fftSize = 1 << fftOrder;
    constexpr int hop = 512;
    juce::dsp::FFT realFft(fftOrder);

    std::vector<float> window(fftSize);
    for (int i = 0; i < fftSize; ++i)
        window[static_cast<size_t>(i)] = 0.5f - 0.5f * std::cos(kTwoPi * static_cast<float>(i) / static_cast<float>(fftSize - 1));

    std::vector<float> f0Track;
    std::vector<float> avgMag(fftSize / 2, 0.0f);
    std::array<float, AnalysisPreset::kNumHarmonics> harmSum{};
    float subRatioSum = 0.0f;
    int voicedFrames = 0;
    int totalFrames = 0;

    std::vector<float> frame(fftSize);
    std::vector<float> fftBuf(static_cast<size_t>(fftSize * 2), 0.0f);
    std::vector<float> mag(fftSize / 2, 0.0f);

    for (int start = 0; start + fftSize <= n; start += hop)
    {
        if (threadShouldExit())
            return;

        float energy = 0.0f;
        for (int i = 0; i < fftSize; ++i)
        {
            const float s = x[static_cast<size_t>(start + i)] * window[static_cast<size_t>(i)];
            frame[static_cast<size_t>(i)] = s;
            fftBuf[static_cast<size_t>(i)] = s;
            energy += s * s;
        }
        std::fill(fftBuf.begin() + fftSize, fftBuf.end(), 0.0f);

        realFft.performRealOnlyForwardTransform(fftBuf.data(), true);
        for (int k = 0; k < fftSize / 2; ++k)
        {
            const float re = fftBuf[static_cast<size_t>(2 * k)];
            const float im = fftBuf[static_cast<size_t>(2 * k + 1)];
            const float m = std::sqrt(re * re + im * im);
            mag[static_cast<size_t>(k)] = m;
            avgMag[static_cast<size_t>(k)] += m;
        }
        ++totalFrames;

        float f0 = 0.0f;
        if (energy > 1.0e-4f)
            f0 = estimateYinF0(frame.data(), fftSize, sampleRate, 55.0f, 3200.0f);
        f0Track.push_back(f0);

        if (f0 > 55.0f)
        {
            const float eFund = sampleBinEnergy(mag, sampleRate, fftSize, f0) + 1.0e-6f;
            for (int h = 0; h < AnalysisPreset::kNumHarmonics; ++h)
            {
                const float hf = f0 * static_cast<float>(h + 1);
                if (hf < static_cast<float>(sampleRate) * 0.45f)
                    harmSum[static_cast<size_t>(h)] += sampleBinEnergy(mag, sampleRate, fftSize, hf) / eFund;
            }
            const float eHalf = sampleBinEnergy(mag, sampleRate, fftSize, 0.5f * f0);
            const float eOneHalf = sampleBinEnergy(mag, sampleRate, fftSize, 1.5f * f0);
            subRatioSum += std::clamp((eHalf + eOneHalf) / (2.0f * eFund), 0.0f, 1.0f);
            ++voicedFrames;
        }
    }

    if (totalFrames > 0)
    {
        const float invF = 1.0f / static_cast<float>(totalFrames);
        for (float& m : avgMag)
            m *= invF;
    }

    std::vector<float> validF0;
    for (float f : f0Track)
        if (f > 55.0f)
            validF0.push_back(f);

    if (!validF0.empty())
    {
        std::nth_element(validF0.begin(), validF0.begin() + validF0.size() / 2, validF0.end());
        out.baseFreqHz = std::clamp(validF0[validF0.size() / 2], 60.0f, 3000.0f);
    }
    else
    {
        int peakBin = 2;
        for (int k = 2; k < fftSize / 2; ++k)
            if (avgMag[static_cast<size_t>(k)] > avgMag[static_cast<size_t>(peakBin)])
                peakBin = k;
        out.baseFreqHz = std::clamp(static_cast<float>(peakBin) * static_cast<float>(sampleRate) / static_cast<float>(fftSize), 60.0f, 3000.0f);
    }

    if (voicedFrames > 0)
    {
        float maxH = 1.0e-6f;
        for (int h = 0; h < AnalysisPreset::kNumHarmonics; ++h)
        {
            out.harmonicAmps[static_cast<size_t>(h)] = harmSum[static_cast<size_t>(h)] / static_cast<float>(voicedFrames);
            maxH = std::max(maxH, out.harmonicAmps[static_cast<size_t>(h)]);
        }
        for (float& v : out.harmonicAmps)
            v = std::clamp(v / maxH, 0.0f, 1.0f);
        out.subAmDepth = std::clamp(subRatioSum / static_cast<float>(voicedFrames), 0.0f, 1.0f);
    }

    // c) Analytic Hilbert envelope via complex FFT around dominant band
    int hilbOrder = 10;
    while ((1 << hilbOrder) < n && hilbOrder < 17)
        ++hilbOrder;
    const int hilbSize = 1 << hilbOrder;
    juce::dsp::FFT complexFft(hilbOrder);

    std::vector<std::complex<float>> timeIn(static_cast<size_t>(hilbSize), { 0.0f, 0.0f });
    std::vector<std::complex<float>> freqBuf(static_cast<size_t>(hilbSize), { 0.0f, 0.0f });
    const int copyLen = std::min(n, hilbSize);
    for (int i = 0; i < copyLen; ++i)
        timeIn[static_cast<size_t>(i)] = { x[static_cast<size_t>(i)], 0.0f };

    complexFft.perform(timeIn.data(), freqBuf.data(), false);

    const float bandLow = std::max(40.0f, out.baseFreqHz * 0.45f);
    const float bandHigh = std::min(static_cast<float>(sampleRate) * 0.46f, out.baseFreqHz * 10.0f);
    const int kLow = std::max(1, static_cast<int>(bandLow * static_cast<float>(hilbSize) / static_cast<float>(sampleRate)));
    const int kHigh = std::min(hilbSize / 2 - 1, static_cast<int>(bandHigh * static_cast<float>(hilbSize) / static_cast<float>(sampleRate)));

    freqBuf[0] = { 0.0f, 0.0f };
    for (int k = 1; k < hilbSize; ++k)
    {
        if (k >= kLow && k <= kHigh)
            freqBuf[static_cast<size_t>(k)] *= 2.0f;
        else
            freqBuf[static_cast<size_t>(k)] = { 0.0f, 0.0f };
    }

    complexFft.perform(freqBuf.data(), timeIn.data(), true);

    std::vector<float> hilbEnv(static_cast<size_t>(copyLen), 0.0f);
    for (int i = 0; i < copyLen; ++i)
        hilbEnv[static_cast<size_t>(i)] = std::abs(timeIn[static_cast<size_t>(i)]);

    // d) Decimated Hilbert envelope FFT -> pulseRateHz (5..250 Hz) & pulse tables
    const int decim = std::max(1, static_cast<int>(std::round(sampleRate / 1000.0)));
    const double envSr = sampleRate / static_cast<double>(decim);
    const int envLen = copyLen / decim;
    std::vector<float> decEnv(static_cast<size_t>(envLen), 0.0f);
    float envMean = 0.0f;
    for (int i = 0; i < envLen; ++i)
    {
        float acc = 0.0f;
        for (int j = 0; j < decim; ++j)
            acc += hilbEnv[static_cast<size_t>(i * decim + j)];
        decEnv[static_cast<size_t>(i)] = acc / static_cast<float>(decim);
        envMean += decEnv[static_cast<size_t>(i)];
    }
    if (envLen > 0)
        envMean /= static_cast<float>(envLen);

    constexpr int envFftOrder = 11;
    constexpr int envFftSize = 1 << envFftOrder;
    juce::dsp::FFT envFft(envFftOrder);
    std::vector<float> envSpec(static_cast<size_t>(envFftSize * 2), 0.0f);
    const int envCopy = std::min(envLen, envFftSize);
    for (int i = 0; i < envCopy; ++i)
    {
        const float w = 0.5f - 0.5f * std::cos(kTwoPi * static_cast<float>(i) / static_cast<float>(std::max(1, envCopy - 1)));
        envSpec[static_cast<size_t>(i)] = (decEnv[static_cast<size_t>(i)] - envMean) * w;
    }
    envFft.performRealOnlyForwardTransform(envSpec.data(), true);

    const int pMinBin = std::max(1, static_cast<int>(std::ceil(5.0 * static_cast<double>(envFftSize) / envSr)));
    const int pMaxBin = std::min(envFftSize / 2 - 1, static_cast<int>(std::floor(250.0 * static_cast<double>(envFftSize) / envSr)));
    int bestPulseBin = pMinBin;
    float bestPulseMag = -1.0f;
    for (int k = pMinBin; k <= pMaxBin; ++k)
    {
        const float re = envSpec[static_cast<size_t>(2 * k)];
        const float im = envSpec[static_cast<size_t>(2 * k + 1)];
        const float m = re * re + im * im;
        if (m > bestPulseMag)
        {
            bestPulseMag = m;
            bestPulseBin = k;
        }
    }
    out.pulseRateHz = std::clamp(static_cast<float>(bestPulseBin * envSr / static_cast<double>(envFftSize)), 5.0f, 250.0f);

    const float periodSamples = static_cast<float>(sampleRate) / out.pulseRateHz;
    const int numCycles = std::max(1, static_cast<int>(static_cast<float>(copyLen) / periodSamples));
    const int splitCycle = std::max(1, numCycles / 2);

    std::array<float, AnalysisPreset::kPulseTableSize> earlySum{};
    std::array<float, AnalysisPreset::kPulseTableSize> lateSum{};
    std::array<float, AnalysisPreset::kPulseTableSize> freqSum{};
    int earlyCount = 0;
    int lateCount = 0;

    for (int c = 0; c < numCycles; ++c)
    {
        const float cycleStart = static_cast<float>(c) * periodSamples;
        if (static_cast<int>(cycleStart + periodSamples) >= copyLen)
            break;

        auto& target = (c < splitCycle) ? earlySum : lateSum;
        if (c < splitCycle)
            ++earlyCount;
        else
            ++lateCount;

        for (int i = 0; i < AnalysisPreset::kPulseTableSize; ++i)
        {
            const float pos = cycleStart + (static_cast<float>(i) / static_cast<float>(AnalysisPreset::kPulseTableSize)) * periodSamples;
            const int idx0 = std::clamp(static_cast<int>(pos), 0, copyLen - 2);
            const float frac = pos - static_cast<float>(idx0);
            const float v = hilbEnv[static_cast<size_t>(idx0)] * (1.0f - frac)
                          + hilbEnv[static_cast<size_t>(idx0 + 1)] * frac;
            target[static_cast<size_t>(i)] += v;

            const auto z0 = timeIn[static_cast<size_t>(idx0)];
            const auto z1 = timeIn[static_cast<size_t>(idx0 + 1)];
            const float dPhase = std::arg(z1 * std::conj(z0));
            const float instHz = (dPhase / kTwoPi) * static_cast<float>(sampleRate);
            const float relDev = std::clamp((instHz - out.baseFreqHz) / std::max(40.0f, out.baseFreqHz), -0.5f, 0.5f);
            freqSum[static_cast<size_t>(i)] += relDev;
        }
    }

    auto normalizePulse = [](const std::array<float, AnalysisPreset::kPulseTableSize>& src,
                             int count,
                             std::array<float, AnalysisPreset::kPulseTableSize>& dst)
    {
        if (count <= 0)
            return;
        float minV = 1.0e9f;
        float maxV = -1.0e9f;
        for (int i = 0; i < AnalysisPreset::kPulseTableSize; ++i)
        {
            const float v = src[static_cast<size_t>(i)] / static_cast<float>(count);
            minV = std::min(minV, v);
            maxV = std::max(maxV, v);
        }
        const float span = std::max(1.0e-5f, maxV - minV);
        for (int i = 0; i < AnalysisPreset::kPulseTableSize; ++i)
            dst[static_cast<size_t>(i)] = std::clamp((src[static_cast<size_t>(i)] / static_cast<float>(count) - minV) / span, 0.0f, 1.0f);
    };

    if (earlyCount > 0 && lateCount > 0)
    {
        normalizePulse(earlySum, earlyCount, out.pulseAmpTable[0]);
        normalizePulse(lateSum, lateCount, out.pulseAmpTable[1]);
    }
    else if (earlyCount > 0)
    {
        normalizePulse(earlySum, earlyCount, out.pulseAmpTable[0]);
        out.pulseAmpTable[1] = out.pulseAmpTable[0];
    }

    const int totalCycles = earlyCount + lateCount;
    if (totalCycles > 0)
    {
        for (int i = 0; i < AnalysisPreset::kPulseTableSize; ++i)
            out.pulseFreqTable[static_cast<size_t>(i)] = std::clamp(freqSum[static_cast<size_t>(i)] / static_cast<float>(totalCycles), -0.5f, 0.5f);
    }

    // e) Macro amp & pitch curves, onset density, noise tilt, formants
    float maxRms = 1.0e-6f;
    for (int i = 0; i < AnalysisPreset::kMacroCurveSize; ++i)
    {
        const int s0 = (i * n) / AnalysisPreset::kMacroCurveSize;
        const int s1 = std::max(s0 + 1, ((i + 1) * n) / AnalysisPreset::kMacroCurveSize);
        float sumSq = 0.0f;
        for (int s = s0; s < std::min(s1, n); ++s)
            sumSq += x[static_cast<size_t>(s)] * x[static_cast<size_t>(s)];
        const float rms = std::sqrt(sumSq / static_cast<float>(std::max(1, s1 - s0)));
        out.macroAmpCurve[static_cast<size_t>(i)] = rms;
        maxRms = std::max(maxRms, rms);
    }
    int onsetCount = 0;
    bool above = false;
    for (int i = 0; i < AnalysisPreset::kMacroCurveSize; ++i)
    {
        out.macroAmpCurve[static_cast<size_t>(i)] /= maxRms;
        const float v = out.macroAmpCurve[static_cast<size_t>(i)];
        if (!above && v > 0.35f)
        {
            ++onsetCount;
            above = true;
        }
        else if (above && v < 0.2f)
        {
            above = false;
        }
    }
    out.onsetDensityHz = std::clamp(static_cast<float>(std::max(1, onsetCount)) / out.macroDurationSec, 0.25f, 20.0f);

    if (!f0Track.empty())
    {
        float lastF0 = out.baseFreqHz;
        for (int i = 0; i < AnalysisPreset::kMacroCurveSize; ++i)
        {
            const size_t idx = std::min(f0Track.size() - 1, (static_cast<size_t>(i) * f0Track.size()) / AnalysisPreset::kMacroCurveSize);
            if (f0Track[idx] > 55.0f)
                lastF0 = f0Track[idx];
            const float semiNorm = std::log2(std::max(10.0f, lastF0) / out.baseFreqHz);
            out.macroPitchCurve[static_cast<size_t>(i)] = std::clamp(semiNorm, -0.5f, 0.5f);
        }
    }

    // Spectral tilt (dB/octave) and top 3 resonant peaks (formants)
    double sumX = 0.0, sumY = 0.0, sumXX = 0.0, sumXY = 0.0;
    int regCount = 0;
    float totalSpec = 1.0e-6f;
    float highSpec = 0.0f;

    std::vector<float> smoothMag(fftSize / 2, 0.0f);
    for (int k = 2; k < fftSize / 2 - 2; ++k)
    {
        smoothMag[static_cast<size_t>(k)] = 0.2f * (avgMag[static_cast<size_t>(k - 2)]
                                                  + avgMag[static_cast<size_t>(k - 1)]
                                                  + avgMag[static_cast<size_t>(k)]
                                                  + avgMag[static_cast<size_t>(k + 1)]
                                                  + avgMag[static_cast<size_t>(k + 2)]);
        const float freq = static_cast<float>(k) * static_cast<float>(sampleRate) / static_cast<float>(fftSize);
        if (freq >= 200.0f && freq <= 10000.0f)
        {
            const double lx = std::log2(static_cast<double>(freq));
            const double ly = 20.0 * std::log10(static_cast<double>(smoothMag[static_cast<size_t>(k)]) + 1.0e-6);
            sumX += lx;
            sumY += ly;
            sumXX += lx * lx;
            sumXY += lx * ly;
            ++regCount;
        }
        totalSpec += avgMag[static_cast<size_t>(k)];
        if (freq > 2500.0f)
            highSpec += avgMag[static_cast<size_t>(k)];
    }

    if (regCount > 4)
    {
        const double denom = static_cast<double>(regCount) * sumXX - sumX * sumX;
        if (std::abs(denom) > 1.0e-6)
        {
            const double slope = (static_cast<double>(regCount) * sumXY - sumX * sumY) / denom;
            out.noiseSlopeDb = std::clamp(static_cast<float>(slope), -12.0f, 6.0f);
        }
    }
    out.noiseMix = std::clamp(highSpec / totalSpec, 0.05f, 0.75f);

    struct Peak { float freq; float amp; };
    std::vector<Peak> peaks;
    for (int k = 4; k < fftSize / 2 - 4; ++k)
    {
        const float m = smoothMag[static_cast<size_t>(k)];
        if (m > smoothMag[static_cast<size_t>(k - 1)] && m > smoothMag[static_cast<size_t>(k + 1)])
        {
            const float freq = static_cast<float>(k) * static_cast<float>(sampleRate) / static_cast<float>(fftSize);
            if (freq >= 250.0f && freq <= 7500.0f)
                peaks.push_back({ freq, m });
        }
    }
    std::sort(peaks.begin(), peaks.end(), [](const Peak& a, const Peak& b) { return a.amp > b.amp; });

    std::vector<float> chosen;
    for (const auto& pk : peaks)
    {
        bool farEnough = true;
        for (float existing : chosen)
            if (std::abs(existing - pk.freq) < 350.0f)
                farEnough = false;
        if (farEnough)
            chosen.push_back(pk.freq);
        if (chosen.size() == 3)
            break;
    }
    std::sort(chosen.begin(), chosen.end());
    for (size_t i = 0; i < chosen.size(); ++i)
        out.formantHz[i] = chosen[i];
}

} // namespace bio
