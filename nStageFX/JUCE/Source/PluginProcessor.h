#pragma once

#include <array>
#include <atomic>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "NBundleDsp.h"
#include "Parameters.h"
#include "NStageFXProcessor.h"
#include "PresetLibrary.h"

class NStageFXAudioProcessor : public juce::AudioProcessor,
                               private juce::AsyncUpdater
{
public:
    static constexpr int kNumSnapshots = 4;

    NStageFXAudioProcessor();
    ~NStageFXAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "nStageFX"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.5; }

    int getNumPrograms() override { return static_cast<int>(NStageFX::presets::kFactoryPresets.size()); }
    int getCurrentProgram() override { return currentPresetIndex; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    NStageFX::Processor& getDsp() noexcept { return dsp; }
    const NStageFX::Processor& getDsp() const noexcept { return dsp; }
    double getActiveSampleRate() const noexcept { return activeSampleRate; }
    double getLastHostBpm() const noexcept { return lastHostBpm.load(std::memory_order_relaxed); }

    // Custom sample loading for Pad slots 0..3 (async background loader available so prepareToPlay never blocks)
    bool loadCustomSampleFromFile(int slotIndex, const juce::File& file);
    void loadCustomSampleAsync(int slotIndex, const juce::File& file);
    void clearCustomSampleSlot(int slotIndex);

    // 4 Performance Snapshots (S1..S4) with smooth parameter morphing
    void storeSnapshot(int index);
    void recallSnapshot(int index);
    int getActiveSnapshot() const noexcept { return activeSnapshot.load(std::memory_order_relaxed); }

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
    struct SnapshotData
    {
        bool valid { false };
        int macroMode { 3 };
        float macroAmount { 0.0f };
        float macroSub1 { 50.0f };
        float macroSub2 { 50.0f };
        bool macroFreeze { false };
        int bandMode { 0 };
        float bandLow { 0.0f };
        float bandMid { 0.0f };
        float bandHigh { 0.0f };
        float bandSub { 50.0f };
        float fxDuck { 25.0f };
        float buildWidth { 35.0f };
        float padPitch { 0.0f };
        float padDecay { 100.0f };
        float padTone { 0.0f };
    };

    void handleAsyncUpdate() override;
    void publishSnapshotsToDsp();
    void populateDefaultSnapshotsForPreset(int presetIdx);
    SnapshotData captureCurrentSnapshot() const;
    void applySnapshotInterpolated(const SnapshotData& from, const SnapshotData& to, float alpha);

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState apvts;
    NStageFX::Processor dsp;
    juce::AudioFormatManager formatManager;
    juce::ThreadPool sampleLoadPool { 1 };
    std::atomic<bool> shuttingDown { false };

    double activeSampleRate { 48000.0 };
    std::atomic<double> lastHostBpm { 128.0 };

    int currentPresetIndex { 0 };
    juce::String customPresetName;
    std::array<juce::String, 4> customSamplePaths;

    std::array<SnapshotData, kNumSnapshots> snapshots;
    std::atomic<int> activeSnapshot { 0 };

    bool slotBActive { false };
    juce::ValueTree slotAState;
    juce::ValueTree slotBState;
    nbundle::dsp::OutputSafetyGuard safetyGuard;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NStageFXAudioProcessor)
};
