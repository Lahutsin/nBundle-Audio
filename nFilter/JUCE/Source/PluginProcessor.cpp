#include "PluginProcessor.h"
#include "PluginEditor.h"

NFilterAudioProcessor::NFilterAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undoManager, "PARAMETERS", NFilter::params::createParameterLayout())
{
    dsp.bindParameters(apvts);
    NFilter::presets::applyPreset(apvts, 0, false);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
}

void NFilterAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    dsp.prepare(activeSampleRate, samplesPerBlock);
    safetyGuard.prepare(activeSampleRate);
    latencyReporter.reportImmediate(dsp.getLatencySamples());
}

void NFilterAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NFilterAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();
    if (mainOut != juce::AudioChannelSet::stereo() && mainOut != juce::AudioChannelSet::mono())
        return false;
    if (mainIn != mainOut && mainIn != juce::AudioChannelSet::mono())
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto& scIn = layouts.inputBuses.getReference(1);
        if (!scIn.isDisabled()
            && scIn != juce::AudioChannelSet::mono()
            && scIn != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void NFilterAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    NFilter::TransportInfo transport;
    transport.bpm = lastHostBpm.load(std::memory_order_relaxed);
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (auto bpm = pos->getBpm())
            {
                const double clampedBpm = std::clamp(*bpm, 30.0, 300.0);
                lastHostBpm.store(clampedBpm, std::memory_order_relaxed);
                transport.bpm = clampedBpm;
            }
            transport.isPlaying = pos->getIsPlaying();
            if (auto ppq = pos->getPpqPosition())
            {
                transport.hasPpq = true;
                transport.ppqPosition = *ppq;
            }
        }
    }

    auto mainInBus  = getBusBuffer(buffer, true, 0);
    auto mainOutBus = getBusBuffer(buffer, false, 0);
    const int numSamples = mainOutBus.getNumSamples();
    if (mainInBus.getNumChannels() == 1 && mainOutBus.getNumChannels() >= 2 && numSamples > 0)
    {
        if (mainOutBus.getWritePointer(0) != mainInBus.getReadPointer(0))
            mainOutBus.copyFrom(0, 0, mainInBus, 0, 0, numSamples);
        mainOutBus.copyFrom(1, 0, mainInBus, 0, 0, numSamples);
    }

    juce::AudioBuffer<float> scBuf;
    const juce::AudioBuffer<float>* scPtr = nullptr;
    if (auto* scBus = getBus(true, 1); scBus != nullptr && scBus->isEnabled())
    {
        scBuf = getBusBuffer(buffer, true, 1);
        if (scBuf.getNumChannels() > 0 && scBuf.getNumSamples() == numSamples)
            scPtr = &scBuf;
    }

    dsp.process(mainOutBus, scPtr, midiMessages, apvts, transport);
    safetyGuard.process(mainOutBus);
    latencyReporter.report(dsp.getLatencySamples());
}

void NFilterAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    NFilter::presets::applyPreset(apvts, clamped, true);
}

const juce::String NFilterAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NFilter::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NFilterAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    const int numPresets = static_cast<int>(NFilter::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NFilter::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Default";
}

juce::String NFilterAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    const int numPresets = static_cast<int>(NFilter::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NFilter::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Funk & Envelope";
}

bool NFilterAudioProcessor::savePresetToFile(const juce::File& file)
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

bool NFilterAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (!xml)
        return false;
    auto vt = juce::ValueTree::fromXml(*xml);
    if (!vt.isValid() || vt.getType() != apvts.state.getType())
        return false;

    const bool mixLocked = nbundle::dsp::loadBool(apvts, NFilter::params::kMixLock, false);
    const float savedMix = nbundle::dsp::loadFloat(apvts, NFilter::params::kMix, 100.0f);

    apvts.replaceState(vt);
    if (mixLocked)
    {
        nbundle::dsp::setParamPlain(apvts, NFilter::params::kMixLock, 1.0f);
        nbundle::dsp::setParamPlain(apvts, NFilter::params::kMix, savedMix);
    }
    customPresetName = xml->getStringAttribute("presetName", file.getFileNameWithoutExtension());
    return true;
}

void NFilterAudioProcessor::initPreset()
{
    currentPresetIndex = 0;
    customPresetName = "Init";
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kPower, 1.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kFilterMode, 0.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kFilterRouting, 0.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kFilterBMode, 2.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kFilterBMorph, 0.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kCutoff, 1200.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kResonance, 25.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kDrive, 12.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kDrivePos, 0.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kSpread, 0.0f);
    if (!nbundle::dsp::loadBool(apvts, NFilter::params::kMixLock, false))
        nbundle::dsp::setParamPlain(apvts, NFilter::params::kMix, 100.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kOutput, 0.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kLfoDepth, 0.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kEnvDepth, 0.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kStepDepth, 0.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kStepSmooth, 10.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kStepLength, 8.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kExtSc, 0.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kMidiTrack, 0.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kMidiVel, 0.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kMidiRetrig, 0.0f);
    nbundle::dsp::setParamPlain(apvts, NFilter::params::kMidiEnv, 0.0f);
}

void NFilterAudioProcessor::selectSlot(bool slotB)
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

void NFilterAudioProcessor::copyActiveToInactive()
{
    if (slotBActive)
        slotAState = apvts.copyState();
    else
        slotBState = apvts.copyState();
}

void NFilterAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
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

void NFilterAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml && xml->hasTagName(apvts.state.getType()))
    {
        currentPresetIndex = xml->getIntAttribute("presetIndex", 0);
        customPresetName = xml->getStringAttribute("customPresetName");
        apvts.replaceState(juce::ValueTree::fromXml(*xml));
    }
}

juce::AudioProcessorEditor* NFilterAudioProcessor::createEditor()
{
    return new NFilterAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NFilterAudioProcessor();
}
