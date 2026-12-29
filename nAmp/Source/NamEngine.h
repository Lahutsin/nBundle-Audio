#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>
#include <juce_core/juce_core.h>

namespace NAmp
{
// Self-contained, zero-dependency, RT-safe Native .nam (Neural Amp Modeler) Inference Engine.
// Supports both official NAM JSON architectures:
//   1. "LSTM"    (multi-layer LSTM + linear head)
//   2. "WaveNet" (multi-stage dilated causal Conv1D with residual/skip connections, optional gated activations & head_scale)
class NamModel
{
public:
    enum class Architecture { None = 0, Lstm, WaveNet };
    enum class Activation { Tanh = 0, ReLU, LeakyReLU, Sigmoid, SiLU };

    bool loadFromJsonString(const juce::String& displayName, const juce::String& jsonText, juce::String& errorOut)
    {
        juce::var parsed;
        const auto res = juce::JSON::parse(jsonText, parsed);
        if (res.failed() || !parsed.isObject())
        {
            errorOut = "Invalid .nam JSON: " + res.getErrorMessage();
            return false;
        }

        const auto* root = parsed.getDynamicObject();
        const juce::String archStr = root->getProperty("architecture").toString();
        const auto configVar = root->getProperty("config");
        const auto weightsVar = root->getProperty("weights");
        if (!configVar.isObject() || !weightsVar.isArray())
        {
            errorOut = ".nam missing config object or weights array.";
            return false;
        }

        const auto* wArr = weightsVar.getArray();
        std::vector<float> weights;
        weights.reserve(static_cast<size_t>(wArr->size()));
        for (const auto& v : *wArr)
            weights.push_back(static_cast<float>(v));

        name = displayName.isNotEmpty() ? displayName : "NAM Capture";
        if (root->hasProperty("sample_rate"))
            modelSampleRate = std::max(8000.0, static_cast<double>(root->getProperty("sample_rate")));
        if (auto* meta = root->getProperty("metadata").getDynamicObject())
        {
            if (meta->hasProperty("loudness"))
                loudnessDb = static_cast<float>(meta->getProperty("loudness"));
            if (meta->hasProperty("gain"))
                metadataGain = static_cast<float>(meta->getProperty("gain"));
        }

        if (archStr.equalsIgnoreCase("LSTM"))
            return initLstm(configVar.getDynamicObject(), weights, errorOut);
        if (archStr.equalsIgnoreCase("WaveNet"))
            return initWaveNet(configVar.getDynamicObject(), weights, errorOut);

        errorOut = "Unsupported .nam architecture: " + archStr;
        return false;
    }

    bool loadFromFile(const juce::File& file, juce::String& errorOut)
    {
        if (!file.existsAsFile())
        {
            errorOut = ".nam file does not exist.";
            return false;
        }
        return loadFromJsonString(file.getFileNameWithoutExtension(), file.loadFileAsString(), errorOut);
    }

    bool isValid() const noexcept { return arch != Architecture::None; }
    Architecture getArchitecture() const noexcept { return arch; }
    const juce::String& getName() const noexcept { return name; }
    double getModelSampleRate() const noexcept { return modelSampleRate; }

    void reset() noexcept
    {
        for (auto& ch : lstmState)
        {
            for (auto& h : ch.h) std::fill(h.begin(), h.end(), 0.0f);
            for (auto& c : ch.c) std::fill(c.begin(), c.end(), 0.0f);
        }
        for (auto& ch : wnState)
        {
            for (auto& st : ch.stages)
            {
                for (auto& layerBuf : st.dilatedRing)
                    std::fill(layerBuf.begin(), layerBuf.end(), 0.0f);
                std::fill(st.ringPos.begin(), st.ringPos.end(), 0);
            }
        }
    }

    // Real-time audio-thread single-sample inference (zero heap allocations, ch in {0, 1})
    inline float processSample(int ch, float x) noexcept
    {
        const size_t c = static_cast<size_t>(ch & 1);
        if (arch == Architecture::Lstm)
            return processLstmSample(c, x);
        if (arch == Architecture::WaveNet)
            return processWaveNetSample(c, x);
        return x;
    }

private:
    static Activation parseActivation(const juce::String& s) noexcept
    {
        if (s.equalsIgnoreCase("ReLU"))      return Activation::ReLU;
        if (s.equalsIgnoreCase("LeakyReLU")) return Activation::LeakyReLU;
        if (s.equalsIgnoreCase("Sigmoid"))   return Activation::Sigmoid;
        if (s.equalsIgnoreCase("SiLU") || s.equalsIgnoreCase("Swish")) return Activation::SiLU;
        return Activation::Tanh;
    }

