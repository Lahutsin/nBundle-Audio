#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "NBundleDsp.h"
#include "Parameters.h"
#include "PresetLibrary.h"
#include "PluginHostChain.h"
#include "PhaseEngine.h"

class NPhaseAudioProcessor : public juce::AudioProcessor
{
public:
    NPhaseAudioProcessor();
    ~NPhaseAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "nPhase"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.25; }

    int getNumPrograms() override { return static_cast<int>(NPhase::presets::kFactoryPresets.size()); }
    int getCurrentProgram() override { return currentPresetIndex; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    NPhase::PluginHostChain& getHostChain() noexcept { return hostChain; }
    const NPhase::PluginHostChain& getHostChain() const noexcept { return hostChain; }
    NPhase::PhaseEngine& getPhaseEngine() noexcept { return phaseEngine; }
    const NPhase::PhaseEngine& getPhaseEngine() const noexcept { return phaseEngine; }
    double getActiveSampleRate() const noexcept { return activeSampleRate; }

    // Calibration & measurement actions
    void triggerCalibration() noexcept { phaseEngine.triggerCalibration(); }
    void resetMeasurement() { phaseEngine.resetMeasurement(); }
    void notifyChainModified();
    void collectGarbage();
    bool runCalibrationSync() { return phaseEngine.runCalibrationSync(hostChain, apvts); }
    void runAnalysisNow() { phaseEngine.runAnalysisNow(); }

    // Presets
    juce::String getCurrentPresetName() const;
    juce::String getCurrentPresetCategory() const;
    bool savePresetToFile(const juce::File& file);
    bool loadPresetFromFile(const juce::File& file);
    void initPreset();

    // A/B Compare (linearizer settings)
    void selectSlot(bool slotB);
    void copyActiveToInactive();
    bool isSlotBActive() const noexcept { return slotBActive; }

private:
    int computeLatencySamples() const noexcept;

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState apvts;
    NPhase::PluginHostChain hostChain;
    NPhase::PhaseEngine phaseEngine;
    double activeSampleRate { 48000.0 };
    juce::AudioBuffer<float> scCopyBuffer;

    int currentPresetIndex { 0 };
    juce::String customPresetName;

    bool slotBActive { false };
    juce::ValueTree slotAState;
    juce::ValueTree slotBState;
    nbundle::dsp::OutputSafetyGuard safetyGuard;
    nbundle::dsp::AsyncLatencyReporter latencyReporter { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NPhaseAudioProcessor)
};
