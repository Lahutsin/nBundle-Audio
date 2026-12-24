#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "NBundleDsp.h"
#include "Parameters.h"
#include "NConvProcessor.h"
#include "PresetLibrary.h"

class NConvAudioProcessor : public juce::AudioProcessor
{
public:
    NConvAudioProcessor();
    ~NConvAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "nConv"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return static_cast<int>(NConv::presets::kFactoryPresets.size()); }
    int getCurrentProgram() override { return currentPresetIndex; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    NConv::Processor& getDsp() noexcept { return dsp; }
    const NConv::Processor& getDsp() const noexcept { return dsp; }
    double getActiveSampleRate() const noexcept { return activeSampleRate; }

    // Custom IR (Slot A & Slot B)
    bool loadCustomIr(const juce::File& file, juce::String& errorOut, bool slotB = false);
    bool stepCustomIr(int delta, juce::String& errorOut, bool slotB = false);
    void selectBuiltInIr(int irBankIndex, bool slotB = false);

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

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState apvts;
    NConv::Processor dsp;
    double activeSampleRate { 48000.0 };
    int preparedBlockSize { 512 };

    int currentPresetIndex { 0 };
    juce::String customPresetName;

    bool slotBActive { false };
    juce::ValueTree slotAState;
    juce::ValueTree slotBState;
    nbundle::dsp::OutputSafetyGuard safetyGuard;
    nbundle::dsp::AsyncLatencyReporter latencyReporter { *this };
    juce::AudioBuffer<float> scScratch;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NConvAudioProcessor)
};
