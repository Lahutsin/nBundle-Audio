#include "PluginProcessor.h"

#include <unordered_map>
#include "FactoryPresets.h"
#include "PluginEditor.h"

namespace
{
constexpr const char* kStateRootType = "NDUCK_STATE";
constexpr const char* kStateRoleProperty = "__role";
constexpr const char* kRoleCurrent = "current";
constexpr const char* kRoleSlotA = "slotA";
constexpr const char* kRoleSlotB = "slotB";
constexpr const char* kPropFactoryIndex = "__presetFactory";
constexpr const char* kPropUserFile = "__presetFile";
constexpr const char* kPropDirty = "__presetDirty";
constexpr const char* kPropABSlot = "__abSlot";
constexpr const char* kPresetExtension = ".nduckpreset";

constexpr double kSidechainHoldSeconds = 0.5;
constexpr float kSidechainSilenceGain = 1.0e-6f; // -120 dB

juce::File normalisePresetFile(const juce::File& file)
{
    return file.hasFileExtension(kPresetExtension) ? file : file.withFileExtension(kPresetExtension);
}

void stripPresetMetadata(juce::ValueTree& tree)
{
    for (auto* prop : { kStateRoleProperty, kPropFactoryIndex, kPropUserFile, kPropDirty })
        tree.removeProperty(prop, nullptr);
}

void replaceChild(juce::ValueTree parent, const juce::ValueTree& child)
{
    for (auto existing = parent.getChildWithName(child.getType()); existing.isValid(); existing = parent.getChildWithName(child.getType()))
        parent.removeChild(existing, nullptr);
    parent.appendChild(child, nullptr);
}
} // namespace

NDuckAudioProcessor::NDuckAudioProcessor()
    : juce::AudioProcessor(BusesProperties()
                               .withInput("Input", juce::AudioChannelSet::stereo(), true)
                               .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                               .withInput("Sidechain", juce::AudioChannelSet::stereo(), false))
    , apvts(*this, &undoManager, "nduck_params", NDuck::params::createLayout())
{
    cachedParams.bind(apvts);
    for (const auto* id : NDuck::params::kAllParamIds)
        apvts.addParameterListener(id, this);

    setCurve(NDuck::DuckCurve::fromShape(NDuck::kFactoryPresets[0].shapeIndex), false, false);
    setPresetInfo(0, {}, false);

    abSlots[0] = apvts.copyState();
    abSlots[1] = apvts.copyState();
}

NDuckAudioProcessor::~NDuckAudioProcessor()
{
    for (const auto* id : NDuck::params::kAllParamIds)
        apvts.removeParameterListener(id, this);
}

//==============================================================================
void NDuckAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    engine.prepare(sampleRate);
    scCopyBuf.setSize(2, std::max(4096, samplesPerBlock), false, true, false);
    safetyGuard.prepare(sampleRate);
    lutDirty.store(true);
    sidechainSignalHold = 0;

    const auto s = readSettings();
    const int initLatency = (s.mode == NDuck::params::TriggerMode::audio || s.mode == NDuck::params::TriggerMode::midi)
        ? juce::roundToInt(juce::jlimit(0.0f, static_cast<float>(NDuck::DuckEngine::kMaxLookaheadMs), s.lookaheadMs) * 0.001 * sampleRate)
        : 0;
    latencyReporter.reportImmediate(initLatency);
}

void NDuckAudioProcessor::releaseResources()
{
    safetyGuard.reset();
}

bool NDuckAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainIn = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();

    if (mainOut != juce::AudioChannelSet::mono() && mainOut != juce::AudioChannelSet::stereo())
        return false;

    if (mainIn != mainOut && mainIn != juce::AudioChannelSet::mono())
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto side = layouts.inputBuses[1];
        if (!side.isDisabled() && side != juce::AudioChannelSet::mono() && side != juce::AudioChannelSet::stereo())
            return false;
    }

    return true;
}

