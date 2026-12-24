#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "NBundleDsp.h"
#include "Parameters.h"
#include "NVerDelProcessor.h"
#include "PresetLibrary.h"

class NVerDelAudioProcessor : public juce::AudioProcessor
{
public:
    NVerDelAudioProcessor();
    ~NVerDelAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "nVerDel"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return static_cast<int>(NVerDel::presets::kFactoryPresets.size()); }
    int getCurrentProgram() override { return currentPresetIndex; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    const NVerDel::Processor& getDsp() const noexcept { return dsp; }
    double getActiveSampleRate() const noexcept { return activeSampleRate; }
    double getLastHostBpm() const noexcept { return lastHostBpm.load(std::memory_order_relaxed); }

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
    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState apvts;
    NVerDel::Processor dsp;
    double activeSampleRate { 48000.0 };
    int preparedBlockSize { 512 };
    std::atomic<double> lastHostBpm { 120.0 };

    int currentPresetIndex { 0 };
    juce::String customPresetName;

    bool slotBActive { false };
    juce::ValueTree slotAState;
    juce::ValueTree slotBState;
    nbundle::dsp::OutputSafetyGuard safetyGuard;
    juce::AudioBuffer<float> scScratch;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NVerDelAudioProcessor)
};
