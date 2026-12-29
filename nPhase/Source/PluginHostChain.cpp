#include "PluginHostChain.h"
#include "NBundleTheme.h"
#include <algorithm>
#include <thread>

namespace NPhase
{

//==============================================================================
// PluginCatalog
//==============================================================================
PluginCatalog::PluginCatalog()
{
    juce::addDefaultFormatsToManager(formatManager);
    loadFromDisk();
}

PluginCatalog::~PluginCatalog()
{
    cancelScan();
}

juce::File PluginCatalog::getCatalogDir()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("nBundle Audio")
        .getChildFile("nPhase");
}

juce::File PluginCatalog::getCatalogFile()
{
    return getCatalogDir().getChildFile("PluginCatalog.xml");
}

juce::File PluginCatalog::getDeadMansPedalFile()
{
    return getCatalogDir().getChildFile("DeadMansPedal.txt");
}

bool PluginCatalog::isSelfPlugin(const juce::PluginDescription& desc) noexcept
{
    if (desc.name.equalsIgnoreCase("nPhase"))
        return true;
    if (desc.fileOrIdentifier.containsIgnoreCase("nPhase.component")
        || desc.fileOrIdentifier.containsIgnoreCase("nPhase.vst3")
        || desc.fileOrIdentifier.containsIgnoreCase("com.nbundleaudio.nphase"))
        return true;
    if (desc.manufacturerName.equalsIgnoreCase("nBundle Audio") && desc.name.containsIgnoreCase("nPhase"))
        return true;
    return false;
}

void PluginCatalog::loadFromDisk()
{
    const auto file = getCatalogFile();
    if (!file.existsAsFile())
        return;

    if (auto xml = juce::XmlDocument::parse(file))
    {
        const juce::ScopedLock sl(listLock);
        knownPlugins.recreateFromXml(*xml);
        catalogRevision.fetch_add(1, std::memory_order_relaxed);
    }
}

void PluginCatalog::saveToDisk() const
{
    const auto dir = getCatalogDir();
    dir.createDirectory();
    std::unique_ptr<juce::XmlElement> xml;
    {
        const juce::ScopedLock sl(listLock);
        xml = knownPlugins.createXml();
    }
    if (xml)
        xml->writeTo(getCatalogFile());
}

std::vector<juce::PluginDescription> PluginCatalog::getAvailableEffectPlugins(const juce::String& searchFilter) const
{
    std::vector<juce::PluginDescription> result;
    const auto query = searchFilter.trim().toLowerCase();

    const juce::ScopedLock sl(listLock);
    for (const auto& desc : knownPlugins.getTypes())
    {
        if (desc.isInstrument)
            continue;
        if (isSelfPlugin(desc))
            continue;
        if (query.isNotEmpty())
        {
            const bool match = desc.name.toLowerCase().contains(query)
                            || desc.manufacturerName.toLowerCase().contains(query)
                            || desc.pluginFormatName.toLowerCase().contains(query)
                            || desc.category.toLowerCase().contains(query);
            if (!match)
                continue;
        }
        result.push_back(desc);
    }

    std::sort(result.begin(), result.end(),
              [](const juce::PluginDescription& a, const juce::PluginDescription& b)
              {
                  const int cmp = a.name.compareIgnoreCase(b.name);
                  if (cmp != 0)
                      return cmp < 0;
                  return a.pluginFormatName.compareIgnoreCase(b.pluginFormatName) < 0;
              });
    return result;
}

void PluginCatalog::startScan(bool clearExisting)
{
    cancelScan();

    if (clearExisting)
    {
        const juce::ScopedLock sl(listLock);
        knownPlugins.clear();
    }

    getCatalogDir().createDirectory();
    scanningFormatIdx = -1;
    scanning.store(true, std::memory_order_release);
    scanProgress.store(0.0f, std::memory_order_relaxed);
    advanceToNextFormat();

    if (activeScanner != nullptr)
        startTimer(15);
    else
        scanning.store(false, std::memory_order_release);
}

void PluginCatalog::cancelScan()
{
    stopTimer();
    activeScanner.reset();
    scanning.store(false, std::memory_order_release);
    scanningFormatIdx = -1;
}

juce::String PluginCatalog::getScanStatusText() const
{
    const juce::ScopedLock sl(statusLock);
    return scanStatus;
}

