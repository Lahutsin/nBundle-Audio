#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>
#include <cmath>
#include <cstring>

NCleanAudioProcessor::NCleanAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, &undoManager, "PARAMETERS", NClean::params::createParameterLayout())
{
    dsp.bindParameters(apvts);
    NClean::presets::applyPreset(apvts, 0);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
}

NCleanAudioProcessor::~NCleanAudioProcessor() = default;

void NCleanAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    dsp.prepare(activeSampleRate, samplesPerBlock);
    safetyGuard.prepare(activeSampleRate);
    latencyReporter.reportImmediate(dsp.getLatencySamples());
}

void NCleanAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NCleanAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn  = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();

    if (mainOut != juce::AudioChannelSet::stereo() && mainOut != juce::AudioChannelSet::mono())
        return false;

    // Support Mono->Mono, Stereo->Stereo, and Mono->Stereo
    if (mainIn == mainOut)
        return true;
    if (mainIn == juce::AudioChannelSet::mono() && mainOut == juce::AudioChannelSet::stereo())
        return true;

    return false;
}

void NCleanAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numInCh = getTotalNumInputChannels();
    dsp.process(buffer, numInCh > 0 ? numInCh : buffer.getNumChannels());
    safetyGuard.process(buffer);
    latencyReporter.report(dsp.getLatencySamples());
}

void NCleanAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    NClean::presets::applyPreset(apvts, clamped);
}

const juce::String NCleanAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NClean::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NCleanAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    const int numPresets = static_cast<int>(NClean::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NClean::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Vocal Clean Studio";
}

juce::String NCleanAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    const int numPresets = static_cast<int>(NClean::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NClean::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Vocals";
}

bool NCleanAudioProcessor::savePresetToFile(const juce::File& file)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (!xml)
        return false;
    xml->setAttribute("presetName", file.getFileNameWithoutExtension());

    std::array<float, NClean::kNumBins> learnedPsd {};
    double learnedSr = activeSampleRate;
    if (dsp.getLearnedNoiseProfile(learnedPsd, learnedSr))
    {
        xml->setAttribute("hasLearnedProfile", true);
        xml->setAttribute("learnedSampleRate", learnedSr);
        xml->setAttribute("learnedNoiseB64", juce::Base64::toBase64(learnedPsd.data(), learnedPsd.size() * sizeof(float)));
    }

    if (xml->writeTo(file))
    {
        customPresetName = file.getFileNameWithoutExtension();
        return true;
    }
    return false;
}

bool NCleanAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (!xml)
        return false;
    auto vt = juce::ValueTree::fromXml(*xml);
    if (!vt.isValid() || vt.getType() != apvts.state.getType())
        return false;
    apvts.replaceState(vt);

    const bool hasProf = xml->getBoolAttribute("hasLearnedProfile", false);
    const double profSr = xml->getDoubleAttribute("learnedSampleRate", activeSampleRate);
    const auto b64 = xml->getStringAttribute("learnedNoiseB64", {});
    if (hasProf && b64.isNotEmpty())
    {
        juce::MemoryOutputStream mos;
        std::array<float, NClean::kNumBins> restored {};
        if (juce::Base64::convertFromBase64(mos, b64)
            && mos.getDataSize() == restored.size() * sizeof(float))
        {
            std::memcpy(restored.data(), mos.getData(), restored.size() * sizeof(float));
            bool ok = true;
            for (float v : restored)
            {
                if (!std::isfinite(v) || v < 0.0f)
                {
                    ok = false;
                    break;
                }
            }
            if (ok)
                dsp.loadLearnedNoiseProfile(restored, profSr);
        }
    }

    customPresetName = file.getFileNameWithoutExtension();
    return true;
}

void NCleanAudioProcessor::initPreset()
{
    setCurrentProgram(NClean::presets::kInitPresetIndex);
}

void NCleanAudioProcessor::selectSlot(bool slotB)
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

void NCleanAudioProcessor::copyActiveToInactive()
{
    auto copy = apvts.copyState();
    if (slotBActive)
        slotAState = std::move(copy);
    else
        slotBState = std::move(copy);
}

void NCleanAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (xml)
    {
        xml->setAttribute("presetIndex", currentPresetIndex);
        xml->setAttribute("customPresetName", customPresetName);

        std::array<float, NClean::kNumBins> learnedPsd {};
        double learnedSr = activeSampleRate;
        const bool hasProf = dsp.getLearnedNoiseProfile(learnedPsd, learnedSr);
        xml->setAttribute("hasLearnedProfile", hasProf);
        if (hasProf)
        {
            xml->setAttribute("learnedSampleRate", learnedSr);
            xml->setAttribute("learnedNoiseB64", juce::Base64::toBase64(learnedPsd.data(), learnedPsd.size() * sizeof(float)));
        }
        for (int b = 0; b < NClean::kThreshBands; ++b)
            xml->setAttribute("bandThreshOff" + juce::String(b), static_cast<double>(dsp.getBandThresholdOffsetDb(b)));

        copyXmlToBinary(*xml, destData);
    }
}

void NCleanAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (!xml)
        return;

    currentPresetIndex = xml->getIntAttribute("presetIndex", 0);
    customPresetName = xml->getStringAttribute("customPresetName", {});
    const bool hasProf = xml->getBoolAttribute("hasLearnedProfile", false);
    const double profSr = xml->getDoubleAttribute("learnedSampleRate", activeSampleRate);
    const auto b64 = xml->getStringAttribute("learnedNoiseB64", {});

    auto vt = juce::ValueTree::fromXml(*xml);
    if (vt.isValid() && vt.getType() == apvts.state.getType())
        apvts.replaceState(vt);

    bool restored = false;
    if (hasProf && b64.isNotEmpty())
    {
        juce::MemoryOutputStream mos;
        std::array<float, NClean::kNumBins> psd {};
        if (juce::Base64::convertFromBase64(mos, b64)
            && mos.getDataSize() == psd.size() * sizeof(float))
        {
            std::memcpy(psd.data(), mos.getData(), psd.size() * sizeof(float));
            bool allValid = true;
            for (float v : psd)
            {
                if (!std::isfinite(v) || v < 0.0f)
                {
                    allValid = false;
                    break;
                }
            }
            if (allValid)
            {
                dsp.loadLearnedNoiseProfile(psd, profSr);
                restored = true;
            }
        }
    }
    if (!restored)
        dsp.clearLearnedNoiseProfile();

    for (int b = 0; b < NClean::kThreshBands; ++b)
        dsp.setBandThresholdOffsetDb(b, static_cast<float>(xml->getDoubleAttribute("bandThreshOff" + juce::String(b), 0.0)));
}

juce::AudioProcessorEditor* NCleanAudioProcessor::createEditor()
{
    return new NCleanAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NCleanAudioProcessor();
}
