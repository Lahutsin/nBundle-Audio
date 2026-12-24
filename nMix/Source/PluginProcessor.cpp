#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>

NMixAudioProcessor::NMixAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, &undoManager, "NMIX_PARAMS", NMix::params::createLayout())
{
    dsp.bindParameters(apvts);
    mySlot = sharedHub->registerInstance("Track", false);
    {
        std::lock_guard<std::mutex> lock(mySlot->controlMutex);
        mySlot->applyControls = [this](const auto& command) { applyTrackControlStateToApvts(command); };
        mySlot->readControls = [this] { return dsp.readTrackStateFromParams(); };
    }
    NMix::applyFactoryPreset(apvts, 0);
    pushLocalApvtsToSlot();
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
}

NMixAudioProcessor::~NMixAudioProcessor()
{
    if (mySlot)
    {
        std::lock_guard<std::mutex> lock(mySlot->controlMutex);
        mySlot->applyControls = {};
        mySlot->readControls = {};
    }
    if (mySlot)
        sharedHub->unregisterInstance(mySlot);
}

void NMixAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    if (mySlot->sampleRate.load() != activeSampleRate)
        mySlot->resetFullTrackStats();
    dsp.prepare(activeSampleRate, samplesPerBlock);
    dsp.updateSlotMirrors(*mySlot);
    safetyGuard.prepare(activeSampleRate);
    dsp.updateLatency(sharedHub->isGlobalPhaseLinear());
    latencyReporter.reportImmediate(dsp.getLatencySamples());
}

void NMixAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NMixAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn  = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();
    if (mainOut != juce::AudioChannelSet::stereo() && mainOut != juce::AudioChannelSet::mono())
        return false;
    if (mainIn != mainOut && mainIn != juce::AudioChannelSet::mono())
        return false;
    return true;
}

void NMixAudioProcessor::updateTrackProperties(const TrackProperties& properties)
{
    if (properties.name.has_value() && properties.name->isNotEmpty())
        setCustomTrackName(*properties.name);
}

void NMixAudioProcessor::setCustomTrackName(const juce::String& name)
{
    customTrackName = name.trim();
    if (mySlot && customTrackName.isNotEmpty())
        sharedHub->setTrackName(mySlot->id, customTrackName);
}

juce::String NMixAudioProcessor::getCustomTrackName() const
{
    if (mySlot)
    {
        std::lock_guard<std::mutex> lock(mySlot->stateMutex);
        return mySlot->trackName;
    }
    return customTrackName;
}

void NMixAudioProcessor::applyTrackControlStateToApvts(const NMix::TrackControlState& s)
{
    using namespace NMix::params;
    auto set = [&](const char* id, float val) {
        if (auto* p = apvts.getParameter(id))
        {
            const auto next = p->convertTo0to1(val);
            if (std::abs(p->getValue() - next) > 1.0e-6f)
                p->setValueNotifyingHost(next);
        }
    };

    set(kTrackRole,      static_cast<float>(s.trackRole));
    set(kPan,            s.pan);
    set(kDepth,          s.depth);
    set(kGainDb,         s.gainDb);
    set(kWidthPct,       s.widthPct);
    set(kSolo,           s.solo ? 1.0f : 0.0f);
    set(kMute,           s.mute ? 1.0f : 0.0f);
    set(kPower,          s.power ? 1.0f : 0.0f);

    set(kAlignOn,        s.alignOn ? 1.0f : 0.0f);
    set(kAlignDelayMs,   s.alignDelayMs);
    set(kAlignInvert,    s.alignInvert ? 1.0f : 0.0f);
    set(kAlignPhaseDeg,  s.alignPhaseDeg);
    set(kAlignPhaseFreq, s.alignPhaseFreq);

    set(kEqOn,           s.eqOn ? 1.0f : 0.0f);
    set(kHpfHz,          s.hpfHz);
    set(kLpfHz,          s.lpfHz);
    set(kEqLowFreq,      s.eqLowFreq);
    set(kEqLowGain,      s.eqLowGain);
    set(kEqLmfFreq,      s.eqLmfFreq);
    set(kEqLmfGain,      s.eqLmfGain);
    set(kEqLmfQ,         s.eqLmfQ);
    set(kEqHmfFreq,      s.eqHmfFreq);
    set(kEqHmfGain,      s.eqHmfGain);
    set(kEqHmfQ,         s.eqHmfQ);
    set(kEqHighFreq,     s.eqHighFreq);
    set(kEqHighGain,     s.eqHighGain);
    set(kUnmaskAmount,   s.unmaskAmount);
    set(kSculptAmount,   s.sculptAmount);

    set(kCompOn,         s.compOn ? 1.0f : 0.0f);
    set(kCompStyle,      static_cast<float>(s.compStyle));
    set(kCompThresh,     s.compThresh);
    set(kCompRatio,      s.compRatio);
    set(kCompAttack,     s.compAttack);
    set(kCompRelease,    s.compRelease);
    set(kTransientPunch, s.transientPunch);
    set(kDensityAmount,  s.densityAmount);
    set(kClipperAmount,  s.clipperAmount);

    set(kSatOn,          s.satOn ? 1.0f : 0.0f);
    set(kSatModel,       static_cast<float>(s.satModel));
    set(kSatDrive,       s.satDrive);
    set(kSatTone,        s.satTone);

    set(kWidthOn,        s.widthOn ? 1.0f : 0.0f);
    set(kMonoMakerHz,    s.monoMakerHz);

    set(kSpaceOn,        s.spaceOn ? 1.0f : 0.0f);
    set(kReverbSend,     s.reverbSend);
    set(kReverbDecay,    s.reverbDecay);
    set(kDelaySend,      s.delaySend);
    set(kDelayDiv,       static_cast<float>(s.delayDiv));
    dsp.updateLatency(sharedHub->isGlobalPhaseLinear());
    latencyReporter.report(dsp.getLatencySamples());
}