    static inline float applyAct(Activation a, float x) noexcept
    {
        switch (a)
        {
            case Activation::ReLU:      return (x > 0.0f) ? x : 0.0f;
            case Activation::LeakyReLU: return (x > 0.0f) ? x : 0.01f * x;
            case Activation::Sigmoid:   return 1.0f / (1.0f + std::exp(-std::clamp(x, -20.0f, 20.0f)));
            case Activation::SiLU:      return x / (1.0f + std::exp(-std::clamp(x, -20.0f, 20.0f)));
            case Activation::Tanh:
            default:                    return std::tanh(std::clamp(x, -12.0f, 12.0f));
        }
    }

    // ---- LSTM Structures ----
    struct LstmLayerWeights
    {
        int inSize { 1 };
        int hidden { 1 };
        // Row-major w: [4*hidden x (inSize + hidden)], b: [4*hidden]
        // NAM LSTM gate order: i, f, g, o (PyTorch standard)
        std::vector<float> w;
        std::vector<float> b;
    };

    struct LstmChannelState
    {
        std::vector<std::vector<float>> h;
        std::vector<std::vector<float>> c;
        std::vector<float> scratchX;
        std::vector<float> scratchGates;
    };

    bool initLstm(const juce::DynamicObject* cfg, const std::vector<float>& weights, juce::String& errorOut)
    {
        const int numLayers = std::clamp(static_cast<int>(cfg->getProperty("num_layers")), 1, 8);
        const int hidden    = std::clamp(static_cast<int>(cfg->getProperty("hidden_size")), 1, 128);
        const int inputSize = cfg->hasProperty("input_size") ? std::max(1, static_cast<int>(cfg->getProperty("input_size"))) : 1;

        size_t pos = 0;
        auto take = [&](size_t n, std::vector<float>& dst) -> bool
        {
            if (pos + n > weights.size()) return false;
            dst.assign(weights.begin() + static_cast<ptrdiff_t>(pos),
                       weights.begin() + static_cast<ptrdiff_t>(pos + n));
            pos += n;
            return true;
        };

        lstmLayers.clear();
        lstmLayers.resize(static_cast<size_t>(numLayers));
        for (int l = 0; l < numLayers; ++l)
        {
            auto& lw = lstmLayers[static_cast<size_t>(l)];
            lw.inSize = (l == 0) ? inputSize : hidden;
            lw.hidden = hidden;
            const size_t cols = static_cast<size_t>(lw.inSize + hidden);
            const size_t rows = static_cast<size_t>(4 * hidden);
            if (!take(rows * cols, lw.w) || !take(rows, lw.b))
            {
                errorOut = "Truncated weights in NAM LSTM layer " + juce::String(l);
                return false;
            }
            // Also read initial h0/c0 if present in standard NAM weight layout (optional trailing state)
            if (pos + static_cast<size_t>(2 * hidden) + static_cast<size_t>(hidden + 1) <= weights.size())
                pos += static_cast<size_t>(2 * hidden);
        }

        if (!take(static_cast<size_t>(hidden), lstmHeadW) || pos >= weights.size())
        {
            errorOut = "Truncated NAM LSTM head weights.";
            return false;
        }
        lstmHeadB = weights[pos++];

        for (auto& st : lstmState)
        {
            st.h.assign(static_cast<size_t>(numLayers), std::vector<float>(static_cast<size_t>(hidden), 0.0f));
            st.c.assign(static_cast<size_t>(numLayers), std::vector<float>(static_cast<size_t>(hidden), 0.0f));
            st.scratchX.assign(static_cast<size_t>(std::max(inputSize, hidden) + hidden), 0.0f);
            st.scratchGates.assign(static_cast<size_t>(4 * hidden), 0.0f);
        }

        arch = Architecture::Lstm;
        return true;
    }

