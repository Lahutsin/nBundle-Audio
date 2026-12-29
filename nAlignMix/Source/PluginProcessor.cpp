#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

NAlignMixAudioProcessor::NAlignMixAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, &undoManager, "PARAMETERS", NAlignMix::params::createParameterLayout())
{
    NAlignMix::presets::applyPreset(apvts, 0);
    hubChannel = sharedHub->registerTrack(0);
    lastSyncedGroup.store(0, std::memory_order_relaxed);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
}

NAlignMixAudioProcessor::~NAlignMixAudioProcessor()
{
    cancelPendingUpdate();
    if (hubChannel)
        sharedHub->unregisterTrack(hubChannel->id);
}

void NAlignMixAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    dsp.prepare(activeSampleRate, samplesPerBlock);
    safetyGuard.prepare(activeSampleRate);
    latencyReporter.reportImmediate(dsp.computePdcSamples(apvts));
}

void NAlignMixAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NAlignMixAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn  = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();
    if (mainOut != juce::AudioChannelSet::stereo() && mainOut != juce::AudioChannelSet::mono())
        return false;
    if (mainIn != mainOut)
        return false;
    return true;
}

void NAlignMixAudioProcessor::updateTrackProperties(const TrackProperties& properties)
{
    if (!userRenamedTrack && properties.name.has_value() && properties.name->isNotEmpty() && hubChannel)
        hubChannel->setName(*properties.name);
}

void NAlignMixAudioProcessor::setTrackName(const juce::String& name, bool userEdited)
{
    if (userEdited)
        userRenamedTrack = true;
    if (hubChannel && name.trim().isNotEmpty())
        hubChannel->setName(name.trim());
}

juce::String NAlignMixAudioProcessor::getTrackName() const
{
    return hubChannel ? hubChannel->getName() : "Track";
}

int NAlignMixAudioProcessor::getCurrentGroupIndex() const noexcept
{
    return std::clamp(nbundle::dsp::loadInt(const_cast<juce::AudioProcessorValueTreeState&>(apvts),
                                            NAlignMix::params::kGroup, 0),
                      0, NAlignMix::params::kGroupCount - 1);
}

void NAlignMixAudioProcessor::syncGroupMembership()
{
    const int grp = getCurrentGroupIndex();
    if (grp != lastSyncedGroup.load(std::memory_order_relaxed) && hubChannel)
    {
        lastSyncedGroup.store(grp, std::memory_order_release);
        sharedHub->setTrackGroup(hubChannel->id, grp);
    }
}

void NAlignMixAudioProcessor::makeThisTrackReference()
{
    syncGroupMembership();
    if (hubChannel)
        sharedHub->setReferenceTrack(getCurrentGroupIndex(), hubChannel->id);
}

void NAlignMixAudioProcessor::setGroupReference(uint64_t trackId)
{
    syncGroupMembership();
    sharedHub->setReferenceTrack(getCurrentGroupIndex(), trackId);
}

NAlignMix::SolveConfig NAlignMixAudioProcessor::buildSolveConfig() const noexcept
{
    auto& st = const_cast<juce::AudioProcessorValueTreeState&>(apvts);
    NAlignMix::SolveConfig cfg;
    cfg.alignMode   = nbundle::dsp::loadInt(st, NAlignMix::params::kAlignMode, 1);
    cfg.pdcMode     = nbundle::dsp::loadBool(st, NAlignMix::params::kPdcMode, true);
    cfg.focusHpf    = nbundle::dsp::loadFloat(st, NAlignMix::params::kFocusHpf, 40.0f);
    cfg.focusLpf    = nbundle::dsp::loadFloat(st, NAlignMix::params::kFocusLpf, 8000.0f);
    cfg.spectralAmt = nbundle::dsp::loadFloat(st, NAlignMix::params::kSpectralAmt, 75.0f);
    return cfg;
}

void NAlignMixAudioProcessor::triggerAlignGroup()
{
    syncGroupMembership();
    sharedHub->requestGroupAlign(getCurrentGroupIndex(), buildSolveConfig());
}

void NAlignMixAudioProcessor::resetGroup()
{
    syncGroupMembership();
    sharedHub->resetGroup(getCurrentGroupIndex());
}

