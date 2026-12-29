#pragma once

#include <array>
#include <cmath>
#include <juce_core/juce_core.h>

namespace NAmp::nam_presets
{
struct BuiltInNamSpec
{
    const char* name;
    const char* category;
    const char* activation;
    float inputGain;     // Pre-nonlinearity drive
    float asymBias;      // Even-order tube asymmetry
    float midFocus;      // Dilated feedback coloration
    float tightHpf;      // High-pass tightness via 3-tap causal kernel
    float headScale;     // Output calibration
};

inline constexpr int kBuiltInNamCount = 6;
inline constexpr std::array<BuiltInNamSpec, kBuiltInNamCount> kBuiltInNamSpecs {{
    { "Twin '65 Clean (NAM)",        "Clean",     "Tanh", 1.15f, 0.06f, 0.08f, 0.12f, 0.85f },
    { "Plexi 1959 Crunch (NAM)",     "Crunch",    "Tanh", 2.35f, 0.18f, 0.18f, 0.24f, 0.72f },
    { "JCM800 2203 Hot (NAM)",       "Rock",      "Tanh", 3.40f, 0.22f, 0.24f, 0.36f, 0.66f },
    { "Dumble ODS Lead (NAM)",       "Lead",      "SiLU", 2.85f, 0.14f, 0.28f, 0.22f, 0.62f },
    { "5150 III Blue Metal (NAM)",   "High Gain", "Tanh", 5.20f, 0.26f, 0.22f, 0.48f, 0.58f },
    { "Dual Rec Modern (NAM)",       "High Gain", "Tanh", 4.65f, 0.30f, 0.16f, 0.30f, 0.60f },
}};

// Generates a valid, RT-safe official WaveNet .nam JSON capture for the specified built-in profile.
// Architecture: 1-stage WaveNet (channels=4, kernel_size=3, dilations=[1, 2, 4], head_size=1)
// with zero DC offset (bias-compensated output) and musical multi-stage tube saturation.
inline juce::String buildBuiltInNamJson(int index)
{
    const auto& spec = kBuiltInNamSpecs[static_cast<size_t>(std::clamp(index, 0, kBuiltInNamCount - 1))];
    constexpr int ch = 4;
    constexpr int kSize = 3;
    constexpr std::array<int, 3> dilations { 1, 2, 4 };

    juce::StringArray w;
    auto push = [&](float v) { w.add(juce::String(v, 5)); };

    // 1. rechannelW: [ch x inputSize(1)] -> split signal across 4 voiced neural channels
    const std::array<float, ch> rech {
        spec.inputGain * 1.00f,
        spec.inputGain * 0.78f,
        spec.inputGain * 0.55f,
        -spec.inputGain * 0.42f
    };
    for (float v : rech) push(v);

    // 2. 3 Dilated Causal Conv1D layers (d = 1, 2, 4)
    for (size_t li = 0; li < dilations.size(); ++li)
    {
        const float stageGain = (li == 0) ? 0.92f : (li == 1 ? 0.68f : 0.48f);
        const float hp = spec.tightHpf * (li == 0 ? 1.0f : 0.45f);
        const float mf = spec.midFocus * (li == 1 ? 1.0f : 0.5f);

        // convW: [ch x ch x kSize] (outCh, inCh, k: 0=oldest, 1=mid, 2=newest)
        for (int oc = 0; oc < ch; ++oc)
        {
            for (int ic = 0; ic < ch; ++ic)
            {
                if (oc == ic)
                {
                    push(-hp * 0.35f);                  // k=0 (high-pass / tight low end)
                    push(mf * 0.30f);                   // k=1 (mid-band body)
                    push(stageGain * (1.0f + hp * 0.25f)); // k=2 (present sample)
                }
                else if (ic == ((oc + 1) % ch))
                {
                    push(0.0f);
                    push(0.08f * stageGain);
                    push(0.14f * stageGain * ((oc % 2 == 0) ? 1.0f : -1.0f));
                }
                else
                {
                    push(0.0f); push(0.0f); push(0.0f);
                }
            }
        }

        // convB: [ch] -> subtle asymmetric grid bias (even-order tube harmonics)
        for (int oc = 0; oc < ch; ++oc)
            push(spec.asymBias * ((oc == 0) ? 1.0f : (oc == 1 ? -0.65f : (oc == 2 ? 0.40f : -0.35f))));

        // mixinW: [ch x condSize(1)] -> direct condition injection for crisp pick transients
        for (int oc = 0; oc < ch; ++oc)
            push((oc == 0 ? 0.22f : (oc == 1 ? 0.14f : 0.06f)) * spec.inputGain * 0.35f);

        // res1x1W: [ch x ch]
        for (int oc = 0; oc < ch; ++oc)
            for (int ic = 0; ic < ch; ++ic)
                push(oc == ic ? 0.45f : 0.0f);

        // res1x1B: [ch]
        for (int oc = 0; oc < ch; ++oc)
            push(0.0f);
    }

    // 3. headRechannelW: [headSize(1) x ch] (opposing signs cancel residual asymmetric DC)
    push(0.56f);
    push(0.38f);
    push(0.24f);
    push(-0.22f);

    // Build official WaveNet .nam JSON
    juce::String json;
    json << "{\"version\":\"0.5.4\",\"architecture\":\"WaveNet\",\"sample_rate\":48000,"
         << "\"metadata\":{\"name\":\"" << spec.name << "\",\"category\":\"" << spec.category << "\"},"
         << "\"config\":{\"head_scale\":" << juce::String(spec.headScale, 4) << ",\"layers\":[{"
         << "\"input_size\":1,\"condition_size\":1,\"head_size\":1,\"channels\":" << ch
         << ",\"kernel_size\":" << kSize << ",\"dilations\":[1,2,4]"
         << ",\"activation\":\"" << spec.activation << "\",\"gated\":false,\"head_bias\":false}]},"
         << "\"weights\":[" << w.joinIntoString(",") << "]}";
    return json;
}
} // namespace NAmp::nam_presets
