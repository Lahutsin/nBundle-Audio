#include "PluginProcessor.h"
#include "PluginEditor.h"

NLimitAudioProcessor::NLimitAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true))
    , apvts(*this, &undoManager, "nlimit_params", NLimit::params::createLayout())
{
    dsp.bindParameters(apvts);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
    if (!NLimit::presets::kFactoryPresets.empty())
        setCurrentProgram(0);
}

void NLimitAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = sampleRate;
    const auto layout = getBusesLayout();
    juce::dsp::ProcessSpec spec {
        sampleRate,
        static_cast<juce::uint32>(std::max(64, samplesPerBlock)),
        static_cast<juce::uint32>(std::max(1, layout.getMainOutputChannels()))
    };
    safetyGuard.prepare(sampleRate);
    dsp.bindParameters(apvts);
    dsp.prepare(spec);
    latencyReporter.reportImmediate(dsp.getLatencySamples());
}

void NLimitAudioProcessor::releaseResources()
{
    dsp.reset();
}

bool NLimitAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainIn  = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();

    const bool validOut = (mainOut == juce::AudioChannelSet::mono() || mainOut == juce::AudioChannelSet::stereo());
    const bool validIn  = (mainIn == mainOut)
                       || (mainIn == juce::AudioChannelSet::mono() && mainOut == juce::AudioChannelSet::stereo());
    return validOut && validIn;
}

void NLimitAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused(midiMessages);
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0)
        return;

    auto mainIn  = getBusBuffer(buffer, true, 0);
    auto mainOut = getBusBuffer(buffer, false, 0);
    const int inCh = mainIn.getNumChannels();
    const int outCh = mainOut.getNumChannels();

    if (inCh == 1 && outCh >= 2)
    {
        if (mainOut.getWritePointer(0) != mainIn.getReadPointer(0))
            mainOut.copyFrom(0, 0, mainIn.getReadPointer(0), numSamples);
        for (int ch = 1; ch < outCh; ++ch)
            mainOut.copyFrom(ch, 0, mainIn.getReadPointer(0), numSamples);
    }
    else if (inCh >= outCh && outCh > 0)
    {
        for (int ch = 0; ch < outCh; ++ch)
            if (mainOut.getWritePointer(ch) != mainIn.getReadPointer(ch))
                mainOut.copyFrom(ch, 0, mainIn.getReadPointer(ch), numSamples);
    }
    else
    {
        mainOut.clear();
    }

    dsp.process(mainOut, apvts);
    safetyGuard.process(mainOut);
    latencyReporter.report(dsp.getLatencySamples());
}

juce::AudioProcessorEditor* NLimitAudioProcessor::createEditor()
{
    return new NLimitAudioProcessorEditor(*this);
}

void NLimitAudioProcessor::setCurrentProgram(int index)
{
    const int count = static_cast<int>(NLimit::presets::kFactoryPresets.size());
    if (count == 0)
        return;

    currentPresetIndex = juce::jlimit(0, count - 1, index);
    customPresetName.clear();

    const auto& preset = NLimit::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)];
    if (auto xml = juce::XmlDocument::parse(juce::String(preset.xml)))
    {
        auto tree = juce::ValueTree::fromXml(*xml);
        if (tree.isValid())
            apvts.replaceState(tree);
    }
}

const juce::String NLimitAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < static_cast<int>(NLimit::presets::kFactoryPresets.size()))
        return juce::String(NLimit::presets::kFactoryPresets[static_cast<size_t>(index)].name);
    return {};
}

juce::String NLimitAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(NLimit::presets::kFactoryPresets.size()))
        return juce::String(NLimit::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name);
    return "Init Transparent Master";
}

void NLimitAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("presetIndex", currentPresetIndex, nullptr);
    state.setProperty("customPresetName", customPresetName, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void NLimitAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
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

bool NLimitAudioProcessor::savePresetToFile(const juce::File& file)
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

bool NLimitAudioProcessor::loadPresetFromFile(const juce::File& file)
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

void NLimitAudioProcessor::selectSlot(bool slotB)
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

void NLimitAudioProcessor::copyActiveToInactive()
{
    auto current = apvts.copyState();
    if (slotBActive)
        slotAState = current;
    else
        slotBState = current;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NLimitAudioProcessor();
}
