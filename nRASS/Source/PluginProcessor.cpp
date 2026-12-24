#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

NRassAudioProcessor::NRassAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undoManager, "PARAMETERS", NRass::params::createParameterLayout())
{
    engine.bindParameters(apvts);
    NRass::presets::applyPreset(apvts, 0);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
}

NRassAudioProcessor::~NRassAudioProcessor()
{
    cancelPendingUpdate();
}

void NRassAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    scCopyBuffer.setSize(2, std::max(samplesPerBlock, 8192), false, true, true);
    engine.bindParameters(apvts);
    engine.prepare(activeSampleRate, samplesPerBlock);
    safetyGuard.prepare(activeSampleRate);
    latencyReporter.reportImmediate(0);
}

void NRassAudioProcessor::releaseResources()
{
    engine.reset();
    safetyGuard.reset();
}

bool NRassAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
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

void NRassAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    latencyReporter.report(0);

    const int numSamples = buffer.getNumSamples();
    auto mainOutBuf = getBusBuffer(buffer, false, 0);
    if (mainOutBuf.getNumChannels() <= 0 || numSamples <= 0)
        return;

    const int mainInCh = getMainBusNumInputChannels();
    const int mainOutCh = mainOutBuf.getNumChannels();

    const juce::AudioBuffer<float>* scPtr = nullptr;
    juce::AudioBuffer<float> scBuf;
    juce::AudioBuffer<float> scAliasView;
    if (getBusCount(true) > 1)
    {
        if (const auto* scBus = getBus(true, 1); scBus != nullptr && scBus->isEnabled())
        {
            scBuf = getBusBuffer(buffer, true, 1);
            if (scBuf.getNumChannels() > 0 && scBuf.getNumSamples() == numSamples)
                scPtr = &scBuf;
        }
    }

    if (mainInCh == 1 && mainOutCh >= 2)
    {
        if (scPtr != nullptr && numSamples <= scCopyBuffer.getNumSamples())
        {
            const int scCh = std::min(2, scPtr->getNumChannels());
            for (int c = 0; c < scCh; ++c)
                scCopyBuffer.copyFrom(c, 0, *scPtr, c, 0, numSamples);
            scAliasView.setDataToReferTo(scCopyBuffer.getArrayOfWritePointers(), scCh, numSamples);
            scPtr = &scAliasView;
        }
        mainOutBuf.copyFrom(1, 0, mainOutBuf, 0, 0, numSamples);
    }

    engine.process(mainOutBuf, scPtr, getPlayHead());
    safetyGuard.process(mainOutBuf);

    float trackedMs = 0.0f;
    if (engine.consumeTrackedDelayUpdate(trackedMs))
    {
        pendingTrackMs.store(trackedMs, std::memory_order_relaxed);
        trackUpdatePending.store(true, std::memory_order_release);
        if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
            triggerAsyncUpdate();
    }
}

void NRassAudioProcessor::handleAsyncUpdate()
{
    if (trackUpdatePending.exchange(false, std::memory_order_acq_rel))
    {
        const float nextDelay = std::clamp(pendingTrackMs.load(std::memory_order_relaxed), -50.0f, 200.0f);
        nbundle::dsp::setParamPlain(apvts, NRass::params::kRefDelayMs, nextDelay);
    }
}

void NRassAudioProcessor::applyDelayFinder()
{
    const auto snap = engine.getSnapshot();
    if (!snap.delayValid)
        return;

    const double totalMs = std::clamp(static_cast<double>(snap.detectedDelayMs), -50.0, 200.0);
    const double coarseMs = std::clamp(std::round(totalMs * 100.0) * 0.01, -50.0, 200.0);
    const double residualMs = totalMs - coarseMs;
    const double sr = std::max(8000.0, snap.sampleRate);
    const double residualSamples = std::clamp(residualMs * (sr * 0.001), -50.0, 50.0);

    undoManager.beginNewTransaction("Find Delay");
    nbundle::dsp::setParamPlain(apvts, NRass::params::kRefDelayMs, static_cast<float>(coarseMs));
    nbundle::dsp::setParamPlain(apvts, NRass::params::kFineSamples, static_cast<float>(residualSamples));
    nbundle::dsp::setParamPlain(apvts, NRass::params::kInvertMeas, snap.detectedInvert ? 1.0f : 0.0f);
}

void NRassAudioProcessor::captureTrace(int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= NRass::kMaxTraces)
        return;
    const auto snap = engine.getSnapshot();
    const int viewMode = nbundle::dsp::loadInt(apvts, NRass::params::kViewMode, 0);
    auto& tr = traces[static_cast<size_t>(slotIndex)];
    tr.active = true;
    tr.visible = true;
    tr.label = "T" + juce::String(slotIndex + 1);
    tr.magDb = snap.tfMagDb;
    tr.phaseDeg = snap.tfPhaseDeg;
    tr.coherence = snap.coherence;
    tr.rtaDb = (viewMode == 4) ? snap.mixTotalDb : snap.rtaMeasDb;
}

void NRassAudioProcessor::toggleTraceVisible(int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= NRass::kMaxTraces)
        return;
    auto& tr = traces[static_cast<size_t>(slotIndex)];
    if (!tr.active)
        captureTrace(slotIndex);
    else
        tr.visible = !tr.visible;
}

void NRassAudioProcessor::clearTrace(int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= NRass::kMaxTraces)
        return;
    traces[static_cast<size_t>(slotIndex)] = {};
}

void NRassAudioProcessor::clearAllTraces()
{
    for (auto& tr : traces)
        tr = {};
}

const NRass::TraceSnapshot& NRassAudioProcessor::getTrace(int slotIndex) const noexcept
{
    const int idx = std::clamp(slotIndex, 0, NRass::kMaxTraces - 1);
    return traces[static_cast<size_t>(idx)];
}

void NRassAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    NRass::presets::applyPreset(apvts, clamped);
}

const juce::String NRassAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NRass::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NRassAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    const int numPresets = static_cast<int>(NRass::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NRass::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Master Mix Spectrum HD";
}

juce::String NRassAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    const int numPresets = static_cast<int>(NRass::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NRass::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Mix Analyzer";
}

bool NRassAudioProcessor::savePresetToFile(const juce::File& file)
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

bool NRassAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (!xml)
        return false;
    auto vt = juce::ValueTree::fromXml(*xml);
    if (!vt.isValid() || vt.getType() != apvts.state.getType())
        return false;

    apvts.replaceState(vt);
    customPresetName = file.getFileNameWithoutExtension();
    return true;
}

void NRassAudioProcessor::initPreset()
{
    setCurrentProgram(0);
}

void NRassAudioProcessor::selectSlot(bool slotB)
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

void NRassAudioProcessor::copyActiveToInactive()
{
    auto copy = apvts.copyState();
    if (slotBActive)
        slotAState = std::move(copy);
    else
        slotBState = std::move(copy);
}

void NRassAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (xml)
    {
        xml->setAttribute("presetIndex", currentPresetIndex);
        xml->setAttribute("customPresetName", customPresetName);
        copyXmlToBinary(*xml, destData);
    }
}

void NRassAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml)
    {
        currentPresetIndex = xml->getIntAttribute("presetIndex", 0);
        customPresetName = xml->getStringAttribute("customPresetName", {});
        auto vt = juce::ValueTree::fromXml(*xml);
        if (vt.isValid() && vt.getType() == apvts.state.getType())
            apvts.replaceState(vt);
    }
}

juce::AudioProcessorEditor* NRassAudioProcessor::createEditor()
{
    return new NRassAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NRassAudioProcessor();
}
