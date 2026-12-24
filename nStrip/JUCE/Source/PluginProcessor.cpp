#include "PluginProcessor.h"
#include "PluginEditor.h"

NStripAudioProcessor::NStripAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false))
    , apvts(*this, &undoManager, "nstrip_params", NStrip::params::createLayout())
{
    dsp.bindParameters(apvts);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
    if (!NStrip::presets::kFactoryPresets.empty())
        setCurrentProgram(0);
}

void NStripAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = sampleRate;
    const auto layout = getBusesLayout();
    cachedHasSidechain = (layout.inputBuses.size() > 1 && !layout.inputBuses[1].isDisabled());
    safetyGuard.prepare(sampleRate);
    juce::dsp::ProcessSpec spec {
        sampleRate,
        static_cast<juce::uint32>(std::max(64, samplesPerBlock)),
        static_cast<juce::uint32>(std::max(1, layout.getMainOutputChannels()))
    };
    dsp.bindParameters(apvts);
    dsp.prepare(spec);
    latencyReporter.reportImmediate(dsp.getLatencySamples());
}

void NStripAudioProcessor::releaseResources()
{
    dsp.reset();
}

bool NStripAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainIn  = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();

    const bool validOut = (mainOut == juce::AudioChannelSet::mono() || mainOut == juce::AudioChannelSet::stereo());
    const bool validIn  = (mainIn == mainOut)
                       || (mainIn == juce::AudioChannelSet::mono() && mainOut == juce::AudioChannelSet::stereo());
    if (!validOut || !validIn)
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet(true, 1);
        if (!sc.isDisabled()
            && sc != juce::AudioChannelSet::mono()
            && sc != juce::AudioChannelSet::stereo())
            return false;
    }

    return true;
}

void NStripAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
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

    const juce::AudioBuffer<float>* scPtr = nullptr;
    juce::AudioBuffer<float> scBus;

    if (cachedHasSidechain && getBusCount(true) > 1)
    {
        scBus = getBusBuffer(buffer, true, 1);
        if (scBus.getNumChannels() > 0)
            scPtr = &scBus;
    }

    dsp.process(mainOut, scPtr, apvts);
    safetyGuard.process(mainOut);
    latencyReporter.report(dsp.getLatencySamples());
}

juce::AudioProcessorEditor* NStripAudioProcessor::createEditor()
{
    return new NStripAudioProcessorEditor(*this);
}

void NStripAudioProcessor::setCurrentProgram(int index)
{
    const int count = static_cast<int>(NStrip::presets::kFactoryPresets.size());
    if (count == 0)
        return;

    currentPresetIndex = juce::jlimit(0, count - 1, index);
    customPresetName.clear();

    const auto& preset = NStrip::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)];
    if (auto xml = juce::XmlDocument::parse(juce::String(preset.xml)))
    {
        auto tree = juce::ValueTree::fromXml(*xml);
        if (tree.isValid())
            apvts.replaceState(tree);
    }
}

const juce::String NStripAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < static_cast<int>(NStrip::presets::kFactoryPresets.size()))
        return juce::String(NStrip::presets::kFactoryPresets[static_cast<size_t>(index)].name);
    return {};
}

juce::String NStripAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(NStrip::presets::kFactoryPresets.size()))
        return juce::String(NStrip::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name);
    return "Init Console 76";
}

void NStripAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("presetIndex", currentPresetIndex, nullptr);
    state.setProperty("customPresetName", customPresetName, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void NStripAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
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

bool NStripAudioProcessor::savePresetToFile(const juce::File& file)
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

bool NStripAudioProcessor::loadPresetFromFile(const juce::File& file)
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

void NStripAudioProcessor::selectSlot(bool slotB)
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

void NStripAudioProcessor::copyActiveToInactive()
{
    auto current = apvts.copyState();
    if (slotBActive)
        slotAState = current;
    else
        slotBState = current;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NStripAudioProcessor();
}