NDuck::DuckEngine::Settings NDuckAudioProcessor::readSettings() const noexcept
{
    using namespace NDuck::params;

    NDuck::DuckEngine::Settings s;
    s.power = cachedParams.power.loadBool();
    s.mode = static_cast<TriggerMode>(juce::jlimit(0, 2, cachedParams.mode.loadInt()));
    s.cycleQuarterNotes = rateQuarterNotes(cachedParams.rate.loadInt());
    s.depth = cachedParams.depth.load() * 0.01f;
    s.offset = cachedParams.offset.load() * 0.01f;
    s.smoothMs = cachedParams.smooth.load();
    s.fadeMs = cachedParams.fade.load();
    s.mix = cachedParams.mix.load() * 0.01f;
    s.outputDb = cachedParams.output.load();

    s.thresholdDb = cachedParams.threshold.load();
    s.holdMs = cachedParams.hold.load();
    s.lookaheadMs = cachedParams.lookahead.load();
    s.scGainDb = cachedParams.scGain.load();
    s.scFilter = static_cast<ScFilterType>(juce::jlimit(0, 3, cachedParams.scFilter.loadInt()));
    s.scFreq = cachedParams.scFreq.load();
    s.scQ = cachedParams.scQ.load();
    s.scListen = cachedParams.scListen.loadBool();

    s.splitMode = cachedParams.splitMode.loadBool();
    s.splitFreq = cachedParams.splitFreq.load();
    s.highDepth = cachedParams.highDepth.load() * 0.01f;
    s.channelMode = static_cast<ChannelMode>(juce::jlimit(0, 2, cachedParams.channelMode.loadInt()));
    s.delta = cachedParams.delta.loadBool();

    s.rotateOn = cachedParams.rotateOn.loadBool();
    s.rotateDeg = cachedParams.rotateAngle.load();
    s.bassMono = cachedParams.bassMono.loadBool();
    s.bassMonoFreq = cachedParams.bassMonoFreq.load();
    s.matchFreq = cachedParams.matchFreq.load();
    return s;
}

void NDuckAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    if (lutDirty.load(std::memory_order_acquire))
    {
        const juce::SpinLock::ScopedTryLockType lock(lutLock);
        if (lock.isLocked())
        {
            engine.setLut(pendingLut);
            for (int b = 0; b < NDuck::DuckEngine::kNumBands; ++b)
            {
                if (pendingBandDirty[static_cast<size_t>(b)])
                {
                    engine.setBandLut(b, pendingBandLuts[static_cast<size_t>(b)]);
                    pendingBandDirty[static_cast<size_t>(b)] = false;
                }
            }
            for (int k = 0; k < NDuck::DuckEngine::kNumBanks; ++k)
            {
                if (pendingBankDirty[static_cast<size_t>(k)])
                {
                    engine.setBankLut(k, pendingBankLuts[static_cast<size_t>(k)]);
                    pendingBankDirty[static_cast<size_t>(k)] = false;
                }
            }
            lutDirty.store(false, std::memory_order_release);
        }
    }

    const int numSamples = buffer.getNumSamples();
    auto mainBuffer = getBusBuffer(buffer, false, 0);
    const int mainInCh = getMainBusNumInputChannels();
    const int mainOutCh = mainBuffer.getNumChannels();

    // Sidechain counts only while it carries signal; otherwise the track itself drives AUDIO mode.
    juce::AudioBuffer<float> sidechainView;
    juce::AudioBuffer<float> scSafeView;
    const juce::AudioBuffer<float>* sidechain = nullptr;

    if (getBusCount(true) > 1 && getChannelCountOfBus(true, 1) > 0)
    {
        sidechainView = getBusBuffer(buffer, true, 1);
        float peak = 0.0f;
        for (int ch = 0; ch < sidechainView.getNumChannels(); ++ch)
            peak = juce::jmax(peak, sidechainView.getMagnitude(ch, 0, numSamples));

        if (peak > kSidechainSilenceGain)
            sidechainSignalHold = static_cast<int>(kSidechainHoldSeconds * getSampleRate());
        else
            sidechainSignalHold = juce::jmax(0, sidechainSignalHold - numSamples);

        if (sidechainSignalHold > 0)
        {
            if (mainInCh == 1 && mainOutCh >= 2 && numSamples <= scCopyBuf.getNumSamples())
            {
                const int scCh = std::min(2, sidechainView.getNumChannels());
                for (int c = 0; c < scCh; ++c)
                    scCopyBuf.copyFrom(c, 0, sidechainView, c, 0, numSamples);
                scSafeView.setDataToReferTo(scCopyBuf.getArrayOfWritePointers(), scCh, numSamples);
                sidechain = &scSafeView;
            }
            else
            {
                sidechain = &sidechainView;
            }
        }
    }
    else
    {
        sidechainSignalHold = 0;
    }

    if (mainInCh == 1 && mainOutCh >= 2)
    {
        for (int ch = 1; ch < mainOutCh; ++ch)
            mainBuffer.copyFrom(ch, 0, mainBuffer, 0, 0, numSamples);
    }

    sidechainConnected.store(sidechain != nullptr);

    NDuck::DuckEngine::Transport transport;
    transport.bpm = lastBpm;

    if (auto* playHead = getPlayHead())
    {
        if (const auto position = playHead->getPosition())
        {
            if (const auto bpm = position->getBpm(); bpm.hasValue() && *bpm > 1.0)
                lastBpm = transport.bpm = *bpm;

            transport.isPlaying = position->getIsPlaying();

            if (const auto ppq = position->getPpqPosition(); ppq.hasValue())
            {
                transport.hasPpq = true;
                transport.ppqPosition = *ppq;
            }
        }
    }

    engine.process(mainBuffer, sidechain, midi, readSettings(), transport);
    latencyReporter.report(engine.getLatencySamples());
    safetyGuard.process(mainBuffer);
    midi.clear();

    displayPhase.store(engine.getDisplayPhase());
    duckGain.store(engine.getCurrentDuckGain());
    hostBpm.store(transport.bpm);
    hostPlaying.store(transport.isPlaying);

    const float blockMin = engine.getBlockMinGain();
    float previous = peakReduction.load();
    while (blockMin < previous && !peakReduction.compare_exchange_weak(previous, blockMin)) {}

    const float detector = engine.getDetectorPeak();
    previous = detectorPeak.load();
    while (detector > previous && !detectorPeak.compare_exchange_weak(previous, detector)) {}

    if (const auto count = engine.getCycleStartCount(); count != lastCycleStartCount)
    {
        lastCycleStartCount = count;
        triggerFlash.store(true);
    }
}

//==============================================================================
void NDuckAudioProcessor::setParam(const char* id, float plainValue)
{
    if (auto* param = apvts.getParameter(id))
        param->setValueNotifyingHost(param->convertTo0to1(plainValue));
}

void NDuckAudioProcessor::setCurve(const NDuck::DuckCurve& newCurve, bool markDirty, bool notify)
{
    curve = newCurve;
    replaceChild(apvts.state, curve.toValueTree());
    rebuildLut();

    if (markDirty && !applyingPreset.load())
        presetDirty.store(true);

    if (notify)
        sendChangeMessage();
}

void NDuckAudioProcessor::setBandCurve(int bandIndex, const NDuck::DuckCurve& newCurve, bool markDirty)
{
    if (bandIndex < 0 || bandIndex >= NDuck::DuckEngine::kNumBands)
        return;
    bandCurves[static_cast<size_t>(bandIndex)] = newCurve;
    NDuck::DuckCurve::Lut lut;
    newCurve.renderLut(lut);
    {
        const juce::SpinLock::ScopedLockType lock(lutLock);
        pendingBandLuts[static_cast<size_t>(bandIndex)] = lut;
        pendingBandDirty[static_cast<size_t>(bandIndex)] = true;
        lutDirty.store(true, std::memory_order_release);
    }
    if (markDirty && !applyingPreset.load())
        presetDirty.store(true);
}

