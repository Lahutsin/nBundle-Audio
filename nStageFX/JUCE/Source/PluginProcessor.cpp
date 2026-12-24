#include "PluginProcessor.h"
#include "PluginEditor.h"

NStageFXAudioProcessor::NStageFXAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undoManager, "PARAMETERS", NStageFX::params::createParameterLayout())
{
    formatManager.registerBasicFormats();
    dsp.bindParameters(apvts);
    NStageFX::presets::applyPreset(apvts, 0, false);
    populateDefaultSnapshotsForPreset(0);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
}

NStageFXAudioProcessor::~NStageFXAudioProcessor()
{
    shuttingDown.store(true, std::memory_order_release);
    cancelPendingUpdate();
    sampleLoadPool.removeAllJobs(true, 2000);
}

void NStageFXAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    const double newSr = std::max(8000.0, sampleRate);
    const bool srChanged = std::abs(newSr - activeSampleRate) > 1.0;
    activeSampleRate = newSr;
    dsp.prepare(activeSampleRate, samplesPerBlock);
    safetyGuard.prepare(activeSampleRate);

    // Never run synchronous disk I/O in prepareToPlay(); reload any custom samples asynchronously on background thread
    if (srChanged)
    {
        for (int i = 0; i < 4; ++i)
        {
            if (customSamplePaths[static_cast<size_t>(i)].isNotEmpty())
                loadCustomSampleAsync(i, juce::File(customSamplePaths[static_cast<size_t>(i)]));
        }
    }
}

void NStageFXAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NStageFXAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();
    if (mainOut != juce::AudioChannelSet::stereo() && mainOut != juce::AudioChannelSet::mono())
        return false;
    if (mainIn != mainOut && mainIn != juce::AudioChannelSet::mono())
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto& sc = layouts.getChannelSet(true, 1);
        if (!sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void NStageFXAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    bool hostPlaying = false;
    double hostPpq = -1.0;

    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (auto bpm = pos->getBpm())
                lastHostBpm.store(std::clamp(*bpm, 40.0, 240.0), std::memory_order_relaxed);
            hostPlaying = pos->getIsPlaying();
            if (auto ppq = pos->getPpqPosition())
                hostPpq = *ppq;
        }
    }

    auto mainInBus  = getBusBuffer(buffer, true, 0);
    auto mainOutBus = getBusBuffer(buffer, false, 0);
    const int numSamples = mainOutBus.getNumSamples();
    if (mainInBus.getNumChannels() == 1 && mainOutBus.getNumChannels() >= 2 && numSamples > 0)
    {
        if (mainOutBus.getWritePointer(0) != mainInBus.getReadPointer(0))
            mainOutBus.copyFrom(0, 0, mainInBus, 0, 0, numSamples);
        mainOutBus.copyFrom(1, 0, mainInBus, 0, 0, numSamples);
    }

    const juce::AudioBuffer<float>* scPtr = nullptr;
    juce::AudioBuffer<float> scBuf;
    if (getBusCount(true) > 1)
    {
        if (const auto* scBus = getBus(true, 1); scBus != nullptr && scBus->isEnabled())
        {
            scBuf = getBusBuffer(buffer, true, 1);
            if (scBuf.getNumChannels() > 0 && scBuf.getNumSamples() == numSamples)
                scPtr = &scBuf;
        }
    }

    dsp.process(mainOutBus, midi, apvts, lastHostBpm.load(std::memory_order_relaxed), hostPlaying, hostPpq, scPtr);
    safetyGuard.process(mainOutBus);

    // Sync host/APVTS state off the audio thread even when editor is closed
    if (dsp.hasPendingHostSync() && juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        triggerAsyncUpdate();
}