void NMixAudioProcessor::pushLocalApvtsToSlot()
{
    if (!mySlot)
        return;
    const auto st = dsp.readTrackStateFromParams();
    {
        std::lock_guard<std::mutex> lock(mySlot->stateMutex);
        mySlot->currentState = st;
    }
    dsp.updateSlotMirrors(*mySlot);
    if (mySlot->isMaster.load())
    {
        sharedHub->setGlobalGenre(static_cast<NMix::GenreId>(nbundle::dsp::loadInt(apvts, NMix::params::kGenre, 0)));
        sharedHub->setGlobalPhaseLinear(nbundle::dsp::loadBool(apvts, NMix::params::kPhaseLinearMode, true));
    }
    dsp.updateLatency(sharedHub->isGlobalPhaseLinear());
    latencyReporter.report(dsp.getLatencySamples());
}

void NMixAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused(midiMessages);
    juce::ScopedNoDenormals noDenormals;

    if (getMainBusNumInputChannels() == 1 && buffer.getNumChannels() >= 2)
        buffer.copyFrom(1, 0, buffer, 0, 0, buffer.getNumSamples());

    if (mySlot)
        dsp.process(buffer, getPlayHead(), *sharedHub, *mySlot, isNonRealtime());

    safetyGuard.process(buffer);
    latencyReporter.report(dsp.getLatencySamples());
}

void NMixAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    NMix::applyFactoryPreset(apvts, clamped);
    pushLocalApvtsToSlot();
}

const juce::String NMixAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NMix::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NMixAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(NMix::kFactoryPresets.size()))
        return NMix::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Modern Pop Console";
}

juce::String NMixAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(NMix::kFactoryPresets.size()))
        return NMix::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Genre";
}

bool NMixAudioProcessor::savePresetToFile(const juce::File& file)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (!xml) return false;
    xml->setAttribute("presetName", file.getFileNameWithoutExtension());
    if (xml->writeTo(file))
    {
        customPresetName = file.getFileNameWithoutExtension();
        return true;
    }
    return false;
}

bool NMixAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (!xml) return false;
    auto vt = juce::ValueTree::fromXml(*xml);
    if (!vt.isValid() || vt.getType() != apvts.state.getType())
        return false;
    apvts.replaceState(vt);
    customPresetName = file.getFileNameWithoutExtension();
    pushLocalApvtsToSlot();
    return true;
}

void NMixAudioProcessor::initPreset()
{
    setCurrentProgram(static_cast<int>(NMix::kFactoryPresets.size()) - 1);
}

