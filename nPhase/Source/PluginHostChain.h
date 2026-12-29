#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>

namespace NPhase
{

// Shared AU/VST3 plugin catalog with disk cache and safe incremental message-thread scanning.
// Managed via juce::SharedResourcePointer so it cleanly tears down when the last nPhase instance closes.
class PluginCatalog : private juce::Timer
{
public:
    PluginCatalog();
    ~PluginCatalog() override;

    juce::AudioPluginFormatManager& getFormatManager() noexcept { return formatManager; }
    const juce::KnownPluginList& getKnownPlugins() const noexcept { return knownPlugins; }

    std::vector<juce::PluginDescription> getAvailableEffectPlugins(const juce::String& searchFilter = {}) const;

    static bool isSelfPlugin(const juce::PluginDescription& desc) noexcept;

    void startScan(bool clearExisting = false);
    void cancelScan();
    bool isScanning() const noexcept { return scanning.load(std::memory_order_relaxed); }
    float getScanProgress() const noexcept { return scanProgress.load(std::memory_order_relaxed); }
    juce::String getScanStatusText() const;
    uint64_t getCatalogRevision() const noexcept { return catalogRevision.load(std::memory_order_relaxed); }

    // Synchronous creation (for state restoration / tests)
    std::unique_ptr<juce::AudioPluginInstance> createInstance(const juce::PluginDescription& desc,
                                                              double sampleRate,
                                                              int blockSize,
                                                              juce::String& errorOut);

    // Asynchronous creation (recommended for UI — fully supports both AUv2, AUv3, and VST3 without blocking!)
    void createInstanceAsync(const juce::PluginDescription& desc,
                             double sampleRate,
                             int blockSize,
                             std::function<void(std::unique_ptr<juce::AudioPluginInstance>, const juce::String&)> callback);

    void loadFromDisk();
    void saveToDisk() const;

private:
    void timerCallback() override;
    void advanceToNextFormat();
    static juce::File getCatalogDir();
    static juce::File getCatalogFile();
    static juce::File getDeadMansPedalFile();

    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;
    mutable juce::CriticalSection listLock;

    std::unique_ptr<juce::PluginDirectoryScanner> activeScanner;
    int scanningFormatIdx { -1 };
    std::atomic<bool> scanning { false };
    std::atomic<float> scanProgress { 0.0f };
    std::atomic<uint64_t> catalogRevision { 1 };
    mutable juce::CriticalSection statusLock;
    juce::String scanStatus;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginCatalog)
};

// Native floating window hosting an embedded plugin's custom or generic editor.
// Positioned beside the parent nPhase window (never hidden behind it) with safe async close.
class HostedEditorWindow : public juce::DocumentWindow
{
public:
    HostedEditorWindow(const juce::String& title,
                       juce::AudioProcessor& proc,
                       juce::Rectangle<int> anchorScreenBounds,
                       int slotIndex,
                       std::function<void()> onCloseCallback);
    ~HostedEditorWindow() override;

    void positionBesideAnchor(juce::Rectangle<int> anchorScreenBounds, int slotIndex);
    void closeButtonPressed() override;
    void childBoundsChanged(juce::Component* child) override;

private:
    juce::Rectangle<int> savedAnchor;
    int savedSlotIndex { 0 };
    bool hasCustomSizePlaced { false };
    std::function<void()> onClose;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HostedEditorWindow)
};

// One slot in the hosted effect rack.
class HostedSlot : public juce::AudioProcessorListener,
                   public std::enable_shared_from_this<HostedSlot>
{
public:
    HostedSlot(std::shared_ptr<juce::AudioProcessor> proc,
               const juce::PluginDescription& desc,
               std::atomic<uint64_t>& paramRevCounter);
    ~HostedSlot() override;

    juce::AudioProcessor* getProcessor() const noexcept { return processor.get(); }
    const juce::PluginDescription& getDescription() const noexcept { return description; }
    juce::String getDisplayName() const { return description.name.isNotEmpty() ? description.name : "Effect"; }
    juce::String getFormatTag() const;

    bool isBypassed() const noexcept { return bypassed.load(std::memory_order_relaxed); }
    void setBypassed(bool shouldBypass) noexcept { bypassed.store(shouldBypass, std::memory_order_relaxed); }

    float getWetMix() const noexcept { return wetMix.load(std::memory_order_relaxed); }
    void setWetMix(float mix01) noexcept { wetMix.store(std::clamp(mix01, 0.0f, 1.0f), std::memory_order_relaxed); }

    int getReportedLatency() const noexcept { return reportedLatency.load(std::memory_order_relaxed); }
    void updateReportedLatency() noexcept;

    void openEditorWindow(juce::Rectangle<int> anchorScreenBounds, int slotIndex);
    void closeEditorWindow();
    bool hasOpenEditor() const noexcept { return editorWindow != nullptr; }

    // juce::AudioProcessorListener
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override;
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override;

private:
    std::shared_ptr<juce::AudioProcessor> processor;
    juce::PluginDescription description;
    std::atomic<uint64_t>& paramRevisionRef;
    std::atomic<bool> bypassed { false };
    std::atomic<float> wetMix { 1.0f };
    std::atomic<int> reportedLatency { 0 };
    std::unique_ptr<HostedEditorWindow> editorWindow;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HostedSlot)
};

