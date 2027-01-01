#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "HardwareRomLoader.h"
#include "JV1080Sysex.h"

namespace n1080
{

juce::AudioProcessorValueTreeState::ParameterLayout N1080AudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("volume", 1), "Master Volume",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.85f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("cutoff", 1), "TVF Cutoff Offset",
        juce::NormalisableRange<float>(-64.0f, 64.0f, 0.1f), 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("reso", 1), "TVF Reso Offset",
        juce::NormalisableRange<float>(-64.0f, 64.0f, 0.1f), 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("attack", 1), "Env Attack Scale",
        juce::NormalisableRange<float>(0.2f, 4.0f, 0.01f, 0.5f), 1.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("release", 1), "Env Release Scale",
        juce::NormalisableRange<float>(0.2f, 4.0f, 0.01f, 0.5f), 1.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("efx_mix", 1), "EFX Mix Scale",
        juce::NormalisableRange<float>(0.0f, 1.5f, 0.01f), 1.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("chorus_lvl", 1), "Chorus Scale",
        juce::NormalisableRange<float>(0.0f, 1.5f, 0.01f), 1.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("reverb_lvl", 1), "Reverb Scale",
        juce::NormalisableRange<float>(0.0f, 1.5f, 0.01f), 1.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("analog_feel", 1), "Analog Feel Add",
        juce::NormalisableRange<float>(0.0f, 64.0f, 0.1f), 0.0f));
    return { params.begin(), params.end() };
}

N1080AudioProcessor::N1080AudioProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts_(*this, nullptr, "N1080_PARAMS", createParameterLayout()),
      panel_(engine_)
{
    pVolume_.bind(apvts_, "volume", 0.85f);
    pCutoff_.bind(apvts_, "cutoff", 0.0f);
    pReso_.bind(apvts_, "reso", 0.0f);
    pAttack_.bind(apvts_, "attack", 1.0f);
    pRelease_.bind(apvts_, "release", 1.0f);
    pEfxMix_.bind(apvts_, "efx_mix", 1.0f);
    pChorus_.bind(apvts_, "chorus_lvl", 1.0f);
    pReverb_.bind(apvts_, "reverb_lvl", 1.0f);
    pAnalogFeel_.bind(apvts_, "analog_feel", 0.0f);
}

void N1080AudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    const juce::ScopedLock sl(stateLock_);
    engine_.prepare(sampleRate, samplesPerBlock);
    safetyGuard_.prepare(sampleRate);
}

bool N1080AudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void N1080AudioProcessor::syncMacrosFromApvts() noexcept
{
    MacroOffsets m;
    m.masterVolume  = pVolume_.load();
    m.cutoffOffset  = pCutoff_.load();
    m.resoOffset    = pReso_.load();
    m.attackScale   = pAttack_.load();
    m.releaseScale  = pRelease_.load();
    m.efxMixScale   = pEfxMix_.load();
    m.chorusScale   = pChorus_.load();
    m.reverbScale   = pReverb_.load();
    m.analogFeelAdd = pAnalogFeel_.load();
    engine_.setMacros(m);
}

void N1080AudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2)
    {
        buffer.clear();
        return;
    }

    float* outL = buffer.getWritePointer(0);
    float* outR = buffer.getWritePointer(1);

    const juce::ScopedTryLock sl(stateLock_);
    if (!sl.isLocked())
    {
        buffer.clear();
        return;
    }

    syncMacrosFromApvts();

    int pos = 0;
    for (const auto metadata : midiMessages)
    {
        const int eventPos = std::clamp(metadata.samplePosition, pos, numSamples);
        if (eventPos > pos)
        {
            engine_.renderBlock(outL + pos, outR + pos, eventPos - pos);
            pos = eventPos;
        }

        const auto msg = metadata.getMessage();
        const int ch = std::clamp(msg.getChannel() - 1, 0, 15);
        if (msg.isNoteOn())
        {
            engine_.noteOn(ch, msg.getNoteNumber(), msg.getVelocity());
        }
        else if (msg.isNoteOff())
        {
            engine_.noteOff(ch, msg.getNoteNumber());
        }
        else if (msg.isPitchWheel())
        {
            const float bend = (static_cast<float>(msg.getPitchWheelValue()) - 8192.0f) / 8192.0f;
            engine_.setPitchBend(ch, bend);
        }
        else if (msg.isChannelPressure())
        {
            engine_.setChannelPressure(ch, msg.getChannelPressureValue() / 127.0f);
        }
        else if (msg.isController())
        {
            engine_.setController(ch, msg.getControllerNumber(), msg.getControllerValue());
        }
        else if (msg.isProgramChange())
        {
            const int pgm = msg.getProgramChangeNumber();
            if (engine_.getPlayMode() == PlayMode::Patch)
            {
                panel_.loadPatchFromBank(panel_.getCurrentBank(), pgm);
                currentProgramIndex_ = pgm;
            }
            else
            {
                engine_.setProgramChange(ch, pgm);
            }
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            engine_.allNotesOff();
        }
    }

    if (pos < numSamples)
        engine_.renderBlock(outL + pos, outR + pos, numSamples - pos);

    safetyGuard_.process(buffer);
    midiMessages.clear();
}