void NStageFXAudioProcessor::handleAsyncUpdate()
{
    const int snapIdx = dsp.consumeSyncMidiSnapshot();
    if (snapIdx >= 0 && snapIdx < kNumSnapshots)
        recallSnapshot(snapIdx);

    const int freezeSync = dsp.consumeSyncFreezeState();
    if (freezeSync >= 0)
        nbundle::dsp::setParamPlain(apvts, NStageFX::params::kMacroFreeze, freezeSync != 0 ? 1.0f : 0.0f);

    if (dsp.consumeSyncRampComplete())
        nbundle::dsp::setParamPlain(apvts, NStageFX::params::kRampTrigger, 0.0f);

    if (dsp.consumeSyncAutoReset())
    {
        nbundle::dsp::setParamPlain(apvts, NStageFX::params::kMacroAmount, 0.0f);
        nbundle::dsp::setParamPlain(apvts, NStageFX::params::kPadHold, 0.0f);
        nbundle::dsp::setParamPlain(apvts, NStageFX::params::kPadActive, 0.0f);
    }
}

void NStageFXAudioProcessor::loadCustomSampleAsync(int slotIndex, const juce::File& file)
{
    if (slotIndex < 0 || slotIndex >= 4 || shuttingDown.load(std::memory_order_acquire))
        return;
    customSamplePaths[static_cast<size_t>(slotIndex)] = file.getFullPathName();
    sampleLoadPool.addJob([this, slotIndex, file]()
    {
        if (shuttingDown.load(std::memory_order_acquire) || !file.existsAsFile())
            return;
        juce::AudioFormatManager localFm;
        localFm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(localFm.createReaderFor(file));
        if (!reader || reader->lengthInSamples <= 0 || shuttingDown.load(std::memory_order_acquire))
            return;

        const int maxRead = static_cast<int>(std::min<int64_t>(reader->lengthInSamples, static_cast<int64_t>(reader->sampleRate * 5.0)));
        const int numCh = std::clamp(static_cast<int>(reader->numChannels), 1, 2);
        juce::AudioBuffer<float> tmp(numCh, maxRead);
        reader->read(&tmp, 0, maxRead, 0, true, numCh > 1);
        if (!shuttingDown.load(std::memory_order_acquire))
            dsp.loadCustomSample(slotIndex, tmp, reader->sampleRate, file.getFileNameWithoutExtension().toUpperCase().substring(0, 14));
    });
}

bool NStageFXAudioProcessor::loadCustomSampleFromFile(int slotIndex, const juce::File& file)
{
    if (slotIndex < 0 || slotIndex >= 4 || !file.existsAsFile())
        return false;

    std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
    if (!reader || reader->lengthInSamples <= 0)
        return false;

    const int maxRead = static_cast<int>(std::min<int64_t>(reader->lengthInSamples, static_cast<int64_t>(reader->sampleRate * 5.0)));
    const int numCh = std::clamp(static_cast<int>(reader->numChannels), 1, 2);
    juce::AudioBuffer<float> tmp(numCh, maxRead);
    reader->read(&tmp, 0, maxRead, 0, true, numCh > 1);

    if (dsp.loadCustomSample(slotIndex, tmp, reader->sampleRate, file.getFileNameWithoutExtension().toUpperCase().substring(0, 14)))
    {
        customSamplePaths[static_cast<size_t>(slotIndex)] = file.getFullPathName();
        return true;
    }
    return false;
}

void NStageFXAudioProcessor::clearCustomSampleSlot(int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= 4)
        return;
    customSamplePaths[static_cast<size_t>(slotIndex)].clear();
    dsp.clearCustomSample(slotIndex);
}

