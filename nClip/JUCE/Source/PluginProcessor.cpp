#include "PluginProcessor.h"
#include "PluginEditor.h"

NClipAudioProcessor::NClipAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true))
    , apvts(*this, &undoManager, "nclip_params", NClip::params::createLayout())
{
    dsp.bindParameters(apvts);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
    if (!NClip::presets::kFactoryPresets.empty())
        setCurrentProgram(0);
}

void NClipAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = sampleRate;
    const auto layout = getBusesLayout();
    juce::dsp::ProcessSpec spec {
        sampleRate,
        static_cast<juce::uint32>(std::max(64, samplesPerBlock)),
        static_cast<juce::uint32>(std::max(1, layout.getMainOutputChannels()))
    };
    dsp.bindParameters(apvts);
    dsp.prepare(spec);
    safetyGuard.prepare(sampleRate);
    latencyReporter.reportImmediate(dsp.getLatencySamples());
}

void NClipAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NClipAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainIn  = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();

    const bool validOut = (mainOut == juce::AudioChannelSet::mono() || mainOut == juce::AudioChannelSet::stereo());
    const bool validIn  = (mainIn == mainOut)
                       || (mainIn == juce::AudioChannelSet::mono() && mainOut == juce::AudioChannelSet::stereo());
    return validOut && validIn;
}

void NClipAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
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

juce::AudioProcessorEditor* NClipAudioProcessor::createEditor()
{
    return new NClipAudioProcessorEditor(*this);
}

void NClipAudioProcessor::setCurrentProgram(int index)
{
    const int count = static_cast<int>(NClip::presets::kFactoryPresets.size());
    if (count == 0)
        return;

    currentPresetIndex = juce::jlimit(0, count - 1, index);
    customPresetName.clear();

    const auto& preset = NClip::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)];
    if (auto xml = juce::XmlDocument::parse(juce::String(preset.xml)))
    {
        auto tree = juce::ValueTree::fromXml(*xml);
        if (tree.isValid())
            apvts.replaceState(tree);
    }
}

const juce::String NClipAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < static_cast<int>(NClip::presets::kFactoryPresets.size()))
        return juce::String(NClip::presets::kFactoryPresets[static_cast<size_t>(index)].name);
    return {};
}

juce::String NClipAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(NClip::presets::kFactoryPresets.size()))
        return juce::String(NClip::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name);
    return "Init Transparent Clip";
}

void NClipAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("presetIndex", currentPresetIndex, nullptr);
    state.setProperty("customPresetName", customPresetName, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void NClipAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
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

bool NClipAudioProcessor::savePresetToFile(const juce::File& file)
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

bool NClipAudioProcessor::loadPresetFromFile(const juce::File& file)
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

void NClipAudioProcessor::selectSlot(bool slotB)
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

void NClipAudioProcessor::copyActiveToInactive()
{
    auto current = apvts.copyState();
    if (slotBActive)
        slotAState = current;
    else
        slotBState = current;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NClipAudioProcessor();
}