void PluginCatalog::advanceToNextFormat()
{
    activeScanner.reset();
    const int numFormats = formatManager.getNumFormats();
    while (++scanningFormatIdx < numFormats)
    {
        auto* fmt = formatManager.getFormat(scanningFormatIdx);
        if (fmt == nullptr)
            continue;
        const auto searchPaths = fmt->getDefaultLocationsToSearch();
        activeScanner = std::make_unique<juce::PluginDirectoryScanner>(
            knownPlugins,
            *fmt,
            searchPaths,
            true,
            getDeadMansPedalFile(),
            false);
        return;
    }

    scanning.store(false, std::memory_order_release);
    scanProgress.store(1.0f, std::memory_order_relaxed);
    {
        const juce::ScopedLock sl(statusLock);
        scanStatus = "Scan complete (" + juce::String(static_cast<int>(getAvailableEffectPlugins().size())) + " FX)";
    }
    saveToDisk();
    catalogRevision.fetch_add(1, std::memory_order_relaxed);
    stopTimer();
}

void PluginCatalog::timerCallback()
{
    if (activeScanner == nullptr)
    {
        advanceToNextFormat();
        return;
    }

    juce::String currentPluginName;
    bool hasMore = false;
    {
        const juce::ScopedLock sl(listLock);
        hasMore = activeScanner->scanNextFile(true, currentPluginName);
    }

    const int numFormats = std::max(1, formatManager.getNumFormats());
    const float fmtBase = static_cast<float>(std::max(0, scanningFormatIdx)) / static_cast<float>(numFormats);
    const float fmtFrac = activeScanner->getProgress() / static_cast<float>(numFormats);
    scanProgress.store(std::clamp(fmtBase + fmtFrac, 0.0f, 1.0f), std::memory_order_relaxed);

    {
        const juce::ScopedLock sl(statusLock);
        const auto* fmt = formatManager.getFormat(scanningFormatIdx);
        const juce::String fmtName = fmt ? fmt->getName() : "";
        scanStatus = "Scanning " + fmtName + ": " + currentPluginName;
    }
    catalogRevision.fetch_add(1, std::memory_order_relaxed);

    if (!hasMore)
    {
        saveToDisk();
        advanceToNextFormat();
    }
}

std::unique_ptr<juce::AudioPluginInstance> PluginCatalog::createInstance(const juce::PluginDescription& desc,
                                                                         double sampleRate,
                                                                         int blockSize,
                                                                         juce::String& errorOut)
{
    if (isSelfPlugin(desc))
    {
        errorOut = "Cannot host nPhase inside itself.";
        return nullptr;
    }
    return formatManager.createPluginInstance(desc, std::max(8000.0, sampleRate), std::max(512, blockSize), errorOut);
}

void PluginCatalog::createInstanceAsync(const juce::PluginDescription& desc,
                                        double sampleRate,
                                        int blockSize,
                                        std::function<void(std::unique_ptr<juce::AudioPluginInstance>, const juce::String&)> callback)
{
    if (isSelfPlugin(desc))
    {
        if (callback)
            callback(nullptr, "Cannot host nPhase inside itself.");
        return;
    }
    formatManager.createPluginInstanceAsync(desc, std::max(8000.0, sampleRate), std::max(512, blockSize),
                                            std::move(callback));
}

//==============================================================================
// HostedEditorWindow
//==============================================================================
HostedEditorWindow::HostedEditorWindow(const juce::String& title,
                                       juce::AudioProcessor& proc,
                                       juce::Rectangle<int> anchorScreenBounds,
                                       int slotIndex,
                                       std::function<void()> onCloseCallback)
    : juce::DocumentWindow(title, nbundle::theme::kBgObsidian,
                           juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton),
      savedAnchor(anchorScreenBounds),
      savedSlotIndex(slotIndex),
      onClose(std::move(onCloseCallback))
{
    setUsingNativeTitleBar(true);
    // Keep hosted plugin windows floating above DAW plugin windows so they never open behind nPhase!
    setAlwaysOnTop(true);

    juce::AudioProcessorEditor* ed = proc.hasEditor() ? proc.createEditorAndMakeActive() : nullptr;
    if (ed == nullptr)
        ed = new juce::GenericAudioProcessorEditor(proc);

    setContentOwned(ed, true);
    setResizable(ed->isResizable(), false);

    const int initW = std::max(240, getWidth());
    const int initH = std::max(120, getHeight());
    setSize(initW, initH);
    positionBesideAnchor(savedAnchor, savedSlotIndex);
    hasCustomSizePlaced = (initW > 180 && initH > 140);

    setVisible(true);
    toFront(true);
}

HostedEditorWindow::~HostedEditorWindow()
{
    clearContentComponent();
}

