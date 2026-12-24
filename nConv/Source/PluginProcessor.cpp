#include "PluginProcessor.h"
#include "PluginEditor.h"

NConvAudioProcessor::NConvAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undoManager, "PARAMETERS", NConv::params::createParameterLayout())
{
    NConv::presets::applyPreset(apvts, 0, false);
    slotAState = captureFullSlotState();
    slotBState = captureFullSlotState();
}

void NConvAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    preparedBlockSize = std::max(64, samplesPerBlock);
    dsp.prepare(activeSampleRate, preparedBlockSize);
    safetyGuard.prepare(activeSampleRate);
    scScratch.setSize(2, preparedBlockSize, false, true, true);
    latencyReporter.reportImmediate(dsp.getLatencySamples());
}

void NConvAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NConvAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();
    if (mainOut != juce::AudioChannelSet::stereo() && mainOut != juce::AudioChannelSet::mono())
        return false;
    if (mainIn != mainOut && mainIn != juce::AudioChannelSet::mono())
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto& scIn = layouts.inputBuses[1];
        if (!scIn.isDisabled() && scIn != juce::AudioChannelSet::mono() && scIn != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void NConvAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    double hostBpm = 120.0;
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (auto bpm = pos->getBpm())
            {
                if (*bpm > 1.0)
                    hostBpm = *bpm;
            }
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

        dsp.process(chunkView, scPtr, apvts, hostBpm);
        safetyGuard.process(chunkView);

        offset += chunk;
    }

    latencyReporter.report(dsp.getLatencySamples());
}

double NConvAudioProcessor::getTailLengthSeconds() const
{
    return static_cast<double>(dsp.getMeterSnapshot().irLengthMs) * 0.001 + 0.35;
}

bool NConvAudioProcessor::loadCustomIr(const juce::File& file, juce::String& errorOut, bool slotB)
{
    return dsp.loadCustomIrFromFile(file, errorOut, slotB);
}

bool NConvAudioProcessor::stepCustomIr(int delta, juce::String& errorOut, bool slotB)
{
    return dsp.stepCustomIrFolder(delta, errorOut, slotB);
}

void NConvAudioProcessor::selectBuiltInIr(int irBankIndex, bool slotB)
{
    dsp.clearCustomIr(slotB);
    nbundle::dsp::setParamPlain(apvts, slotB ? NConv::params::kIrBankB : NConv::params::kIrBank,
                                static_cast<float>(irBankIndex));
}

void NConvAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    dsp.clearCustomIr(false);
    dsp.clearCustomIr(true);
    NConv::presets::applyPreset(apvts, clamped, true);
}

const juce::String NConvAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NConv::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NConvAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    const int numPresets = static_cast<int>(NConv::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NConv::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Default";
}

juce::String NConvAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    const int numPresets = static_cast<int>(NConv::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NConv::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Acoustic Spaces";
}

bool NConvAudioProcessor::savePresetToFile(const juce::File& file)
{
    auto state = apvts.copyState();
    state.setProperty("customIrPath", dsp.getCustomIrPath(false), nullptr);
    state.setProperty("customIrActive", dsp.isCustomIrActive(false), nullptr);
    state.setProperty("customIrBPath", dsp.getCustomIrPath(true), nullptr);
    state.setProperty("customIrBActive", dsp.isCustomIrActive(true), nullptr);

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

bool NConvAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (!xml)
        return false;
    auto vt = juce::ValueTree::fromXml(*xml);
    if (!vt.isValid() || vt.getType() != apvts.state.getType())
        return false;

    const bool mixLocked = nbundle::dsp::loadBool(apvts, NConv::params::kMixLock, false);
    const float prevMix = nbundle::dsp::loadFloat(apvts, NConv::params::kMix, 38.0f);
    const bool prevKillDry = nbundle::dsp::loadBool(apvts, NConv::params::kKillDry, false);

    const juce::String irPath  = vt.getProperty("customIrPath", "").toString();
    const bool irActive        = static_cast<bool>(vt.getProperty("customIrActive", false));
    const juce::String irBPath = vt.getProperty("customIrBPath", "").toString();
    const bool irBActive       = static_cast<bool>(vt.getProperty("customIrBActive", false));

    apvts.replaceState(vt);
    if (mixLocked)
    {
        nbundle::dsp::setParamPlain(apvts, NConv::params::kMixLock, 1.0f);
        nbundle::dsp::setParamPlain(apvts, NConv::params::kMix, prevMix);
        nbundle::dsp::setParamPlain(apvts, NConv::params::kKillDry, prevKillDry ? 1.0f : 0.0f);
    }

    if (irActive && irPath.isNotEmpty())
    {
        juce::String err;
        if (!dsp.loadCustomIrFromFile(juce::File(irPath), err, false))
            dsp.clearCustomIr(false);
    }
    else
    {
        dsp.clearCustomIr(false);
    }

    if (irBActive && irBPath.isNotEmpty())
    {
        juce::String err;
        if (!dsp.loadCustomIrFromFile(juce::File(irBPath), err, true))
            dsp.clearCustomIr(true);
    }
    else
    {
        dsp.clearCustomIr(true);
    }

    customPresetName = file.getFileNameWithoutExtension();
    return true;
}

