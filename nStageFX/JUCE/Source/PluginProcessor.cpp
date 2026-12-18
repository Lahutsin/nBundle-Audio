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
    NStageFX::presets::applyPreset(apvts, 0, false);
    populateDefaultSnapshotsForPreset(0);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
}

void NStageFXAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    dsp.prepare(activeSampleRate, samplesPerBlock);
    safetyGuard.prepare(activeSampleRate);

    for (int i = 0; i < 4; ++i)
    {
        if (customSamplePaths[static_cast<size_t>(i)].isNotEmpty())
        {
            juce::File f(customSamplePaths[static_cast<size_t>(i)]);
            if (f.existsAsFile())
                loadCustomSampleFromFile(i, f);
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

    auto mainBuf = getBusBuffer(buffer, true, 0);
    const juce::AudioBuffer<float>* scPtr = nullptr;
    juce::AudioBuffer<float> scBuf;
    if (getBusCount(true) > 1)
    {
        if (const auto* scBus = getBus(true, 1); scBus != nullptr && scBus->isEnabled())
        {
            scBuf = getBusBuffer(buffer, true, 1);
            if (scBuf.getNumChannels() > 0 && scBuf.getNumSamples() == mainBuf.getNumSamples())
                scPtr = &scBuf;
        }
    }

    dsp.process(mainBuf, midi, apvts, lastHostBpm.load(std::memory_order_relaxed), hostPlaying, hostPpq, scPtr);
    safetyGuard.process(mainBuf);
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

    activeSnapshot = 0;
    morphActive = false;
}

void NStageFXAudioProcessor::storeSnapshot(int index)
{
    const int idx = std::clamp(index, 0, kNumSnapshots - 1);
    snapshots[static_cast<size_t>(idx)] = captureCurrentSnapshot();
    activeSnapshot = idx;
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
    activeSnapshot = idx;
    morphFrom = captureCurrentSnapshot();
    morphTo = snapshots[static_cast<size_t>(idx)];
    morphProgress = 0.0f;
    morphActive = true;
    // Apply immediate step if headless (no editor ticking)
    if (getActiveEditor() == nullptr)
    {
        applySnapshotInterpolated(morphFrom, morphTo, 1.0f);
        morphActive = false;
    }
}

void NStageFXAudioProcessor::tickSnapshotMorph()
{
    if (!morphActive)
        return;
    morphProgress = std::min(1.0f, morphProgress + 0.16f); // ~200 ms smooth morph @ 30 Hz
    const float shaped = morphProgress * morphProgress * (3.0f - 2.0f * morphProgress);
    applySnapshotInterpolated(morphFrom, morphTo, shaped);
    if (morphProgress >= 1.0f)
        morphActive = false;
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
    for (int i = 0; i < 4; ++i)
        if (customSamplePaths[static_cast<size_t>(i)].isNotEmpty())
            xml->setAttribute("customSample" + juce::String(i), customSamplePaths[static_cast<size_t>(i)]);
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
            if (p.isNotEmpty() && juce::File(p).existsAsFile())
                loadCustomSampleFromFile(i, juce::File(p));
        }
        populateDefaultSnapshotsForPreset(currentPresetIndex);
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