NStageFXAudioProcessor::SnapshotData NStageFXAudioProcessor::captureCurrentSnapshot() const
{
    auto& st = const_cast<juce::AudioProcessorValueTreeState&>(apvts);
    SnapshotData s;
    s.valid       = true;
    s.macroMode   = nbundle::dsp::loadInt(st, NStageFX::params::kMacroMode, 3);
    s.macroAmount = nbundle::dsp::loadFloat(st, NStageFX::params::kMacroAmount, 0.0f);
    s.macroSub1   = nbundle::dsp::loadFloat(st, NStageFX::params::kMacroSub1, 50.0f);
    s.macroSub2   = nbundle::dsp::loadFloat(st, NStageFX::params::kMacroSub2, 50.0f);
    s.macroFreeze = nbundle::dsp::loadBool(st, NStageFX::params::kMacroFreeze, false);
    s.bandMode    = nbundle::dsp::loadInt(st, NStageFX::params::kBandMode, 0);
    s.bandLow     = nbundle::dsp::loadFloat(st, NStageFX::params::kBandLow, 0.0f);
    s.bandMid     = nbundle::dsp::loadFloat(st, NStageFX::params::kBandMid, 0.0f);
    s.bandHigh    = nbundle::dsp::loadFloat(st, NStageFX::params::kBandHigh, 0.0f);
    s.bandSub     = nbundle::dsp::loadFloat(st, NStageFX::params::kBandSub, 50.0f);
    s.fxDuck      = nbundle::dsp::loadFloat(st, NStageFX::params::kFxDuck, 25.0f);
    s.buildWidth  = nbundle::dsp::loadFloat(st, NStageFX::params::kBuildWidth, 35.0f);
    s.padPitch    = nbundle::dsp::loadFloat(st, NStageFX::params::kPadPitch, 0.0f);
    s.padDecay    = nbundle::dsp::loadFloat(st, NStageFX::params::kPadDecay, 100.0f);
    s.padTone     = nbundle::dsp::loadFloat(st, NStageFX::params::kPadTone, 0.0f);
    return s;
}

void NStageFXAudioProcessor::publishSnapshotsToDsp()
{
    std::array<NStageFX::Processor::DspSnapshot, 4> dst {};
    for (size_t i = 0; i < 4; ++i)
    {
        const auto& s = snapshots[i];
        auto& d = dst[i];
        d.valid       = s.valid;
        d.macroMode   = s.macroMode;
        d.macroAmount = s.macroAmount;
        d.macroSub1   = s.macroSub1;
        d.macroSub2   = s.macroSub2;
        d.macroFreeze = s.macroFreeze;
        d.bandMode    = s.bandMode;
        d.bandLow     = s.bandLow;
        d.bandMid     = s.bandMid;
        d.bandHigh    = s.bandHigh;
        d.bandSub     = s.bandSub;
        d.fxDuck      = s.fxDuck;
        d.buildWidth  = s.buildWidth;
        d.padPitch    = s.padPitch;
        d.padDecay    = s.padDecay;
        d.padTone     = s.padTone;
    }
    dsp.publishSnapshots(dst);
}

void NStageFXAudioProcessor::populateDefaultSnapshotsForPreset(int presetIdx)
{
    const auto base = captureCurrentSnapshot();
    // S1: Active Preset Base
    snapshots[0] = base;

    // S2: Clean / Drop Ready
    snapshots[1] = base;
    snapshots[1].macroAmount = 0.0f;
    snapshots[1].macroFreeze = false;
    snapshots[1].bandLow = 0.0f;
    snapshots[1].bandMid = 0.0f;
    snapshots[1].bandHigh = 0.0f;

    // S3: High-Energy Build-Up Peak
    snapshots[2] = base;
    snapshots[2].macroMode = (presetIdx % 2 == 0) ? NStageFX::params::MacroSpiralUp : NStageFX::params::MacroReverbUp;
    snapshots[2].macroAmount = 82.0f;
    snapshots[2].bandMode = NStageFX::params::BandCutAdd;
    snapshots[2].bandLow = -65.0f;
    snapshots[2].bandHigh = 28.0f;
    snapshots[2].fxDuck = 60.0f;
    snapshots[2].buildWidth = 80.0f;

    // S4: Breakdown / Stutter Chaos
    snapshots[3] = base;
    snapshots[3].macroMode = (presetIdx % 2 == 0) ? NStageFX::params::MacroHpfEcho : NStageFX::params::MacroCrushEcho;
    snapshots[3].macroAmount = 68.0f;
    snapshots[3].bandMode = NStageFX::params::BandChopRoll;
    snapshots[3].bandLow = 0.0f;
    snapshots[3].bandMid = -55.0f;
    snapshots[3].bandHigh = 58.0f;

    activeSnapshot.store(0, std::memory_order_relaxed);
    publishSnapshotsToDsp();
}

