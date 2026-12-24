#include "PluginProcessor.h"
#include "PluginEditor.h"

NModAudioProcessor::NModAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false))
    , apvts(*this, &undoManager, "nmod_params", NMod::params::createLayout())
{
    dsp.bindParameters(apvts);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
    if (!NMod::presets::kFactoryPresets.empty())
        setCurrentProgram(0);
}

void NModAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = sampleRate;
    juce::dsp::ProcessSpec spec {
        sampleRate,
        static_cast<juce::uint32>(std::max(64, samplesPerBlock)),
        2
    };
    dsp.prepare(spec);
    safetyGuard.prepare(sampleRate);
    latencyReporter.reportImmediate(dsp.computeLatencySamples(apvts));
}

void NModAudioProcessor::releaseResources()
{
    dsp.reset();
}

bool NModAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainIn  = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();

    if (mainOut != juce::AudioChannelSet::mono() && mainOut != juce::AudioChannelSet::stereo())
        return false;

    if (mainIn != mainOut && !(mainIn == juce::AudioChannelSet::mono() && mainOut == juce::AudioChannelSet::stereo()))
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto scIn = layouts.getChannelSet(true, 1);
        if (!scIn.isDisabled()
            && scIn != juce::AudioChannelSet::mono()
            && scIn != juce::AudioChannelSet::stereo())
            return false;
    }

    return true;
}

void NModAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused(midiMessages);
    juce::ScopedNoDenormals noDenormals;

    double bpm = 120.0;
    bool isPlaying = false;
    bool hasPpq = false;
    double ppqPosition = 0.0;
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (auto hostBpm = pos->getBpm())
                bpm = *hostBpm;
            isPlaying = pos->getIsPlaying();
            if (auto ppq = pos->getPpqPosition())
            {
                hasPpq = true;
                ppqPosition = *ppq;
            }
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

    const juce::AudioBuffer<float>* scBusPtr = nullptr;
    juce::AudioBuffer<float> scBus;
    if (getBusCount(true) > 1)
    {
        if (auto* bus = getBus(true, 1); bus != nullptr && bus->isEnabled())
        {
            scBus = getBusBuffer(buffer, true, 1);
            if (scBus.getNumChannels() > 0 && scBus.getNumSamples() == numSamples)
                scBusPtr = &scBus;
        }
    }

    dsp.process(mainOutBus, apvts, bpm, isPlaying, hasPpq, ppqPosition, scBusPtr);
    latencyReporter.report(dsp.getCurrentLatencySamples());
    safetyGuard.process(mainOutBus);
}

juce::AudioProcessorEditor* NModAudioProcessor::createEditor()
{
    return new NModAudioProcessorEditor(*this);
}

void NModAudioProcessor::setCurrentProgram(int index)
{
    const int count = static_cast<int>(NMod::presets::kFactoryPresets.size());
    if (count == 0)
        return;

    currentPresetIndex = juce::jlimit(0, count - 1, index);
    customPresetName.clear();

    const auto& preset = NMod::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)];
    if (auto xml = juce::XmlDocument::parse(juce::String(preset.xml)))
    {
        auto tree = juce::ValueTree::fromXml(*xml);
        if (tree.isValid())
            apvts.replaceState(tree);
    }
}

const juce::String NModAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < static_cast<int>(NMod::presets::kFactoryPresets.size()))
        return juce::String(NMod::presets::kFactoryPresets[static_cast<size_t>(index)].name);
    return {};
}

juce::String NModAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(NMod::presets::kFactoryPresets.size()))
        return juce::String(NMod::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name);
    return "Juno 60 Lush Chorus";
}

void NModAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("presetIndex", currentPresetIndex, nullptr);
    state.setProperty("customPresetName", customPresetName, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void NModAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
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

bool NModAudioProcessor::savePresetToFile(const juce::File& file)
{
    auto state = apvts.copyState();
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

bool NModAudioProcessor::loadPresetFromFile(const juce::File& file)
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

void NModAudioProcessor::selectSlot(bool slotB)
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

void NModAudioProcessor::copyActiveToInactive()
{
    auto current = apvts.copyState();
    if (slotBActive)
        slotAState = current;
    else
        slotBState = current;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NModAudioProcessor();
}