void NDuckAudioProcessor::setBankCurve(int bankIndex, const NDuck::DuckCurve& newCurve, bool markDirty)
{
    if (bankIndex < 0 || bankIndex >= NDuck::DuckEngine::kNumBanks)
        return;
    bankCurves[static_cast<size_t>(bankIndex)] = newCurve;
    NDuck::DuckCurve::Lut lut;
    newCurve.renderLut(lut);
    {
        const juce::SpinLock::ScopedLockType lock(lutLock);
        pendingBankLuts[static_cast<size_t>(bankIndex)] = lut;
        pendingBankDirty[static_cast<size_t>(bankIndex)] = true;
        lutDirty.store(true, std::memory_order_release);
    }
    if (markDirty && !applyingPreset.load())
        presetDirty.store(true);
}

void NDuckAudioProcessor::rebuildLut()
{
    NDuck::DuckCurve::Lut lut;
    curve.renderLut(lut);

    const juce::SpinLock::ScopedLockType lock(lutLock);
    pendingLut = lut;
    lutDirty.store(true, std::memory_order_release);
}

void NDuckAudioProcessor::parameterChanged(const juce::String& parameterID, float)
{
    if (!applyingPreset.load() && parameterID != NDuck::params::matchFreq)
        presetDirty.store(true);
}

void NDuckAudioProcessor::startPhaseMatch()
{
    engine.getAnalysis().requestPhaseMatch(kPhaseMatchSeconds);
}

bool NDuckAudioProcessor::isPhaseMatchListening() const noexcept
{
    return const_cast<NDuck::DuckEngine&>(engine).getAnalysis().getMatchState() == NDuck::DuckAnalysis::MatchState::listening;
}

juce::String NDuckAudioProcessor::updatePhaseMatch()
{
    auto& analysis = engine.getAnalysis();
    switch (analysis.getMatchState())
    {
        case NDuck::DuckAnalysis::MatchState::done:
            return applyMatchResult(analysis.takeMatchResult());
        case NDuck::DuckAnalysis::MatchState::failed:
            analysis.takeMatchResult();
            return "MATCH: no kick heard - play the song with the kick routed to the sidechain";
        case NDuck::DuckAnalysis::MatchState::idle:
        case NDuck::DuckAnalysis::MatchState::listening:
            break;
    }
    return {};
}

juce::String NDuckAudioProcessor::applyMatchResult(const NDuck::DuckAnalysis::MatchResult& r)
{
    const auto below = " below " + juce::String(juce::roundToInt(getParam(NDuck::params::matchFreq))) + " Hz";
    const auto degree = juce::String::fromUTF8("\xc2\xb0");

    if (r.bestCorrelation < 0.2f)
        return "MATCH: kick and bass barely overlap" + below + " (corr " + juce::String(r.bestCorrelation, 2)
             + ") - rotation cannot help, try a higher Match frequency";

    if (r.bestCorrelation - r.originalCorrelation < 0.03f)
    {
        setParam(NDuck::params::rotateOn, 0.0f);
        setParam(NDuck::params::rotateAngle, 0.0f);
        return "MATCH: original phase is already best" + below + " (corr " + juce::String(r.originalCorrelation, 2) + ") - rotation off";
    }

    const int angle = juce::roundToInt(r.angleDeg) % 360;
    setParam(NDuck::params::rotateAngle, static_cast<float>(angle));
    setParam(NDuck::params::rotateOn, 1.0f);
    return "MATCH: rotated " + juce::String(angle) + degree + below + " - corr " + juce::String(r.originalCorrelation, 2)
         + " -> " + juce::String(r.bestCorrelation, 2);
}

void NDuckAudioProcessor::setPresetInfo(int factoryIndex, const juce::File& userFile, bool dirty)
{
    currentFactoryIndex = factoryIndex;
    currentUserPresetFile = userFile;
    presetDirty.store(dirty);
    sendChangeMessage();
}

