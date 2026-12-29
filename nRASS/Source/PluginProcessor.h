#pragma once

#include <array>
#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "NBundleDsp.h"
#include "Parameters.h"
#include "NRassEngine.h"
#include "PresetLibrary.h"

class NRassAudioProcessor : public juce::AudioProcessor,
                            private juce::AsyncUpdater
{
public:
    NRassAudioProcessor();
    ~NRassAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "nRASS"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return static_cast<int>(NRass::presets::kFactoryPresets.size()); }
    int getCurrentProgram() override { return currentPresetIndex; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    NRass::Engine& getEngine() noexcept { return engine; }
    const NRass::Engine& getEngine() const noexcept { return engine; }
    double getActiveSampleRate() const noexcept { return activeSampleRate; }

    void runAnalysisNow() { engine.runAnalysisNow(); }
    void applyDelayFinder();
    void clearAverages() { engine.clearAveragesAndPeaks(); }

    // 4 Reference Trace Snapshots (T1..T4)
    void captureTrace(int slotIndex);
    void toggleTraceVisible(int slotIndex);
    void clearTrace(int slotIndex);
    void clearAllTraces();
    const NRass::TraceSnapshot& getTrace(int slotIndex) const noexcept;
    bool exportTraceToCsv(int slotIndex, const juce::File& file) const;
    bool captureSpatialAverageTrace(int dstSlot, bool complexVectorMode = false);
    bool exportSplLogToCsv(const juce::File& file) const;

    // Measurement microphone calibration (.cal / .txt)
    bool loadMicCalibrationFile(const juce::File& file) { return engine.loadMicCalibrationFile(file); }
    void clearMicCalibration() { engine.clearMicCalibration(); }
    bool hasMicCalibration() const noexcept { return engine.hasMicCalibration(); }
    juce::String getMicCalibrationName() const { return engine.getMicCalibrationName(); }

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

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState apvts;
    NRass::Engine engine;
    double activeSampleRate { 48000.0 };
    juce::AudioBuffer<float> scCopyBuffer;

    std::array<NRass::TraceSnapshot, NRass::kMaxTraces> traces {};

    int currentPresetIndex { 0 };
    juce::String customPresetName;

    bool slotBActive { false };
    juce::ValueTree slotAState;
    juce::ValueTree slotBState;
    nbundle::dsp::OutputSafetyGuard safetyGuard;
    nbundle::dsp::AsyncLatencyReporter latencyReporter { *this };

    std::atomic<float> pendingTrackMs { 0.0f };
    std::atomic<bool>  trackUpdatePending { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NRassAudioProcessor)
};