void NMixAudioProcessor::selectSlot(bool slotB)
{
    if (slotB == slotBActive) return;
    if (slotBActive) slotBState = apvts.copyState();
    else             slotAState = apvts.copyState();
    slotBActive = slotB;
    const auto& target = slotBActive ? slotBState : slotAState;
    if (target.isValid())
    {
        apvts.replaceState(target.createCopy());
        pushLocalApvtsToSlot();
    }
}

void NMixAudioProcessor::copyActiveToInactive()
{
    auto copy = apvts.copyState();
    if (slotBActive) slotAState = std::move(copy);
    else             slotBState = std::move(copy);
}

void NMixAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (!xml) return;
    xml->setAttribute("customTrackName", getCustomTrackName());
    xml->setAttribute("presetIndex", currentPresetIndex);
    xml->setAttribute("customPresetName", customPresetName);
    // Do not retain old serialized metadata when the project is saved again.
    xml->removeAttribute("referencePath");
    xml->deleteAllChildElementsWithTagName("NMIX_REFERENCE");
    xml->setAttribute("automaticRole", mySlot->automaticRole.load());
    if (mySlot->isMaster.load())
    {
        const auto ref = sharedHub->getReferenceProfile();
        if (ref.loaded)
        {
            auto* profile = xml->createNewChildElement("NMIX_REFERENCE");
            profile->setAttribute("name", ref.name);
            profile->setAttribute("count", ref.trackCount);
            profile->setAttribute("lufs", ref.integratedLufs);
            profile->setAttribute("width", ref.stereoWidth);
            for (int b = 0; b < NMix::kSpecBands; ++b)
            {
                profile->setAttribute("center" + juce::String(b), ref.centerDb[b]);
                profile->setAttribute("spread" + juce::String(b), ref.bandSpreadDb[b]);
            }
        }
    }
    copyXmlToBinary(*xml, destData);
}

void NMixAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (!xml) return;

    const auto savedName = xml->getStringAttribute("customTrackName");
    currentPresetIndex = xml->getIntAttribute("presetIndex", 0);
    customPresetName = xml->getStringAttribute("customPresetName");
    const auto savedRefPath = xml->getStringAttribute("referencePath");
    NMix::ReferenceProfile ref;
    if (const auto* profile = xml->getChildByName("NMIX_REFERENCE"))
    {
        ref.name = profile->getStringAttribute("name");
        ref.trackCount = std::max(1, profile->getIntAttribute("count", 1));
        ref.integratedLufs = static_cast<float>(profile->getDoubleAttribute("lufs", -10));
        ref.stereoWidth = static_cast<float>(profile->getDoubleAttribute("width", 1));
        ref.loaded = std::isfinite(ref.integratedLufs) && std::isfinite(ref.stereoWidth);
        for (int b = 0; b < NMix::kSpecBands; ++b)
        {
            ref.centerDb[b] = static_cast<float>(profile->getDoubleAttribute("center" + juce::String(b)));
            ref.bandSpreadDb[b] = static_cast<float>(profile->getDoubleAttribute("spread" + juce::String(b), 2.8));
            ref.loaded &= std::isfinite(ref.centerDb[b]) && std::isfinite(ref.bandSpreadDb[b]);
        }
        xml->deleteAllChildElementsWithTagName("NMIX_REFERENCE");
    }

    auto vt = juce::ValueTree::fromXml(*xml);
    if (vt.isValid() && vt.getType() == apvts.state.getType())
        apvts.replaceState(vt);

    if (savedName.isNotEmpty())
        setCustomTrackName(savedName);
    if (xml->hasAttribute("automaticRole"))
        mySlot->automaticRole.store(std::clamp(xml->getIntAttribute("automaticRole"), 0, NMix::kNumTrackRoles - 1));
    pushLocalApvtsToSlot();

    if (mySlot->isMaster.load())
        sharedHub->restoreReference(ref);
    if (mySlot->isMaster.load() && !ref.loaded && savedRefPath.isNotEmpty())
    {
        juce::File rf(savedRefPath);
        if (rf.existsAsFile())
            sharedHub->loadReferenceFileAsync(rf);
    }
}

juce::AudioProcessorEditor* NMixAudioProcessor::createEditor()
{
    return new NMixAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NMixAudioProcessor();
}