void NDuckAudioProcessor::applyStateTree(const juce::ValueTree& tree)
{
    if (!tree.isValid() || !tree.hasType(apvts.state.getType()))
        return;

    applyingPreset.store(true);
    apvts.replaceState(tree.createCopy());
    setCurve(NDuck::DuckCurve::fromValueTree(tree.getChildWithName(NDuck::DuckCurve::kTreeType)), false, true);
    applyingPreset.store(false);
}

juce::ValueTree NDuckAudioProcessor::createStateTree()
{
    auto state = apvts.copyState();
    stripPresetMetadata(state);
    return state;
}

//==============================================================================
int NDuckAudioProcessor::getNumPrograms()
{
    return static_cast<int>(NDuck::kFactoryPresets.size());
}

int NDuckAudioProcessor::getCurrentProgram()
{
    return juce::jmax(0, currentFactoryIndex);
}

const juce::String NDuckAudioProcessor::getProgramName(int index)
{
    if (!juce::isPositiveAndBelow(index, getNumPrograms()))
        return {};
    return NDuck::kFactoryPresets[static_cast<size_t>(index)].name;
}

void NDuckAudioProcessor::setCurrentProgram(int index)
{
    if (!juce::isPositiveAndBelow(index, getNumPrograms()))
        return;

    using namespace NDuck::params;
    const auto& preset = NDuck::kFactoryPresets[static_cast<size_t>(index)];

    applyingPreset.store(true);

    for (auto* param : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param))
            ranged->setValueNotifyingHost(ranged->getDefaultValue());

    setParam(mode, static_cast<float>(static_cast<int>(preset.mode)));
    setParam(rate, static_cast<float>(preset.rateIndex));
    setParam(depth, preset.depth);
    setParam(smooth, preset.smoothMs);
    setParam(mix, preset.mix);

    if (preset.mode == TriggerMode::audio)
    {
        setParam(scFilter, static_cast<float>(static_cast<int>(ScFilterType::lowPass)));
        setParam(scFreq, 150.0f);
    }

    setCurve(NDuck::DuckCurve::fromShape(preset.shapeIndex), false, true);
    applyingPreset.store(false);

    setPresetInfo(index, {}, false);
}

juce::String NDuckAudioProcessor::getCurrentPresetName() const
{
    if (juce::isPositiveAndBelow(currentFactoryIndex, static_cast<int>(NDuck::kFactoryPresets.size())))
        return NDuck::kFactoryPresets[static_cast<size_t>(currentFactoryIndex)].name;

    if (currentUserPresetFile != juce::File())
        return currentUserPresetFile.getFileNameWithoutExtension();

    return "Manual";
}

juce::File NDuckAudioProcessor::getUserPresetDirectory() const
{
    return juce::File::getSpecialLocation(juce::File::userMusicDirectory)
        .getChildFile("Audio Music Apps")
        .getChildFile("nDuck")
        .getChildFile("Presets");
}

std::vector<juce::File> NDuckAudioProcessor::getUserPresetFiles() const
{
    std::vector<juce::File> result;
    const auto dir = getUserPresetDirectory();

    if (!dir.isDirectory())
        return result;

    for (const auto& file : dir.findChildFiles(juce::File::findFiles, true, juce::String("*") + kPresetExtension))
        result.push_back(file);

    std::sort(result.begin(), result.end(), [] (const juce::File& a, const juce::File& b)
    {
        return a.getFileName().compareNatural(b.getFileName()) < 0;
    });

    return result;
}

bool NDuckAudioProcessor::loadPresetFromFile(const juce::File& file, juce::String* errorMessage)
{
    const auto fail = [errorMessage] (const juce::String& message)
    {
        if (errorMessage != nullptr)
            *errorMessage = message;
        return false;
    };

    const auto presetFile = normalisePresetFile(file);
    if (!presetFile.existsAsFile())
        return fail("Preset file does not exist.");

    const auto xml = juce::XmlDocument::parse(presetFile);
    if (xml == nullptr)
        return fail("Preset file could not be parsed.");

    auto tree = juce::ValueTree::fromXml(*xml);
    if (!tree.hasType(apvts.state.getType()))
        return fail("This file is not an nDuck preset.");

    stripPresetMetadata(tree);
    applyStateTree(tree);
    setPresetInfo(-1, presetFile, false);
    return true;
}

