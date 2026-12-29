#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "NamPresets.h"

NAmpAudioProcessor::NAmpAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, &undoManager, "PARAMETERS", NAmp::params::createParameterLayout())
{
    dsp.bindParameters(apvts);
    NAmp::presets::applyPreset(apvts, 0, false);
    slotAState = captureFullSlotState();
    slotBState = captureFullSlotState();
}

void NAmpAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    preparedBlockSize = std::max(64, samplesPerBlock);
    dsp.bindParameters(apvts);
    dsp.prepare(activeSampleRate, preparedBlockSize);
    safetyGuard.prepare(activeSampleRate);
    latencyReporter.reportImmediate(dsp.getLatencySamples());
}

void NAmpAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NAmpAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();
    if (mainOut != juce::AudioChannelSet::stereo() && mainOut != juce::AudioChannelSet::mono())
        return false;
    // Support Stereo->Stereo, Mono->Stereo (standard Guitar/Bass DI!), and Mono->Mono
    if (mainIn != mainOut && mainIn != juce::AudioChannelSet::mono())
        return false;
    return true;
}

void NAmpAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0)
        return;

    auto mainIn  = getBusBuffer(buffer, true, 0);
    auto mainOut = getBusBuffer(buffer, false, 0);
    const int inCh  = mainIn.getNumChannels();
    const int outCh = mainOut.getNumChannels();
    if (outCh <= 0)
        return;

    // Clear any extra unused output channels
    for (int ch = 2; ch < outCh; ++ch)
        mainOut.clear(ch, 0, numSamples);

    const bool monoToStereo = (inCh == 1 && outCh >= 2);
    const int maxChunk = std::max(64, preparedBlockSize);

    int offset = 0;
    while (offset < numSamples)
    {
        const int chunk = std::min(maxChunk, numSamples - offset);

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

        dsp.process(chunkView, apvts);
        safetyGuard.process(chunkView);

        offset += chunk;
    }

    latencyReporter.report(dsp.getLatencySamples());
}

bool NAmpAudioProcessor::loadCustomIr(const juce::File& file, juce::String& errorOut, bool slotB)
{
    return dsp.loadCustomIrFromFile(file, errorOut, slotB);
}

void NAmpAudioProcessor::selectBuiltInCab(int cabIndex, bool slotB)
{
    dsp.clearCustomIr(slotB);
    nbundle::dsp::setParamPlain(apvts, slotB ? NAmp::params::kCabB : NAmp::params::kCabA,
                                static_cast<float>(std::clamp(cabIndex, 0, NAmp::params::kCabCount - 1)));
}

bool NAmpAudioProcessor::loadNamFile(const juce::File& file, juce::String& errorOut)
{
    if (dsp.loadNamFile(file, errorOut))
    {
        loadedNamPath = file.getFullPathName();
        return true;
    }
    return false;
}

bool NAmpAudioProcessor::loadBuiltInNamPreset(int index, juce::String& errorOut)
{
    if (index < 0 || index >= NAmp::nam_presets::kBuiltInNamCount)
    {
        errorOut = "Invalid built-in NAM preset index.";
        return false;
    }
    const auto& spec = NAmp::nam_presets::kBuiltInNamSpecs[static_cast<size_t>(index)];
    const auto json = NAmp::nam_presets::buildBuiltInNamJson(index);
    if (dsp.loadNamJsonString(spec.name, json, errorOut))
    {
        loadedNamPath = "builtin:" + juce::String(index);
        return true;
    }
    return false;
}

void NAmpAudioProcessor::clearNamModel()
{
    dsp.clearNamModel();
    loadedNamPath.clear();
}

void NAmpAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    dsp.clearCustomIr(false);
    dsp.clearCustomIr(true);
    NAmp::presets::applyPreset(apvts, clamped, true);
}

const juce::String NAmpAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NAmp::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NAmpAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    const int numPresets = static_cast<int>(NAmp::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NAmp::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Default";
}

juce::String NAmpAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    const int numPresets = static_cast<int>(NAmp::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NAmp::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Clean";
}

