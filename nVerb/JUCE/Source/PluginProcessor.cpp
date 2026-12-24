#include "PluginProcessor.h"
#include "PluginEditor.h"

NVerbAudioProcessor::NVerbAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false))
    , apvts(*this, &undoManager, "nverb_params", NVerb::params::createLayout())
{
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
    if (!NVerb::presets::kFactoryPresets.empty())
        setCurrentProgram(0);
}

void NVerbAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    preparedBlockSize = std::max(64, samplesPerBlock);
    juce::dsp::ProcessSpec spec {
        activeSampleRate,
        static_cast<juce::uint32>(preparedBlockSize),
        2
    };
    dsp.prepare(spec);
    safetyGuard.prepare(activeSampleRate);
    scScratch.setSize(2, preparedBlockSize, false, true, true);
    setLatencySamples(0);
}

void NVerbAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NVerbAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn  = layouts.getMainInputChannelSet();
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

    // Duplicate mono input into stereo output safely before chunked processing (only after checking sidechain pointers)
    const bool monoToStereo = (mainIn.getNumChannels() == 1 && outCh >= 2);
    const int maxChunk = std::max(64, std::min(preparedBlockSize, scScratch.getNumSamples()));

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
    NVerb::presets::applyPreset(apvts, NVerb::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)], true);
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
            const bool mixLocked = nbundle::dsp::loadBool(apvts, NVerb::params::mixLock, false);
            const float savedMix = nbundle::dsp::loadFloat(apvts, NVerb::params::mix, 32.0f);

            apvts.replaceState(tree);
            if (mixLocked)
            {
                nbundle::dsp::setParamPlain(apvts, NVerb::params::mixLock, 1.0f);
                nbundle::dsp::setParamPlain(apvts, NVerb::params::mix, savedMix);
            }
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