void N1080AudioProcessor::setCurrentProgram(int index)
{
    const juce::ScopedLock sl(stateLock_);
    currentProgramIndex_ = std::clamp(index, 0, 127);
    panel_.setPlayModeDirect(PlayMode::Patch);
    panel_.loadPatchFromBank(BankGroup::PrA, currentProgramIndex_);
}

const juce::String N1080AudioProcessor::getProgramName(int index)
{
    const auto& p = FactoryBank::instance().getPatch(BankGroup::PrA, std::clamp(index, 0, 127));
    return juce::String(p.name).trim();
}

void N1080AudioProcessor::pressPanelButton(PanelButton btn)
{
    const juce::ScopedLock sl(stateLock_);
    panel_.pressButton(btn);
}

void N1080AudioProcessor::rotateValueDial(int delta)
{
    const juce::ScopedLock sl(stateLock_);
    panel_.rotateValue(delta);
}

void N1080AudioProcessor::triggerVirtualNote(int note, int velocity)
{
    const juce::ScopedLock sl(stateLock_);
    engine_.noteOn(0, note, velocity);
}

void N1080AudioProcessor::releaseVirtualNote(int note)
{
    const juce::ScopedLock sl(stateLock_);
    engine_.noteOff(0, note);
}

void N1080AudioProcessor::selectBankAndPatch(BankGroup bank, int patchNum)
{
    const juce::ScopedLock sl(stateLock_);
    panel_.setPlayModeDirect(bank == BankGroup::GM ? PlayMode::GM : PlayMode::Patch);
    panel_.loadPatchFromBank(bank, patchNum);
}

void N1080AudioProcessor::selectMode(PlayMode mode)
{
    const juce::ScopedLock sl(stateLock_);
    panel_.setPlayModeDirect(mode);
}

void N1080AudioProcessor::setToneSwitch(int toneIdx, bool on)
{
    const juce::ScopedLock sl(stateLock_);
    engine_.getCurrentPatch().tones[static_cast<size_t>(std::clamp(toneIdx, 0, 3))].enabled = on;
}

void N1080AudioProcessor::setActiveTone(int toneIdx)
{
    const juce::ScopedLock sl(stateLock_);
    panel_.selectTone(toneIdx);
}

PanelSnapshot N1080AudioProcessor::getPanelSnapshot()
{
    const juce::ScopedLock sl(stateLock_);
    auto s = panel_.getSnapshot();
    return s;
}

PatchData N1080AudioProcessor::getCurrentPatchCopy()
{
    const juce::ScopedLock sl(stateLock_);
    return engine_.getCurrentPatch();
}

PerformanceData N1080AudioProcessor::getCurrentPerformanceCopy()
{
    const juce::ScopedLock sl(stateLock_);
    return engine_.getCurrentPerformance();
}

SystemSettings N1080AudioProcessor::getSystemCopy()
{
    const juce::ScopedLock sl(stateLock_);
    return engine_.getSystem();
}

bool N1080AudioProcessor::loadSampleBankFile(int slot, const juce::File& file, std::string& messageOut)
{
    const auto ext = file.getFileExtension().toLowerCase();
    std::shared_ptr<SampleBank> bank;
    if (ext == ".rom" || ext == ".bin")
        bank = HardwareRomLoader::loadFromFile(file, messageOut);
    else
        bank = SampleBankLoader::loadFromFile(file, messageOut);

    if (!bank)
        return false;
    mountSampleBankDirect(slot, bank, true);
    messageOut = "LOADED: " + bank->displayName.substr(0, 18) + " (" + std::to_string(bank->programs.size()) + "p)";
    const juce::ScopedLock sl(stateLock_);
    panel_.setStatusFlash(messageOut);
    return true;
}

bool N1080AudioProcessor::mountSampleBankDirect(int slot, std::shared_ptr<const SampleBank> bank, bool assignActiveTone)
{
    const int s = std::clamp(slot, 0, kNumSampleSlots - 1);
    const juce::ScopedLock sl(stateLock_);
    engine_.mountSampleBank(s, bank);
    if (assignActiveTone && bank && !bank->programs.empty())
    {
        auto& tn = engine_.getCurrentPatch().tones[static_cast<size_t>(panel_.getActiveTone())];
        tn.userSampleSlot = s;
        tn.userSampleProgram = 0;
        tn.enabled = true;
    }
    return true;
}

