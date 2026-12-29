#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "NBundleDsp.h"
#include "Parameters.h"
#include "NAmpProcessor.h"
#include "PresetLibrary.h"

class NAmpAudioProcessor : public juce::AudioProcessor
{
public:
    NAmpAudioProcessor();
    ~NAmpAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "nAmp"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.6; }

    int getNumPrograms() override { return static_cast<int>(NAmp::presets::kFactoryPresets.size()); }
    int getCurrentProgram() override { return currentPresetIndex; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    NAmp::Processor& getDsp() noexcept { return dsp; }
    const NAmp::Processor& getDsp() const noexcept { return dsp; }
    double getActiveSampleRate() const noexcept { return activeSampleRate; }

    // Custom WAV IR (Cab A & Cab B) & Native .nam Neural Amp Loader
    bool loadCustomIr(const juce::File& file, juce::String& errorOut, bool slotB = false);
    void selectBuiltInCab(int cabIndex, bool slotB = false);
    bool loadNamFile(const juce::File& file, juce::String& errorOut);
    bool loadBuiltInNamPreset(int index, juce::String& errorOut);
    void clearNamModel();
    juce::String getLoadedNamPath() const noexcept { return loadedNamPath; }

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
    juce::ValueTree captureFullSlotState();
    void restoreFullSlotState(const juce::ValueTree& state);

    // undoManager MUST be declared BEFORE apvts!
    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState apvts;
    NAmp::Processor dsp;
    double activeSampleRate { 48000.0 };
    int preparedBlockSize { 512 };

    int currentPresetIndex { 0 };
    juce::String customPresetName;
    juce::String loadedNamPath;

    bool slotBActive { false };
    juce::ValueTree slotAState;
    juce::ValueTree slotBState;

    nbundle::dsp::OutputSafetyGuard safetyGuard;
    nbundle::dsp::AsyncLatencyReporter latencyReporter { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NAmpAudioProcessor)
};
