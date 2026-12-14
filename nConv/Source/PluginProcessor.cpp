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
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
}

void NConvAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    dsp.prepare(activeSampleRate, samplesPerBlock);
    safetyGuard.prepare(activeSampleRate);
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

    auto mainBuf = getBusBuffer(buffer, true, 0);
    juce::AudioBuffer<float> scBuf;
    const juce::AudioBuffer<float>* scPtr = nullptr;

    if (auto* scBus = getBus(true, 1); scBus != nullptr && scBus->isEnabled())
    {
        scBuf = getBusBuffer(buffer, true, 1);
        if (scBuf.getNumChannels() > 0 && scBuf.getNumSamples() == mainBuf.getNumSamples())
            scPtr = &scBuf;
    }

    dsp.process(mainBuf, scPtr, apvts, hostBpm);
    safetyGuard.process(mainBuf);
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

void NConvAudioProcessor::selectSlot(bool slotB)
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

void NConvAudioProcessor::copyActiveToInactive()
{
    if (slotBActive)
        slotAState = apvts.copyState();
    else
        slotBState = apvts.copyState();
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
