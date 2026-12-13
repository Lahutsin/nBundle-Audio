#include "PluginProcessor.h"
#include "PluginEditor.h"

NGateAudioProcessor::NGateAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undoManager, "PARAMETERS", NGate::params::createParameterLayout())
{
    NGate::presets::applyPreset(apvts, 0, false);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
}

void NGateAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    dsp.prepare(activeSampleRate, samplesPerBlock);
    safetyGuard.prepare(activeSampleRate);
}

void NGateAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NGateAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();
    if (mainOut != juce::AudioChannelSet::stereo() && mainOut != juce::AudioChannelSet::mono())
        return false;
    if (mainIn != mainOut && mainIn != juce::AudioChannelSet::mono())
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto& sc = layouts.getChannelSet(true, 1);
        if (!sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void NGateAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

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

    dsp.process(mainBuf, apvts, scPtr);
    safetyGuard.process(mainBuf);
}

void NGateAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    NGate::presets::applyPreset(apvts, clamped, false);
}

const juce::String NGateAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NGate::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NGateAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    const int numPresets = static_cast<int>(NGate::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NGate::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Tight Kick Gate";
}

juce::String NGateAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    const int numPresets = static_cast<int>(NGate::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NGate::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Drums & Percussion";
}

bool NGateAudioProcessor::savePresetToFile(const juce::File& file)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (!xml)
        return false;
    xml->setAttribute("presetName", file.getFileNameWithoutExtension());
    if (xml->writeTo(file))
    {
        customPresetName = file.getFileNameWithoutExtension();
        return true;
    }
    return false;
}

bool NGateAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (!xml)
        return false;
    auto vt = juce::ValueTree::fromXml(*xml);
    if (!vt.isValid() || vt.getType() != apvts.state.getType())
        return false;

    apvts.replaceState(vt);
    customPresetName = file.getFileNameWithoutExtension();
    return true;
}

void NGateAudioProcessor::initPreset()
{
    setCurrentProgram(0);
}

void NGateAudioProcessor::selectSlot(bool slotB)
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

void NGateAudioProcessor::copyActiveToInactive()
{
    auto copy = apvts.copyState();
    if (slotBActive)
        slotAState = std::move(copy);
    else
        slotBState = std::move(copy);
}

void NGateAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (xml)
    {
        xml->setAttribute("presetIndex", currentPresetIndex);
        xml->setAttribute("customPresetName", customPresetName);
        copyXmlToBinary(*xml, destData);
    }
}

void NGateAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml)
    {
        currentPresetIndex = xml->getIntAttribute("presetIndex", 0);
        customPresetName = xml->getStringAttribute("customPresetName", {});
        auto vt = juce::ValueTree::fromXml(*xml);
        if (vt.isValid() && vt.getType() == apvts.state.getType())
            apvts.replaceState(vt);
    }
}

juce::AudioProcessorEditor* NGateAudioProcessor::createEditor()
{
    return new NGateAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NGateAudioProcessor();
}