void NStageFXAudioProcessor::storeSnapshot(int index)
{
    const int idx = std::clamp(index, 0, kNumSnapshots - 1);
    snapshots[static_cast<size_t>(idx)] = captureCurrentSnapshot();
    activeSnapshot.store(idx, std::memory_order_relaxed);
    publishSnapshotsToDsp();
}

void NStageFXAudioProcessor::applySnapshotInterpolated(const SnapshotData& a, const SnapshotData& b, float t)
{
    const float u = std::clamp(t, 0.0f, 1.0f);
    auto lerp = [u](float x, float y) { return x + (y - x) * u; };

    if (u >= 0.5f)
    {
        nbundle::dsp::setParamPlain(apvts, NStageFX::params::kMacroMode,   static_cast<float>(b.macroMode));
        nbundle::dsp::setParamPlain(apvts, NStageFX::params::kMacroFreeze, b.macroFreeze ? 1.0f : 0.0f);
        nbundle::dsp::setParamPlain(apvts, NStageFX::params::kBandMode,    static_cast<float>(b.bandMode));
    }
    nbundle::dsp::setParamPlain(apvts, NStageFX::params::kMacroAmount, lerp(a.macroAmount, b.macroAmount));
    nbundle::dsp::setParamPlain(apvts, NStageFX::params::kMacroSub1,   lerp(a.macroSub1,   b.macroSub1));
    nbundle::dsp::setParamPlain(apvts, NStageFX::params::kMacroSub2,   lerp(a.macroSub2,   b.macroSub2));
    nbundle::dsp::setParamPlain(apvts, NStageFX::params::kBandLow,     lerp(a.bandLow,     b.bandLow));
    nbundle::dsp::setParamPlain(apvts, NStageFX::params::kBandMid,     lerp(a.bandMid,     b.bandMid));
    nbundle::dsp::setParamPlain(apvts, NStageFX::params::kBandHigh,    lerp(a.bandHigh,    b.bandHigh));
    nbundle::dsp::setParamPlain(apvts, NStageFX::params::kBandSub,     lerp(a.bandSub,     b.bandSub));
    nbundle::dsp::setParamPlain(apvts, NStageFX::params::kFxDuck,      lerp(a.fxDuck,      b.fxDuck));
    nbundle::dsp::setParamPlain(apvts, NStageFX::params::kBuildWidth,  lerp(a.buildWidth,  b.buildWidth));
    nbundle::dsp::setParamPlain(apvts, NStageFX::params::kPadPitch,    lerp(a.padPitch,    b.padPitch));
    nbundle::dsp::setParamPlain(apvts, NStageFX::params::kPadDecay,    lerp(a.padDecay,    b.padDecay));
    nbundle::dsp::setParamPlain(apvts, NStageFX::params::kPadTone,     lerp(a.padTone,     b.padTone));
}

void NStageFXAudioProcessor::recallSnapshot(int index)
{
    const int idx = std::clamp(index, 0, kNumSnapshots - 1);
    if (!snapshots[static_cast<size_t>(idx)].valid)
        return;
    activeSnapshot.store(idx, std::memory_order_relaxed);
    const auto cur = captureCurrentSnapshot();
    applySnapshotInterpolated(cur, snapshots[static_cast<size_t>(idx)], 1.0f);
}

void NStageFXAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    NStageFX::presets::applyPreset(apvts, clamped, true);
    populateDefaultSnapshotsForPreset(clamped);
}

const juce::String NStageFXAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NStageFX::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NStageFXAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    const int numPresets = static_cast<int>(NStageFX::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NStageFX::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Stage Ready (Init)";
}

juce::String NStageFXAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    const int numPresets = static_cast<int>(NStageFX::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NStageFX::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Performance";
}

bool NStageFXAudioProcessor::savePresetToFile(const juce::File& file)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (!xml)
        return false;
    xml->setAttribute("presetName", file.getFileNameWithoutExtension());
    for (int i = 0; i < 4; ++i)
        if (customSamplePaths[static_cast<size_t>(i)].isNotEmpty())
            xml->setAttribute("customSample" + juce::String(i), customSamplePaths[static_cast<size_t>(i)]);
    if (xml->writeTo(file))
    {
        customPresetName = file.getFileNameWithoutExtension();
        return true;
    }
    return false;
}

