#pragma once

#include "JV1080Engine.h"
#include "PanelController.h"
#include "NBundleDsp.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>

namespace n1080
{

class N1080AudioProcessor : public juce::AudioProcessor
{
public:
    N1080AudioProcessor();
    ~N1080AudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "n1080"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    int getNumPrograms() override { return 128; }
    int getCurrentProgram() override { return currentProgramIndex_; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // Thread-safe UI interaction API (guards engine_ + panel_ with CriticalSection)
    void pressPanelButton(PanelButton btn);
    void rotateValueDial(int delta);
    void triggerVirtualNote(int note, int velocity);
    void releaseVirtualNote(int note);
    void selectBankAndPatch(BankGroup bank, int patchNum);
    void selectMode(PlayMode mode);
    void setToneSwitch(int toneIdx, bool on);
    void setActiveTone(int toneIdx);

    // Direct structured edit callback for Deep Editor drawer
    template <typename Fn>
    void modifySynthState(Fn&& fn)
    {
        const juce::ScopedLock sl(stateLock_);
        fn(engine_, panel_);
    }

    PanelSnapshot getPanelSnapshot();
    PatchData getCurrentPatchCopy();
    PerformanceData getCurrentPerformanceCopy();
    SystemSettings getSystemCopy();

    // SF2 / WAV Multi-Sample Card & Expansion Slots (0=PCM, 1..4=EXP-A..D)
    bool loadSampleBankFile(int slot, const juce::File& file, std::string& messageOut);
    bool mountSampleBankDirect(int slot, std::shared_ptr<const SampleBank> bank, bool assignActiveTone = true);
    void clearSampleBankSlot(int slot);
    std::string getSampleSlotLabel(int slot);
    std::vector<std::string> getSampleSlotProgramNames(int slot);

    // Roland JV-1080 SysEx (.syx) Patch & Bank Import / Export
    bool importSysexFile(const juce::File& file, std::string& messageOut);
    bool importSysexBytes(const uint8_t* data, size_t size, std::string& messageOut);
    bool exportCurrentPatchSysex(const juce::File& file);

    // Unified nBundle XML User Preset Save / Load / Init
    bool savePresetToFile(const juce::File& file);
    bool loadPresetFromFile(const juce::File& file);
    void initCurrentPatch();

    // A/B state comparison in top utility bar
    void toggleAB();
    bool isSlotB() const noexcept { return slotB_; }

    juce::AudioProcessorValueTreeState& getApvts() noexcept { return apvts_; }
    float getOutputPeakL() const noexcept { return engine_.getPeakL(); }
    float getOutputPeakR() const noexcept { return engine_.getPeakR(); }
    bool consumeMidiLed() noexcept { return engine_.consumeMidiActivity(); }

    // UI persistent state
    std::atomic<bool> showKeyboard { false };
    std::atomic<bool> showDeepEditor { false };
    std::atomic<float> uiScale { 1.0f };

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    juce::AudioProcessorValueTreeState apvts_;
    nbundle::dsp::CachedParam pVolume_, pCutoff_, pReso_, pAttack_, pRelease_;
    nbundle::dsp::CachedParam pEfxMix_, pChorus_, pReverb_, pAnalogFeel_;

    juce::CriticalSection stateLock_;
    JV1080Engine engine_;
    PanelController panel_;
    nbundle::dsp::OutputSafetyGuard safetyGuard_;
    int currentProgramIndex_ { 0 };

    // A/B snapshots
    bool slotB_ { false };
    PatchData abPatchA_, abPatchB_;
    bool abInitialized_ { false };

    void syncMacrosFromApvts() noexcept;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(N1080AudioProcessor)
};

} // namespace n1080
