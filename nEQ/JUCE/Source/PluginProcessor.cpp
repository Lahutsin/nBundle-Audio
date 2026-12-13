#include "PluginProcessor.h"
#include "PluginEditor.h"

NEQAudioProcessor::NEQAudioProcessor()
    : juce::AudioProcessor(BusesProperties()
                               .withInput("Input", juce::AudioChannelSet::stereo(), true)
                               .withOutput("Output", juce::AudioChannelSet::stereo(), true))
    , apvts(*this, &undoManager, "neq_params", NEQ::params::createLayout())
{
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
    setLatencySamples(0);
}

void NEQAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = sampleRate;
    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32>(samplesPerBlock);
    spec.numChannels = static_cast<juce::uint32>(juce::jmax(1, getTotalNumOutputChannels()));
    dsp.prepare(spec);

    lastReportedLatency = dsp.getLatencySamples();
    setLatencySamples(lastReportedLatency);
}

void NEQAudioProcessor::releaseResources()
{
    dsp.reset();
}

bool NEQAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainInput = layouts.getMainInputChannelSet();
    const auto mainOutput = layouts.getMainOutputChannelSet();

    if (mainInput != mainOutput)
        return false;

    return mainInput == juce::AudioChannelSet::mono() || mainInput == juce::AudioChannelSet::stereo();
}

void NEQAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused(midiMessages);
    juce::ScopedNoDenormals noDenormals;

    for (int channel = getTotalNumInputChannels(); channel < getTotalNumOutputChannels(); ++channel)
        buffer.clear(channel, 0, buffer.getNumSamples());

    dsp.process(buffer, apvts);
    safetyGuard.process(buffer);

    const int newLatency = dsp.getLatencySamples();
    if (newLatency != lastReportedLatency)
    {
        lastReportedLatency = newLatency;
        setLatencySamples(newLatency);
    }
}

juce::AudioProcessorEditor* NEQAudioProcessor::createEditor()
{
    return new NEQAudioProcessorEditor(*this);
}

void NEQAudioProcessor::setCurrentProgram(int index)
{
    const int count = getNumPrograms();
    if (count <= 0)
        return;

    index = juce::jlimit(0, count - 1, index);
    currentPresetIndex = index;
    customPresetName.clear();

    const auto& preset = NEQ::presets::kFactoryPresets[static_cast<size_t>(index)];
    if (auto xml = juce::XmlDocument::parse(juce::String(preset.xml)))
    {
        if (xml->hasTagName(apvts.state.getType()))
            apvts.replaceState(juce::ValueTree::fromXml(*xml));
    }
}

const juce::String NEQAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NEQ::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NEQAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(NEQ::presets::kFactoryPresets.size()))
        return NEQ::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Init Mastering Clean";
}

bool NEQAudioProcessor::savePresetToFile(const juce::File& file)
{
    if (auto xml = apvts.copyState().createXml())
        return xml->writeTo(file);
    return false;
}

bool NEQAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    if (auto xml = juce::XmlDocument::parse(file))
    {
        if (xml->hasTagName(apvts.state.getType()))
        {
            apvts.replaceState(juce::ValueTree::fromXml(*xml));
            customPresetName = file.getFileNameWithoutExtension();
            return true;
        }
    }
    return false;
}

void NEQAudioProcessor::selectSlot(bool slotB)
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

void NEQAudioProcessor::copyActiveToInactive()
{
    if (slotBActive)
        slotAState = apvts.copyState();
    else
        slotBState = apvts.copyState();
}

void NEQAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void NEQAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(apvts.state.getType()))
            apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NEQAudioProcessor();
}
