#pragma once

#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace bio
{

struct AnalysisPreset
{
    static constexpr int kNumHarmonics = 16;
    static constexpr int kPulseTableSize = 256;
    static constexpr int kMacroCurveSize = 128;

    float baseFreqHz = 261.625565f;
    std::array<float, kNumHarmonics> harmonicAmps{};
    float subAmDepth = 0.25f;
    float pulseRateHz = 36.0f;
    std::array<std::array<float, kPulseTableSize>, 2> pulseAmpTable{};
    std::array<float, kPulseTableSize> pulseFreqTable{};
    std::array<float, kMacroCurveSize> macroAmpCurve{};
    std::array<float, kMacroCurveSize> macroPitchCurve{};
    float macroDurationSec = 0.75f;
    float noiseMix = 0.16f;
    float noiseSlopeDb = -4.5f;
    std::array<float, 3> formantHz{ 720.0f, 1680.0f, 3250.0f };
    float onsetDensityHz = 2.4f;

    static AnalysisPreset makeDefault()
    {
        AnalysisPreset p;
        constexpr float harmonics[kNumHarmonics] = {
            1.00f, 0.72f, 0.58f, 0.44f, 0.36f, 0.28f, 0.22f, 0.16f,
            0.13f, 0.10f, 0.08f, 0.06f, 0.05f, 0.04f, 0.03f, 0.02f
        };
        for (int i = 0; i < kNumHarmonics; ++i)
            p.harmonicAmps[static_cast<size_t>(i)] = harmonics[i];

        constexpr float pi = 3.14159265358979323846f;
        constexpr float twoPi = 6.28318530717958647692f;
        for (int i = 0; i < kPulseTableSize; ++i)
        {
            const float x = static_cast<float>(i) / static_cast<float>(kPulseTableSize);
            const float narrow = std::pow(std::sin(x * pi), 3.2f)
                               * std::exp(-2.2f * std::max(0.0f, x - 0.18f));
            const float wide = std::pow(std::sin(x * pi), 1.25f);
            p.pulseAmpTable[0][static_cast<size_t>(i)] = narrow;
            p.pulseAmpTable[1][static_cast<size_t>(i)] = wide;
            p.pulseFreqTable[static_cast<size_t>(i)] = 0.06f * std::sin(twoPi * x)
                                                     + 0.03f * (1.0f - 2.0f * x);
        }

        auto normalize = [](std::array<float, kPulseTableSize>& arr)
        {
            float peak = 1.0e-6f;
            for (float v : arr)
                peak = std::max(peak, std::abs(v));
            for (float& v : arr)
                v = std::clamp(v / peak, 0.0f, 1.0f);
        };
        normalize(p.pulseAmpTable[0]);
        normalize(p.pulseAmpTable[1]);

        for (int i = 0; i < kMacroCurveSize; ++i)
        {
            const float x = static_cast<float>(i) / static_cast<float>(kMacroCurveSize - 1);
            const float env = std::pow(std::sin(x * pi), 0.65f)
                            * (0.75f + 0.25f * std::sin(x * pi * 3.0f));
            p.macroAmpCurve[static_cast<size_t>(i)] = std::clamp(env, 0.0f, 1.0f);
            p.macroPitchCurve[static_cast<size_t>(i)] = 0.07f * std::sin(x * pi) - 0.04f * x;
        }
        return p;
    }

    void sanitize() noexcept
    {
        const auto fallback = makeDefault();
        auto cleanFloat = [](float v, float lo, float hi, float defVal) noexcept
        {
            return std::isfinite(v) ? std::clamp(v, lo, hi) : defVal;
        };

        baseFreqHz = cleanFloat(baseFreqHz, 40.0f, 3500.0f, fallback.baseFreqHz);
        subAmDepth = cleanFloat(subAmDepth, 0.0f, 1.0f, fallback.subAmDepth);
        pulseRateHz = cleanFloat(pulseRateHz, 4.0f, 260.0f, fallback.pulseRateHz);
        macroDurationSec = cleanFloat(macroDurationSec, 0.12f, 6.0f, fallback.macroDurationSec);
        noiseMix = cleanFloat(noiseMix, 0.0f, 0.85f, fallback.noiseMix);
        noiseSlopeDb = cleanFloat(noiseSlopeDb, -12.0f, 6.0f, fallback.noiseSlopeDb);
        onsetDensityHz = cleanFloat(onsetDensityHz, 0.25f, 20.0f, fallback.onsetDensityHz);

        for (size_t i = 0; i < 3; ++i)
            formantHz[i] = cleanFloat(formantHz[i], 200.0f, 8000.0f, fallback.formantHz[i]);

        float maxH = 0.0f;
        for (float& h : harmonicAmps)
        {
            h = cleanFloat(h, 0.0f, 1.0f, 0.0f);
            maxH = std::max(maxH, h);
        }
        if (maxH < 0.1f)
            harmonicAmps = fallback.harmonicAmps;
        else
            for (float& h : harmonicAmps)
                h /= maxH;

        for (size_t tbl = 0; tbl < 2; ++tbl)
        {
            float maxP = 0.0f;
            for (float& v : pulseAmpTable[tbl])
            {
                v = cleanFloat(v, 0.0f, 1.0f, 0.0f);
                maxP = std::max(maxP, v);
            }
            if (maxP < 0.1f)
                pulseAmpTable[tbl] = fallback.pulseAmpTable[tbl];
            else
                for (float& v : pulseAmpTable[tbl])
                    v /= maxP;
        }

        for (float& f : pulseFreqTable)
            f = cleanFloat(f, -0.5f, 0.5f, 0.0f);

        float maxM = 0.0f;
        for (float& m : macroAmpCurve)
        {
            m = cleanFloat(m, 0.0f, 1.0f, 0.0f);
            maxM = std::max(maxM, m);
        }
        if (maxM < 0.1f)
            macroAmpCurve = fallback.macroAmpCurve;
        else
            for (float& m : macroAmpCurve)
                m /= maxM;

        for (float& mp : macroPitchCurve)
            mp = cleanFloat(mp, -0.5f, 0.5f, 0.0f);
    }

    std::unique_ptr<juce::XmlElement> toXml() const
    {
        auto xml = std::make_unique<juce::XmlElement>("BioAnalysisPreset");
        xml->setAttribute("version", 2);
        juce::MemoryBlock block(this, sizeof(AnalysisPreset));
        xml->setAttribute("blob", block.toBase64Encoding());
        return xml;
    }

    static bool fromXml(const juce::XmlElement& xml, AnalysisPreset& out)
    {
        if (!xml.hasTagName("BioAnalysisPreset"))
            return false;
        if (xml.getIntAttribute("version", 0) < 2)
            return false;
        const auto encoded = xml.getStringAttribute("blob");
        if (encoded.isEmpty())
            return false;
        juce::MemoryBlock block;
        if (!block.fromBase64Encoding(encoded) || block.getSize() != sizeof(AnalysisPreset))
            return false;
        std::memcpy(&out, block.getData(), sizeof(AnalysisPreset));
        out.sanitize();
        return true;
    }
};

class AnalysisPresetBuffer
{
public:
    AnalysisPresetBuffer()
    {
        buffers[0] = AnalysisPreset::makeDefault();
        buffers[1] = buffers[0];
    }

    const AnalysisPreset& getActive() const noexcept
    {
        return buffers[static_cast<size_t>(activeIndex.load(std::memory_order_acquire))];
    }

    AnalysisPreset& getInactiveForWrite() noexcept
    {
        const int inactive = 1 - activeIndex.load(std::memory_order_relaxed);
        return buffers[static_cast<size_t>(inactive)];
    }

    void publish() noexcept
    {
        const int next = 1 - activeIndex.load(std::memory_order_relaxed);
        activeIndex.store(next, std::memory_order_release);
        generation.fetch_add(1, std::memory_order_release);
    }

    uint32_t getGeneration() const noexcept
    {
        return generation.load(std::memory_order_acquire);
    }

private:
    AnalysisPreset buffers[2];
    std::atomic<int> activeIndex{ 0 };
    std::atomic<uint32_t> generation{ 1 };
};

} // namespace bio
