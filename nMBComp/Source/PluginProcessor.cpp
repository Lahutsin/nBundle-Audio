#include "PluginProcessor.h"
#include "PluginEditor.h"

NMBCompAudioProcessor::NMBCompAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undoManager, "PARAMETERS", NMBComp::params::createParameterLayout())
{
    dsp.bindParameters(apvts);
    NMBComp::presets::applyPreset(apvts, 0);
    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
}

void NMBCompAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    dsp.bindParameters(apvts);
    dsp.prepare(activeSampleRate, samplesPerBlock);
    safetyGuard.prepare(activeSampleRate);

    cachedHasSidechain = (getBusCount(true) > 1 && getBus(true, 1) != nullptr && getBus(true, 1)->isEnabled());
    latencyReporter.reportImmediate(dsp.computeLatencySamples());
}

void NMBCompAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NMBCompAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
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

void NMBCompAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    latencyReporter.report(dsp.computeLatencySamples());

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
        dsp.process(monoView, apvts, scPtr);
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

        dsp.process(mainOut, apvts, scPtr);
        safetyGuard.process(mainOut);
    }
}

void NMBCompAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    NMBComp::presets::applyPreset(apvts, clamped);
}

const juce::String NMBCompAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NMBComp::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NMBCompAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    const int numPresets = static_cast<int>(NMBComp::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NMBComp::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "Mastering Glue";
}

juce::String NMBCompAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    const int numPresets = static_cast<int>(NMBComp::presets::kFactoryPresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < numPresets)
        return NMBComp::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Mastering";
}

bool NMBCompAudioProcessor::savePresetToFile(const juce::File& file)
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

bool NMBCompAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (!xml)
        return false;
    auto vt = juce::ValueTree::fromXml(*xml);
    if (!vt.isValid() || vt.getType() != apvts.state.getType())
        return false;

    for (const auto& id : NMBComp::params::kTube)
        nbundle::tube::migrate(vt, id, true);
    apvts.replaceState(vt);
    customPresetName = file.getFileNameWithoutExtension();
    return true;
}

void NMBCompAudioProcessor::initPreset()
{
    setCurrentProgram(NMBComp::presets::kInitPresetIndex);
}

void NMBCompAudioProcessor::selectSlot(bool slotB)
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

void NMBCompAudioProcessor::copyActiveToInactive()
{
    auto copy = apvts.copyState();
    if (slotBActive)
        slotAState = std::move(copy);
    else
        slotBState = std::move(copy);
}

void NMBCompAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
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

void NMBCompAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml)
    {
        currentPresetIndex = xml->getIntAttribute("presetIndex", 0);
        customPresetName = xml->getStringAttribute("customPresetName", {});
        auto vt = juce::ValueTree::fromXml(*xml);
        if (vt.isValid() && vt.getType() == apvts.state.getType())
        {
            for (const auto& id : NMBComp::params::kTube)
                nbundle::tube::migrate(vt, id, true);
            apvts.replaceState(vt);
        }
    }
}

juce::AudioProcessorEditor* NMBCompAudioProcessor::createEditor()
{
    return new NMBCompAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NMBCompAudioProcessor();
}
