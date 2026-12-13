#include "PluginProcessor.h"
#include "PluginEditor.h"

NVerbAudioProcessor::NVerbAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true))
    , apvts(*this, &undoManager, "nverb_params", NVerb::params::createLayout())
{
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
    if (!NVerb::presets::kFactoryPresets.empty())
        setCurrentProgram(0);
}

void NVerbAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = sampleRate;
    juce::dsp::ProcessSpec spec {
        sampleRate,
        static_cast<juce::uint32>(std::max(64, samplesPerBlock)),
        2
    };
    dsp.prepare(spec);
    setLatencySamples(0);
}

void NVerbAudioProcessor::releaseResources()
{
    dsp.reset();
}

bool NVerbAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainIn  = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();

    if (mainIn != mainOut)
        return false;

    return mainIn == juce::AudioChannelSet::mono()
        || mainIn == juce::AudioChannelSet::stereo();
}

double NVerbAudioProcessor::getTailLengthSeconds() const
{
    if (auto* v = apvts.getRawParameterValue(NVerb::params::decay))
        return static_cast<double>(v->load(std::memory_order_relaxed));
    return 2.4;
}

void NVerbAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused(midiMessages);
    juce::ScopedNoDenormals noDenormals;

    double bpm = 120.0;
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (auto hostBpm = pos->getBpm())
            {
                if (*hostBpm > 20.0 && *hostBpm < 300.0)
                    bpm = *hostBpm;
            }
        }
    }
    lastHostBpm.store(bpm, std::memory_order_relaxed);

    dsp.process(buffer, apvts, bpm);
    safetyGuard.process(buffer);
}

juce::AudioProcessorEditor* NVerbAudioProcessor::createEditor()
{
    return new NVerbAudioProcessorEditor(*this);
}

void NVerbAudioProcessor::setCurrentProgram(int index)
{
    const int count = static_cast<int>(NVerb::presets::kFactoryPresets.size());
    if (count == 0)
        return;

    currentPresetIndex = juce::jlimit(0, count - 1, index);
    customPresetName.clear();

    undoManager.beginNewTransaction("Load Preset");
    NVerb::presets::applyPreset(apvts, NVerb::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)]);
}

const juce::String NVerbAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < static_cast<int>(NVerb::presets::kFactoryPresets.size()))
        return juce::String(NVerb::presets::kFactoryPresets[static_cast<size_t>(index)].name);
    return {};
}

juce::String NVerbAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(NVerb::presets::kFactoryPresets.size()))
        return juce::String(NVerb::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name);
    return "Velvet Vocal Plate";
}

juce::String NVerbAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(NVerb::presets::kFactoryPresets.size()))
        return juce::String(NVerb::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category);
    return {};
}

void NVerbAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("presetIndex", currentPresetIndex, nullptr);
    state.setProperty("customPresetName", customPresetName, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void NVerbAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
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

bool NVerbAudioProcessor::savePresetToFile(const juce::File& file)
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

bool NVerbAudioProcessor::loadPresetFromFile(const juce::File& file)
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

void NVerbAudioProcessor::selectSlot(bool slotB)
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

void NVerbAudioProcessor::copyActiveToInactive()
{
    auto current = apvts.copyState();
    if (slotBActive)
        slotAState = current;
    else
        slotBState = current;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NVerbAudioProcessor();
}
