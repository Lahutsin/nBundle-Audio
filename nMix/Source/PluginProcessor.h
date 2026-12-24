#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "Parameters.h"
#include "GenreTargets.h"
#include "MixBusHub.h"
#include "NMixProcessor.h"
#include "NBundleDsp.h"

class NMixAudioProcessor : public juce::AudioProcessor
{
public:
    NMixAudioProcessor();
    ~NMixAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    void updateTrackProperties(const TrackProperties& properties) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "nMix"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 1.5; }

    int getNumPrograms() override { return static_cast<int>(NMix::kFactoryPresets.size()); }
    int getCurrentProgram() override { return currentPresetIndex; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    NMix::MixBusHub& getHub() noexcept { return *sharedHub; }
    std::shared_ptr<NMix::MixTrackSlot> getMySlot() const noexcept { return mySlot; }
    int getMyTrackId() const noexcept { return mySlot ? mySlot->id : 0; }
    NMix::NMixProcessor& getDsp() noexcept { return dsp; }
    NMix::LocalMeters getMeters() const { return dsp.getMeters(); }
    double getActiveSampleRate() const noexcept { return activeSampleRate; }

    // Programmatic helper for tests & UI
    void setCustomTrackName(const juce::String& name);
    juce::String getCustomTrackName() const;
    void pushLocalApvtsToSlot();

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
    void applyTrackControlStateToApvts(const NMix::TrackControlState& s);

    // Order guaranteed: sharedHub & undoManager declared BEFORE apvts!
    juce::SharedResourcePointer<NMix::MixBusHub> sharedHub;
    std::shared_ptr<NMix::MixTrackSlot> mySlot;
    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState apvts;

    NMix::NMixProcessor dsp;
    double activeSampleRate { 48000.0 };
    juce::String customTrackName;

    int currentPresetIndex { 0 };
    juce::String customPresetName;
    bool slotBActive { false };
    juce::ValueTree slotAState;
    juce::ValueTree slotBState;

    nbundle::dsp::OutputSafetyGuard safetyGuard;
    nbundle::dsp::AsyncLatencyReporter latencyReporter { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NMixAudioProcessor)
};
