#include "PluginProcessor.h"
#include "PluginEditor.h"

NDelayAudioProcessor::NDelayAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false))
    , apvts(*this, &undoManager, "ndelay_params", NDelay::params::createLayout())
{
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
    if (!NDelay::presets::kFactoryPresets.empty())
        setCurrentProgram(0);
}

NDelayAudioProcessor::~NDelayAudioProcessor()
{
    cancelPendingUpdate();
}

void NDelayAudioProcessor::handleAsyncUpdate()
{
    if (midiPitchPending.exchange(false, std::memory_order_acq_rel))
    {
        const float st = midiPitchSt.load(std::memory_order_relaxed);
        nbundle::dsp::setParamPlain(apvts, NDelay::params::loopPitch, st);
        dsp.clearMidiPitchOverride();
    }

    const int toggles = midiFreezeToggleCount.exchange(0, std::memory_order_acq_rel);
    if ((toggles & 1) != 0)
    {
        const bool cur = nbundle::dsp::loadBool(apvts, NDelay::params::freeze, false);
        nbundle::dsp::setParamPlain(apvts, NDelay::params::freeze, cur ? 0.0f : 1.0f);
    }
    if (toggles > 0)
        dsp.clearMidiFreezeOverride();
}

void NDelayAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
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

void NDelayAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NDelayAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainIn  = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();

    if (mainOut != juce::AudioChannelSet::mono() && mainOut != juce::AudioChannelSet::stereo())
        return false;

    if (mainIn != mainOut && mainIn != juce::AudioChannelSet::mono())
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto scIn = layouts.getChannelSet(true, 1);
        if (!scIn.isDisabled()
            && scIn != juce::AudioChannelSet::mono()
            && scIn != juce::AudioChannelSet::stereo())
            return false;
    }

    return true;
}

void NDelayAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    // Lock-free MIDI performance control (zero APVTS writes on audio thread!):
    // - Notes C2..C4 (48..72): pitch loop/pad chromatically around C3 (60) and trigger pad
    // - Sustain Pedal CC64 / Note 37: footswitch toggle for FREEZE
    bool needAsyncSync = false;
    for (const auto metadata : midiMessages)
    {
        const auto msg = metadata.getMessage();
        if (msg.isNoteOn())
        {
            const int note = msg.getNoteNumber();
            if (note >= 48 && note <= 72)
            {
                const float st = static_cast<float>(note - 60);
                midiPitchSt.store(st, std::memory_order_relaxed);
                midiPitchPending.store(true, std::memory_order_release);
                dsp.setMidiPitchOverride(st);
                dsp.triggerPad();
                needAsyncSync = true;
            }
            else if (note == 36)
            {
                dsp.triggerPad();
            }
            else if (note == 37)
            {
                midiFreezeToggleCount.fetch_add(1, std::memory_order_acq_rel);
                dsp.toggleMidiFreezeOverride();
                needAsyncSync = true;
            }
        }
        else if (msg.isController() && msg.getControllerNumber() == 64)
        {
            const bool down = (msg.getControllerValue() >= 64);
            if (down && !lastFootswitchDown)
            {
                midiFreezeToggleCount.fetch_add(1, std::memory_order_acq_rel);
                dsp.toggleMidiFreezeOverride();
                needAsyncSync = true;
            }
            lastFootswitchDown = down;
        }
    }
    if (needAsyncSync && juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        triggerAsyncUpdate();

    NDelay::TransportInfo transport;
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (auto hostBpm = pos->getBpm())
                transport.bpm = *hostBpm;
            if (auto ppq = pos->getPpqPosition())
                transport.ppqPosition = *ppq;
            transport.isPlaying = pos->getIsPlaying();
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

        dsp.process(chunkView, apvts, transport.bpm, scPtr, &transport);
        safetyGuard.process(chunkView);

        offset += chunk;
    }
}

