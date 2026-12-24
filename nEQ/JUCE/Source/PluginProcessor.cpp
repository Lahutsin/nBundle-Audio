#include "PluginProcessor.h"
#include "PluginEditor.h"

NEQAudioProcessor::NEQAudioProcessor()
    : juce::AudioProcessor(BusesProperties()
                               .withInput("Input", juce::AudioChannelSet::stereo(), true)
                               .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                               .withInput("Sidechain", juce::AudioChannelSet::stereo(), false))
    , apvts(*this, &undoManager, "neq_params", NEQ::params::createLayout())
{
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
    dsp.bindParameters(apvts);
    latencyReporter.reportImmediate(0);
}

void NEQAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = sampleRate;
    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32>(samplesPerBlock);
    spec.numChannels = static_cast<juce::uint32>(juce::jmax(1, getMainBusNumOutputChannels()));
    dsp.prepare(spec);
    scCopyBuf.setSize(2, std::max(4096, samplesPerBlock), false, true, false);
    safetyGuard.prepare(sampleRate);

    latencyReporter.reportImmediate(dsp.getLatencySamples());
}

void NEQAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NEQAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainInput = layouts.getMainInputChannelSet();
    const auto mainOutput = layouts.getMainOutputChannelSet();

    if (mainOutput != juce::AudioChannelSet::mono() && mainOutput != juce::AudioChannelSet::stereo())
        return false;

    if (mainInput != mainOutput && mainInput != juce::AudioChannelSet::mono())
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet(true, 1);
        if (!sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }

    return true;
}

void NEQAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused(midiMessages);
    juce::ScopedNoDenormals noDenormals;

    auto mainBuffer = getBusBuffer(buffer, false, 0);
    const int mainInCh = getMainBusNumInputChannels();
    const int mainOutCh = mainBuffer.getNumChannels();
    const int numSamples = mainBuffer.getNumSamples();

    const juce::AudioBuffer<float>* sidechainPtr = nullptr;
    juce::AudioBuffer<float> scBuffer;
    juce::AudioBuffer<float> scSafeView;
    if (getBusCount(true) > 1)
    {
        if (auto* scBus = getBus(true, 1); scBus != nullptr && scBus->isEnabled())
        {
            scBuffer = getBusBuffer(buffer, true, 1);
            if (scBuffer.getNumChannels() > 0 && scBuffer.getNumSamples() == numSamples)
            {
                if (mainInCh == 1 && mainOutCh >= 2 && numSamples <= scCopyBuf.getNumSamples())
                {
                    const int scCh = std::min(2, scBuffer.getNumChannels());
                    for (int c = 0; c < scCh; ++c)
                        scCopyBuf.copyFrom(c, 0, scBuffer, c, 0, numSamples);
                    scSafeView.setDataToReferTo(scCopyBuf.getArrayOfWritePointers(), scCh, numSamples);
                    sidechainPtr = &scSafeView;
                }
                else
                {
                    sidechainPtr = &scBuffer;
                }
            }
        }
    }

    if (mainInCh == 1 && mainOutCh >= 2)
    {
        for (int channel = 1; channel < mainOutCh; ++channel)
            mainBuffer.copyFrom(channel, 0, mainBuffer, 0, 0, numSamples);
    }
    else
    {
        for (int channel = mainInCh; channel < mainOutCh; ++channel)
            mainBuffer.clear(channel, 0, numSamples);
    }

    dsp.process(mainBuffer, apvts, sidechainPtr, isNonRealtime());
    safetyGuard.process(mainBuffer);

    latencyReporter.report(dsp.getLatencySamples());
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
        return juce::String::fromUTF8(NEQ::presets::kFactoryPresets[static_cast<size_t>(index)].name);
    return {};
}

juce::String NEQAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(NEQ::presets::kFactoryPresets.size()))
        return juce::String::fromUTF8(NEQ::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name);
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
