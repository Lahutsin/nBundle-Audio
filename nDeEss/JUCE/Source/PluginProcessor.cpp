#include "PluginProcessor.h"
#include "PluginEditor.h"

NDeEssAudioProcessor::NDeEssAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false))
    , apvts(*this, &undoManager, "ndeess_params", NDeEss::params::createLayout())
{
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
    dsp.bindParameters(apvts);
    if (!NDeEss::presets::kFactoryPresets.empty())
        setCurrentProgram(0);
}

void NDeEssAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = sampleRate;
    juce::dsp::ProcessSpec spec {
        sampleRate,
        static_cast<juce::uint32>(std::max(64, samplesPerBlock)),
        2
    };
    const double initLookMs = static_cast<double>(nbundle::dsp::loadFloat(apvts, NDeEss::params::lookahead, 1.5f));
    const int initMode = std::clamp(nbundle::dsp::loadInt(apvts, NDeEss::params::mode, 0), 0, NDeEss::params::kModeCount - 1);
    dsp.prepare(spec, initLookMs, initMode);
    safetyGuard.prepare(sampleRate);
    latencyReporter.reportImmediate(dsp.getLatencySamples());
}

void NDeEssAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NDeEssAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainIn  = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();

    const bool validMain = (mainIn == mainOut && (mainIn == juce::AudioChannelSet::mono() || mainIn == juce::AudioChannelSet::stereo()))
                        || (mainIn == juce::AudioChannelSet::mono() && mainOut == juce::AudioChannelSet::stereo());
    if (!validMain)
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

void NDeEssAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused(midiMessages);
    juce::ScopedNoDenormals noDenormals;

    auto mainBuf = getBusBuffer(buffer, false, 0);
    const int mainInCh = getMainBusNumInputChannels();
    const int mainOutCh = mainBuf.getNumChannels();
    if (mainInCh == 1 && mainOutCh >= 2)
        mainBuf.copyFrom(1, 0, mainBuf, 0, 0, mainBuf.getNumSamples());
    for (int ch = std::max(mainInCh, 2); ch < mainOutCh; ++ch)
        mainBuf.clear(ch, 0, mainBuf.getNumSamples());

    juce::AudioBuffer<float> scBusBuf;
    const juce::AudioBuffer<float>* scPtr = nullptr;

    if (getBusCount(true) > 1)
    {
        if (auto* scBus = getBus(true, 1); scBus != nullptr && scBus->isEnabled())
        {
            scBusBuf = getBusBuffer(buffer, true, 1);
            if (scBusBuf.getNumChannels() > 0 && scBusBuf.getNumSamples() == mainBuf.getNumSamples())
                scPtr = &scBusBuf;
        }
    }

    dsp.process(mainBuf, apvts, scPtr);
    safetyGuard.process(mainBuf);
    latencyReporter.report(dsp.getLatencySamples());
}

juce::AudioProcessorEditor* NDeEssAudioProcessor::createEditor()
{
    return new NDeEssAudioProcessorEditor(*this);
}

void NDeEssAudioProcessor::setCurrentProgram(int index)
{
    const int count = static_cast<int>(NDeEss::presets::kFactoryPresets.size());
    if (count == 0)
        return;

    currentPresetIndex = juce::jlimit(0, count - 1, index);
    customPresetName.clear();

    const auto& preset = NDeEss::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)];
    if (auto xml = juce::XmlDocument::parse(juce::String(preset.xml)))
    {
        auto tree = juce::ValueTree::fromXml(*xml);
        if (tree.isValid())
            apvts.replaceState(tree);
    }
}

const juce::String NDeEssAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < static_cast<int>(NDeEss::presets::kFactoryPresets.size()))
        return juce::String(NDeEss::presets::kFactoryPresets[static_cast<size_t>(index)].name);
    return {};
}

juce::String NDeEssAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(NDeEss::presets::kFactoryPresets.size()))
        return juce::String(NDeEss::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name);
    return "Init Vocal De-Esser";
}

void NDeEssAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("presetIndex", currentPresetIndex, nullptr);
    state.setProperty("customPresetName", customPresetName, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void NDeEssAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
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

bool NDeEssAudioProcessor::savePresetToFile(const juce::File& file)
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

bool NDeEssAudioProcessor::loadPresetFromFile(const juce::File& file)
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

void NDeEssAudioProcessor::selectSlot(bool slotB)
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

void NDeEssAudioProcessor::copyActiveToInactive()
{
    if (slotBActive)
        slotAState = apvts.copyState();
    else
        slotBState = apvts.copyState();
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NDeEssAudioProcessor();
}
