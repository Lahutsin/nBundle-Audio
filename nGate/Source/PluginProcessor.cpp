#include "PluginProcessor.h"
#include "PluginEditor.h"

NGateAudioProcessor::NGateAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undoManager, "PARAMETERS", NGate::params::createParameterLayout())
{
    pLookahead.bind(apvts, NGate::params::kLookahead, 2.0f);
    dsp.bindParameters(apvts);
    NGate::presets::applyPreset(apvts, 0, false);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
}

void NGateAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    dsp.bindParameters(apvts);
    dsp.prepare(activeSampleRate, samplesPerBlock);
    safetyGuard.prepare(activeSampleRate);

    cachedHasSidechain = (getBusCount(true) > 1 && getBus(true, 1) != nullptr && getBus(true, 1)->isEnabled());

    const double lookMs = std::clamp(static_cast<double>(pLookahead.load()), 0.0, 10.0);
    latencyReporter.reportImmediate(static_cast<int>(std::lround(lookMs * 0.001 * activeSampleRate)));
}

void NGateAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NGateAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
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

void NGateAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    const double lookMs = std::clamp(static_cast<double>(pLookahead.load()), 0.0, 10.0);
    latencyReporter.report(static_cast<int>(std::lround(lookMs * 0.001 * activeSampleRate)));

    auto mainIn  = getBusBuffer(buffer, true, 0);
    auto mainOut = getBusBuffer(buffer, false, 0);
    const int inCh = mainIn.getNumChannels();
    const int outCh = mainOut.getNumChannels();
    const int numSamples = mainOut.getNumSamples();
    if (outCh <= 0 || numSamples <= 0)
        return;

    const juce::AudioBuffer<float>* scPtr = nullptr;
    juce::AudioBuffer<float> scBuf;
    if (cachedHasSidechain && getBusCount(true) > 1)
    {
        if (const auto* scBus = getBus(true, 1); scBus != nullptr && scBus->isEnabled())
        {
            scBuf = getBusBuffer(buffer, true, 1);
            if (scBuf.getNumChannels() > 0 && scBuf.getNumSamples() == numSamples)
                scPtr = &scBuf;
        }
    }

    if (inCh == 1 && outCh >= 2)
    {
        if (mainOut.getWritePointer(0) != mainIn.getReadPointer(0))
            mainOut.copyFrom(0, 0, mainIn, 0, 0, numSamples);
        float* monoPtr = mainOut.getWritePointer(0);
        juce::AudioBuffer<float> monoView(&monoPtr, 1, numSamples);
        dsp.process(monoView, apvts, scPtr, &midiMessages);
        for (int ch = 1; ch < outCh; ++ch)
            mainOut.copyFrom(ch, 0, mainOut, 0, 0, numSamples);
        safetyGuard.process(mainOut);
    }
    else
    {
        const int copyCh = std::min(inCh, outCh);
        for (int ch = 0; ch < copyCh; ++ch)
        {
            if (mainOut.getWritePointer(ch) != mainIn.getReadPointer(ch))
                mainOut.copyFrom(ch, 0, mainIn, ch, 0, numSamples);
        }
        for (int ch = copyCh; ch < outCh; ++ch)
            mainOut.clear(ch, 0, numSamples);

        dsp.process(mainOut, apvts, scPtr, &midiMessages);
        safetyGuard.process(mainOut);
    }
}

void NGateAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    NGate::presets::applyPreset(apvts, clamped, false);
}

const juce::String NGateAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NGate::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NGateAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    const int numPresets = static_cast<int>(NGate::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NGate::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Tight Kick Gate";
}

juce::String NGateAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    const int numPresets = static_cast<int>(NGate::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NGate::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Drums & Percussion";
}

bool NGateAudioProcessor::savePresetToFile(const juce::File& file)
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

bool NGateAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (!xml)
        return false;
    auto vt = juce::ValueTree::fromXml(*xml);
    if (!vt.isValid() || vt.getType() != apvts.state.getType())
        return false;

    apvts.replaceState(vt);
    customPresetName = file.getFileNameWithoutExtension();
    return true;
}

void NGateAudioProcessor::initPreset()
{
    setCurrentProgram(0);
}

void NGateAudioProcessor::selectSlot(bool slotB)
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

void NGateAudioProcessor::copyActiveToInactive()
{
    auto copy = apvts.copyState();
    if (slotBActive)
        slotAState = std::move(copy);
    else
        slotBState = std::move(copy);
}

void NGateAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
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

void NGateAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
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

juce::AudioProcessorEditor* NGateAudioProcessor::createEditor()
{
    return new NGateAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NGateAudioProcessor();
}
