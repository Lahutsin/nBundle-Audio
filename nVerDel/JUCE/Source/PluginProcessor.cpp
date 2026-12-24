#include "PluginProcessor.h"
#include "PluginEditor.h"

NVerDelAudioProcessor::NVerDelAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undoManager, "PARAMETERS", NVerDel::params::createParameterLayout())
{
    NVerDel::presets::applyPreset(apvts, 0, false);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
}

void NVerDelAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    preparedBlockSize = std::max(64, samplesPerBlock);
    dsp.prepare(activeSampleRate, preparedBlockSize);
    safetyGuard.prepare(activeSampleRate);
    scScratch.setSize(2, preparedBlockSize, false, true, true);
    setLatencySamples(0);
}

void NVerDelAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NVerDelAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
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

void NVerDelAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (auto bpm = pos->getBpm())
                lastHostBpm.store(std::clamp(*bpm, 30.0, 300.0), std::memory_order_relaxed);
        }
    }

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0)
        return;

    auto mainIn  = getBusBuffer(buffer, true, 0);
    auto mainOut = getBusBuffer(buffer, false, 0);
    const int outCh = mainOut.getNumChannels();
    if (outCh <= 0)
        return;

    const bool hasExtSc = (getBusCount(true) > 1)
                       && (getBus(true, 1) != nullptr)
                       && getBus(true, 1)->isEnabled();
    const juce::AudioBuffer<float> scBusBuf = hasExtSc
        ? getBusBuffer(buffer, true, 1)
        : juce::AudioBuffer<float>();
    const bool validScBus = hasExtSc && scBusBuf.getNumChannels() > 0 && scBusBuf.getNumSamples() == numSamples;
    const int scCh = validScBus ? scBusBuf.getNumChannels() : 0;

    const bool monoToStereo = (mainIn.getNumChannels() == 1 && outCh >= 2);
    const int maxChunk = std::max(64, std::min(preparedBlockSize, scScratch.getNumSamples()));
    const double bpm = lastHostBpm.load(std::memory_order_relaxed);

    int offset = 0;
    while (offset < numSamples)
    {
        const int chunk = std::min(maxChunk, numSamples - offset);

        const juce::AudioBuffer<float>* scPtr = nullptr;
        juce::AudioBuffer<float> scView;
        if (validScBus)
        {
            scScratch.copyFrom(0, 0, scBusBuf, 0, offset, chunk);
            scScratch.copyFrom(1, 0, scBusBuf, scCh > 1 ? 1 : 0, offset, chunk);
            float* scPtrs[2] = { scScratch.getWritePointer(0), scScratch.getWritePointer(1) };
            scView.setDataToReferTo(scPtrs, 2, chunk);
            scPtr = &scView;
        }

        if (monoToStereo)
        {
            const float* src = mainIn.getReadPointer(0, offset);
            float* dstL = mainOut.getWritePointer(0, offset);
            float* dstR = mainOut.getWritePointer(1, offset);
            if (dstL != src)
                std::copy(src, src + chunk, dstL);
            std::copy(src, src + chunk, dstR);
        }

        float* outPtrs[2] = {
            mainOut.getWritePointer(0, offset),
            outCh > 1 ? mainOut.getWritePointer(1, offset) : nullptr
        };
        juce::AudioBuffer<float> chunkView(outPtrs, std::min(outCh, 2), chunk);

        dsp.process(chunkView, apvts, bpm, scPtr);
        safetyGuard.process(chunkView);

        offset += chunk;
    }
}

double NVerDelAudioProcessor::getTailLengthSeconds() const
{
    return static_cast<double>(nbundle::dsp::loadFloat(const_cast<juce::AudioProcessorValueTreeState&>(apvts),
                                                       NVerDel::params::kRevDecay, 2.8f)) + 1.0;
}

void NVerDelAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    NVerDel::presets::applyPreset(apvts, clamped, true);
}

const juce::String NVerDelAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NVerDel::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NVerDelAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    const int numPresets = static_cast<int>(NVerDel::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NVerDel::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Default";
}

juce::String NVerDelAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    const int numPresets = static_cast<int>(NVerDel::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NVerDel::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Ambient & Space";
}

bool NVerDelAudioProcessor::savePresetToFile(const juce::File& file)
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

bool NVerDelAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (!xml)
        return false;
    auto vt = juce::ValueTree::fromXml(*xml);
    if (!vt.isValid() || vt.getType() != apvts.state.getType())
        return false;

    const bool mixLocked = nbundle::dsp::loadBool(apvts, NVerDel::params::kMixLock, false);
    const float savedMix = nbundle::dsp::loadFloat(apvts, NVerDel::params::kMix, 42.0f);

    apvts.replaceState(vt);
    if (mixLocked)
    {
        nbundle::dsp::setParamPlain(apvts, NVerDel::params::kMixLock, 1.0f);
        nbundle::dsp::setParamPlain(apvts, NVerDel::params::kMix, savedMix);
    }
    customPresetName = file.getFileNameWithoutExtension();
    return true;
}

void NVerDelAudioProcessor::initPreset()
{
    setCurrentProgram(0);
}

void NVerDelAudioProcessor::selectSlot(bool slotB)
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

void NVerDelAudioProcessor::copyActiveToInactive()
{
    auto copy = apvts.copyState();
    if (slotBActive)
        slotAState = std::move(copy);
    else
        slotBState = std::move(copy);
}

void NVerDelAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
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

void NVerDelAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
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

juce::AudioProcessorEditor* NVerDelAudioProcessor::createEditor()
{
    return new NVerDelAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NVerDelAudioProcessor();
}
