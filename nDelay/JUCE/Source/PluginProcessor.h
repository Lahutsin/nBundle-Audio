#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Parameters.h"
#include "NDelayProcessor.h"
#include "PresetLibrary.h"

class NDelayAudioProcessor : public juce::AudioProcessor,
                             private juce::AsyncUpdater
{
public:
    NDelayAudioProcessor();
    ~NDelayAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "nDelay"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 16.0; }

    int getNumPrograms() override { return static_cast<int>(NDelay::presets::kFactoryPresets.size()); }
    int getCurrentProgram() override { return currentPresetIndex; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    const NDelay::Processor& getDsp() const noexcept { return dsp; }
    NDelay::Processor& getDsp() noexcept { return dsp; }
    double getActiveSampleRate() const noexcept { return activeSampleRate; }

    // Looper / Sampler actions
    void triggerPad() noexcept { dsp.triggerPad(); }
    bool saveLoopToWav(const juce::File& file, bool trimmedOnly = false);
    bool loadLoopFromWav(const juce::File& file);

    // Presets
    juce::String getCurrentPresetName() const;
    bool savePresetToFile(const juce::File& file);
    bool loadPresetFromFile(const juce::File& file);

    // A/B Compare
    void selectSlot(bool slotB);
    void copyActiveToInactive();
    bool isSlotBActive() const noexcept { return slotBActive; }

private:
    void handleAsyncUpdate() override;

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState apvts;
    NDelay::Processor dsp;
    double activeSampleRate { 48000.0 };
    int preparedBlockSize { 512 };

    int currentPresetIndex { 0 };
    juce::String customPresetName;

    bool slotBActive { false };
    juce::ValueTree slotAState;
    juce::ValueTree slotBState;
    nbundle::dsp::OutputSafetyGuard safetyGuard;
    juce::AudioBuffer<float> scScratch;
    bool lastFootswitchDown { false };

    // Lock-free MIDI -> APVTS handoff (never mutate APVTS on audio thread!)
    std::atomic<bool>  midiPitchPending { false };
    std::atomic<float> midiPitchSt { 0.0f };
    std::atomic<int>   midiFreezeToggleCount { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NDelayAudioProcessor)
};