void HostedEditorWindow::positionBesideAnchor(juce::Rectangle<int> anchorScreenBounds, int slotIndex)
{
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    const auto* disp = anchorScreenBounds.isEmpty()
        ? displays.getPrimaryDisplay()
        : displays.getDisplayForRect(anchorScreenBounds);
    const auto area = disp != nullptr ? disp->userBounds.toNearestInt() : juce::Rectangle<int>(0, 40, 1440, 860);

    const int w = std::max(240, getWidth());
    const int h = std::max(120, getHeight());
    const int cascadeY = std::clamp(slotIndex, 0, 8) * 28;
    constexpr int gap = 14;

    if (anchorScreenBounds.isEmpty())
    {
        const int x = area.getCentreX() - w / 2 + cascadeY;
        const int y = area.getCentreY() - h / 2 + cascadeY;
        setTopLeftPosition(std::clamp(x, area.getX(), std::max(area.getX(), area.getRight() - w)),
                           std::clamp(y, area.getY(), std::max(area.getY(), area.getBottom() - h)));
        return;
    }

    int targetX = anchorScreenBounds.getRight() + gap;
    int targetY = anchorScreenBounds.getY() + cascadeY;

    // Prefer right side of nPhase; if it doesn't fit, try left side of nPhase
    if (targetX + w > area.getRight())
    {
        const int leftCandidate = anchorScreenBounds.getX() - w - gap;
        if (leftCandidate >= area.getX())
            targetX = leftCandidate;
        else
            targetX = std::max(area.getX(), area.getRight() - w - 8);
    }

    targetY = std::clamp(targetY, area.getY(), std::max(area.getY(), area.getBottom() - h));
    setTopLeftPosition(targetX, targetY);
}

void HostedEditorWindow::childBoundsChanged(juce::Component* child)
{
    juce::DocumentWindow::childBoundsChanged(child);
    // AUv2/AUv3 Cocoa views often report their real dimensions asynchronously after creation;
    // re-place beside nPhase once the real view size arrives so it never goes off-screen or behind nPhase.
    if (!hasCustomSizePlaced && getWidth() > 180 && getHeight() > 140)
    {
        hasCustomSizePlaced = true;
        positionBesideAnchor(savedAnchor, savedSlotIndex);
        toFront(true);
    }
}

void HostedEditorWindow::closeButtonPressed()
{
    // Hide immediately and defer destruction to next message loop tick (prevents Cocoa windowShouldClose UAF!)
    setVisible(false);
    if (onClose)
        onClose();
}

//==============================================================================
// HostedSlot
//==============================================================================
HostedSlot::HostedSlot(std::shared_ptr<juce::AudioProcessor> proc,
                       const juce::PluginDescription& desc,
                       std::atomic<uint64_t>& paramRevCounter)
    : processor(std::move(proc)),
      description(desc),
      paramRevisionRef(paramRevCounter)
{
    if (processor)
    {
        processor->addListener(this);
        updateReportedLatency();
    }
}

HostedSlot::~HostedSlot()
{
    closeEditorWindow();
    if (processor)
        processor->removeListener(this);
}

juce::String HostedSlot::getFormatTag() const
{
    if (description.pluginFormatName.containsIgnoreCase("AudioUnit"))
        return "AU";
    if (description.pluginFormatName.containsIgnoreCase("VST3"))
        return "VST3";
    return description.pluginFormatName.isNotEmpty() ? description.pluginFormatName.substring(0, 4).toUpperCase() : "DSP";
}

void HostedSlot::updateReportedLatency() noexcept
{
    if (processor)
        reportedLatency.store(std::max(0, processor->getLatencySamples()), std::memory_order_relaxed);
}

void HostedSlot::openEditorWindow(juce::Rectangle<int> anchorScreenBounds, int slotIndex)
{
    if (!processor)
        return;

    if (editorWindow != nullptr)
    {
        editorWindow->positionBesideAnchor(anchorScreenBounds, slotIndex);
        editorWindow->setVisible(true);
        editorWindow->toFront(true);
        return;
    }

    const juce::String title = juce::String::fromUTF8("nPhase Rack \xe2\x80\x94 ") + getDisplayName() + " [" + getFormatTag() + "]";
    std::weak_ptr<HostedSlot> weakSelf = shared_from_this();
    editorWindow = std::make_unique<HostedEditorWindow>(
        title, *processor, anchorScreenBounds, slotIndex,
        [weakSelf]()
        {
            juce::MessageManager::callAsync([weakSelf]()
            {
                if (auto self = weakSelf.lock())
                    self->closeEditorWindow();
            });
        });
}

void HostedSlot::closeEditorWindow()
{
    editorWindow.reset();
}