void N1080AudioProcessor::clearSampleBankSlot(int slot)
{
    const int s = std::clamp(slot, 0, kNumSampleSlots - 1);
    const juce::ScopedLock sl(stateLock_);
    engine_.mountSampleBank(s, nullptr);
    for (auto& tn : engine_.getCurrentPatch().tones)
        if (tn.userSampleSlot == s) tn.userSampleSlot = -1;
    panel_.setStatusFlash("SLOT CLEARED -> INT ROM");
}

std::string N1080AudioProcessor::getSampleSlotLabel(int slot)
{
    const juce::ScopedLock sl(stateLock_);
    if (auto b = engine_.getSampleBank(slot))
        return b->displayName;
    return {};
}

std::vector<std::string> N1080AudioProcessor::getSampleSlotProgramNames(int slot)
{
    const juce::ScopedLock sl(stateLock_);
    std::vector<std::string> out;
    if (auto b = engine_.getSampleBank(slot))
        for (const auto& pr : b->programs)
            out.push_back(pr.name);
    return out;
}

bool N1080AudioProcessor::importSysexBytes(const uint8_t* data, size_t size, std::string& messageOut)
{
    auto res = JV1080Sysex::importSysexBytes(data, size);
    messageOut = res.message;
    if (!res.ok)
        return false;

    const juce::ScopedLock sl(stateLock_);
    int firstUserSlot = -1;
    for (const auto& [slot, patch] : res.patches)
    {
        if (slot >= 0 && slot < kNumUserPatches)
        {
            engine_.getUserPatch(slot) = patch;
            if (firstUserSlot < 0) firstUserSlot = slot;
        }
        else
        {
            engine_.setPatch(patch);
        }
    }
    if (firstUserSlot >= 0)
    {
        panel_.setPlayModeDirect(PlayMode::Patch);
        panel_.loadPatchFromBank(BankGroup::User, firstUserSlot);
    }
    panel_.setStatusFlash("SYX: " + std::to_string(res.patchesImported) + " PATCH(ES) LOADED");
    return true;
}

bool N1080AudioProcessor::importSysexFile(const juce::File& file, std::string& messageOut)
{
    juce::MemoryBlock mb;
    if (!file.loadFileAsData(mb))
    {
        messageOut = "Could not read .syx file";
        return false;
    }
    return importSysexBytes(static_cast<const uint8_t*>(mb.getData()), mb.getSize(), messageOut);
}

bool N1080AudioProcessor::exportCurrentPatchSysex(const juce::File& file)
{
    PatchData copy = getCurrentPatchCopy();
    auto bytes = JV1080Sysex::exportPatchSysex(copy, -1);
    juce::FileOutputStream out(file);
    if (!out.openedOk()) return false;
    out.setPosition(0);
    out.truncate();
    const bool ok = out.write(bytes.data(), bytes.size());
    if (ok)
    {
        const juce::ScopedLock sl(stateLock_);
        panel_.setStatusFlash("EXPORTED .SYX PATCH");
    }
    return ok;
}

bool N1080AudioProcessor::savePresetToFile(const juce::File& file)
{
    juce::MemoryBlock mb;
    getStateInformation(mb);
    auto xml = getXmlFromBinary(mb.getData(), static_cast<int>(mb.getSize()));
    if (!xml) return false;
    file.getParentDirectory().createDirectory();
    const bool ok = xml->writeTo(file);
    if (ok)
    {
        const juce::ScopedLock sl(stateLock_);
        panel_.setStatusFlash("SAVED: " + file.getFileNameWithoutExtension().toStdString().substr(0, 20));
    }
    return ok;
}

bool N1080AudioProcessor::loadPresetFromFile(const juce::File& file)
{
    if (!file.existsAsFile()) return false;
    if (file.getFileExtension().equalsIgnoreCase(".syx"))
    {
        std::string msg;
        return importSysexFile(file, msg);
    }
    auto xml = juce::XmlDocument::parse(file);
    if (!xml || !xml->hasTagName("N1080_STATE")) return false;
    juce::MemoryBlock mb;
    copyXmlToBinary(*xml, mb);
    setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));
    const juce::ScopedLock sl(stateLock_);
    panel_.setStatusFlash("LOADED: " + file.getFileNameWithoutExtension().toStdString().substr(0, 19));
    return true;
}

void N1080AudioProcessor::initCurrentPatch()
{
    const juce::ScopedLock sl(stateLock_);
    panel_.setPlayModeDirect(PlayMode::Patch);
    engine_.setPatch(FactoryBank::makeInitPatch());
    panel_.setStatusFlash("PATCH INITIALIZED");
}