bool NAlignMixAudioProcessor::solveGroupSync()
{
    syncGroupMembership();
    return sharedHub->solveGroupSync(getCurrentGroupIndex(), buildSolveConfig());
}

void NAlignMixAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    // Detect if group parameter changed via host automation -> lock-free atomic mirror + async reference sync
    const int grp = getCurrentGroupIndex();
    if (hubChannel && hubChannel->groupIndex.load(std::memory_order_relaxed) != grp)
    {
        hubChannel->groupIndex.store(grp, std::memory_order_relaxed);
        hubChannel->isReference.store(false, std::memory_order_relaxed);
    }
    if (grp != lastSyncedGroup.load(std::memory_order_acquire))
        triggerAsyncUpdate();

    dsp.process(buffer, getPlayHead(), hubChannel.get(), apvts);
    safetyGuard.process(buffer);

    latencyReporter.report(dsp.computePdcSamples(apvts));

    // Check if AlignGroupHub published a new group alignment solution for this track
    if (hubChannel)
    {
        const uint64_t pubSer = hubChannel->publishedSolutionSerial.load(std::memory_order_acquire);
        if (pubSer != lastAppliedSolutionSerial.load(std::memory_order_relaxed))
            triggerAsyncUpdate();
    }
}

void NAlignMixAudioProcessor::handleAsyncUpdate()
{
    syncGroupMembership();
    applyPendingSolutionNow();
}

void NAlignMixAudioProcessor::applyPendingSolutionNow()
{
    if (!hubChannel)
        return;

    const uint64_t pubSer = hubChannel->publishedSolutionSerial.load(std::memory_order_acquire);
    if (pubSer == 0 || pubSer == lastAppliedSolutionSerial.load(std::memory_order_relaxed))
        return;

    NAlignMix::TrackSolution sol;
    {
        const juce::SpinLock::ScopedLockType sl(hubChannel->solutionLock);
        sol = hubChannel->solution;
    }
    const bool isReset = hubChannel->resetRequested.exchange(false, std::memory_order_acq_rel);
    lastAppliedSolutionSerial.store(pubSer, std::memory_order_release);

    undoManager.beginNewTransaction(isReset ? "Reset Group" : "Align Group");
    nbundle::dsp::setParamPlain(apvts, NAlignMix::params::kDelayMs,     std::clamp(sol.delayMs, -25.0f, 25.0f));
    nbundle::dsp::setParamPlain(apvts, NAlignMix::params::kFineSamples, std::clamp(sol.fineSamples, -50.0f, 50.0f));
    nbundle::dsp::setParamPlain(apvts, NAlignMix::params::kInvert,      sol.invert ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, NAlignMix::params::kPhaseDeg,    std::clamp(sol.phaseDeg, 0.0f, 360.0f));
    nbundle::dsp::setParamPlain(apvts, NAlignMix::params::kPhaseFreq,   std::clamp(sol.phaseFreq, 40.0f, 2000.0f));

    if (sol.hasSpectralIr && !isReset)
        dsp.loadSpectralIr(sol.spectralIr);
    else
        dsp.clearSpectralIr();

    dsp.setStereoSkewSamples(isReset ? 0.0 : static_cast<double>(sol.stereoSkewSamples));
}

NAlignMix::TrackSolution NAlignMixAudioProcessor::getLatestSolutionSnapshot() const
{
    if (!hubChannel)
        return {};
    const juce::SpinLock::ScopedLockType sl(hubChannel->solutionLock);
    return hubChannel->solution;
}

NAlignMix::GroupStatusSnapshot NAlignMixAudioProcessor::getGroupStatus() const
{
    return sharedHub->getGroupStatus(getCurrentGroupIndex(), getTrackId());
}

void NAlignMixAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    NAlignMix::presets::applyPreset(apvts, clamped);
}

const juce::String NAlignMixAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NAlignMix::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NAlignMixAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    const int numPresets = static_cast<int>(NAlignMix::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NAlignMix::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Live Drum Kit (Full)";
}

juce::String NAlignMixAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    const int numPresets = static_cast<int>(NAlignMix::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NAlignMix::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Drums";
}