bool NAmpAudioProcessor::savePresetToFile(const juce::File& file)
{
    auto state = captureFullSlotState();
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

bool NAmpAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (!xml)
        return false;
    auto vt = juce::ValueTree::fromXml(*xml);
    if (!vt.isValid() || vt.getType() != apvts.state.getType())
        return false;

    restoreFullSlotState(vt);
    customPresetName = file.getFileNameWithoutExtension();
    return true;
}

void NAmpAudioProcessor::initPreset()
{
    setCurrentProgram(0);
}

juce::ValueTree NAmpAudioProcessor::captureFullSlotState()
{
    auto state = apvts.copyState();
    state.setProperty("customCabAPath", dsp.getCustomIrPath(false), nullptr);
    state.setProperty("customCabAActive", dsp.isCustomIrActive(false), nullptr);
    state.setProperty("customCabBPath", dsp.getCustomIrPath(true), nullptr);
    state.setProperty("customCabBActive", dsp.isCustomIrActive(true), nullptr);
    state.setProperty("namPath", loadedNamPath, nullptr);
    state.setProperty("namActive", dsp.isNamActive(), nullptr);
    return state;
}

void NAmpAudioProcessor::restoreFullSlotState(const juce::ValueTree& state)
{
    if (!state.isValid())
        return;

    const juce::String irAPath = state.getProperty("customCabAPath", "").toString();
    const bool irAActive       = static_cast<bool>(state.getProperty("customCabAActive", false));
    const juce::String irBPath = state.getProperty("customCabBPath", "").toString();
    const bool irBActive       = static_cast<bool>(state.getProperty("customCabBActive", false));
    const juce::String namPath = state.getProperty("namPath", "").toString();
    const bool namAct          = static_cast<bool>(state.getProperty("namActive", false));

    apvts.replaceState(state.createCopy());

    if (namAct && namPath.isNotEmpty())
    {
        if (!dsp.isNamActive() || loadedNamPath != namPath)
        {
            juce::String err;
            bool ok = false;
            if (namPath.startsWith("builtin:"))
                ok = loadBuiltInNamPreset(namPath.fromFirstOccurrenceOf("builtin:", false, false).getIntValue(), err);
            else
                ok = loadNamFile(juce::File(namPath), err);
            if (!ok)
                clearNamModel();
        }
    }
    else if (dsp.isNamActive())
    {
        clearNamModel();
    }

    if (irAActive && irAPath.isNotEmpty())
    {
        if (!dsp.isCustomIrActive(false) || dsp.getCustomIrPath(false) != irAPath)
        {
            juce::String err;
            if (!dsp.loadCustomIrFromFile(juce::File(irAPath), err, false))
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

void NAmpAudioProcessor::selectSlot(bool slotB)
{
    if (slotB == slotBActive)
        return;

    if (slotBActive)
        slotBState = captureFullSlotState();
    else
        slotAState = captureFullSlotState();

    slotBActive = slotB;
    restoreFullSlotState(slotBActive ? slotBState : slotAState);
}

void NAmpAudioProcessor::copyActiveToInactive()
{
    auto current = captureFullSlotState();
    if (slotBActive)
        slotAState = std::move(current);
    else
        slotBState = std::move(current);
}

void NAmpAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = captureFullSlotState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (xml)
    {
        xml->setAttribute("currentPresetIndex", currentPresetIndex);
        xml->setAttribute("customPresetName", customPresetName);
        copyXmlToBinary(*xml, destData);
    }
}

void NAmpAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml && xml->hasTagName(apvts.state.getType()))
    {
        currentPresetIndex = xml->getIntAttribute("currentPresetIndex", 0);
        customPresetName = xml->getStringAttribute("customPresetName", "");
        auto vt = juce::ValueTree::fromXml(*xml);
        if (vt.isValid())
            restoreFullSlotState(vt);
    }
}

juce::AudioProcessorEditor* NAmpAudioProcessor::createEditor()
{
    return new NAmpAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NAmpAudioProcessor();
}
