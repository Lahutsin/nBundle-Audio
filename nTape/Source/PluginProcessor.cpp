#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>

NTapeAudioProcessor::NTapeAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, &undoManager, "PARAMETERS", NTape::params::createParameterLayout())
{
    engine.bindParameters(apvts);
    NTape::presets::applyPreset(apvts, 0);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
}

void NTapeAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    engine.prepare(activeSampleRate, samplesPerBlock);
    safetyGuard.prepare(activeSampleRate);
    latencyReporter.reportImmediate(engine.getLatencySamples());
}

void NTapeAudioProcessor::releaseResources()
{
    engine.reset();
    safetyGuard.reset();
}

bool NTapeAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn  = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();

    if (mainOut != juce::AudioChannelSet::stereo() && mainOut != juce::AudioChannelSet::mono())
        return false;

    // Support Stereo->Stereo, Mono->Mono, AND Mono->Stereo!
    if (mainIn == mainOut)
        return true;
    if (mainIn == juce::AudioChannelSet::mono() && mainOut == juce::AudioChannelSet::stereo())
        return true;

    return false;
}

void NTapeAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int totalInCh  = getTotalNumInputChannels();
    const int totalOutCh = getTotalNumOutputChannels();

    // Mono-in -> Stereo-out expansion before stereo vintage processing
    if (totalInCh == 1 && totalOutCh >= 2 && buffer.getNumChannels() >= 2)
    {
        buffer.copyFrom(1, 0, buffer, 0, 0, buffer.getNumSamples());
    }
    else
    {
        for (int ch = totalInCh; ch < totalOutCh && ch < buffer.getNumChannels(); ++ch)
            buffer.clear(ch, 0, buffer.getNumSamples());
    }

    engine.process(buffer);
    safetyGuard.process(buffer);
    latencyReporter.report(engine.getLatencySamples());
}

void NTapeAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    NTape::presets::applyPreset(apvts, clamped);
}

const juce::String NTapeAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NTape::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NTapeAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    const int numPresets = static_cast<int>(NTape::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NTape::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Vinyl 1 (Classic Lo-Fi)";
}

juce::String NTapeAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    const int numPresets = static_cast<int>(NTape::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NTape::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Lo-Fi";
}

bool NTapeAudioProcessor::savePresetToFile(const juce::File& file)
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

bool NTapeAudioProcessor::loadPresetFromFile(const juce::File& file)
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

void NTapeAudioProcessor::initPreset()
{
    setCurrentProgram(static_cast<int>(NTape::presets::kFactoryPresets.size()) - 1); // Init Clean
}

void NTapeAudioProcessor::selectSlot(bool slotB)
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

void NTapeAudioProcessor::copyActiveToInactive()
{
    auto copy = apvts.copyState();
    if (slotBActive)
        slotAState = std::move(copy);
    else
        slotBState = std::move(copy);
}

void NTapeAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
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

void NTapeAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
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

juce::AudioProcessorEditor* NTapeAudioProcessor::createEditor()
{
    return new NTapeAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NTapeAudioProcessor();
}