bool NAlignMixAudioProcessor::savePresetToFile(const juce::File& file)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (!xml)
        return false;
    xml->setAttribute("presetName", file.getFileNameWithoutExtension());
    if (xml->writeTo(file))
    {
        customPresetName = file.getFileNameWithoutExtension();
        return true;
    }
    return false;
}

bool NAlignMixAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (!xml)
        return false;
    auto vt = juce::ValueTree::fromXml(*xml);
    if (!vt.isValid() || vt.getType() != apvts.state.getType())
        return false;
    apvts.replaceState(vt);
    syncGroupMembership();
    customPresetName = file.getFileNameWithoutExtension();
    return true;
}

void NAlignMixAudioProcessor::initPreset()
{
    setCurrentProgram(11); // Init / Neutral
}

void NAlignMixAudioProcessor::selectSlot(bool slotB)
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
    syncGroupMembership();
}

void NAlignMixAudioProcessor::copyActiveToInactive()
{
    auto copy = apvts.copyState();
    if (slotBActive)
        slotAState = std::move(copy);
    else
        slotBState = std::move(copy);
}

void NAlignMixAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (xml)
    {
        xml->setAttribute("presetIndex", currentPresetIndex);
        xml->setAttribute("customPresetName", customPresetName);
        xml->setAttribute("trackName", getTrackName());
        xml->setAttribute("userRenamed", userRenamedTrack);
        xml->setAttribute("isReference", hubChannel ? hubChannel->isReference.load(std::memory_order_relaxed) : false);

        std::array<float, NAlignMix::kSpectralIrSize> savedIr {};
        const bool hasSpecIr = dsp.getSavedSpectralIr(savedIr);
        xml->setAttribute("spectralActive", hasSpecIr);
        if (hasSpecIr)
            xml->setAttribute("spectralIrB64", juce::Base64::toBase64(savedIr.data(), savedIr.size() * sizeof(float)));

        xml->setAttribute("stereoSkewSamples", dsp.getStereoSkewSamples());
        copyXmlToBinary(*xml, destData);
    }
}

void NAlignMixAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml)
    {
        currentPresetIndex = xml->getIntAttribute("presetIndex", 0);
        customPresetName = xml->getStringAttribute("customPresetName", {});
        const auto savedName = xml->getStringAttribute("trackName", {});
        const bool renamed = xml->getBoolAttribute("userRenamed", false);
        const bool wasRef = xml->getBoolAttribute("isReference", false);
        const bool specActive = xml->getBoolAttribute("spectralActive", false);
        const auto specB64 = xml->getStringAttribute("spectralIrB64", {});

        auto vt = juce::ValueTree::fromXml(*xml);
        if (vt.isValid() && vt.getType() == apvts.state.getType())
            apvts.replaceState(vt);

        syncGroupMembership();
        if (savedName.isNotEmpty())
            setTrackName(savedName, renamed);
        if (wasRef)
            makeThisTrackReference();

        bool restoredSpec = false;
        if (specActive && specB64.isNotEmpty())
        {
            juce::MemoryOutputStream mos;
            std::array<float, NAlignMix::kSpectralIrSize> restoredIr {};
            if (juce::Base64::convertFromBase64(mos, specB64)
                && mos.getDataSize() == restoredIr.size() * sizeof(float))
            {
                std::memcpy(restoredIr.data(), mos.getData(), restoredIr.size() * sizeof(float));
                bool allFinite = true;
                for (float v : restoredIr)
                {
                    if (!std::isfinite(v))
                    {
                        allFinite = false;
                        break;
                    }
                }
                if (allFinite)
                {
                    dsp.loadSpectralIr(restoredIr);
                    if (hubChannel)
                    {
                        const juce::SpinLock::ScopedLockType sl(hubChannel->solutionLock);
                        hubChannel->solution.hasSpectralIr = true;
                        hubChannel->solution.spectralIr = restoredIr;
                    }
                    restoredSpec = true;
                }
            }
        }
        if (!restoredSpec)
            dsp.clearSpectralIr();
        dsp.setStereoSkewSamples(xml->getDoubleAttribute("stereoSkewSamples", 0.0));
    }
}

juce::AudioProcessorEditor* NAlignMixAudioProcessor::createEditor()
{
    return new NAlignMixAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NAlignMixAudioProcessor();
}
