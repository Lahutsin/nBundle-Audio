#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>

NMBDuckAudioProcessor::NMBDuckAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undoManager, "PARAMETERS", NMBDuck::params::createParameterLayout())
{
    dsp.bindParameters(apvts);
    for (int bank = 0; bank < NMBDuck::kNumBanks; ++bank)
    {
        for (int b = 0; b < NMBDuck::kNumBands; ++b)
            bankCurves[static_cast<size_t>(bank)][static_cast<size_t>(b)] = NMBDuck::DuckCurve::fromShape(b == 0 ? 1 : 0);
    }

    std::array<NMBDuck::DuckCurve, NMBDuck::kNumBands> initCurves;
    NMBDuck::presets::applyPreset(apvts, initCurves, 0);
    bankCurves[0] = initCurves;
    publishAllCurvesToDsp();

    slotAState = apvts.copyState();
    slotBState = apvts.copyState();
    slotACurves = bankCurves[0];
    slotBCurves = bankCurves[0];
}

void NMBDuckAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    activeSampleRate = std::max(8000.0, sampleRate);
    dsp.prepare(activeSampleRate, samplesPerBlock);
    publishAllCurvesToDsp();
    safetyGuard.prepare(activeSampleRate);
    latencyReporter.reportImmediate(dsp.getLatencySamples());
}

void NMBDuckAudioProcessor::releaseResources()
{
    dsp.reset();
    safetyGuard.reset();
}

bool NMBDuckAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn  = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();

    if (mainOut != juce::AudioChannelSet::stereo() && mainOut != juce::AudioChannelSet::mono())
        return false;
    if (mainIn != mainOut && !(mainIn == juce::AudioChannelSet::mono() && mainOut == juce::AudioChannelSet::stereo()))
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto& sc = layouts.inputBuses[1];
        if (!sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void NMBDuckAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    auto mainBuf = getBusBuffer(buffer, true, 0);
    const int mainInCh = getChannelCountOfBus(true, 0);

    juce::AudioBuffer<float> scBuf;
    const juce::AudioBuffer<float>* scPtr = nullptr;
    if (getBusCount(true) > 1 && getBus(true, 1)->isEnabled() && getChannelCountOfBus(true, 1) > 0)
    {
        scBuf = getBusBuffer(buffer, true, 1);
        if (scBuf.getNumChannels() > 0 && scBuf.getNumSamples() == mainBuf.getNumSamples())
            scPtr = &scBuf;
    }

    NMBDuck::TransportInfo tr;
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            tr.isPlaying = pos->getIsPlaying();
            if (auto bpm = pos->getBpm())
                tr.bpm = *bpm;
            if (auto ppq = pos->getPpqPosition())
            {
                tr.hasPpq = true;
                tr.ppqPosition = *ppq;
            }
        }
    }

    dsp.process(mainBuf, scPtr, midiMessages, tr, mainInCh > 0 ? mainInCh : mainBuf.getNumChannels());
    safetyGuard.process(mainBuf);
    latencyReporter.report(dsp.getLatencySamples());
}

NMBDuck::DuckCurve NMBDuckAudioProcessor::getBandCurve(int bandIndex, int bankIndex) const
{
    const int b = std::clamp(bandIndex, 0, NMBDuck::kNumBands - 1);
    const int bk = (bankIndex < 0)
        ? std::clamp(dsp.getActiveBank(), 0, NMBDuck::kNumBanks - 1)
        : std::clamp(bankIndex, 0, NMBDuck::kNumBanks - 1);
    const juce::SpinLock::ScopedLockType sl(curvesLock);
    return bankCurves[static_cast<size_t>(bk)][static_cast<size_t>(b)];
}