void N1080AudioProcessor::toggleAB()
{
    const juce::ScopedLock sl(stateLock_);
    if (!abInitialized_)
    {
        abPatchA_ = engine_.getCurrentPatch();
        abPatchB_ = abPatchA_;
        abInitialized_ = true;
    }
    if (!slotB_)
    {
        abPatchA_ = engine_.getCurrentPatch();
        engine_.setPatch(abPatchB_);
        slotB_ = true;
    }
    else
    {
        abPatchB_ = engine_.getCurrentPatch();
        engine_.setPatch(abPatchA_);
        slotB_ = false;
    }
}

namespace
{
std::unique_ptr<juce::XmlElement> serializePatch(const PatchData& p, const char* tag)
{
    auto el = std::make_unique<juce::XmlElement>(tag);
    el->setAttribute("name", p.name);
    el->setAttribute("cat", p.category);
    el->setAttribute("s12", p.structure12);
    el->setAttribute("s34", p.structure34);
    el->setAttribute("b12", p.booster12);
    el->setAttribute("b34", p.booster34);
    el->setAttribute("lvl", p.patchLevel);
    el->setAttribute("pan", p.patchPan);
    el->setAttribute("oct", p.octaveShift);
    el->setAttribute("af", p.analogFeel);
    el->setAttribute("bu", p.bendUp);
    el->setAttribute("bd", p.bendDown);
    el->setAttribute("mono", p.monoMode);
    el->setAttribute("leg", p.legato);
    el->setAttribute("prt", p.portaOn);
    el->setAttribute("ptm", p.portaTime);

    auto* efx = el->createNewChildElement("EFX");
    efx->setAttribute("t", p.efx.type);
    efx->setAttribute("p1", p.efx.param1);
    efx->setAttribute("p2", p.efx.param2);
    efx->setAttribute("p3", p.efx.param3);
    efx->setAttribute("p4", p.efx.param4);
    efx->setAttribute("mix", p.efx.mix);
    efx->setAttribute("cs", p.efx.chorusSend);
    efx->setAttribute("rs", p.efx.reverbSend);

    auto* cho = el->createNewChildElement("CHO");
    cho->setAttribute("l", p.chorus.level);
    cho->setAttribute("r", p.chorus.rate);
    cho->setAttribute("d", p.chorus.depth);
    cho->setAttribute("p", p.chorus.preDelay);
    cho->setAttribute("f", p.chorus.feedback);
    cho->setAttribute("o", p.chorus.output);

    auto* rev = el->createNewChildElement("REV");
    rev->setAttribute("t", static_cast<int>(p.reverb.type));
    rev->setAttribute("l", p.reverb.level);
    rev->setAttribute("tm", p.reverb.time);
    rev->setAttribute("hf", p.reverb.hfDamp);
    rev->setAttribute("fb", p.reverb.feedback);

    for (int i = 0; i < 4; ++i)
    {
        auto* c = el->createNewChildElement("CTRL");
        c->setAttribute("i", i);
        c->setAttribute("s", static_cast<int>(p.ctrl[static_cast<size_t>(i)].src));
        c->setAttribute("d", static_cast<int>(p.ctrl[static_cast<size_t>(i)].dest));
        c->setAttribute("v", p.ctrl[static_cast<size_t>(i)].depth);
    }

    for (int i = 0; i < kNumTones; ++i)
    {
        const auto& t = p.tones[static_cast<size_t>(i)];
        auto* tn = el->createNewChildElement("TONE");
        tn->setAttribute("i", i);
        tn->setAttribute("en", t.enabled);
        tn->setAttribute("w", t.waveIndex);
        tn->setAttribute("wg", t.waveGainDb);
        tn->setAttribute("fxm", t.fxmOn);
        tn->setAttribute("fxmc", t.fxmColor);
        tn->setAttribute("fxmd", t.fxmDepth);
        tn->setAttribute("kl", t.keyLow);
        tn->setAttribute("kh", t.keyHigh);
        tn->setAttribute("vl", t.velLow);
        tn->setAttribute("vh", t.velHigh);
        tn->setAttribute("ct", t.coarseTune);
        tn->setAttribute("ft", t.fineTune);
        tn->setAttribute("rp", t.randomPitch);
        tn->setAttribute("pkf", t.pitchKeyFollow);
        tn->setAttribute("ped", t.pitchEnvDepth);
        tn->setAttribute("flt", static_cast<int>(t.filterType));
        tn->setAttribute("cut", t.cutoff);
        tn->setAttribute("res", t.resonance);
        tn->setAttribute("ckf", t.cutoffKeyFollow);
        tn->setAttribute("fed", t.tvfEnvDepth);
        tn->setAttribute("fvs", t.tvfVelSens);
        tn->setAttribute("fvc", t.tvfVelCurve);
        tn->setAttribute("ftk", t.tvfEnvTimeKf);
        tn->setAttribute("ft1", t.tvfEnv.t1); tn->setAttribute("ft2", t.tvfEnv.t2);
        tn->setAttribute("ft3", t.tvfEnv.t3); tn->setAttribute("ft4", t.tvfEnv.t4);
        tn->setAttribute("fl1", t.tvfEnv.l1); tn->setAttribute("fl2", t.tvfEnv.l2); tn->setAttribute("fl3", t.tvfEnv.l3);
        tn->setAttribute("lv", t.level);
        tn->setAttribute("avs", t.tvaVelSens);
        tn->setAttribute("avc", t.tvaVelCurve);
        tn->setAttribute("atk", t.tvaEnvTimeKf);
        tn->setAttribute("abp", t.tvaBiasPoint);
        tn->setAttribute("abl", t.tvaBiasLevel);
        tn->setAttribute("pan", t.pan);
        tn->setAttribute("uss", t.userSampleSlot);
        tn->setAttribute("usp", t.userSampleProgram);
        for (int s = 0; s < 4; ++s)
        {
            auto* tc = tn->createNewChildElement("TCTRL");
            tc->setAttribute("i", s);
            tc->setAttribute("s", static_cast<int>(t.ctrl[static_cast<size_t>(s)].src));
            tc->setAttribute("d", static_cast<int>(t.ctrl[static_cast<size_t>(s)].dest));
            tc->setAttribute("v", t.ctrl[static_cast<size_t>(s)].depth);
        }
        tn->setAttribute("at1", t.tvaEnv.t1); tn->setAttribute("at2", t.tvaEnv.t2);
        tn->setAttribute("at3", t.tvaEnv.t3); tn->setAttribute("at4", t.tvaEnv.t4);
        tn->setAttribute("al1", t.tvaEnv.l1); tn->setAttribute("al2", t.tvaEnv.l2); tn->setAttribute("al3", t.tvaEnv.l3);
        tn->setAttribute("l1w", static_cast<int>(t.lfo1.wave)); tn->setAttribute("l1r", t.lfo1.rate);
        tn->setAttribute("l1p", t.lfo1.pitchDepth); tn->setAttribute("l1f", t.lfo1.tvfDepth);
        tn->setAttribute("l1a", t.lfo1.tvaDepth); tn->setAttribute("l1n", t.lfo1.panDepth);
        tn->setAttribute("l2w", static_cast<int>(t.lfo2.wave)); tn->setAttribute("l2r", t.lfo2.rate);
        tn->setAttribute("l2p", t.lfo2.pitchDepth); tn->setAttribute("l2f", t.lfo2.tvfDepth);
        tn->setAttribute("om", t.outputMode);
        tn->setAttribute("cs", t.chorusSend);
        tn->setAttribute("rs", t.reverbSend);
    }
    return el;
}

void deserializePatch(const juce::XmlElement& el, PatchData& p)
{
    p.name = el.getStringAttribute("name", p.name).toStdString();
    p.category = el.getStringAttribute("cat", p.category).toStdString();
    p.structure12 = el.getIntAttribute("s12", p.structure12);
    p.structure34 = el.getIntAttribute("s34", p.structure34);
    p.booster12 = el.getIntAttribute("b12", p.booster12);
    p.booster34 = el.getIntAttribute("b34", p.booster34);
    p.patchLevel = el.getIntAttribute("lvl", p.patchLevel);
    p.patchPan = el.getIntAttribute("pan", p.patchPan);
    p.octaveShift = el.getIntAttribute("oct", p.octaveShift);
    p.analogFeel = el.getIntAttribute("af", p.analogFeel);
    p.bendUp = el.getIntAttribute("bu", p.bendUp);
    p.bendDown = el.getIntAttribute("bd", p.bendDown);
    p.monoMode = el.getBoolAttribute("mono", p.monoMode);
    p.legato = el.getBoolAttribute("leg", p.legato);
    p.portaOn = el.getBoolAttribute("prt", p.portaOn);
    p.portaTime = el.getIntAttribute("ptm", p.portaTime);

    if (auto* efx = el.getChildByName("EFX"))
    {
        p.efx.type = efx->getIntAttribute("t", p.efx.type);
        p.efx.param1 = efx->getIntAttribute("p1", p.efx.param1);
        p.efx.param2 = efx->getIntAttribute("p2", p.efx.param2);
        p.efx.param3 = efx->getIntAttribute("p3", p.efx.param3);
        p.efx.param4 = efx->getIntAttribute("p4", p.efx.param4);
        p.efx.mix = efx->getIntAttribute("mix", p.efx.mix);
        p.efx.chorusSend = efx->getIntAttribute("cs", p.efx.chorusSend);
        p.efx.reverbSend = efx->getIntAttribute("rs", p.efx.reverbSend);
    }
    if (auto* cho = el.getChildByName("CHO"))
    {
        p.chorus.level = cho->getIntAttribute("l", p.chorus.level);
        p.chorus.rate = cho->getIntAttribute("r", p.chorus.rate);
        p.chorus.depth = cho->getIntAttribute("d", p.chorus.depth);
        p.chorus.preDelay = cho->getIntAttribute("p", p.chorus.preDelay);
        p.chorus.feedback = cho->getIntAttribute("f", p.chorus.feedback);
        p.chorus.output = cho->getIntAttribute("o", p.chorus.output);
    }
    if (auto* rev = el.getChildByName("REV"))
    {
        p.reverb.type = static_cast<ReverbType>(rev->getIntAttribute("t", static_cast<int>(p.reverb.type)));
        p.reverb.level = rev->getIntAttribute("l", p.reverb.level);
        p.reverb.time = rev->getIntAttribute("tm", p.reverb.time);
        p.reverb.hfDamp = rev->getIntAttribute("hf", p.reverb.hfDamp);
        p.reverb.feedback = rev->getIntAttribute("fb", p.reverb.feedback);
    }
    for (auto* c : el.getChildWithTagNameIterator("CTRL"))
    {
        const int i = std::clamp(c->getIntAttribute("i", 0), 0, 3);
        p.ctrl[static_cast<size_t>(i)].src = static_cast<ModSource>(c->getIntAttribute("s", 0));
        p.ctrl[static_cast<size_t>(i)].dest = static_cast<ModDest>(c->getIntAttribute("d", 0));
        p.ctrl[static_cast<size_t>(i)].depth = c->getIntAttribute("v", 0);
    }
    for (auto* tn : el.getChildWithTagNameIterator("TONE"))
    {
        const int i = std::clamp(tn->getIntAttribute("i", 0), 0, 3);
        auto& t = p.tones[static_cast<size_t>(i)];
        t.enabled = tn->getBoolAttribute("en", t.enabled);
        t.waveIndex = tn->getIntAttribute("w", t.waveIndex);
        t.waveGainDb = tn->getIntAttribute("wg", t.waveGainDb);
        t.fxmOn = tn->getBoolAttribute("fxm", t.fxmOn);
        t.fxmColor = tn->getIntAttribute("fxmc", t.fxmColor);
        t.fxmDepth = tn->getIntAttribute("fxmd", t.fxmDepth);
        t.keyLow = tn->getIntAttribute("kl", t.keyLow);
        t.keyHigh = tn->getIntAttribute("kh", t.keyHigh);
        t.velLow = tn->getIntAttribute("vl", t.velLow);
        t.velHigh = tn->getIntAttribute("vh", t.velHigh);
        t.coarseTune = tn->getIntAttribute("ct", t.coarseTune);
        t.fineTune = tn->getIntAttribute("ft", t.fineTune);
        t.randomPitch = tn->getIntAttribute("rp", t.randomPitch);
        t.pitchKeyFollow = tn->getIntAttribute("pkf", t.pitchKeyFollow);
        t.pitchEnvDepth = tn->getIntAttribute("ped", t.pitchEnvDepth);
        t.filterType = static_cast<FilterType>(tn->getIntAttribute("flt", static_cast<int>(t.filterType)));
        t.cutoff = tn->getIntAttribute("cut", t.cutoff);
        t.resonance = tn->getIntAttribute("res", t.resonance);
        t.cutoffKeyFollow = tn->getIntAttribute("ckf", t.cutoffKeyFollow);
        t.tvfEnvDepth = tn->getIntAttribute("fed", t.tvfEnvDepth);
        t.tvfVelSens = tn->getIntAttribute("fvs", t.tvfVelSens);
        t.tvfVelCurve = tn->getIntAttribute("fvc", t.tvfVelCurve);
        t.tvfEnvTimeKf = tn->getIntAttribute("ftk", t.tvfEnvTimeKf);
        t.tvfEnv.t1 = tn->getIntAttribute("ft1", t.tvfEnv.t1); t.tvfEnv.t2 = tn->getIntAttribute("ft2", t.tvfEnv.t2);
        t.tvfEnv.t3 = tn->getIntAttribute("ft3", t.tvfEnv.t3); t.tvfEnv.t4 = tn->getIntAttribute("ft4", t.tvfEnv.t4);
        t.tvfEnv.l1 = tn->getIntAttribute("fl1", t.tvfEnv.l1); t.tvfEnv.l2 = tn->getIntAttribute("fl2", t.tvfEnv.l2); t.tvfEnv.l3 = tn->getIntAttribute("fl3", t.tvfEnv.l3);
        t.level = tn->getIntAttribute("lv", t.level);
        t.tvaVelSens = tn->getIntAttribute("avs", t.tvaVelSens);
        t.tvaVelCurve = tn->getIntAttribute("avc", t.tvaVelCurve);
        t.tvaEnvTimeKf = tn->getIntAttribute("atk", t.tvaEnvTimeKf);
        t.tvaBiasPoint = tn->getIntAttribute("abp", t.tvaBiasPoint);
        t.tvaBiasLevel = tn->getIntAttribute("abl", t.tvaBiasLevel);
        t.pan = tn->getIntAttribute("pan", t.pan);
        t.userSampleSlot = tn->getIntAttribute("uss", t.userSampleSlot);
        t.userSampleProgram = tn->getIntAttribute("usp", t.userSampleProgram);
        for (auto* tc : tn->getChildWithTagNameIterator("TCTRL"))
        {
            const int s = std::clamp(tc->getIntAttribute("i", 0), 0, 3);
            t.ctrl[static_cast<size_t>(s)].src = static_cast<ModSource>(tc->getIntAttribute("s", 0));
            t.ctrl[static_cast<size_t>(s)].dest = static_cast<ModDest>(tc->getIntAttribute("d", 0));
            t.ctrl[static_cast<size_t>(s)].depth = tc->getIntAttribute("v", 0);
        }
        t.tvaEnv.t1 = tn->getIntAttribute("at1", t.tvaEnv.t1); t.tvaEnv.t2 = tn->getIntAttribute("at2", t.tvaEnv.t2);
        t.tvaEnv.t3 = tn->getIntAttribute("at3", t.tvaEnv.t3); t.tvaEnv.t4 = tn->getIntAttribute("at4", t.tvaEnv.t4);
        t.tvaEnv.l1 = tn->getIntAttribute("al1", t.tvaEnv.l1); t.tvaEnv.l2 = tn->getIntAttribute("al2", t.tvaEnv.l2); t.tvaEnv.l3 = tn->getIntAttribute("al3", t.tvaEnv.l3);
        t.lfo1.wave = static_cast<LfoWave>(tn->getIntAttribute("l1w", 0)); t.lfo1.rate = tn->getIntAttribute("l1r", t.lfo1.rate);
        t.lfo1.pitchDepth = tn->getIntAttribute("l1p", 0); t.lfo1.tvfDepth = tn->getIntAttribute("l1f", 0);
        t.lfo1.tvaDepth = tn->getIntAttribute("l1a", 0); t.lfo1.panDepth = tn->getIntAttribute("l1n", 0);
        t.lfo2.wave = static_cast<LfoWave>(tn->getIntAttribute("l2w", 0)); t.lfo2.rate = tn->getIntAttribute("l2r", t.lfo2.rate);
        t.lfo2.pitchDepth = tn->getIntAttribute("l2p", 0); t.lfo2.tvfDepth = tn->getIntAttribute("l2f", 0);
        t.outputMode = tn->getIntAttribute("om", t.outputMode);
        t.chorusSend = tn->getIntAttribute("cs", t.chorusSend);
        t.reverbSend = tn->getIntAttribute("rs", t.reverbSend);
    }
}
} // namespace