void NConvAudioProcessor::initPreset()
{
    setCurrentProgram(0);
}

juce::ValueTree NConvAudioProcessor::captureFullSlotState()
{
    auto state = apvts.copyState();
    state.setProperty("customIrPath", dsp.getCustomIrPath(false), nullptr);
    state.setProperty("customIrActive", dsp.isCustomIrActive(false), nullptr);
    state.setProperty("customIrBPath", dsp.getCustomIrPath(true), nullptr);
    state.setProperty("customIrBActive", dsp.isCustomIrActive(true), nullptr);
    return state;
}

void NConvAudioProcessor::restoreFullSlotState(const juce::ValueTree& state)
{
    if (!state.isValid())
        return;

    const juce::String irPath  = state.getProperty("customIrPath", "").toString();
    const bool irActive        = static_cast<bool>(state.getProperty("customIrActive", false));
    const juce::String irBPath = state.getProperty("customIrBPath", "").toString();
    const bool irBActive       = static_cast<bool>(state.getProperty("customIrBActive", false));

    apvts.replaceState(state.createCopy());

    if (irActive && irPath.isNotEmpty())
    {
        if (!dsp.isCustomIrActive(false) || dsp.getCustomIrPath(false) != irPath)
        {
            juce::String err;
            if (!dsp.loadCustomIrFromFile(juce::File(irPath), err, false))
                dsp.clearCustomIr(false);
        }
    }
    else if (dsp.isCustomIrActive(false))
    {
        dsp.clearCustomIr(false);
    }

    if (irBActive && irBPath.isNotEmpty())
    {
        if (!dsp.isCustomIrActive(true) || dsp.getCustomIrPath(true) != irBPath)
        {
            juce::String err;
            if (!dsp.loadCustomIrFromFile(juce::File(irBPath), err, true))
                dsp.clearCustomIr(true);
        }
    }
    else if (dsp.isCustomIrActive(true))
    {
        dsp.clearCustomIr(true);
    }
}

void NConvAudioProcessor::selectSlot(bool slotB)
{
    if (slotB == slotBActive)
        return;

    if (slotBActive)
        slotBState = captureFullSlotState();
    else
        slotAState = captureFullSlotState();

    slotBActive = slotB;
    const auto& target = slotBActive ? slotBState : slotAState;
    restoreFullSlotState(target);
}

void NConvAudioProcessor::copyActiveToInactive()
{
    auto current = captureFullSlotState();
    if (slotBActive)
        slotAState = std::move(current);
    else
        slotBState = std::move(current);
}

void NConvAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("customIrPath", dsp.getCustomIrPath(false), nullptr);
    state.setProperty("customIrActive", dsp.isCustomIrActive(false), nullptr);
    state.setProperty("customIrBPath", dsp.getCustomIrPath(true), nullptr);
    state.setProperty("customIrBActive", dsp.isCustomIrActive(true), nullptr);

    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (xml)
    {
        xml->setAttribute("currentPresetIndex", currentPresetIndex);
        xml->setAttribute("customPresetName", customPresetName);
        copyXmlToBinary(*xml, destData);
    }
}

void NConvAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml && xml->hasTagName(apvts.state.getType()))
    {
        currentPresetIndex = xml->getIntAttribute("currentPresetIndex", 0);
        customPresetName = xml->getStringAttribute("customPresetName", "");
        auto vt = juce::ValueTree::fromXml(*xml);
        if (vt.isValid())
        {
            const juce::String irPath  = vt.getProperty("customIrPath", "").toString();
            const bool irActive        = static_cast<bool>(vt.getProperty("customIrActive", false));
            const juce::String irBPath = vt.getProperty("customIrBPath", "").toString();
            const bool irBActive       = static_cast<bool>(vt.getProperty("customIrBActive", false));
            apvts.replaceState(vt);
            if (irActive && irPath.isNotEmpty())
            {
                juce::String err;
                if (!dsp.loadCustomIrFromFile(juce::File(irPath), err, false))
                    dsp.clearCustomIr(false);
            }
            else
            {
                dsp.clearCustomIr(false);
            }

            if (irBActive && irBPath.isNotEmpty())
            {
                juce::String err;
                if (!dsp.loadCustomIrFromFile(juce::File(irBPath), err, true))
                    dsp.clearCustomIr(true);
            }
            else
            {
                dsp.clearCustomIr(true);
            }
        }
    }
}

juce::AudioProcessorEditor* NConvAudioProcessor::createEditor()
{
    return new NConvAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NConvAudioProcessor();
}
