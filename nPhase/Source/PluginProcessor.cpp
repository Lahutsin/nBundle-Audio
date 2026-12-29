#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>

NPhaseAudioProcessor::NPhaseAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undoManager, "PARAMETERS", NPhase::params::createParameterLayout())
{
    NPhase::presets::applyPreset(apvts, 0);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
}

NPhaseAudioProcessor::~NPhaseAudioProcessor()
{
    hostChain.closeAllEditors();
    hostChain.clearAll();
    collectGarbage();
}

int NPhaseAudioProcessor::computeLatencySamples() const noexcept
{
    return phaseEngine.getTotalLatencySamples(hostChain,
                                              const_cast<juce::AudioProcessorValueTreeState&>(apvts));
}

void NPhaseAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    scCopyBuffer.setSize(2, std::max(samplesPerBlock, 8192), false, true, true);
    hostChain.prepare(activeSampleRate, samplesPerBlock);
    phaseEngine.prepare(activeSampleRate, samplesPerBlock);
    safetyGuard.prepare(activeSampleRate);
    latencyReporter.reportImmediate(computeLatencySamples());
}

void NPhaseAudioProcessor::releaseResources()
{
    hostChain.reset();
    phaseEngine.reset();
    safetyGuard.reset();
    collectGarbage();
}

void NPhaseAudioProcessor::notifyChainModified()
{
    const bool locked = nbundle::dsp::loadBool(apvts, NPhase::params::kLockCurve, false);
    phaseEngine.onChainModified(hostChain.getActiveSlotCount() > 0, locked);
}

void NPhaseAudioProcessor::collectGarbage()
{
    hostChain.collectGarbage();
    phaseEngine.collectGarbage();
}

bool NPhaseAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn  = layouts.getMainInputChannelSet();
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

void NPhaseAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    auto mainOutBuf = getBusBuffer(buffer, false, 0);
    if (mainOutBuf.getNumChannels() <= 0 || numSamples <= 0)
        return;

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

    if (getMainBusNumInputChannels() == 1 && mainOutBuf.getNumChannels() >= 2)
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

    phaseEngine.process(mainOutBuf, midiMessages, getPlayHead(), hostChain, apvts, scPtr);
    safetyGuard.process(mainOutBuf);

    latencyReporter.report(computeLatencySamples());
}

void NPhaseAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    NPhase::presets::applyPreset(apvts, clamped);
}

const juce::String NPhaseAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NPhase::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NPhaseAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    const int numPresets = static_cast<int>(NPhase::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NPhase::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Transparent Studio";
}

juce::String NPhaseAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    const int numPresets = static_cast<int>(NPhase::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NPhase::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Mix Bus";
}

bool NPhaseAudioProcessor::savePresetToFile(const juce::File& file)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (!xml)
        return false;
    xml->setAttribute("presetName", file.getFileNameWithoutExtension());
    if (auto chainXml = hostChain.saveToXml())
        xml->addChildElement(chainXml.release());
    if (xml->writeTo(file))
    {
        customPresetName = file.getFileNameWithoutExtension();
        return true;
    }
    return false;
}

bool NPhaseAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (!xml)
        return false;

    std::unique_ptr<juce::XmlElement> chainCopy;
    if (auto* chainEl = xml->getChildByName("HOSTED_CHAIN"))
    {
        chainCopy = std::make_unique<juce::XmlElement>(*chainEl);
        xml->removeChildElement(chainEl, true);
    }

    auto vt = juce::ValueTree::fromXml(*xml);
    if (!vt.isValid() || vt.getType() != apvts.state.getType())
        return false;

    apvts.replaceState(vt);
    if (chainCopy)
        hostChain.loadFromXml(*chainCopy);
    customPresetName = file.getFileNameWithoutExtension();
    return true;
}

void NPhaseAudioProcessor::initPreset()
{
    setCurrentProgram(0);
}

void NPhaseAudioProcessor::selectSlot(bool slotB)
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

void NPhaseAudioProcessor::copyActiveToInactive()
{
    auto copy = apvts.copyState();
    if (slotBActive)
        slotAState = std::move(copy);
    else
        slotBState = std::move(copy);
}

void NPhaseAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (xml)
    {
        xml->setAttribute("presetIndex", currentPresetIndex);
        xml->setAttribute("customPresetName", customPresetName);
        if (auto chainXml = hostChain.saveToXml())
            xml->addChildElement(chainXml.release());
        if (auto calXml = phaseEngine.saveCalibrationToXml())
            xml->addChildElement(calXml.release());
        copyXmlToBinary(*xml, destData);
    }
}

void NPhaseAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml)
    {
        currentPresetIndex = xml->getIntAttribute("presetIndex", 0);
        customPresetName = xml->getStringAttribute("customPresetName", {});

        std::unique_ptr<juce::XmlElement> chainCopy;
        if (auto* chainEl = xml->getChildByName("HOSTED_CHAIN"))
        {
            chainCopy = std::make_unique<juce::XmlElement>(*chainEl);
            xml->removeChildElement(chainEl, true);
        }

        std::unique_ptr<juce::XmlElement> calCopy;
        if (auto* calEl = xml->getChildByName("PHASE_CALIBRATION"))
        {
            calCopy = std::make_unique<juce::XmlElement>(*calEl);
            xml->removeChildElement(calEl, true);
        }

        auto vt = juce::ValueTree::fromXml(*xml);
        if (vt.isValid() && vt.getType() == apvts.state.getType())
            apvts.replaceState(vt);

        if (chainCopy)
            hostChain.loadFromXml(*chainCopy);

        const bool restoredCal = (calCopy != nullptr) && phaseEngine.loadCalibrationFromXml(*calCopy, apvts);
        if (chainCopy && !restoredCal)
            notifyChainModified();

        collectGarbage();
    }
}

juce::AudioProcessorEditor* NPhaseAudioProcessor::createEditor()
{
    return new NPhaseAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NPhaseAudioProcessor();
}
