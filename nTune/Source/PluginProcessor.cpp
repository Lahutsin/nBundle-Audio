#include "PluginProcessor.h"
#include "PluginEditor.h"

NTuneAudioProcessor::NTuneAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, &undoManager, "PARAMETERS", NTune::params::createParameterLayout())
{
    NTune::presets::applyPreset(apvts, 0, false);
    dsp.bindParameters(apvts);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
}

void NTuneAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    dsp.prepare(activeSampleRate, samplesPerBlock);
    safetyGuard.prepare(activeSampleRate);
    latencyReporter.reportImmediate(dsp.getLatencySamples());
}

void NTuneAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NTuneAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();
    if (mainOut != juce::AudioChannelSet::stereo() && mainOut != juce::AudioChannelSet::mono())
        return false;
    if (mainIn != mainOut && mainIn != juce::AudioChannelSet::mono())
        return false;
    return true;
}

void NTuneAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    if (getTotalNumInputChannels() < 2 && buffer.getNumChannels() >= 2)
        buffer.copyFrom(1, 0, buffer, 0, 0, buffer.getNumSamples());

    double playheadSec = -1.0;
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (auto t = pos->getTimeInSeconds())
                playheadSec = *t;
        }
    }

    dsp.process(buffer, midiMessages, apvts, playheadSec);
    latencyReporter.report(dsp.getLatencySamples());
    safetyGuard.process(buffer);
}

void NTuneAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    NTune::presets::applyPreset(apvts, clamped, true);
}

const juce::String NTuneAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NTune::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NTuneAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    const int numPresets = static_cast<int>(NTune::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NTune::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Default";
}

juce::String NTuneAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    const int numPresets = static_cast<int>(NTune::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NTune::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Vocal Tuning";
}

bool NTuneAudioProcessor::savePresetToFile(const juce::File& file)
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

bool NTuneAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (!xml || !xml->hasTagName(apvts.state.getType()))
        return false;
    apvts.replaceState(juce::ValueTree::fromXml(*xml));
    customPresetName = xml->getStringAttribute("presetName", file.getFileNameWithoutExtension());
    return true;
}

void NTuneAudioProcessor::initPreset()
{
    currentPresetIndex = 1; // "Transparent Vocal Polish"
    customPresetName.clear();
    NTune::presets::applyPreset(apvts, 1, true);
}

void NTuneAudioProcessor::selectSlot(bool slotB)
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

void NTuneAudioProcessor::copyActiveToInactive()
{
    if (slotBActive)
        slotAState = apvts.copyState();
    else
        slotBState = apvts.copyState();
}

void NTuneAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (!xml)
        return;
    xml->setAttribute("presetIndex", currentPresetIndex);
    xml->setAttribute("customPresetName", customPresetName);
    xml->setAttribute("slotBActive", slotBActive ? 1 : 0);

    const auto blobs = dsp.getGraphBlobs();
    if (!blobs.empty())
    {
        auto* blobsXml = xml->createNewChildElement("GraphBlobs");
        for (const auto& b : blobs)
        {
            auto* bx = blobsXml->createNewChildElement("Blob");
            bx->setAttribute("startSec", b.startSec);
            bx->setAttribute("endSec", b.endSec);
            bx->setAttribute("detectedMidi", static_cast<double>(b.detectedMidi));
            bx->setAttribute("targetMidi", static_cast<double>(b.targetMidi));
            bx->setAttribute("drift", static_cast<double>(b.pitchDriftScale));
            bx->setAttribute("vib", static_cast<double>(b.vibratoScale));
            bx->setAttribute("formant", static_cast<double>(b.formantShiftSt));
            bx->setAttribute("gainDb", static_cast<double>(b.gainDb));
            bx->setAttribute("muted", b.muted ? 1 : 0);
        }
    }

    copyXmlToBinary(*xml, destData);
}

void NTuneAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (!xml || !xml->hasTagName(apvts.state.getType()))
        return;
    currentPresetIndex = std::clamp(xml->getIntAttribute("presetIndex", 0), 0, getNumPrograms() - 1);
    customPresetName = xml->getStringAttribute("customPresetName", {});
    slotBActive = xml->getIntAttribute("slotBActive", 0) != 0;

    std::vector<NTune::GraphNoteBlob> restoredBlobs;
    if (auto* blobsXml = xml->getChildByName("GraphBlobs"))
    {
        for (auto* bx : blobsXml->getChildWithTagNameIterator("Blob"))
        {
            NTune::GraphNoteBlob b;
            b.startSec        = bx->getDoubleAttribute("startSec", 0.0);
            b.endSec          = bx->getDoubleAttribute("endSec", 0.0);
            b.detectedMidi    = static_cast<float>(bx->getDoubleAttribute("detectedMidi", 69.0));
            b.targetMidi      = static_cast<float>(bx->getDoubleAttribute("targetMidi", 69.0));
            b.pitchDriftScale = static_cast<float>(bx->getDoubleAttribute("drift", 0.0));
            b.vibratoScale    = static_cast<float>(bx->getDoubleAttribute("vib", 1.0));
            b.formantShiftSt  = static_cast<float>(bx->getDoubleAttribute("formant", 0.0));
            b.gainDb          = static_cast<float>(bx->getDoubleAttribute("gainDb", 0.0));
            b.muted           = bx->getIntAttribute("muted", 0) != 0;
            if (b.endSec > b.startSec)
                restoredBlobs.push_back(b);
        }
    }
    dsp.setGraphBlobs(restoredBlobs);

    apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessorEditor* NTuneAudioProcessor::createEditor()
{
    return new NTuneAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NTuneAudioProcessor();
}