    inline float processLstmSample(size_t ch, float x) noexcept
    {
        auto& st = lstmState[ch];
        float inScalar = std::clamp(x, -8.0f, 8.0f);
        for (size_t l = 0; l < lstmLayers.size(); ++l)
        {
            const auto& lw = lstmLayers[l];
            const int H = lw.hidden;
            const int I = lw.inSize;
            const int C = I + H;

            if (l == 0)
            {
                st.scratchX[0] = inScalar;
                for (int k = 1; k < I; ++k) st.scratchX[static_cast<size_t>(k)] = 0.0f;
            }
            else
            {
                const auto& prevH = st.h[l - 1];
                std::copy(prevH.begin(), prevH.end(), st.scratchX.begin());
            }
            std::copy(st.h[l].begin(), st.h[l].end(), st.scratchX.begin() + I);

            const float* wPtr = lw.w.data();
            const float* xPtr = st.scratchX.data();
            for (int r = 0; r < 4 * H; ++r)
            {
                float acc = lw.b[static_cast<size_t>(r)];
                const float* row = wPtr + static_cast<size_t>(r * C);
                for (int j = 0; j < C; ++j)
                    acc += row[j] * xPtr[j];
                st.scratchGates[static_cast<size_t>(r)] = acc;
            }

            auto& hCur = st.h[l];
            auto& cCur = st.c[l];
            for (int k = 0; k < H; ++k)
            {
                const float iGate = applyAct(Activation::Sigmoid, st.scratchGates[static_cast<size_t>(k)]);
                const float fGate = applyAct(Activation::Sigmoid, st.scratchGates[static_cast<size_t>(H + k)]);
                const float gGate = std::tanh(std::clamp(st.scratchGates[static_cast<size_t>(2 * H + k)], -12.0f, 12.0f));
                const float oGate = applyAct(Activation::Sigmoid, st.scratchGates[static_cast<size_t>(3 * H + k)]);
                const float cNew  = fGate * cCur[static_cast<size_t>(k)] + iGate * gGate;
                cCur[static_cast<size_t>(k)] = cNew;
                hCur[static_cast<size_t>(k)] = oGate * std::tanh(std::clamp(cNew, -12.0f, 12.0f));
            }
        }

        const auto& lastH = st.h.back();
        float y = lstmHeadB;
        for (size_t k = 0; k < lstmHeadW.size(); ++k)
            y += lstmHeadW[k] * lastH[k];
        return std::isfinite(y) ? std::clamp(y, -8.0f, 8.0f) : 0.0f;
    }

    // ---- WaveNet Structures ----
    struct WaveNetLayer
    {
        int channels { 8 };
        int condSize { 1 };
        int kernelSize { 3 };
        int dilation { 1 };
        bool gated { false };
        Activation activation { Activation::Tanh };

        // convW: [outCh x channels x kernelSize] where outCh = gated ? 2*channels : channels
        std::vector<float> convW, convB;
        // inputMixinW: [outCh x condSize]
        std::vector<float> mixinW;
        // res1x1W: [channels x channels], res1x1B: [channels]
        std::vector<float> resW, resB;
    };

    struct WaveNetStage
    {
        int inputSize { 1 };
        int channels { 8 };
        int headSize { 8 };
        bool headBias { false };
        std::vector<float> rechannelW; // [channels x inputSize]
        std::vector<WaveNetLayer> layers;
        std::vector<float> headRechannelW; // [headSize x channels]
        std::vector<float> headRechannelB; // [headSize] if headBias
    };

    struct WaveNetStageState
    {
        // Per layer ring buffer storing interleaved channels: [ringLen * channels]
        std::vector<std::vector<float>> dilatedRing;
        std::vector<int> ringLen;
        std::vector<int> ringPos;
    };

    struct WaveNetChannelState
    {
        std::vector<WaveNetStageState> stages;
        std::vector<float> layerIn;
        std::vector<float> convOut;
        std::vector<float> actOut;
        std::vector<float> headSum;
    };

