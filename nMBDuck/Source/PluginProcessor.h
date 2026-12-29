#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "NBundleDsp.h"
#include "Parameters.h"
#include "DuckCurve.h"
#include "NMBDuckProcessor.h"
#include "PresetLibrary.h"

class NMBDuckAudioProcessor : public juce::AudioProcessor
{
public:
    NMBDuckAudioProcessor();
    ~NMBDuckAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "nMBDuck"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }

    int getNumPrograms() override { return static_cast<int>(NMBDuck::presets::kFactoryPresets.size()); }
    int getCurrentProgram() override { return currentPresetIndex; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    NMBDuck::DspProcessor& getDsp() noexcept { return dsp; }
    const NMBDuck::DspProcessor& getDsp() const noexcept { return dsp; }
    double getActiveSampleRate() const noexcept { return activeSampleRate; }

    // Per-band & per-bank editable breakpoint curves (thread-safe, wait-free publish to DSP)
    NMBDuck::DuckCurve getBandCurve(int bandIndex, int bankIndex = -1) const;
    void setBandCurve(int bandIndex, const NMBDuck::DuckCurve& curve, int bankIndex = -1);

    // Presets
    juce::String getCurrentPresetName() const;
    juce::String getCurrentPresetCategory() const;
    bool savePresetToFile(const juce::File& file);
    bool loadPresetFromFile(const juce::File& file);
    void initPreset();

    // A/B Compare
    void selectSlot(bool slotB);
    void copyActiveToInactive();
    bool isSlotBActive() const noexcept { return slotBActive; }

private:
    void publishAllCurvesToDsp();

    // undoManager MUST be declared BEFORE apvts for safe destruction order
    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState apvts;
    NMBDuck::DspProcessor dsp;
    double activeSampleRate { 48000.0 };

    mutable juce::SpinLock curvesLock;
    std::array<std::array<NMBDuck::DuckCurve, NMBDuck::kNumBands>, NMBDuck::kNumBanks> bankCurves;

    int currentPresetIndex { 0 };
    juce::String customPresetName;

    bool slotBActive { false };
    juce::ValueTree slotAState;
    juce::ValueTree slotBState;
    std::array<NMBDuck::DuckCurve, NMBDuck::kNumBands> slotACurves;
    std::array<NMBDuck::DuckCurve, NMBDuck::kNumBands> slotBCurves;

    nbundle::dsp::OutputSafetyGuard safetyGuard;
    nbundle::dsp::AsyncLatencyReporter latencyReporter { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NMBDuckAudioProcessor)
};