bool NStageFXAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (!xml)
        return false;
    auto vt = juce::ValueTree::fromXml(*xml);
    if (!vt.isValid() || vt.getType() != apvts.state.getType())
        return false;

    apvts.replaceState(vt);
    for (int i = 0; i < 4; ++i)
    {
        const auto p = xml->getStringAttribute("customSample" + juce::String(i));
        if (p.isNotEmpty() && juce::File(p).existsAsFile())
            loadCustomSampleFromFile(i, juce::File(p));
    }
    populateDefaultSnapshotsForPreset(0);
    customPresetName = file.getFileNameWithoutExtension();
    return true;
}

void NStageFXAudioProcessor::initPreset()
{
    setCurrentProgram(0);
}

void NStageFXAudioProcessor::selectSlot(bool slotB)
{
    if (slotB == slotBActive)
        return;
    if (slotBActive)
        slotBState = apvts.copyState();
    else
        slotAState = apvts.copyState();

    slotBActive = slotB;
    const auto& target = slotBActive ? slotBState : slotAState;
    if (target.isValid())
        apvts.replaceState(target.createCopy());
}

void NStageFXAudioProcessor::copyActiveToInactive()
{
    if (slotBActive)
        slotAState = apvts.copyState();
    else
        slotBState = apvts.copyState();
}

void NStageFXAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (!xml)
        return;
    xml->setAttribute("presetIndex", currentPresetIndex);
    xml->setAttribute("customPresetName", customPresetName);
    xml->setAttribute("activeSnapshot", activeSnapshot.load(std::memory_order_relaxed));
    for (int i = 0; i < 4; ++i)
        if (customSamplePaths[static_cast<size_t>(i)].isNotEmpty())
            xml->setAttribute("customSample" + juce::String(i), customSamplePaths[static_cast<size_t>(i)]);

    // Persist S1..S4 performance snapshots
    auto* snapsEl = xml->createNewChildElement("SNAPSHOTS");
    for (int i = 0; i < kNumSnapshots; ++i)
    {
        const auto& s = snapshots[static_cast<size_t>(i)];
        auto* el = snapsEl->createNewChildElement("SNAPSHOT");
        el->setAttribute("idx", i);
        el->setAttribute("valid", s.valid ? 1 : 0);
        el->setAttribute("macroMode", s.macroMode);
        el->setAttribute("macroAmount", static_cast<double>(s.macroAmount));
        el->setAttribute("macroSub1", static_cast<double>(s.macroSub1));
        el->setAttribute("macroSub2", static_cast<double>(s.macroSub2));
        el->setAttribute("macroFreeze", s.macroFreeze ? 1 : 0);
        el->setAttribute("bandMode", s.bandMode);
        el->setAttribute("bandLow", static_cast<double>(s.bandLow));
        el->setAttribute("bandMid", static_cast<double>(s.bandMid));
        el->setAttribute("bandHigh", static_cast<double>(s.bandHigh));
        el->setAttribute("bandSub", static_cast<double>(s.bandSub));
        el->setAttribute("fxDuck", static_cast<double>(s.fxDuck));
        el->setAttribute("buildWidth", static_cast<double>(s.buildWidth));
        el->setAttribute("padPitch", static_cast<double>(s.padPitch));
        el->setAttribute("padDecay", static_cast<double>(s.padDecay));
        el->setAttribute("padTone", static_cast<double>(s.padTone));
    }

    // Persist 32-step Pad Overdub pattern
    const auto pattern = dsp.getOverdubPatternSnapshot();
    auto* dubEl = xml->createNewChildElement("OVERDUB_PATTERN");
    for (int s = 0; s < NStageFX::Processor::kOverdubSteps; ++s)
    {
        const auto& st = pattern[static_cast<size_t>(s)];
        if (!st.active)
            continue;
        auto* el = dubEl->createNewChildElement("STEP");
        el->setAttribute("idx", s);
        el->setAttribute("slot", st.slot);
        el->setAttribute("pitch", static_cast<double>(st.pitchSt));
        el->setAttribute("rev", st.reverse ? 1 : 0);
    }

    copyXmlToBinary(*xml, destData);
}

void NStageFXAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (!xml)
        return;
    if (xml->hasTagName(apvts.state.getType()))
    {
        currentPresetIndex = xml->getIntAttribute("presetIndex", 0);
        customPresetName = xml->getStringAttribute("customPresetName");
        apvts.replaceState(juce::ValueTree::fromXml(*xml));
        for (int i = 0; i < 4; ++i)
        {
            const auto p = xml->getStringAttribute("customSample" + juce::String(i));
            if (p.isNotEmpty())
                loadCustomSampleAsync(i, juce::File(p));
        }

        // Restore S1..S4 snapshots if saved, otherwise populate defaults
        bool restoredSnaps = false;
        if (auto* snapsEl = xml->getChildByName("SNAPSHOTS"))
        {
            for (auto* el : snapsEl->getChildWithTagNameIterator("SNAPSHOT"))
            {
                const int idx = el->getIntAttribute("idx", -1);
                if (idx < 0 || idx >= kNumSnapshots)
                    continue;
                auto& s = snapshots[static_cast<size_t>(idx)];
                s.valid       = el->getIntAttribute("valid", 1) != 0;
                s.macroMode   = el->getIntAttribute("macroMode", 3);
                s.macroAmount = static_cast<float>(el->getDoubleAttribute("macroAmount", 0.0));
                s.macroSub1   = static_cast<float>(el->getDoubleAttribute("macroSub1", 50.0));
                s.macroSub2   = static_cast<float>(el->getDoubleAttribute("macroSub2", 50.0));
                s.macroFreeze = el->getIntAttribute("macroFreeze", 0) != 0;
                s.bandMode    = el->getIntAttribute("bandMode", 0);
                s.bandLow     = static_cast<float>(el->getDoubleAttribute("bandLow", 0.0));
                s.bandMid     = static_cast<float>(el->getDoubleAttribute("bandMid", 0.0));
                s.bandHigh    = static_cast<float>(el->getDoubleAttribute("bandHigh", 0.0));
                s.bandSub     = static_cast<float>(el->getDoubleAttribute("bandSub", 50.0));
                s.fxDuck      = static_cast<float>(el->getDoubleAttribute("fxDuck", 25.0));
                s.buildWidth  = static_cast<float>(el->getDoubleAttribute("buildWidth", 35.0));
                s.padPitch    = static_cast<float>(el->getDoubleAttribute("padPitch", 0.0));
                s.padDecay    = static_cast<float>(el->getDoubleAttribute("padDecay", 100.0));
                s.padTone     = static_cast<float>(el->getDoubleAttribute("padTone", 0.0));
                restoredSnaps = true;
            }
        }
        if (restoredSnaps)
        {
            activeSnapshot.store(std::clamp(xml->getIntAttribute("activeSnapshot", 0), 0, kNumSnapshots - 1),
                                 std::memory_order_relaxed);
            publishSnapshotsToDsp();
        }
        else
        {
            populateDefaultSnapshotsForPreset(currentPresetIndex);
        }

        // Restore 32-step Pad Overdub pattern
        std::array<NStageFX::Processor::OverdubStepData, NStageFX::Processor::kOverdubSteps> pattern {};
        if (auto* dubEl = xml->getChildByName("OVERDUB_PATTERN"))
        {
            for (auto* el : dubEl->getChildWithTagNameIterator("STEP"))
            {
                const int idx = el->getIntAttribute("idx", -1);
                if (idx < 0 || idx >= NStageFX::Processor::kOverdubSteps)
                    continue;
                auto& st = pattern[static_cast<size_t>(idx)];
                st.active  = true;
                st.slot    = std::clamp(el->getIntAttribute("slot", 0), 0, 3);
                st.pitchSt = static_cast<float>(el->getDoubleAttribute("pitch", 0.0));
                st.reverse = el->getIntAttribute("rev", 0) != 0;
            }
        }
        dsp.loadOverdubPattern(pattern);
    }
}

juce::AudioProcessorEditor* NStageFXAudioProcessor::createEditor()
{
    return new NStageFXAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NStageFXAudioProcessor();
}