    bool initWaveNet(const juce::DynamicObject* cfg, const std::vector<float>& weights, juce::String& errorOut)
    {
        const auto layersVar = cfg->getProperty("layers");
        if (!layersVar.isArray() || layersVar.getArray()->isEmpty())
        {
            errorOut = "WaveNet config missing layers array.";
            return false;
        }
        wnHeadScale = cfg->hasProperty("head_scale") ? static_cast<float>(cfg->getProperty("head_scale")) : 1.0f;

        size_t pos = 0;
        auto take = [&](size_t n, std::vector<float>& dst) -> bool
        {
            if (pos + n > weights.size()) return false;
            dst.assign(weights.begin() + static_cast<ptrdiff_t>(pos),
                       weights.begin() + static_cast<ptrdiff_t>(pos + n));
            pos += n;
            return true;
        };

        wnStages.clear();
        int maxCh = 1;
        int maxHead = 1;

        for (const auto& stVar : *layersVar.getArray())
        {
            const auto* stObj = stVar.getDynamicObject();
            if (!stObj) continue;

            WaveNetStage st;
            st.inputSize = std::max(1, static_cast<int>(stObj->getProperty("input_size")));
            st.channels  = std::clamp(static_cast<int>(stObj->getProperty("channels")), 1, 64);
            st.headSize  = std::clamp(static_cast<int>(stObj->getProperty("head_size")), 1, 64);
            st.headBias  = static_cast<bool>(stObj->getProperty("head_bias"));
            const int condSize  = std::max(1, static_cast<int>(stObj->getProperty("condition_size")));
            const int kSize     = std::clamp(static_cast<int>(stObj->getProperty("kernel_size")), 1, 7);
            const bool gated    = static_cast<bool>(stObj->getProperty("gated"));
            const auto act      = parseActivation(stObj->getProperty("activation").toString());
            const auto* dilArr  = stObj->getProperty("dilations").getArray();
            if (!dilArr || dilArr->isEmpty())
            {
                errorOut = "WaveNet stage missing dilations.";
                return false;
            }

            maxCh   = std::max(maxCh, st.channels);
            maxHead = std::max(maxHead, st.headSize);

            if (!take(static_cast<size_t>(st.channels * st.inputSize), st.rechannelW))
            {
                errorOut = "Truncated WaveNet rechannel weights.";
                return false;
            }

            const int outCh = gated ? (2 * st.channels) : st.channels;
            for (const auto& dVar : *dilArr)
            {
                WaveNetLayer ly;
                ly.channels   = st.channels;
                ly.condSize   = condSize;
                ly.kernelSize = kSize;
                ly.dilation   = std::clamp(static_cast<int>(dVar), 1, 2048);
                ly.gated      = gated;
                ly.activation = act;

                if (!take(static_cast<size_t>(outCh * st.channels * kSize), ly.convW)
                    || !take(static_cast<size_t>(outCh), ly.convB)
                    || !take(static_cast<size_t>(outCh * condSize), ly.mixinW)
                    || !take(static_cast<size_t>(st.channels * st.channels), ly.resW)
                    || !take(static_cast<size_t>(st.channels), ly.resB))
                {
                    errorOut = "Truncated WaveNet layer weights.";
                    return false;
                }
                st.layers.push_back(std::move(ly));
            }

            if (!take(static_cast<size_t>(st.headSize * st.channels), st.headRechannelW))
            {
                errorOut = "Truncated WaveNet head_rechannel weights.";
                return false;
            }
            if (st.headBias && !take(static_cast<size_t>(st.headSize), st.headRechannelB))
            {
                errorOut = "Truncated WaveNet head_rechannel bias.";
                return false;
            }

            wnStages.push_back(std::move(st));
        }

        if (wnStages.empty())
        {
            errorOut = "WaveNet has zero stages.";
            return false;
        }

        for (auto& chSt : wnState)
        {
            chSt.stages.resize(wnStages.size());
            for (size_t s = 0; s < wnStages.size(); ++s)
            {
                const auto& st = wnStages[s];
                auto& dst = chSt.stages[s];
                dst.dilatedRing.resize(st.layers.size());
                dst.ringLen.resize(st.layers.size());
                dst.ringPos.assign(st.layers.size(), 0);
                for (size_t l = 0; l < st.layers.size(); ++l)
                {
                    const int len = st.layers[l].dilation * (st.layers[l].kernelSize - 1) + 2;
                    dst.ringLen[l] = len;
                    dst.dilatedRing[l].assign(static_cast<size_t>(len * st.channels), 0.0f);
                }
            }
            chSt.layerIn.assign(static_cast<size_t>(maxCh), 0.0f);
            chSt.convOut.assign(static_cast<size_t>(2 * maxCh), 0.0f);
            chSt.actOut.assign(static_cast<size_t>(maxCh), 0.0f);
            chSt.headSum.assign(static_cast<size_t>(maxHead), 0.0f);
        }

        arch = Architecture::WaveNet;
        return true;
    }