void HostedSlot::audioProcessorParameterChanged(juce::AudioProcessor*, int, float)
{
    paramRevisionRef.fetch_add(1, std::memory_order_release);
}

void HostedSlot::audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details)
{
    if (details.latencyChanged)
        updateReportedLatency();
    if (details.parameterInfoChanged || details.programChanged || details.nonParameterStateChanged || details.latencyChanged)
        paramRevisionRef.fetch_add(1, std::memory_order_release);
}

//==============================================================================
// PluginHostChain::ScopedAudioSuspend
//==============================================================================
PluginHostChain::ScopedAudioSuspend::ScopedAudioSuspend(PluginHostChain& ownerIn) noexcept
    : owner(ownerIn)
{
    owner.suspendCount.fetch_add(1, std::memory_order_seq_cst);
    int spins = 0;
    while (owner.inAudioProcess.load(std::memory_order_seq_cst) && ++spins < 20000)
        std::this_thread::yield();
}

PluginHostChain::ScopedAudioSuspend::~ScopedAudioSuspend() noexcept
{
    owner.suspendCount.fetch_sub(1, std::memory_order_seq_cst);
}

//==============================================================================
// PluginHostChain
//==============================================================================
PluginHostChain::PluginHostChain()
{
    activeSnapshot = std::make_shared<ChainSnapshot>();
    slotScratch.setSize(kMaxHostedChannels, preparedPluginBlockSize, false, true, true);
}

PluginHostChain::~PluginHostChain()
{
    aliveFlag->store(false, std::memory_order_release);
    clearAll();
    retiredSnapshots.clear();
}

void PluginHostChain::configureProcessorBuses(juce::AudioProcessor& proc) const
{
    // AudioUnits assert (!prepared) inside setBusesLayout -> always releaseResources first!
    proc.releaseResources();

    const int numInBuses  = proc.getBusCount(true);
    const int numOutBuses = proc.getBusCount(false);
    if (numInBuses <= 0 || numOutBuses <= 0)
        return;

    // 1) Try clean Stereo Main + disabled aux/sidechain buses
    juce::AudioProcessor::BusesLayout stereoOnly;
    stereoOnly.inputBuses.add(juce::AudioChannelSet::stereo());
    // 1) If the hosted plugin offers an auxiliary/sidechain input bus, prefer Stereo Main + Stereo Sidechain
    // so hosted compressors/dynamic EQs receive nPhase's DAW external sidechain cleanly.
    if (numInBuses >= 2)
    {
        juce::AudioProcessor::BusesLayout stereoWithSc;
        stereoWithSc.inputBuses.add(juce::AudioChannelSet::stereo());
        stereoWithSc.inputBuses.add(juce::AudioChannelSet::stereo());
        for (int i = 2; i < numInBuses; ++i)
            stereoWithSc.inputBuses.add(juce::AudioChannelSet::disabled());
        stereoWithSc.outputBuses.add(juce::AudioChannelSet::stereo());
        for (int i = 1; i < numOutBuses; ++i)
            stereoWithSc.outputBuses.add(juce::AudioChannelSet::disabled());

        if (proc.checkBusesLayoutSupported(stereoWithSc) && proc.setBusesLayout(stereoWithSc))
            return;
    }

    // 2) Try standard Stereo-Only main bus with extra buses disabled
    stereoOnly.outputBuses.add(juce::AudioChannelSet::stereo());
    for (int i = 1; i < numInBuses; ++i)
        stereoOnly.inputBuses.add(juce::AudioChannelSet::disabled());
    for (int i = 1; i < numOutBuses; ++i)
        stereoOnly.outputBuses.add(juce::AudioChannelSet::disabled());

    if (proc.checkBusesLayoutSupported(stereoOnly) && proc.setBusesLayout(stereoOnly))
        return;

    // 2) Fallback for AUs with mandatory sidechain/aux buses: keep Stereo Main + stereo aux buses
    juce::AudioProcessor::BusesLayout stereoWithAux;
    for (int i = 0; i < numInBuses; ++i)
        stereoWithAux.inputBuses.add(juce::AudioChannelSet::stereo());
    for (int i = 0; i < numOutBuses; ++i)
        stereoWithAux.outputBuses.add(juce::AudioChannelSet::stereo());

    if (proc.checkBusesLayoutSupported(stereoWithAux) && proc.setBusesLayout(stereoWithAux))
        return;

    // 3) Last resort: leave plugin's native default bus layout intact (slotScratch handles up to 16 ch safely!)
}