bool NDuckAudioProcessor::savePresetToFile(const juce::File& file, juce::String* errorMessage)
{
    const auto presetFile = normalisePresetFile(file);

    if (const auto result = presetFile.getParentDirectory().createDirectory(); result.failed())
    {
        if (errorMessage != nullptr)
            *errorMessage = result.getErrorMessage();
        return false;
    }

    const auto xml = createStateTree().createXml();
    if (xml == nullptr || !xml->writeTo(presetFile))
    {
        if (errorMessage != nullptr)
            *errorMessage = "Preset file could not be written.";
        return false;
    }

    setPresetInfo(-1, presetFile, false);
    return true;
}

//==============================================================================
void NDuckAudioProcessor::selectABSlot(int slot)
{
    slot = juce::jlimit(0, 1, slot);
    if (slot == currentABSlot)
        return;

    abSlots[static_cast<size_t>(currentABSlot)] = createStateTree();
    currentABSlot = slot;

    const bool wasDirty = presetDirty.load();
    applyStateTree(abSlots[static_cast<size_t>(slot)]);
    presetDirty.store(wasDirty);
    sendChangeMessage();
}

void NDuckAudioProcessor::copyActiveABSlotToInactive()
{
    abSlots[static_cast<size_t>(1 - currentABSlot)] = createStateTree();
}

//==============================================================================
void NDuckAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    juce::ValueTree root(kStateRootType);
    root.setProperty(kPropFactoryIndex, currentFactoryIndex, nullptr);
    root.setProperty(kPropUserFile, currentUserPresetFile.getFullPathName(), nullptr);
    root.setProperty(kPropDirty, presetDirty.load(), nullptr);
    root.setProperty(kPropABSlot, currentABSlot, nullptr);

    auto current = createStateTree();
    current.setProperty(kStateRoleProperty, kRoleCurrent, nullptr);
    root.appendChild(current, nullptr);

    const auto inactive = 1 - currentABSlot;
    if (abSlots[static_cast<size_t>(inactive)].isValid())
    {
        auto other = abSlots[static_cast<size_t>(inactive)].createCopy();
        other.setProperty(kStateRoleProperty, inactive == 0 ? kRoleSlotA : kRoleSlotB, nullptr);
        root.appendChild(other, nullptr);
    }

    juce::MemoryOutputStream stream(destData, false);
    root.writeToStream(stream);
}

void NDuckAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    const auto root = juce::ValueTree::readFromData(data, static_cast<size_t>(sizeInBytes));
    if (!root.hasType(kStateRootType))
        return;

    juce::ValueTree current, slotA, slotB;
    for (const auto& child : root)
    {
        const auto role = child.getProperty(kStateRoleProperty).toString();
        auto copy = child.createCopy();
        stripPresetMetadata(copy);

        if (role == kRoleCurrent)
            current = copy;
        else if (role == kRoleSlotA)
            slotA = copy;
        else if (role == kRoleSlotB)
            slotB = copy;
    }

    if (!current.isValid())
        return;

    applyStateTree(current);

    currentABSlot = juce::jlimit(0, 1, static_cast<int>(root.getProperty(kPropABSlot, 0)));
    abSlots[static_cast<size_t>(currentABSlot)] = current;
    const auto& other = currentABSlot == 0 ? slotB : slotA;
    abSlots[static_cast<size_t>(1 - currentABSlot)] = other.isValid() ? other : current.createCopy();

    const auto filePath = root.getProperty(kPropUserFile).toString();
    setPresetInfo(static_cast<int>(root.getProperty(kPropFactoryIndex, -1)),
                  filePath.isNotEmpty() ? juce::File(filePath) : juce::File(),
                  static_cast<bool>(root.getProperty(kPropDirty, false)));
}

//==============================================================================
juce::AudioProcessorEditor* NDuckAudioProcessor::createEditor()
{
    return new NDuckAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NDuckAudioProcessor();
}
