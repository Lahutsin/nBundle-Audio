#include "PluginProcessor.h"
#include "PluginEditor.h"

NConvAudioProcessor::NConvAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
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
    return true;
}

void NConvAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    dsp.process(buffer, apvts);
    safetyGuard.process(buffer);
}

double NConvAudioProcessor::getTailLengthSeconds() const
{
    return static_cast<double>(dsp.getMeterSnapshot().irLengthMs) * 0.001 + 0.35;
}

bool NConvAudioProcessor::loadCustomIr(const juce::File& file, juce::String& errorOut)
{
    return dsp.loadCustomIrFromFile(file, errorOut);
}

void NConvAudioProcessor::selectBuiltInIr(int irBankIndex)
{
    dsp.clearCustomIr();
    nbundle::dsp::setParamPlain(apvts, NConv::params::kIrBank, static_cast<float>(irBankIndex));
}

void NConvAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    dsp.clearCustomIr();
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
    state.setProperty("customIrPath", dsp.getCustomIrPath(), nullptr);
    state.setProperty("customIrActive", dsp.isCustomIrActive(), nullptr);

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

    const juce::String irPath = vt.getProperty("customIrPath", "").toString();
    const bool irActive = static_cast<bool>(vt.getProperty("customIrActive", false));

    apvts.replaceState(vt);
    if (irActive && irPath.isNotEmpty())
    {
        juce::String err;
        if (!dsp.loadCustomIrFromFile(juce::File(irPath), err))
            dsp.clearCustomIr();
    }
    else
    {
        dsp.clearCustomIr();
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
    state.setProperty("customIrPath", dsp.getCustomIrPath(), nullptr);
    state.setProperty("customIrActive", dsp.isCustomIrActive(), nullptr);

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
            const juce::String irPath = vt.getProperty("customIrPath", "").toString();
            const bool irActive = static_cast<bool>(vt.getProperty("customIrActive", false));
            apvts.replaceState(vt);
            if (irActive && irPath.isNotEmpty())
            {
                juce::String err;
                if (!dsp.loadCustomIrFromFile(juce::File(irPath), err))
                    dsp.clearCustomIr();
            }
            else
            {
                dsp.clearCustomIr();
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
