#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

NAlignAudioProcessor::NAlignAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undoManager, "PARAMETERS", NAlign::params::createParameterLayout())
{
    NAlign::presets::applyPreset(apvts, 0);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
}

NAlignAudioProcessor::~NAlignAudioProcessor()
{
    cancelPendingUpdate();
}

int NAlignAudioProcessor::computeLatencySamples() const noexcept
{
    const bool pdcOn = nbundle::dsp::loadBool(const_cast<juce::AudioProcessorValueTreeState&>(apvts),
                                              NAlign::params::kPdcMode, false);
    return pdcOn ? static_cast<int>(std::round(0.020 * activeSampleRate)) : 0;
}

void NAlignAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    scCopyBuffer.setSize(2, std::max(samplesPerBlock, 8192), false, true, true);
    dsp.prepare(activeSampleRate, samplesPerBlock);
    safetyGuard.prepare(activeSampleRate);
    latencyReporter.reportImmediate(computeLatencySamples());
}

void NAlignAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NAlignAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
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

void NAlignAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    latencyReporter.report(computeLatencySamples());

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

    // Mono-in -> Stereo-out: copy sidechain first if it aliases output ch 1, then duplicate L -> R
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

    dsp.process(mainOutBuf, apvts, scPtr);
    safetyGuard.process(mainOutBuf);

    float trackedMs = 0.0f;
    if (dsp.consumeAutoTrackParamUpdate(trackedMs))
    {
        pendingAutoTrackMs.store(trackedMs, std::memory_order_relaxed);
        autoTrackUpdatePending.store(true, std::memory_order_release);
        triggerAsyncUpdate();
    }
}

void NAlignAudioProcessor::handleAsyncUpdate()
{
    flushPendingAutoTrackToState();
}

void NAlignAudioProcessor::flushPendingAutoTrackToState()
{
    if (autoTrackUpdatePending.exchange(false, std::memory_order_acq_rel))
    {
        const float nextDelay = pendingAutoTrackMs.load(std::memory_order_relaxed);
        nbundle::dsp::setParamPlain(apvts, NAlign::params::kDelayMs, std::clamp(nextDelay, -20.0f, 20.0f));
    }
}

void NAlignAudioProcessor::applyAutoAlign()
{
    const auto m = dsp.getMeterSnapshot();
    if (!m.detectorValid)
        return;

    // Preserve full sub-sample precision: split into coarse delayMs (0.01 ms) + residual fineSamples
    const double totalMs = std::clamp(static_cast<double>(m.suggestedDelayMs), -20.0, 20.0);
    const double coarseMs = std::clamp(std::round(totalMs * 100.0) * 0.01, -20.0, 20.0);
    const double residualMs = totalMs - coarseMs;
    const double sr = std::max(8000.0, m.sampleRate);
    const double residualSamples = std::clamp(residualMs * (sr * 0.001), -50.0, 50.0);

    undoManager.beginNewTransaction("Auto Align");
    nbundle::dsp::setParamPlain(apvts, NAlign::params::kDelayMs, static_cast<float>(coarseMs));
    nbundle::dsp::setParamPlain(apvts, NAlign::params::kFineSamples, static_cast<float>(residualSamples));
    nbundle::dsp::setParamPlain(apvts, NAlign::params::kInvert, m.suggestedPolarity ? 1.0f : 0.0f);
}

void NAlignAudioProcessor::applyAutoPhase()
{
    const double phaseFreq = static_cast<double>(nbundle::dsp::loadFloat(apvts, NAlign::params::kPhaseFreq, 250.0f));
    const double delayMs = static_cast<double>(nbundle::dsp::loadFloat(apvts, NAlign::params::kDelayMs, 0.0f));
    const double fineSamples = static_cast<double>(nbundle::dsp::loadFloat(apvts, NAlign::params::kFineSamples, 0.0f));

    float bestPhaseDeg = 0.0f;
    bool bestInvert = false;
    if (!dsp.computeOptimalPhase(phaseFreq, delayMs, fineSamples, bestPhaseDeg, bestInvert))
        return;

    undoManager.beginNewTransaction("Auto Phase");
    nbundle::dsp::setParamPlain(apvts, NAlign::params::kPhaseDeg, bestPhaseDeg);
    nbundle::dsp::setParamPlain(apvts, NAlign::params::kInvert, bestInvert ? 1.0f : 0.0f);
}

void NAlignAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    NAlign::presets::applyPreset(apvts, clamped);
}

const juce::String NAlignAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NAlign::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NAlignAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    const int numPresets = static_cast<int>(NAlign::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NAlign::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Init / Neutral";
}

juce::String NAlignAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    const int numPresets = static_cast<int>(NAlign::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NAlign::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Utility";
}

bool NAlignAudioProcessor::savePresetToFile(const juce::File& file)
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

bool NAlignAudioProcessor::loadPresetFromFile(const juce::File& file)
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

void NAlignAudioProcessor::initPreset()
{
    setCurrentProgram(0);
}

void NAlignAudioProcessor::selectSlot(bool slotB)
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

void NAlignAudioProcessor::copyActiveToInactive()
{
    auto copy = apvts.copyState();
    if (slotBActive)
        slotAState = std::move(copy);
    else
        slotBState = std::move(copy);
}

void NAlignAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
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

void NAlignAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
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

juce::AudioProcessorEditor* NAlignAudioProcessor::createEditor()
{
    return new NAlignAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NAlignAudioProcessor();
}
