#include "PluginProcessor.h"
#include "PluginEditor.h"

NMeterAudioProcessor::NMeterAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true))
    , apvts(*this, &undoManager, "nmeter_params", NMeter::params::createLayout())
{
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
    if (!NMeter::presets::kFactoryPresets.empty())
        setCurrentProgram(0);
}

void NMeterAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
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

void NMeterAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NMeterAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainIn  = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();

    if (mainIn != mainOut)
        return false;

    return mainIn == juce::AudioChannelSet::mono() || mainIn == juce::AudioChannelSet::stereo();
}

void NMeterAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused(midiMessages);
    juce::ScopedNoDenormals noDenormals;

    NMeter::TransportInfo transport;
    if (auto* ph = getPlayHead())
    {
        if (const auto pos = ph->getPosition())
        {
            transport.valid = true;
            transport.isPlaying = pos->getIsPlaying();
            if (const auto samples = pos->getTimeInSamples())
                transport.samplePosition = *samples;
        }
    }

    dsp.process(buffer, apvts, transport);
    safetyGuard.process(buffer);
}

juce::AudioProcessorEditor* NMeterAudioProcessor::createEditor()
{
    return new NMeterAudioProcessorEditor(*this);
}

void NMeterAudioProcessor::setCurrentProgram(int index)
{
    const int count = static_cast<int>(NMeter::presets::kFactoryPresets.size());
    if (count == 0)
        return;

    currentPresetIndex = juce::jlimit(0, count - 1, index);
    customPresetName.clear();

    const auto& preset = NMeter::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)];
    if (auto xml = juce::XmlDocument::parse(juce::String(preset.xml)))
    {
        auto tree = juce::ValueTree::fromXml(*xml);
        if (tree.isValid())
            apvts.replaceState(tree);
    }
}

const juce::String NMeterAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < static_cast<int>(NMeter::presets::kFactoryPresets.size()))
        return juce::String(NMeter::presets::kFactoryPresets[static_cast<size_t>(index)].name);
    return {};
}

juce::String NMeterAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(NMeter::presets::kFactoryPresets.size()))
        return juce::String(NMeter::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name);
    return "Spotify -14 LUFS";
}

void NMeterAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("presetIndex", currentPresetIndex, nullptr);
    state.setProperty("customPresetName", customPresetName, nullptr);
    state.setProperty("refFilePath", dsp.getReferenceFilePath(), nullptr);
    const auto m = dsp.getMeterSnapshot();
    state.setProperty("refLoopStart", m.refLoopStart, nullptr);
    state.setProperty("refLoopEnd", m.refLoopEnd, nullptr);
    state.setProperty("refLoopRegionActive", m.refLoopRegionActive, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void NMeterAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
    {
        auto tree = juce::ValueTree::fromXml(*xml);
        if (tree.isValid() && tree.hasType(apvts.state.getType()))
        {
            currentPresetIndex = static_cast<int>(tree.getProperty("presetIndex", 0));
            customPresetName = tree.getProperty("customPresetName", "").toString();
            const juce::String refPath = tree.getProperty("refFilePath", "").toString();
            const float loopStart = static_cast<float>(tree.getProperty("refLoopStart", 0.0f));
            const float loopEnd   = static_cast<float>(tree.getProperty("refLoopEnd", 1.0f));
            const bool  loopAct   = static_cast<bool>(tree.getProperty("refLoopRegionActive", false));

            apvts.replaceState(tree);

            if (refPath.isNotEmpty())
            {
                juce::File f(refPath);
                if (f.existsAsFile())
                    dsp.loadReferenceFileAsync(f, loopStart, loopEnd, loopAct);
            }
            else if (loopAct)
            {
                dsp.setRefLoopRegion(loopStart, loopEnd, true);
            }
        }
    }
}

bool NMeterAudioProcessor::savePresetToFile(const juce::File& file)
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

bool NMeterAudioProcessor::loadPresetFromFile(const juce::File& file)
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

void NMeterAudioProcessor::selectSlot(bool slotB)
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

void NMeterAudioProcessor::copyActiveToInactive()
{
    auto current = apvts.copyState();
    if (slotBActive)
        slotAState = current;
    else
        slotBState = current;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NMeterAudioProcessor();
}
