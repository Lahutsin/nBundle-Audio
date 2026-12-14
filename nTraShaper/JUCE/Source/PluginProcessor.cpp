#include "PluginProcessor.h"
#include "PluginEditor.h"

NTraShaperAudioProcessor::NTraShaperAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, &undoManager, "NTRASHAPER_STATE", NTraShaper::params::createParameterLayout())
{
    NTraShaper::presets::applyFactoryPreset(apvts, 0);
    currentPresetIndex = 0;
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
    undoManager.clearUndoHistory();
}

void NTraShaperAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = sampleRate;
    dsp.prepare(sampleRate, samplesPerBlock);
    safetyGuard.prepare(sampleRate);
    const bool lookaheadOn = nbundle::dsp::loadBool(apvts, NTraShaper::params::lookahead, true);
    const bool softClipOn  = nbundle::dsp::loadBool(apvts, NTraShaper::params::softClip, true);
    latencyReporter.reportImmediate(dsp.computeLatencySamples(lookaheadOn, softClipOn));
}

void NTraShaperAudioProcessor::releaseResources()
{
    dsp.reset();
}

bool NTraShaperAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();
    if (mainIn != mainOut)
        return false;
    if (mainOut != juce::AudioChannelSet::mono() && mainOut != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto& sc = layouts.getChannelSet(true, 1);
        if (!sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void NTraShaperAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    midiMessages.clear();

    auto mainBus = getBusBuffer(buffer, true, 0);
    const int mainIn = getMainBusNumInputChannels();
    const int mainOut = getMainBusNumOutputChannels();
    for (int ch = mainIn; ch < mainOut; ++ch)
        mainBus.clear(ch, 0, mainBus.getNumSamples());

    const juce::AudioBuffer<float>* scBusPtr = nullptr;
    juce::AudioBuffer<float> scBus;
    if (auto* bus = getBus(true, 1); bus != nullptr && bus->isEnabled())
    {
        scBus = getBusBuffer(buffer, true, 1);
        if (scBus.getNumChannels() > 0 && scBus.getNumSamples() >= mainBus.getNumSamples())
            scBusPtr = &scBus;
    }

    dsp.process(mainBus, apvts, scBusPtr);
    safetyGuard.process(mainBus);
    latencyReporter.report(dsp.getLatencySamples());
}

juce::AudioProcessorEditor* NTraShaperAudioProcessor::createEditor()
{
    return new NTraShaperAudioProcessorEditor(*this);
}

void NTraShaperAudioProcessor::setCurrentProgram(int index)
{
    const int num = getNumPrograms();
    if (num <= 0)
        return;
    currentPresetIndex = juce::jlimit(0, num - 1, index);
    customPresetName.clear();
    NTraShaper::presets::applyFactoryPreset(apvts, currentPresetIndex);
}

const juce::String NTraShaperAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NTraShaper::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NTraShaperAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(NTraShaper::presets::kFactoryPresets.size()))
        return NTraShaper::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Init Neutral";
}

bool NTraShaperAudioProcessor::savePresetToFile(const juce::File& file)
{
    auto state = apvts.copyState();
    state.setProperty("presetName", file.getFileNameWithoutExtension(), nullptr);
    if (auto xml = state.createXml())
    {
        if (xml->writeTo(file))
        {
            customPresetName = file.getFileNameWithoutExtension();
            return true;
        }
    }
    return false;
}

bool NTraShaperAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    if (auto xml = juce::XmlDocument::parse(file))
    {
        auto tree = juce::ValueTree::fromXml(*xml);
        if (tree.isValid() && tree.hasType(apvts.state.getType()))
        {
            apvts.replaceState(tree);
            customPresetName = file.getFileNameWithoutExtension();
            return true;
        }
    }
    return false;
}

void NTraShaperAudioProcessor::selectSlot(bool slotB)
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

void NTraShaperAudioProcessor::copyActiveToInactive()
{
    if (slotBActive)
        slotAState = apvts.copyState();
    else
        slotBState = apvts.copyState();
}

void NTraShaperAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("presetIndex", currentPresetIndex, nullptr);
    state.setProperty("customPresetName", customPresetName, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void NTraShaperAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
    {
        auto tree = juce::ValueTree::fromXml(*xml);
        if (tree.isValid() && tree.hasType(apvts.state.getType()))
        {
            currentPresetIndex = static_cast<int>(tree.getProperty("presetIndex", 0));
            customPresetName = tree.getProperty("customPresetName", "").toString();
            apvts.replaceState(tree);
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NTraShaperAudioProcessor();
}
