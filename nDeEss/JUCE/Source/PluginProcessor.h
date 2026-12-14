#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include "Parameters.h"
#include "NDeEssProcessor.h"
#include "PresetLibrary.h"

class NDeEssAudioProcessor : public juce::AudioProcessor
{
public:
    NDeEssAudioProcessor();
    ~NDeEssAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "nDeEss"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.025; }

    int getNumPrograms() override { return static_cast<int>(NDeEss::presets::kFactoryPresets.size()); }
    int getCurrentProgram() override { return currentPresetIndex; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    const NDeEss::Processor& getDsp() const noexcept { return dsp; }
    NDeEss::Processor& getDspMutable() noexcept { return dsp; }
    double getActiveSampleRate() const noexcept { return activeSampleRate; }

    // Presets
    juce::String getCurrentPresetName() const;
    bool savePresetToFile(const juce::File& file);
    bool loadPresetFromFile(const juce::File& file);

    // A/B Compare
    void selectSlot(bool slotB);
    void copyActiveToInactive();
    bool isSlotBActive() const noexcept { return slotBActive; }

private:
    juce::AudioProcessorValueTreeState apvts;
    juce::UndoManager undoManager;
    NDeEss::Processor dsp;
    double activeSampleRate { 48000.0 };

    int currentPresetIndex { 0 };
    juce::String customPresetName;

    bool slotBActive { false };
    juce::ValueTree slotAState;
    juce::ValueTree slotBState;
    nbundle::dsp::OutputSafetyGuard safetyGuard;
    nbundle::dsp::AsyncLatencyReporter latencyReporter { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NDeEssAudioProcessor)
};