struct SlotUiInfo
{
    juce::String name;
    juce::String manufacturer;
    juce::String formatTag;
    bool bypassed { false };
    float wetMix { 1.0f };
    bool editorOpen { false };
    int latencySamples { 0 };
};

// RT-safe multi-plugin serial rack (arbitrary number of AU / VST3 / internal processors).
class PluginHostChain
{
public:
    static constexpr int kMaxHostedChannels = 16;

    PluginHostChain();
    ~PluginHostChain();

    PluginCatalog& getCatalog() noexcept { return *sharedCatalog; }
    const PluginCatalog& getCatalog() const noexcept { return *sharedCatalog; }

    void prepare(double sampleRate, int maxBlockSize);
    void reset();

    // RT-safe audio processing of the entire hosted chain (multi-bus, external sidechain & arbitrary block-size safe).
    void process(juce::AudioBuffer<float>& buffer,
                 juce::MidiBuffer& midi,
                 juce::AudioPlayHead* playHead,
                 const juce::AudioBuffer<float>* sidechainBuffer = nullptr) noexcept;

    // Message-thread rack management
    bool addPlugin(const juce::PluginDescription& desc, juce::String& errorOut);
    void addPluginAsync(const juce::PluginDescription& desc,
                        std::function<void(bool success, const juce::String& errorOut)> onComplete);
    bool addInternalProcessor(std::shared_ptr<juce::AudioProcessor> proc,
                              const juce::String& displayName,
                              const juce::String& formatTag = "DSP");
    bool removeSlot(int index);
    bool moveSlot(int fromIndex, int toIndex);
    void setSlotBypassed(int index, bool bypassed);
    void setSlotWetMix(int index, float mix01);
    void setAllBypassed(bool bypassed);
    void toggleSlotEditor(int index, juce::Rectangle<int> anchorScreenBounds);
    void closeAllEditors();
    void clearAll();

    // Call periodically on message thread to safely free retired snapshots off the audio thread.
    void collectGarbage();

    int getSlotCount() const;
    int getActiveSlotCount() const;
    std::vector<SlotUiInfo> getSlotUiInfo() const;
    int getTotalReportedLatency() const noexcept { return liveTotalLatency.load(std::memory_order_relaxed); }
    uint64_t getTopologyRevision() const noexcept { return topologyRevision.load(std::memory_order_relaxed); }
    uint64_t getParamRevision() const noexcept { return paramRevision.load(std::memory_order_relaxed); }

    std::unique_ptr<juce::XmlElement> saveToXml() const;
    void loadFromXml(const juce::XmlElement& xml);

private:
    struct ChainSnapshot
    {
        std::vector<std::shared_ptr<HostedSlot>> slots;
        uint64_t version { 0 };
    };

    // RAII guard to safely pause audio-thread plugin calls while re-preparing / uninitializing AU instances
    struct ScopedAudioSuspend
    {
        explicit ScopedAudioSuspend(PluginHostChain& ownerIn) noexcept;
        ~ScopedAudioSuspend() noexcept;
        PluginHostChain& owner;
    };

    void finalizeAndAddInstance(std::unique_ptr<juce::AudioPluginInstance> instance,
                                const juce::PluginDescription& desc);
    void publishLocked();
    std::shared_ptr<const ChainSnapshot> acquireActiveSnapshot() const noexcept;
    void configureProcessorBuses(juce::AudioProcessor& proc) const;

    juce::SharedResourcePointer<PluginCatalog> sharedCatalog;

    mutable juce::CriticalSection editLock; // Message-thread edits only
    std::vector<std::shared_ptr<HostedSlot>> editSlots;
    std::vector<std::shared_ptr<const ChainSnapshot>> retiredSnapshots;

    mutable juce::SpinLock activeSwapLock; // Copy-only shared_ptr swap (~2 ns)
    std::shared_ptr<const ChainSnapshot> activeSnapshot;

    // Lock-free suspend handshake between message thread (prepare/reset) and audio thread (process)
    std::atomic<int>  suspendCount { 0 };
    std::atomic<bool> inAudioProcess { false };

    // Pre-allocated audio-thread multi-channel scratch buffer (prevents AU sidechain/multi-bus OOB crashes!)
    juce::AudioBuffer<float> slotScratch;
    juce::MidiBuffer scratchMidi;

    double currentSampleRate { 48000.0 };
    int currentMaxBlockSize { 512 };
    int preparedPluginBlockSize { 4096 };
    bool isPrepared { false };

    std::atomic<int> liveTotalLatency { 0 };
    std::atomic<uint64_t> topologyRevision { 1 };
    std::atomic<uint64_t> paramRevision { 1 };
    std::shared_ptr<std::atomic<bool>> aliveFlag { std::make_shared<std::atomic<bool>>(true) };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginHostChain)
};

} // namespace NPhase
