#pragma once

#include <atomic>
#include <memory>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "NBundleDsp.h"
#include "Parameters.h"
#include "PresetLibrary.h"
#include "AlignGroupHub.h"
#include "NAlignMixProcessor.h"

class NAlignMixAudioProcessor : public juce::AudioProcessor,
                                private juce::AsyncUpdater,
                                private juce::AudioProcessorValueTreeState::Listener
{
public:
    NAlignMixAudioProcessor();
    ~NAlignMixAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    void updateTrackProperties(const TrackProperties& properties) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "nAlignMix"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.06; }

    int getNumPrograms() override { return static_cast<int>(NAlignMix::presets::kFactoryPresets.size()); }
    int getCurrentProgram() override { return currentPresetIndex; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    const NAlignMix::DspProcessor& getDsp() const noexcept { return dsp; }
    NAlignMix::AlignGroupHub& getHub() noexcept { return *sharedHub; }
    const NAlignMix::AlignGroupHub& getHub() const noexcept { return *sharedHub; }
    uint64_t getTrackId() const noexcept { return hubChannel ? hubChannel->id : 0; }
    double getActiveSampleRate() const noexcept { return activeSampleRate; }

    // Track identity & group coordination
    void setTrackName(const juce::String& name, bool userEdited = false);
    juce::String getTrackName() const;
    int getCurrentGroupIndex() const noexcept;
    void syncGroupMembership();
    void makeThisTrackReference();
    void setGroupReference(uint64_t trackId);
    void triggerAlignGroup();
    void resetGroup();

    // Synchronous helpers for offline tests
    bool solveGroupSync();
    void applyPendingSolutionNow();

    NAlignMix::TrackSolution getLatestSolutionSnapshot() const;
    NAlignMix::GroupStatusSnapshot getGroupStatus() const;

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
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    NAlignMix::SolveConfig buildSolveConfig() const noexcept;

    juce::SharedResourcePointer<NAlignMix::AlignGroupHub> sharedHub;
    std::shared_ptr<NAlignMix::TrackChannel> hubChannel;

    juce::AudioProcessorValueTreeState apvts;
    juce::UndoManager undoManager;
    NAlignMix::DspProcessor dsp;
    double activeSampleRate { 48000.0 };

    int lastSyncedGroup { 0 };
    bool userRenamedTrack { false };
    std::atomic<uint64_t> lastAppliedSolutionSerial { 0 };

    int currentPresetIndex { 0 };
    juce::String customPresetName;

    bool slotBActive { false };
    juce::ValueTree slotAState;
    juce::ValueTree slotBState;
    nbundle::dsp::OutputSafetyGuard safetyGuard;
    nbundle::dsp::AsyncLatencyReporter latencyReporter { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NAlignMixAudioProcessor)
};