void PluginHostChain::prepare(double sampleRate, int maxBlockSize)
{
    const juce::ScopedLock sl(editLock);
    ScopedAudioSuspend suspend(*this);

    currentSampleRate = std::max(8000.0, sampleRate);
    currentMaxBlockSize = std::max(32, maxBlockSize);
    preparedPluginBlockSize = std::max(4096, currentMaxBlockSize);
    isPrepared = true;

    slotScratch.setSize(kMaxHostedChannels, preparedPluginBlockSize, false, true, true);
    scratchMidi.ensureSize(2048);

    int sumLat = 0;
    for (auto& slot : editSlots)
    {
        if (auto* p = slot->getProcessor())
        {
            p->releaseResources();
            p->setRateAndBufferSizeDetails(currentSampleRate, preparedPluginBlockSize);
            p->prepareToPlay(currentSampleRate, preparedPluginBlockSize);
            slot->updateReportedLatency();
            if (!slot->isBypassed())
                sumLat += slot->getReportedLatency();
        }
    }
    liveTotalLatency.store(sumLat, std::memory_order_relaxed);
    collectGarbage();
}

void PluginHostChain::reset()
{
    const juce::ScopedLock sl(editLock);
    ScopedAudioSuspend suspend(*this);
    for (auto& slot : editSlots)
        if (auto* p = slot->getProcessor())
            p->reset();
}

std::shared_ptr<const PluginHostChain::ChainSnapshot> PluginHostChain::acquireActiveSnapshot() const noexcept
{
    const juce::SpinLock::ScopedLockType sl(activeSwapLock);
    return activeSnapshot;
}

void PluginHostChain::publishLocked()
{
    auto nextSnap = std::make_shared<ChainSnapshot>();
    nextSnap->slots = editSlots;
    nextSnap->version = topologyRevision.fetch_add(1, std::memory_order_acq_rel) + 1;

    int sumLat = 0;
    for (const auto& s : editSlots)
        if (!s->isBypassed())
            sumLat += s->getReportedLatency();
    liveTotalLatency.store(sumLat, std::memory_order_relaxed);

    std::shared_ptr<const ChainSnapshot> oldSnap;
    {
        const juce::SpinLock::ScopedLockType sl(activeSwapLock);
        oldSnap = std::move(activeSnapshot);
        activeSnapshot = std::move(nextSnap);
    }

    if (oldSnap)
        retiredSnapshots.push_back(std::move(oldSnap));

    paramRevision.fetch_add(1, std::memory_order_release);
    collectGarbage();
}

void PluginHostChain::collectGarbage()
{
    const juce::ScopedLock sl(editLock);
    retiredSnapshots.erase(
        std::remove_if(retiredSnapshots.begin(), retiredSnapshots.end(),
                       [](const std::shared_ptr<const ChainSnapshot>& ptr)
                       {
                           return ptr.use_count() <= 1;
                       }),
        retiredSnapshots.end());
}

