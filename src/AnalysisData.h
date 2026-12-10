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

    float baseFreqHz = 285.0f;
    std::array<float, kNumHarmonics> harmonicAmps{};
    float subAmDepth = 0.28f;
    float pulseRateHz = 38.0f;
    std::array<std::array<float, kPulseTableSize>, 2> pulseAmpTable{};
    std::array<float, kPulseTableSize> pulseFreqTable{};
    std::array<float, kMacroCurveSize> macroAmpCurve{};
    std::array<float, kMacroCurveSize> macroPitchCurve{};
    float macroDurationSec = 0.65f;
    float noiseMix = 0.18f;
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

        constexpr float twoPi = 6.28318530717958647692f;
        for (int i = 0; i < kPulseTableSize; ++i)
        {
            const float x = static_cast<float>(i) / static_cast<float>(kPulseTableSize);
            const float narrow = std::pow(std::sin(x * 3.14159265358979323846f), 4.0f)
                               * std::exp(-2.8f * std::max(0.0f, x - 0.15f));
            const float wide = std::pow(std::sin(x * 3.14159265358979323846f), 1.35f);
            p.pulseAmpTable[0][static_cast<size_t>(i)] = narrow;
            p.pulseAmpTable[1][static_cast<size_t>(i)] = wide;
            p.pulseFreqTable[static_cast<size_t>(i)] = 0.08f * std::sin(twoPi * x)
                                                     + 0.04f * (1.0f - 2.0f * x);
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
            const float env = std::pow(std::sin(x * 3.14159265358979323846f), 0.75f)
                            * (0.72f + 0.28f * std::sin(x * 3.14159265358979323846f * 3.0f));
            p.macroAmpCurve[static_cast<size_t>(i)] = std::clamp(env, 0.0f, 1.0f);
            p.macroPitchCurve[static_cast<size_t>(i)] = 0.09f * std::sin(x * 3.14159265358979323846f)
                                                      - 0.06f * x;
        }
        return p;
    }

    std::unique_ptr<juce::XmlElement> toXml() const
    {
        auto xml = std::make_unique<juce::XmlElement>("BioAnalysisPreset");
        xml->setAttribute("version", 1);
        juce::MemoryBlock block(this, sizeof(AnalysisPreset));
        xml->setAttribute("blob", block.toBase64Encoding());
        return xml;
    }

    static bool fromXml(const juce::XmlElement& xml, AnalysisPreset& out)
    {
        if (!xml.hasTagName("BioAnalysisPreset"))
            return false;
        const auto encoded = xml.getStringAttribute("blob");
        if (encoded.isEmpty())
            return false;
        juce::MemoryBlock block;
        if (!block.fromBase64Encoding(encoded) || block.getSize() != sizeof(AnalysisPreset))
            return false;
        std::memcpy(&out, block.getData(), sizeof(AnalysisPreset));
        return std::isfinite(out.baseFreqHz) && out.baseFreqHz > 10.0f;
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
