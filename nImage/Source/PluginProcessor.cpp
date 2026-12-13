#include "PluginProcessor.h"
#include "PluginEditor.h"

NImageAudioProcessor::NImageAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, &undoManager, "PARAMETERS", NImage::params::createParameterLayout())
{
    NImage::presets::applyPreset(apvts, 0, false);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
}

void NImageAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    dsp.prepare(activeSampleRate, samplesPerBlock);
    safetyGuard.prepare(activeSampleRate);
}

void NImageAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NImageAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();
    if (mainOut != juce::AudioChannelSet::stereo() && mainOut != juce::AudioChannelSet::mono())
        return false;
    if (mainIn != mainOut && mainIn != juce::AudioChannelSet::mono())
        return false;
    return true;
}

void NImageAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    // If mono input with stereo output, copy L to R before processing
    const int numInCh = getTotalNumInputChannels();
    const int numOutCh = getTotalNumOutputChannels();
    if (numInCh == 1 && numOutCh >= 2 && buffer.getNumChannels() >= 2)
        buffer.copyFrom(1, 0, buffer, 0, 0, buffer.getNumSamples());

    dsp.process(buffer, apvts);
    safetyGuard.process(buffer);
}

void NImageAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    NImage::presets::applyPreset(apvts, clamped, true);
}

const juce::String NImageAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NImage::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NImageAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    const int numPresets = static_cast<int>(NImage::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NImage::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Default";
}

juce::String NImageAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    const int numPresets = static_cast<int>(NImage::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NImage::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Mastering";
}

bool NImageAudioProcessor::savePresetToFile(const juce::File& file)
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

bool NImageAudioProcessor::loadPresetFromFile(const juce::File& file)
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

void NImageAudioProcessor::initPreset()
{
    setCurrentProgram(1); // Neutral Reference
}

void NImageAudioProcessor::selectSlot(bool slotB)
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

void NImageAudioProcessor::copyActiveToInactive()
{
    auto copy = apvts.copyState();
    if (slotBActive)
        slotAState = std::move(copy);
    else
        slotBState = std::move(copy);
}

void NImageAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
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

void NImageAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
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

juce::AudioProcessorEditor* NImageAudioProcessor::createEditor()
{
    return new NImageAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NImageAudioProcessor();
}