void PluginHostChain::process(juce::AudioBuffer<float>& buffer,
                              juce::MidiBuffer& midi,
                              juce::AudioPlayHead* playHead,
                              const juce::AudioBuffer<float>* sidechainBuffer) noexcept
{
    // Lock-free Dekker handshake: if message thread is calling AudioUnitUninitialize/prepareToPlay, pass through cleanly
    inAudioProcess.store(true, std::memory_order_seq_cst);
    if (suspendCount.load(std::memory_order_seq_cst) > 0)
    {
        inAudioProcess.store(false, std::memory_order_seq_cst);
        return;
    }

    auto snap = acquireActiveSnapshot();
    if (!snap || snap->slots.empty())
    {
        liveTotalLatency.store(0, std::memory_order_relaxed);
        inAudioProcess.store(false, std::memory_order_release);
        return;
    }

    const int numCh = buffer.getNumChannels();
    const int totalSamples = buffer.getNumSamples();
    if (numCh <= 0 || totalSamples <= 0 || slotScratch.getNumChannels() < 2 || slotScratch.getNumSamples() <= 0)
    {
        inAudioProcess.store(false, std::memory_order_release);
        return;
    }

    const int maxChunk = std::min(preparedPluginBlockSize, slotScratch.getNumSamples());
    int sumLatency = 0;

    // Process in chunks <= preparedPluginBlockSize so AudioUnits never exceed MaximumFramesPerSlice!
    for (int offset = 0; offset < totalSamples; offset += maxChunk)
    {
        const int chunk = std::min(maxChunk, totalSamples - offset);
        sumLatency = 0;

        for (const auto& slot : snap->slots)
        {
            if (!slot || slot->isBypassed())
                continue;

            auto* proc = slot->getProcessor();
            if (proc == nullptr)
                continue;

            if (proc->getPlayHead() != playHead)
                proc->setPlayHead(playHead);

            const int reqIn  = std::max(0, proc->getTotalNumInputChannels());
            const int reqOut = std::max(0, proc->getTotalNumOutputChannels());
            const int neededCh = std::clamp(std::max({ 2, reqIn, reqOut }), 1, kMaxHostedChannels);

            // Copy stereo/mono main signal into channels 0..1 of slotScratch, forward DAW external sidechain
            // into channels 2..3 when available, and zero remaining aux channels!
            slotScratch.copyFrom(0, 0, buffer, 0, offset, chunk);
            slotScratch.copyFrom(1, 0, buffer, numCh > 1 ? 1 : 0, offset, chunk);
            const bool canFeedSc = (sidechainBuffer != nullptr)
                                && (sidechainBuffer->getNumChannels() > 0)
                                && (sidechainBuffer->getNumSamples() >= offset + chunk)
                                && (neededCh >= 3);
            if (canFeedSc)
            {
                const int scCh = sidechainBuffer->getNumChannels();
                slotScratch.copyFrom(2, 0, *sidechainBuffer, 0, offset, chunk);
                if (neededCh >= 4)
                    slotScratch.copyFrom(3, 0, *sidechainBuffer, scCh > 1 ? 1 : 0, offset, chunk);
                for (int ch = 4; ch < neededCh; ++ch)
                    slotScratch.clear(ch, 0, chunk);
            }
            else
            {
                for (int ch = 2; ch < neededCh; ++ch)
                    slotScratch.clear(ch, 0, chunk);
            }

            scratchMidi.clear();
            scratchMidi.addEvents(midi, offset, chunk, -offset);

            juce::AudioBuffer<float> slotView(slotScratch.getArrayOfWritePointers(), neededCh, chunk);
            proc->processBlock(slotView, scratchMidi);

            // Copy processed stereo/mono output back into buffer with per-slot parallel Dry/Wet mix
            const float mix = slot->getWetMix();
            const int srcR = (reqOut == 1) ? 0 : 1;
            if (mix >= 0.9999f)
            {
                buffer.copyFrom(0, offset, slotScratch, 0, 0, chunk);
                if (numCh > 1)
                    buffer.copyFrom(1, offset, slotScratch, srcR, 0, chunk);
            }
            else if (mix > 1.0e-5f)
            {
                const float dryW = 1.0f - mix;
                float* dstL = buffer.getWritePointer(0, offset);
                const float* wetL = slotScratch.getReadPointer(0);
                for (int s = 0; s < chunk; ++s)
                    dstL[s] = dstL[s] * dryW + wetL[s] * mix;
                if (numCh > 1)
                {
                    float* dstR = buffer.getWritePointer(1, offset);
                    const float* wetR = slotScratch.getReadPointer(srcR);
                    for (int s = 0; s < chunk; ++s)
                        dstR[s] = dstR[s] * dryW + wetR[s] * mix;
                }
            }

            const int lat = std::max(0, proc->getLatencySamples());
            slot->updateReportedLatency();
            sumLatency += lat;
        }
    }

    liveTotalLatency.store(sumLatency, std::memory_order_relaxed);
    inAudioProcess.store(false, std::memory_order_release);
}

void PluginHostChain::finalizeAndAddInstance(std::unique_ptr<juce::AudioPluginInstance> instance,
                                             const juce::PluginDescription& desc)
{
    if (!instance)
        return;

    double sr = 48000.0;
    int blk = 4096;
    {
        const juce::ScopedLock sl(editLock);
        sr = currentSampleRate;
        blk = preparedPluginBlockSize;
    }

    configureProcessorBuses(*instance);
    instance->setRateAndBufferSizeDetails(sr, blk);
    instance->prepareToPlay(sr, blk);

    std::shared_ptr<juce::AudioProcessor> sharedProc(instance.release());
    auto slot = std::make_shared<HostedSlot>(std::move(sharedProc), desc, paramRevision);

    const juce::ScopedLock sl(editLock);
    editSlots.push_back(std::move(slot));
    publishLocked();
}

bool PluginHostChain::addPlugin(const juce::PluginDescription& desc, juce::String& errorOut)
{
    double sr = 48000.0;
    int blk = 4096;
    {
        const juce::ScopedLock sl(editLock);
        sr = currentSampleRate;
        blk = preparedPluginBlockSize;
    }

    auto instance = sharedCatalog->createInstance(desc, sr, blk, errorOut);
    if (!instance)
        return false;

    finalizeAndAddInstance(std::move(instance), desc);
    return true;
}