void NMBDuckAudioProcessor::setBandCurve(int bandIndex, const NMBDuck::DuckCurve& curve, int bankIndex)
{
    const int b = std::clamp(bandIndex, 0, NMBDuck::kNumBands - 1);
    const int bk = (bankIndex < 0)
        ? std::clamp(dsp.getActiveBank(), 0, NMBDuck::kNumBanks - 1)
        : std::clamp(bankIndex, 0, NMBDuck::kNumBanks - 1);
    {
        const juce::SpinLock::ScopedLockType sl(curvesLock);
        bankCurves[static_cast<size_t>(bk)][static_cast<size_t>(b)] = curve;
    }
    NMBDuck::DuckCurve::Lut lut {};
    curve.renderLut(lut);
    dsp.publishBankBandLut(bk, b, lut);
}

void NMBDuckAudioProcessor::publishAllCurvesToDsp()
{
    const juce::SpinLock::ScopedLockType sl(curvesLock);
    NMBDuck::DuckCurve::Lut lut {};
    for (int bank = 0; bank < NMBDuck::kNumBanks; ++bank)
    {
        for (int b = 0; b < NMBDuck::kNumBands; ++b)
        {
            bankCurves[static_cast<size_t>(bank)][static_cast<size_t>(b)].renderLut(lut);
            dsp.publishBankBandLut(bank, b, lut);
        }
    }
}

void NMBDuckAudioProcessor::setCurrentProgram(int index)
{
    const int clamped = std::clamp(index, 0, getNumPrograms() - 1);
    currentPresetIndex = clamped;
    customPresetName.clear();
    std::array<NMBDuck::DuckCurve, NMBDuck::kNumBands> curves;
    NMBDuck::presets::applyPreset(apvts, curves, clamped);
    const int bk = std::clamp(nbundle::dsp::loadInt(apvts, NMBDuck::params::kCurveBank, 0), 0, NMBDuck::kNumBanks - 1);
    {
        const juce::SpinLock::ScopedLockType sl(curvesLock);
        bankCurves[static_cast<size_t>(bk)] = curves;
    }
    publishAllCurvesToDsp();
}

const juce::String NMBDuckAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < getNumPrograms())
        return NMBDuck::presets::kFactoryPresets[static_cast<size_t>(index)].name;
    return {};
}

juce::String NMBDuckAudioProcessor::getCurrentPresetName() const
{
    if (customPresetName.isNotEmpty())
        return customPresetName;
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(NMBDuck::presets::kFactoryPresets.size()))
        return NMBDuck::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].name;
    return "EDM Sub + Mid Pump";
}

juce::String NMBDuckAudioProcessor::getCurrentPresetCategory() const
{
    if (customPresetName.isNotEmpty())
        return "User";
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(NMBDuck::presets::kFactoryPresets.size()))
        return NMBDuck::presets::kFactoryPresets[static_cast<size_t>(currentPresetIndex)].category;
    return "Pump";
}

bool NMBDuckAudioProcessor::savePresetToFile(const juce::File& file)
{
    juce::MemoryBlock mb;
    getStateInformation(mb);
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(mb.getData(), static_cast<int>(mb.getSize())));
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

bool NMBDuckAudioProcessor::loadPresetFromFile(const juce::File& file)
{
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (!xml)
        return false;
    juce::MemoryBlock mb;
    copyXmlToBinary(*xml, mb);
    setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));
    customPresetName = file.getFileNameWithoutExtension();
    return true;
}

void NMBDuckAudioProcessor::initPreset()
{
    setCurrentProgram(NMBDuck::presets::kInitPresetIndex);
}