void N1080AudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    const juce::ScopedLock sl(stateLock_);
    juce::XmlElement root("N1080_STATE");
    root.setAttribute("mode", static_cast<int>(engine_.getPlayMode()));
    root.setAttribute("bank", static_cast<int>(panel_.getCurrentBank()));
    root.setAttribute("patchNum", panel_.getPatchNumber());
    root.setAttribute("perfNum", panel_.getPerfNumber());
    root.setAttribute("rhythmNum", panel_.getRhythmNumber());
    root.setAttribute("showKeys", showKeyboard.load());
    root.setAttribute("showDeep", showDeepEditor.load());
    root.setAttribute("uiScale", static_cast<double>(uiScale.load()));

    if (auto apvtsXml = apvts_.copyState().createXml())
        root.addChildElement(apvtsXml.release());

    const auto& sys = engine_.getSystem();
    auto* sysEl = root.createNewChildElement("SYSTEM");
    sysEl->setAttribute("tune", static_cast<double>(sys.masterTuneHz));
    sysEl->setAttribute("keyShift", sys.keyShift);
    sysEl->setAttribute("contrast", sys.lcdContrast);
    sysEl->setAttribute("vDac", sys.vintageDac);
    sysEl->setAttribute("prevMode", sys.previewMode);
    sysEl->setAttribute("efxSw", sys.efxSwitch);
    sysEl->setAttribute("choSw", sys.chorusSwitch);
    sysEl->setAttribute("revSw", sys.reverbSwitch);

    root.addChildElement(serializePatch(engine_.getCurrentPatch(), "ACTIVE_PATCH").release());

    // Save mounted SF2 / WAV sample slot paths so DAW sessions auto-reload them
    auto* slotsEl = root.createNewChildElement("SAMPLE_SLOTS");
    for (int s = 0; s < kNumSampleSlots; ++s)
    {
        if (auto b = engine_.getSampleBank(s); b && !b->sourcePath.empty())
        {
            auto* se = slotsEl->createNewChildElement("SLOT");
            se->setAttribute("idx", s);
            se->setAttribute("path", b->sourcePath);
        }
    }

    // Save modified user patches compactly (first 16 or any edited)
    auto* usrEl = root.createNewChildElement("USER_BANK");
    for (int i = 0; i < kNumUserPatches; ++i)
    {
        const auto& up = engine_.getUserPatch(i);
        const auto& fp = FactoryBank::instance().getPatch(BankGroup::PrA, i);
        if (up.name != fp.name || up.structure12 != fp.structure12
            || up.tones[0].cutoff != fp.tones[0].cutoff || up.tones[0].waveIndex != fp.tones[0].waveIndex)
        {
            auto pXml = serializePatch(up, "UP");
            pXml->setAttribute("slot", i);
            usrEl->addChildElement(pXml.release());
        }
    }

    copyXmlToBinary(root, destData);
}