bool NDelayAudioProcessor::saveLoopToWav(const juce::File& file, bool trimmedOnly)
{
    juce::AudioBuffer<float> loopAudio;
    double sr = activeSampleRate;
    const float trimS = nbundle::dsp::loadFloat(apvts, NDelay::params::loopTrimStart, 0.0f);
    const float trimE = nbundle::dsp::loadFloat(apvts, NDelay::params::loopTrimEnd,   1.0f);
    if (!dsp.exportLoopToBuffer(loopAudio, sr, trimmedOnly, trimS, trimE))
        return false;

    file.deleteFile();
    juce::WavAudioFormat wav;
    if (auto outStream = std::unique_ptr<juce::FileOutputStream>(file.createOutputStream()))
    {
        if (auto writer = std::unique_ptr<juce::AudioFormatWriter>(
                wav.createWriterFor(outStream.get(), sr, static_cast<unsigned int>(loopAudio.getNumChannels()), 24, {}, 0)))
        {
            outStream.release(); // writer now owns stream
            return writer->writeFromAudioSampleBuffer(loopAudio, 0, loopAudio.getNumSamples());
        }
    }
    return false;
}

bool NDelayAudioProcessor::loadLoopFromWav(const juce::File& file)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    if (auto reader = std::unique_ptr<juce::AudioFormatReader>(fm.createReaderFor(file)))
    {
        const int numSamples = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples,
                                                                      static_cast<juce::int64>(reader->sampleRate * 16.0)));
        if (numSamples < 32)
            return false;
        juce::AudioBuffer<float> buf(static_cast<int>(std::min<unsigned int>(2u, std::max<unsigned int>(1u, reader->numChannels))),
                                     numSamples);
        if (reader->read(&buf, 0, numSamples, 0, true, reader->numChannels > 1))
            return dsp.importLoopFromBuffer(buf, reader->sampleRate);
    }
    return false;
}

juce::AudioProcessorEditor* NDelayAudioProcessor::createEditor()
{
    return new NDelayAudioProcessorEditor(*this);
}

void NDelayAudioProcessor::setCurrentProgram(int index)
{
    const int count = static_cast<int>(NDelay::presets::kFactoryPresets.size());
    if (count == 0)
        return;

    currentPresetIndex = juce::jlimit(0, count - 1, index);
    customPresetName.clear();

    const auto& preset = NDelay::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)];
    if (auto xml = juce::XmlDocument::parse(juce::String(preset.xml)))
    {
        auto tree = juce::ValueTree::fromXml(*xml);
        if (tree.isValid())
        {
            const bool  lockMix  = nbundle::dsp::loadBool(apvts, NDelay::params::mixLock, false);
            const float savedMix = nbundle::dsp::loadFloat(apvts, NDelay::params::mix, 32.0f);
            apvts.replaceState(tree);
            if (lockMix)
            {
                nbundle::dsp::setParamPlain(apvts, NDelay::params::mixLock, 1.0f);
                nbundle::dsp::setParamPlain(apvts, NDelay::params::mix, savedMix);
            }
        }
    }
}

const juce::String NDelayAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < static_cast<int>(NDelay::presets::kFactoryPresets.size()))
        return juce::String(NDelay::presets::kFactoryPresets[static_cast<size_t>(index)].name);
    return {};
}

juce::String NDelayAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(NDelay::presets::kFactoryPresets.size()))
        return juce::String(NDelay::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name);
    return "Studio Vocal Quarter";
}

void NDelayAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("presetIndex", currentPresetIndex, nullptr);
    state.setProperty("customPresetName", customPresetName, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void NDelayAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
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

bool NDelayAudioProcessor::savePresetToFile(const juce::File& file)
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

bool NDelayAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    if (auto xml = juce::XmlDocument::parse(file))
    {
        auto tree = juce::ValueTree::fromXml(*xml);
        if (tree.isValid() && tree.hasType(apvts.state.getType()))
        {
            const bool  lockMix  = nbundle::dsp::loadBool(apvts, NDelay::params::mixLock, false);
            const float savedMix = nbundle::dsp::loadFloat(apvts, NDelay::params::mix, 32.0f);
            apvts.replaceState(tree);
            if (lockMix)
            {
                nbundle::dsp::setParamPlain(apvts, NDelay::params::mixLock, 1.0f);
                nbundle::dsp::setParamPlain(apvts, NDelay::params::mix, savedMix);
            }
            customPresetName = file.getFileNameWithoutExtension();
            return true;
        }
    }
    return false;
}

void NDelayAudioProcessor::selectSlot(bool slotB)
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

void NDelayAudioProcessor::copyActiveToInactive()
{
    auto current = apvts.copyState();
    if (slotBActive)
        slotAState = current;
    else
        slotBState = current;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NDelayAudioProcessor();
}