void NMBDuckAudioProcessor::selectSlot(bool slotB)
{
    if (slotB == slotBActive)
        return;
    const int bk = std::clamp(nbundle::dsp::loadInt(apvts, NMBDuck::params::kCurveBank, 0), 0, NMBDuck::kNumBanks - 1);
    {
        const juce::SpinLock::ScopedLockType sl(curvesLock);
        if (slotBActive)
        {
            slotBState = apvts.copyState();
            slotBCurves = bankCurves[static_cast<size_t>(bk)];
        }
        else
        {
            slotAState = apvts.copyState();
            slotACurves = bankCurves[static_cast<size_t>(bk)];
        }
    }
    slotBActive = slotB;
    const auto& target = slotBActive ? slotBState : slotAState;
    if (target.isValid())
        apvts.replaceState(target.createCopy());
    const int newBk = std::clamp(nbundle::dsp::loadInt(apvts, NMBDuck::params::kCurveBank, 0), 0, NMBDuck::kNumBanks - 1);
    {
        const juce::SpinLock::ScopedLockType sl(curvesLock);
        bankCurves[static_cast<size_t>(newBk)] = slotBActive ? slotBCurves : slotACurves;
    }
    publishAllCurvesToDsp();
}

void NMBDuckAudioProcessor::copyActiveToInactive()
{
    const int bk = std::clamp(nbundle::dsp::loadInt(apvts, NMBDuck::params::kCurveBank, 0), 0, NMBDuck::kNumBanks - 1);
    auto copy = apvts.copyState();
    const juce::SpinLock::ScopedLockType sl(curvesLock);
    if (slotBActive)
    {
        slotAState = std::move(copy);
        slotACurves = bankCurves[static_cast<size_t>(bk)];
    }
    else
    {
        slotBState = std::move(copy);
        slotBCurves = bankCurves[static_cast<size_t>(bk)];
    }
}

void NMBDuckAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (!xml)
        return;

    xml->setAttribute("presetIndex", currentPresetIndex);
    xml->setAttribute("customPresetName", customPresetName);

    auto* curvesXml = xml->createNewChildElement("BankCurves");
    {
        const juce::SpinLock::ScopedLockType sl(curvesLock);
        for (int bank = 0; bank < NMBDuck::kNumBanks; ++bank)
        {
            for (int b = 0; b < NMBDuck::kNumBands; ++b)
            {
                auto vt = bankCurves[static_cast<size_t>(bank)][static_cast<size_t>(b)].toValueTree();
                if (auto cXml = vt.createXml())
                {
                    cXml->setAttribute("bank", bank);
                    cXml->setAttribute("band", b);
                    curvesXml->addChildElement(cXml.release());
                }
            }
        }
    }

    copyXmlToBinary(*xml, destData);
}

void NMBDuckAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (!xml)
        return;

    currentPresetIndex = std::clamp(xml->getIntAttribute("presetIndex", 0), 0, getNumPrograms() - 1);
    customPresetName = xml->getStringAttribute("customPresetName", {});

    if (auto* curvesXml = xml->getChildByName("BankCurves"))
    {
        const juce::SpinLock::ScopedLockType sl(curvesLock);
        for (auto* cXml : curvesXml->getChildIterator())
        {
            const int bank = cXml->getIntAttribute("bank", -1);
            const int band = cXml->getIntAttribute("band", -1);
            if (bank >= 0 && bank < NMBDuck::kNumBanks && band >= 0 && band < NMBDuck::kNumBands)
            {
                auto vt = juce::ValueTree::fromXml(*cXml);
                bankCurves[static_cast<size_t>(bank)][static_cast<size_t>(band)] = NMBDuck::DuckCurve::fromValueTree(vt);
            }
        }
    }

    // Strip custom child before replacing APVTS state
    auto stateCopy = std::make_unique<juce::XmlElement>(*xml);
    if (auto* c = stateCopy->getChildByName("BankCurves"))
        stateCopy->removeChildElement(c, true);
    auto vt = juce::ValueTree::fromXml(*stateCopy);
    if (vt.isValid() && vt.getType() == apvts.state.getType())
        apvts.replaceState(vt);

    publishAllCurvesToDsp();
}

juce::AudioProcessorEditor* NMBDuckAudioProcessor::createEditor()
{
    return new NMBDuckAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NMBDuckAudioProcessor();
}