void PluginHostChain::addPluginAsync(const juce::PluginDescription& desc,
                                     std::function<void(bool success, const juce::String& errorOut)> onComplete)
{
    double sr = 48000.0;
    int blk = 4096;
    {
        const juce::ScopedLock sl(editLock);
        sr = currentSampleRate;
        blk = preparedPluginBlockSize;
    }

    auto alive = aliveFlag;
    sharedCatalog->createInstanceAsync(
        desc, sr, blk,
        [this, alive, desc, cb = std::move(onComplete)](std::unique_ptr<juce::AudioPluginInstance> inst, const juce::String& err)
        {
            if (!alive->load(std::memory_order_acquire))
                return;
            if (!inst)
            {
                if (cb)
                    cb(false, err.isNotEmpty() ? err : "Failed to instantiate plugin.");
                return;
            }
            finalizeAndAddInstance(std::move(inst), desc);
            if (cb)
                cb(true, {});
        });
}

bool PluginHostChain::addInternalProcessor(std::shared_ptr<juce::AudioProcessor> proc,
                                           const juce::String& displayName,
                                           const juce::String& formatTag)
{
    if (!proc)
        return false;

    juce::PluginDescription desc;
    desc.name = displayName;
    desc.manufacturerName = "nBundle Internal";
    desc.pluginFormatName = formatTag;

    const juce::ScopedLock sl(editLock);
    configureProcessorBuses(*proc);
    proc->setRateAndBufferSizeDetails(currentSampleRate, preparedPluginBlockSize);
    proc->prepareToPlay(currentSampleRate, preparedPluginBlockSize);

    auto slot = std::make_shared<HostedSlot>(std::move(proc), desc, paramRevision);
    editSlots.push_back(std::move(slot));
    publishLocked();
    return true;
}

bool PluginHostChain::removeSlot(int index)
{
    const juce::ScopedLock sl(editLock);
    if (index < 0 || index >= static_cast<int>(editSlots.size()))
        return false;

    editSlots[static_cast<size_t>(index)]->closeEditorWindow();
    editSlots.erase(editSlots.begin() + index);
    publishLocked();
    return true;
}

bool PluginHostChain::moveSlot(int fromIndex, int toIndex)
{
    const juce::ScopedLock sl(editLock);
    const int n = static_cast<int>(editSlots.size());
    if (fromIndex < 0 || fromIndex >= n || toIndex < 0 || toIndex >= n || fromIndex == toIndex)
        return false;

    auto item = std::move(editSlots[static_cast<size_t>(fromIndex)]);
    editSlots.erase(editSlots.begin() + fromIndex);
    editSlots.insert(editSlots.begin() + toIndex, std::move(item));
    publishLocked();
    return true;
}

void PluginHostChain::setSlotWetMix(int index, float mix01)
{
    const juce::ScopedLock sl(editLock);
    if (index < 0 || index >= static_cast<int>(editSlots.size()))
        return;

    editSlots[static_cast<size_t>(index)]->setWetMix(mix01);
    paramRevision.fetch_add(1, std::memory_order_release);
}

void PluginHostChain::setSlotBypassed(int index, bool bypassed)
{
    const juce::ScopedLock sl(editLock);
    if (index < 0 || index >= static_cast<int>(editSlots.size()))
        return;

    auto& slot = editSlots[static_cast<size_t>(index)];
    const bool wasBypassed = slot->isBypassed();
    if (wasBypassed == bypassed)
        return;

    // Reset internal filter/delay tails when re-enabling a bypassed slot so stale transients don't pop
    if (!bypassed)
    {
        ScopedAudioSuspend suspend(*this);
        if (auto* p = slot->getProcessor())
            p->reset();
    }

    slot->setBypassed(bypassed);

    int sumLat = 0;
    for (const auto& s : editSlots)
        if (!s->isBypassed())
            sumLat += s->getReportedLatency();
    liveTotalLatency.store(sumLat, std::memory_order_relaxed);
    paramRevision.fetch_add(1, std::memory_order_release);
}

void PluginHostChain::setAllBypassed(bool bypassed)
{
    const juce::ScopedLock sl(editLock);
    if (editSlots.empty())
        return;

    if (!bypassed)
    {
        ScopedAudioSuspend suspend(*this);
        for (auto& slot : editSlots)
            if (slot->isBypassed())
                if (auto* p = slot->getProcessor())
                    p->reset();
    }

    int sumLat = 0;
    for (auto& slot : editSlots)
    {
        slot->setBypassed(bypassed);
        if (!bypassed)
            sumLat += slot->getReportedLatency();
    }
    liveTotalLatency.store(sumLat, std::memory_order_relaxed);
    paramRevision.fetch_add(1, std::memory_order_release);
}