void N1080AudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary(data, sizeInBytes);
    if (!xml || !xml->hasTagName("N1080_STATE"))
        return;

    const juce::ScopedLock sl(stateLock_);
    if (auto* apvtsEl = xml->getChildByName(apvts_.state.getType()))
        apvts_.replaceState(juce::ValueTree::fromXml(*apvtsEl));

    const auto mode = static_cast<PlayMode>(std::clamp(xml->getIntAttribute("mode", 1), 0, 3));
    const auto bank = static_cast<BankGroup>(std::clamp(xml->getIntAttribute("bank", 1), 0, 8));
    panel_.setPlayModeDirect(mode);
    panel_.loadPatchFromBank(bank, xml->getIntAttribute("patchNum", 0));
    panel_.loadPerformance(xml->getIntAttribute("perfNum", 0));
    panel_.loadRhythmSet(xml->getIntAttribute("rhythmNum", 0));

    showKeyboard.store(xml->getBoolAttribute("showKeys", false));
    showDeepEditor.store(xml->getBoolAttribute("showDeep", false));
    uiScale.store(static_cast<float>(std::clamp(xml->getDoubleAttribute("uiScale", 1.0), 0.75, 1.5)));

    if (auto* sysEl = xml->getChildByName("SYSTEM"))
    {
        auto& sys = engine_.getSystem();
        sys.masterTuneHz = static_cast<float>(sysEl->getDoubleAttribute("tune", 440.0));
        sys.keyShift     = sysEl->getIntAttribute("keyShift", 0);
        sys.lcdContrast  = sysEl->getIntAttribute("contrast", 8);
        sys.vintageDac   = sysEl->getBoolAttribute("vDac", true);
        sys.previewMode  = sysEl->getIntAttribute("prevMode", 1);
        sys.efxSwitch    = sysEl->getBoolAttribute("efxSw", true);
        sys.chorusSwitch = sysEl->getBoolAttribute("choSw", true);
        sys.reverbSwitch = sysEl->getBoolAttribute("revSw", true);
    }

    if (auto* usrEl = xml->getChildByName("USER_BANK"))
    {
        for (auto* upEl : usrEl->getChildWithTagNameIterator("UP"))
        {
            const int slot = std::clamp(upEl->getIntAttribute("slot", 0), 0, kNumUserPatches - 1);
            deserializePatch(*upEl, engine_.getUserPatch(slot));
        }
    }

    if (auto* apEl = xml->getChildByName("ACTIVE_PATCH"))
        deserializePatch(*apEl, engine_.getCurrentPatch());

    if (auto* slotsEl = xml->getChildByName("SAMPLE_SLOTS"))
    {
        for (auto* se : slotsEl->getChildWithTagNameIterator("SLOT"))
        {
            const int s = std::clamp(se->getIntAttribute("idx", 0), 0, kNumSampleSlots - 1);
            const juce::File f(se->getStringAttribute("path"));
            if (f.exists())
            {
                std::string dummy;
                const auto ext = f.getFileExtension().toLowerCase();
                auto bank = (ext == ".rom" || ext == ".bin")
                    ? HardwareRomLoader::loadFromFile(f, dummy)
                    : SampleBankLoader::loadFromFile(f, dummy);
                if (bank)
                    engine_.mountSampleBank(s, bank);
            }
        }
    }
}

juce::AudioProcessorEditor* N1080AudioProcessor::createEditor()
{
    return new N1080AudioProcessorEditor(*this);
}

} // namespace n1080

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new n1080::N1080AudioProcessor();
}
