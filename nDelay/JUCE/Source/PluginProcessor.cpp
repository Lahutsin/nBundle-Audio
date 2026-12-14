#include "PluginProcessor.h"
#include "PluginEditor.h"

NDelayAudioProcessor::NDelayAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false))
    , apvts(*this, &undoManager, "ndelay_params", NDelay::params::createLayout())
{
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
    if (!NDelay::presets::kFactoryPresets.empty())
        setCurrentProgram(0);
}

void NDelayAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = sampleRate;
    juce::dsp::ProcessSpec spec {
        sampleRate,
        static_cast<juce::uint32>(std::max(64, samplesPerBlock)),
        2
    };
    dsp.prepare(spec);
    safetyGuard.prepare(sampleRate);
    setLatencySamples(0);
}

void NDelayAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NDelayAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainIn  = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();

    if (mainIn != mainOut)
        return false;

    if (mainIn != juce::AudioChannelSet::mono() && mainIn != juce::AudioChannelSet::stereo())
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

void NDelayAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused(midiMessages);
    juce::ScopedNoDenormals noDenormals;

    double bpm = 120.0;
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (auto hostBpm = pos->getBpm())
                bpm = *hostBpm;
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

    dsp.process(mainBuf, apvts, bpm, scPtr);
    safetyGuard.process(mainBuf);
}

juce::AudioProcessorEditor* NDelayAudioProcessor::createEditor()
{
    return new NDelayAudioProcessorEditor(*this);
}

void NDelayAudioProcessor::setCurrentProgram(int index)
{
    const int count = static_cast<int>(NDelay::presets::kFactoryPresets.size());
    if (count == 0)
        return;

    currentPresetIndex = juce::jlimit(0, count - 1, index);
    customPresetName.clear();

    const auto& preset = NDelay::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)];
    if (auto xml = juce::XmlDocument::parse(juce::String(preset.xml)))
    {
        auto tree = juce::ValueTree::fromXml(*xml);
        if (tree.isValid())
        {
            const bool  lockMix  = nbundle::dsp::loadBool(apvts, NDelay::params::mixLock, false);
            const float savedMix = nbundle::dsp::loadFloat(apvts, NDelay::params::mix, 32.0f);
            apvts.replaceState(tree);
            if (lockMix)
            {
                nbundle::dsp::setParamPlain(apvts, NDelay::params::mixLock, 1.0f);
                nbundle::dsp::setParamPlain(apvts, NDelay::params::mix, savedMix);
            }
        }
    }
}

const juce::String NDelayAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < static_cast<int>(NDelay::presets::kFactoryPresets.size()))
        return juce::String(NDelay::presets::kFactoryPresets[static_cast<size_t>(index)].name);
    return {};
}

juce::String NDelayAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(NDelay::presets::kFactoryPresets.size()))
        return juce::String(NDelay::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name);
    return "Studio Vocal Quarter";
}

void NDelayAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("presetIndex", currentPresetIndex, nullptr);
    state.setProperty("customPresetName", customPresetName, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void NDelayAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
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

bool NDelayAudioProcessor::savePresetToFile(const juce::File& file)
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

bool NDelayAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    if (auto xml = juce::XmlDocument::parse(file))
    {
        auto tree = juce::ValueTree::fromXml(*xml);
        if (tree.isValid() && tree.hasType(apvts.state.getType()))
        {
            const bool  lockMix  = nbundle::dsp::loadBool(apvts, NDelay::params::mixLock, false);
            const float savedMix = nbundle::dsp::loadFloat(apvts, NDelay::params::mix, 32.0f);
            apvts.replaceState(tree);
            if (lockMix)
            {
                nbundle::dsp::setParamPlain(apvts, NDelay::params::mixLock, 1.0f);
                nbundle::dsp::setParamPlain(apvts, NDelay::params::mix, savedMix);
            }
            customPresetName = file.getFileNameWithoutExtension();
            return true;
        }
    }
    return false;
}

void NDelayAudioProcessor::selectSlot(bool slotB)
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

void NDelayAudioProcessor::copyActiveToInactive()
{
    auto current = apvts.copyState();
    if (slotBActive)
        slotAState = current;
    else
        slotBState = current;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NDelayAudioProcessor();
}
