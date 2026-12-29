#pragma once

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <array>
#include <complex>
#include <memory>
#include <vector>

namespace nsynth
{
// Single-cycle wavetable with half-octave mip levels.
// Level j keeps harmonics 1 .. harmonicsAt (j) (2048, 1448, 1024, 724, ..., 1). The oscillator
// reads the brightest level whose highest harmonic stays below maxHarmonicFraction() of the
// sample rate and fades into the next, darker level over the last kFadeOctaves before that
// limit, so the brightness never steps while the pitch moves. See docs/03-DSP-SPEC.md §2.1.
class MipWavetable
{
public:
    static constexpr int kTableSize = 4096;      // 4096-point single-cycle .ws6 format
    static constexpr int kNumLevels = 22;        // 2048, 1448, 1024, ..., 2, 1 harmonics
    static constexpr int kGuard = 3;             // extra points for 4-point interpolation
    static constexpr int kLevelStride = kTableSize + kGuard + 1; // 4100 (16-byte aligned stride)
    // Must stay below the smallest ratio between neighbouring levels (4 -> 3: 0.415 octave),
    // otherwise the fade would not be finished when the next level takes over.
    static constexpr double kFadeOctaves = 0.25;

    // Two neighbouring levels: `weight` of `level`, 1 - weight of the darker `level + 1`.
    struct Blend
    {
        int level { 0 };
        float weight { 1.0f };
    };

    // Builds all mip levels from complex harmonic amplitudes: real = cos part, imag = sin part.
    // harmonics[k] is harmonic k (index 0 = DC, ignored).
    void buildFromHarmonics (const std::vector<std::complex<float>>& harmonics, bool normalisePeak);

    // Builds from one raw cycle of kTableSize samples (FFT -> harmonics -> mip levels).
    void buildFromCycle (const float* cycle, int maxHarmonic, bool normalisePeak);

    // Highest harmonic frequency a level may hold, as a fraction of the sample rate. A harmonic
    // above fs/2 folds back to fs - f, which stays above 20 kHz up to (fs - 20 kHz) / fs.
    static double maxHarmonicFraction (double sampleRate) noexcept;
    static Blend blendForIncrement (double phaseIncrement, double maxHarmonicFraction) noexcept;
    static int harmonicsAt (int level) noexcept;

    // phase in [0, 1). Cubic Hermite interpolation.
    float read (int level, double phase) const noexcept;
    float read (const Blend& blend, double phase) const noexcept;

    const float* levelData (int level) const noexcept { return storage.data() + (size_t) level * kLevelStride; }
    int highestHarmonic (int level) const noexcept { return harmonicsAt (level); }

private:
    std::vector<float> storage; // contiguous flat slab: kNumLevels * kLevelStride floats
};

// Owns the classic DDS1 tables (sine/saw/square/triangle) and the 32 alternative
// waveforms (two groups of 16). Built off the audio thread.
class WaveBank
{
public:
    static constexpr int kNumAltWaves = 32;
    static constexpr int kAltMaxHarmonic = MipWavetable::kTableSize / 8; // band limit fs/8

    WaveBank();

    const MipWavetable& classic (int index) const noexcept { return classicTables[(size_t) index]; } // 0 sine..3 triangle
    const MipWavetable& alt (int index) const noexcept { return altTables[(size_t) juce::jlimit (0, kNumAltWaves - 1, index)]; }

    // Replaces one alternative waveform. cycle must hold kTableSize samples.
    void setAltCycle (int index, const float* cycle);
    const std::vector<float>& altCycle (int index) const { return altCycles[(size_t) index]; }

    // .ws6: headerless little-endian int16, 4096 points.
    static bool readWs6 (const juce::File& file, std::vector<float>& cycleOut, juce::String* error = nullptr);
    static bool writeWs6 (const juce::File& file, const std::vector<float>& cycle, juce::String* error = nullptr);
    // WAV/AIFF audio is interpreted as one periodic cycle, downmixed to mono,
    // resampled to kTableSize, DC-removed and peak-normalised.
    static bool readAudioCycle (const juce::File& file, std::vector<float>& cycleOut, juce::String* error = nullptr);
    // Serum/Vital-compatible multi-frame WAV wavetable import (e.g. 2048- or 4096-sample frames):
    // evenly extracts up to maxFrames (2..32) band-limited cycles into cyclesOut (each kTableSize).
    static bool readMultiFrameWavetable (const juce::File& file,
                                         std::vector<std::vector<float>>& cyclesOut,
                                         int frameSamples = 2048,
                                         int maxFrames = 16,
                                         juce::String* error = nullptr);
    // Imports multi-frame wavetable directly into consecutive alt slots [startSlot .. startSlot + loaded - 1].
    int importMultiFrameWavetable (const juce::File& file, int startSlot, int frameSamples = 2048,
                                   int maxFrames = 16, juce::String* error = nullptr);
    // FFT Spectral Harmonic + Shortest-Arc Phase Morph across numFrames (2..32) consecutive alt slots.
    bool buildSpectralMorphFrames (int startSlot, int numFrames,
                                   const std::vector<float>& cycleA,
                                   const std::vector<float>& cycleB);
    juce::ValueTree toValueTree() const;
    // Hash of the alternative waveforms as toValueTree() stores them: equal hashes = same saved content.
    uint64_t getContentHash() const noexcept;
    bool hasFactoryContent() const noexcept { return getContentHash() == factory()->getContentHash(); }
    // The shared bank with the built-in waveforms (built once, on first use).
    static std::shared_ptr<const WaveBank> factory();
    static bool isValidValueTree (const juce::ValueTree& state, juce::String* error = nullptr);
    bool restoreFromValueTree (const juce::ValueTree& state, juce::String* error = nullptr);

    // nSynth's built-in factory alternative waveforms, modelled on classic digital synths, and their names.
    static std::vector<float> makeFactoryAltCycle (int index);
    static const juce::StringArray& altWaveNames();

    // DDS1 classic cycles (0 sine, 1 saw, 2 square, 3 triangle) with analog-style shapes; DDS2 uses the same shapes.
    static std::vector<float> makeClassicCycle (int index);
    static constexpr double kRampCurve = 0.25;     // Analog saw: slightly convex capacitor ramp
    static constexpr double kSquareDroop = 0.06;   // Analog square: AC-coupled plateau droop
    static double analogRamp (double p) noexcept { return (1.0 - std::exp (-kRampCurve * p)) / (1.0 - std::exp (-kRampCurve)); }
    static double roundTriangle (double t) noexcept { return 1.5 * t - 0.5 * t * t * t; }


private:
    std::array<MipWavetable, 4> classicTables;
    std::array<MipWavetable, kNumAltWaves> altTables;
    std::array<std::vector<float>, kNumAltWaves> altCycles;
    std::array<uint64_t, kNumAltWaves> altHashes {};
};

using WaveBankPtr = std::shared_ptr<const WaveBank>;
} // namespace nsynth