void PluginHostChain::toggleSlotEditor(int index, juce::Rectangle<int> anchorScreenBounds)
{
    const juce::ScopedLock sl(editLock);
    if (index < 0 || index >= static_cast<int>(editSlots.size()))
        return;

    auto& slot = editSlots[static_cast<size_t>(index)];
    if (slot->hasOpenEditor())
        slot->closeEditorWindow();
    else
        slot->openEditorWindow(anchorScreenBounds, index);
}

void PluginHostChain::closeAllEditors()
{
    const juce::ScopedLock sl(editLock);
    for (auto& slot : editSlots)
        slot->closeEditorWindow();
}

void PluginHostChain::clearAll()
{
    const juce::ScopedLock sl(editLock);
    for (auto& slot : editSlots)
        slot->closeEditorWindow();
    editSlots.clear();
    publishLocked();
}

int PluginHostChain::getSlotCount() const
{
    const juce::ScopedLock sl(editLock);
    return static_cast<int>(editSlots.size());
}

int PluginHostChain::getActiveSlotCount() const
{
    const juce::ScopedLock sl(editLock);
    int active = 0;
    for (const auto& s : editSlots)
        if (!s->isBypassed())
            ++active;
    return active;
}

std::vector<SlotUiInfo> PluginHostChain::getSlotUiInfo() const
{
    const juce::ScopedLock sl(editLock);
    std::vector<SlotUiInfo> out;
    out.reserve(editSlots.size());
    for (const auto& slot : editSlots)
    {
        SlotUiInfo info;
        info.name = slot->getDisplayName();
        info.manufacturer = slot->getDescription().manufacturerName;
        info.formatTag = slot->getFormatTag();
        info.bypassed = slot->isBypassed();
        info.wetMix = slot->getWetMix();
        info.editorOpen = slot->hasOpenEditor();
        info.latencySamples = slot->getReportedLatency();
        out.push_back(std::move(info));
    }
    return out;
}

std::unique_ptr<juce::XmlElement> PluginHostChain::saveToXml() const
{
    const juce::ScopedLock sl(editLock);
    auto root = std::make_unique<juce::XmlElement>("HOSTED_CHAIN");

    for (const auto& slot : editSlots)
    {
        auto* slotEl = root->createNewChildElement("SLOT");
        slotEl->setAttribute("bypassed", slot->isBypassed());
        slotEl->setAttribute("wetMix", static_cast<double>(slot->getWetMix()));

        if (auto descXml = slot->getDescription().createXml())
            slotEl->addChildElement(descXml.release());

        if (auto* proc = slot->getProcessor())
        {
            juce::MemoryBlock stateBlock;
            proc->getStateInformation(stateBlock);
            if (stateBlock.getSize() > 0)
                slotEl->setAttribute("stateBase64", stateBlock.toBase64Encoding());
        }
    }

    return root;
}

void PluginHostChain::loadFromXml(const juce::XmlElement& xml)
{
    clearAll();

    for (auto* slotEl : xml.getChildWithTagNameIterator("SLOT"))
    {
        const bool bypassed = slotEl->getBoolAttribute("bypassed", false);
        const float wetMix = static_cast<float>(slotEl->getDoubleAttribute("wetMix", 1.0));
        auto* descXml = slotEl->getChildByName("PLUGIN");
        if (descXml == nullptr)
            continue;

        juce::PluginDescription desc;
        if (!desc.loadFromXml(*descXml))
            continue;

        juce::String err;
        if (addPlugin(desc, err))
        {
            const juce::ScopedLock sl(editLock);
            if (!editSlots.empty())
            {
                auto& slot = editSlots.back();
                slot->setBypassed(bypassed);
                slot->setWetMix(wetMix);
                const auto b64 = slotEl->getStringAttribute("stateBase64");
                if (b64.isNotEmpty())
                {
                    juce::MemoryBlock stateBlock;
                    if (stateBlock.fromBase64Encoding(b64) && stateBlock.getSize() > 0)
                    {
                        if (auto* proc = slot->getProcessor())
                            proc->setStateInformation(stateBlock.getData(), static_cast<int>(stateBlock.getSize()));
                    }
                }
                slot->updateReportedLatency();
            }
        }
    }

    const juce::ScopedLock sl(editLock);
    publishLocked();
}

} // namespace NPhase