    inline float processWaveNetSample(size_t ch, float x) noexcept
    {
        auto& chSt = wnState[ch];
        const float cond = std::clamp(x, -8.0f, 8.0f);
        std::fill(chSt.headSum.begin(), chSt.headSum.end(), 0.0f);

        float stageInputScalar = cond;
        int prevHeadSize = 1;

        for (size_t s = 0; s < wnStages.size(); ++s)
        {
            const auto& st = wnStages[s];
            auto& stState = chSt.stages[s];
            const int C = st.channels;

            // Input rechanneling: [C x inputSize]
            if (s == 0 || st.inputSize == 1)
            {
                for (int c = 0; c < C; ++c)
                    chSt.layerIn[static_cast<size_t>(c)] = st.rechannelW[static_cast<size_t>(c * st.inputSize)] * stageInputScalar;
            }
            else
            {
                const int inN = std::min(st.inputSize, prevHeadSize);
                for (int c = 0; c < C; ++c)
                {
                    float acc = 0.0f;
                    const float* row = st.rechannelW.data() + static_cast<size_t>(c * st.inputSize);
                    for (int k = 0; k < inN; ++k)
                        acc += row[k] * chSt.headSum[static_cast<size_t>(k)];
                    chSt.layerIn[static_cast<size_t>(c)] = acc;
                }
            }

            // Dilated causal Conv1D layers with residual + skip accumulation
            for (size_t l = 0; l < st.layers.size(); ++l)
            {
                const auto& ly = st.layers[l];
                const int outCh = ly.gated ? (2 * C) : C;
                const int rLen = stState.ringLen[l];
                const int wp = stState.ringPos[l];
                float* ringBase = stState.dilatedRing[l].data();
                std::copy(chSt.layerIn.begin(), chSt.layerIn.begin() + C, ringBase + static_cast<size_t>(wp * C));

                for (int oc = 0; oc < outCh; ++oc)
                {
                    float acc = ly.convB[static_cast<size_t>(oc)]
                              + ly.mixinW[static_cast<size_t>(oc * ly.condSize)] * cond;
                    const float* wOc = ly.convW.data() + static_cast<size_t>(oc * C * ly.kernelSize);
                    for (int k = 0; k < ly.kernelSize; ++k)
                    {
                        // Causal tap: k = kernelSize-1 is current sample (delay 0), k = 0 is oldest
                        const int delay = (ly.kernelSize - 1 - k) * ly.dilation;
                        int rp = wp - delay;
                        if (rp < 0) rp += rLen;
                        const float* tap = ringBase + static_cast<size_t>(rp * C);
                        for (int ic = 0; ic < C; ++ic)
                            acc += wOc[static_cast<size_t>(ic * ly.kernelSize + k)] * tap[ic];
                    }
                    chSt.convOut[static_cast<size_t>(oc)] = acc;
                }

                stState.ringPos[l] = (wp + 1 >= rLen) ? 0 : (wp + 1);

                for (int c = 0; c < C; ++c)
                {
                    if (ly.gated)
                    {
                        const float a = applyAct(ly.activation, chSt.convOut[static_cast<size_t>(c)]);
                        const float g = applyAct(Activation::Sigmoid, chSt.convOut[static_cast<size_t>(C + c)]);
                        chSt.actOut[static_cast<size_t>(c)] = a * g;
                    }
                    else
                    {
                        chSt.actOut[static_cast<size_t>(c)] = applyAct(ly.activation, chSt.convOut[static_cast<size_t>(c)]);
                    }
                }

                // 1x1 residual projection + skip update
                for (int c = 0; c < C; ++c)
                {
                    float acc = ly.resB[static_cast<size_t>(c)];
                    const float* row = ly.resW.data() + static_cast<size_t>(c * C);
                    for (int ic = 0; ic < C; ++ic)
                        acc += row[ic] * chSt.actOut[static_cast<size_t>(ic)];
                    chSt.layerIn[static_cast<size_t>(c)] += acc;
                }
            }

            // Stage head rechanneling
            for (int hc = 0; hc < st.headSize; ++hc)
            {
                float acc = st.headBias ? st.headRechannelB[static_cast<size_t>(hc)] : 0.0f;
                const float* row = st.headRechannelW.data() + static_cast<size_t>(hc * C);
                for (int ic = 0; ic < C; ++ic)
                    acc += row[ic] * chSt.layerIn[static_cast<size_t>(ic)];
                chSt.headSum[static_cast<size_t>(hc)] += acc;
            }
            prevHeadSize = st.headSize;
            stageInputScalar = chSt.headSum[0];
        }

        const float y = chSt.headSum[0] * wnHeadScale;
        return std::isfinite(y) ? std::clamp(y, -8.0f, 8.0f) : 0.0f;
    }

    Architecture arch { Architecture::None };
    juce::String name;
    double modelSampleRate { 48000.0 };
    float loudnessDb { -18.0f };
    float metadataGain { 0.0f };

    // LSTM weights & per-channel state
    std::vector<LstmLayerWeights> lstmLayers;
    std::vector<float> lstmHeadW;
    float lstmHeadB { 0.0f };
    std::array<LstmChannelState, 2> lstmState;

    // WaveNet weights & per-channel state
    std::vector<WaveNetStage> wnStages;
    float wnHeadScale { 1.0f };
    std::array<WaveNetChannelState, 2> wnState;
};
} // namespace NAmp
