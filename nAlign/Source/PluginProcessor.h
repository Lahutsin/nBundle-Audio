#pragma once

#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "NBundleDsp.h"
#include "Parameters.h"
#include "NAlignProcessor.h"
#include "PresetLibrary.h"

class NAlignAudioProcessor : public juce::AudioProcessor,
                             private juce::AsyncUpdater
{
public:
    NAlignAudioProcessor();
    ~NAlignAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "nAlign"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.045; }

    int getNumPrograms() override { return static_cast<int>(NAlign::presets::kFactoryPresets.size()); }
    int getCurrentProgram() override { return currentPresetIndex; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    const NAlign::Processor& getDsp() const noexcept { return dsp; }
    double getActiveSampleRate() const noexcept { return activeSampleRate; }

    // Synchronous analysis / message-thread sync helpers (useful for offline tests & UI)
    void runAnalysisNow() { dsp.runAnalysisNow(); }
    void flushPendingAutoTrackToState();

    // Auto-Align & Auto-Phase triggers (message thread)
    void applyAutoAlign();
    void applyAutoPhase();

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
    void handleAsyncUpdate() override;
    int computeLatencySamples() const noexcept;

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState apvts;
    NAlign::Processor dsp;
    double activeSampleRate { 48000.0 };
    juce::AudioBuffer<float> scCopyBuffer;

    int currentPresetIndex { 0 };
    juce::String customPresetName;

    bool slotBActive { false };
    juce::ValueTree slotAState;
    juce::ValueTree slotBState;
    nbundle::dsp::OutputSafetyGuard safetyGuard;
    nbundle::dsp::AsyncLatencyReporter latencyReporter { *this };

    std::atomic<float> pendingAutoTrackMs { 0.0f };
    std::atomic<bool>  autoTrackUpdatePending { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NAlignAudioProcessor)
};
