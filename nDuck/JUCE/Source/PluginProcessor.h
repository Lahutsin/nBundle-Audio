#pragma once

#include <array>
#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include "DuckCurve.h"
#include "DuckEngine.h"
#include "Parameters.h"
#include "NBundleDsp.h"

class NDuckAudioProcessor : public juce::AudioProcessor,
                            public juce::ChangeBroadcaster,
                            private juce::AudioProcessorValueTreeState::Listener
{
public:
    NDuckAudioProcessor();
    ~NDuckAudioProcessor() override;

    //==============================================================================
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "nDuck"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    //==============================================================================
    // Message-thread API used by the editor.
    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }
    float getParam(const char* id) const noexcept { return apvts.getRawParameterValue(id)->load(); }
    void setParam(const char* id, float plainValue);

    const NDuck::DuckCurve& getCurve() const noexcept { return curve; }
    void setCurve(const NDuck::DuckCurve& newCurve, bool markDirty, bool notify);


    juce::String getCurrentPresetName() const;
    bool isCurrentPresetDirty() const noexcept { return presetDirty.load(); }
    bool isCurrentPresetFactory() const noexcept { return currentFactoryIndex >= 0; }
    juce::File getCurrentUserPresetFile() const { return currentUserPresetFile; }
    juce::File getUserPresetDirectory() const;
    std::vector<juce::File> getUserPresetFiles() const;
    bool loadPresetFromFile(const juce::File& file, juce::String* errorMessage = nullptr);
    bool savePresetToFile(const juce::File& file, juce::String* errorMessage = nullptr);

    int getCurrentABSlot() const noexcept { return currentABSlot; }
    void selectABSlot(int slot);
    void copyActiveABSlotToInactive();

    /** Phase Match: listens to ~2 s of kick (only while the kick plays), then sets the rotation
        that best aligns the bass below the Match frequency with the kick. */
    void startPhaseMatch();
    /** Call from the UI timer. Applies a finished measurement; returns its message once, else empty. */
    juce::String updatePhaseMatch();
    bool isPhaseMatchListening() const noexcept;
    float getPhaseMatchProgress() noexcept { return engine.getAnalysis().getMatchProgress(); }
    /** Runs the whole measurement synchronously on already-collected data (tests, snapshot tool). */
    juce::String applyMatchResult(const NDuck::DuckAnalysis::MatchResult& result);

    static constexpr double kPhaseMatchSeconds = 2.0;

    // Real-time readouts for the UI.
    NDuck::DuckAnalysis& getAnalysis() noexcept { return engine.getAnalysis(); }
    float getDisplayPhase() const noexcept { return displayPhase.load(); }
    float getDuckGain() const noexcept { return duckGain.load(); }
    float consumePeakDuckGain() noexcept { return peakReduction.exchange(1.0f); }
    float consumeDetectorPeak() noexcept { return detectorPeak.exchange(0.0f); }
    double getHostBpm() const noexcept { return hostBpm.load(); }
    bool isHostPlaying() const noexcept { return hostPlaying.load(); }
    bool isSidechainConnected() const noexcept { return sidechainConnected.load(); }
    bool consumeTriggerFlash() noexcept { return triggerFlash.exchange(false); }

private:
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    void rebuildLut();
    void applyStateTree(const juce::ValueTree& tree);
    juce::ValueTree createStateTree();
    void setPresetInfo(int factoryIndex, const juce::File& userFile, bool dirty);
    NDuck::DuckEngine::Settings readSettings() const noexcept;

    juce::AudioProcessorValueTreeState apvts;
    NDuck::DuckEngine engine;
    NDuck::DuckCurve curve;

    juce::SpinLock lutLock;
    NDuck::DuckCurve::Lut pendingLut {};
    std::atomic<bool> lutDirty { true };

    double lastBpm { NDuck::DuckEngine::kFallbackBpm };
    uint32_t lastCycleStartCount { 0 };
    int sidechainSignalHold { 0 };

    std::atomic<float> displayPhase { 0.0f };
    std::atomic<float> duckGain { 1.0f };
    std::atomic<float> peakReduction { 1.0f };
    std::atomic<float> detectorPeak { 0.0f };
    std::atomic<double> hostBpm { NDuck::DuckEngine::kFallbackBpm };
    std::atomic<bool> hostPlaying { false };
    std::atomic<bool> sidechainConnected { false };
    std::atomic<bool> triggerFlash { false };

    int currentFactoryIndex { 0 };
    juce::File currentUserPresetFile;
    std::atomic<bool> presetDirty { false };
    std::atomic<bool> applyingPreset { false };

    std::array<juce::ValueTree, 2> abSlots;
    int currentABSlot { 0 };
    nbundle::dsp::OutputSafetyGuard safetyGuard;
    nbundle::dsp::AsyncLatencyReporter latencyReporter { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NDuckAudioProcessor)
};
