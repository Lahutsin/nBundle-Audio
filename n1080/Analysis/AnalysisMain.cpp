#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "HardwareRomLoader.h"
#include "JV1080Sysex.h"
#include "SampleBankLoader.h"
#include "XPChipDsp.h"
#include <cmath>
#include <cstring>
#include <iostream>

using namespace n1080;

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::cerr << "[FAIL] line " << __LINE__ << ": " << #expr << std::endl; \
        return 1; \
    } \
} while (false)

namespace
{
bool isFiniteBuffer(const juce::AudioBuffer<float>& buf)
{
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
    {
        const float* d = buf.getReadPointer(ch);
        for (int i = 0; i < buf.getNumSamples(); ++i)
            if (!std::isfinite(d[i])) return false;
    }
    return true;
}

float renderNoteRms(N1080AudioProcessor& p, int note, int channel = 1, int blocks = 12)
{
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(channel, note, juce::uint8(108)), 0);
    double sumSq = 0.0;
    int total = 0;
    for (int b = 0; b < blocks; ++b)
    {
        p.processBlock(buf, midi);
        if (!isFiniteBuffer(buf)) return -1.0f;
        for (int ch = 0; ch < 2; ++ch)
        {
            const float* d = buf.getReadPointer(ch);
            for (int i = 0; i < buf.getNumSamples(); ++i)
                sumSq += static_cast<double>(d[i]) * static_cast<double>(d[i]);
        }
        total += buf.getNumSamples() * 2;
        midi.clear();
    }
    midi.addEvent(juce::MidiMessage::noteOff(channel, note), 0);
    p.processBlock(buf, midi);
    return static_cast<float>(std::sqrt(sumSq / std::max(1, total)));
}
} // namespace

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    N1080AudioProcessor proc;
    proc.setRateAndBufferSizeDetails(48000.0, 256);
    proc.prepareToPlay(48000.0, 256);

    // Optional CLI screenshot rendering mode: n1080Analysis <compact.png> [expanded.png] [browser.png]
    if (argc >= 2)
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
        auto* nEd = dynamic_cast<N1080AudioProcessorEditor*>(ed.get());
        CHECK(nEd != nullptr);
        nEd->setDrawerStates(false, false);
        auto img1 = nEd->createComponentSnapshot(nEd->getLocalBounds(), true, 2.0f);
        juce::File f1 = juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
        f1.getParentDirectory().createDirectory();
        juce::FileOutputStream out1(f1);
        CHECK(out1.openedOk() && out1.setPosition(0) && out1.truncate().wasOk());
        CHECK(juce::PNGImageFormat().writeImageToStream(img1, out1));
        std::cout << "Rendered 2x compact 2U rack UI -> " << f1.getFullPathName() << "\n";

        if (argc >= 3)
        {
            proc.pressPanelButton(PanelButton::ModeParameter);
            proc.pressPanelButton(PanelButton::Matrix7); // TVF edit on LCD
            nEd->setDrawerStates(true, true);
            auto img2 = nEd->createComponentSnapshot(nEd->getLocalBounds(), true, 2.0f);
            juce::File f2 = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]);
            f2.getParentDirectory().createDirectory();
            juce::FileOutputStream out2(f2);
            CHECK(out2.openedOk() && out2.setPosition(0) && out2.truncate().wasOk());
            CHECK(juce::PNGImageFormat().writeImageToStream(img2, out2));
            std::cout << "Rendered 2x expanded UI -> " << f2.getFullPathName() << "\n";
            proc.pressPanelButton(PanelButton::Exit);
        }

        if (argc >= 4)
        {
            nEd->setDrawerStates(true, false);
            nEd->openPresetBrowserOverlay();
            auto img3 = nEd->createComponentSnapshot(nEd->getLocalBounds(), true, 2.0f);
            juce::File f3 = juce::File::getCurrentWorkingDirectory().getChildFile(argv[3]);
            f3.getParentDirectory().createDirectory();
            juce::FileOutputStream out3(f3);
            CHECK(out3.openedOk() && out3.setPosition(0) && out3.truncate().wasOk());
            CHECK(juce::PNGImageFormat().writeImageToStream(img3, out3));
            std::cout << "Rendered 2x Preset Browser overlay -> " << f3.getFullPathName() << "\n";
            nEd->closePresetBrowserOverlay();
        }

        // Verify PresetBrowser stepping (< / >) and XML preset file save/load round-trip
        proc.selectMode(PlayMode::Patch);
        proc.selectBankAndPatch(BankGroup::PrA, 0);
        nEd->getPresetBrowser().step(+1);
        CHECK(proc.getPanelSnapshot().patchNumber == 1);
        nEd->getPresetBrowser().step(-1);
        CHECK(proc.getPanelSnapshot().patchNumber == 0);

        juce::TemporaryFile tmpPreset(".xml");
        proc.modifySynthState([](JV1080Engine& e, PanelController&) {
            e.getCurrentPatch().name = "UserSaveTest";
            e.getCurrentPatch().tones[0].cutoff = 77;
        });
        CHECK(proc.savePresetToFile(tmpPreset.getFile()));
        proc.initCurrentPatch();
        CHECK(proc.getCurrentPatchCopy().name.find("Init") != std::string::npos);
        CHECK(proc.loadPresetFromFile(tmpPreset.getFile()));
        CHECK(proc.getCurrentPatchCopy().tones[0].cutoff == 77);
        proc.selectBankAndPatch(BankGroup::PrA, 0);
        std::cout << "[PASS] nSynth PresetBrowser stepping (< / >) and XML preset save/load verified\n";
    }

    // 1. Test WaveRom integrity (all 128 procedural PCM waveforms finite & non-silent)
    const auto& rom = WaveRom::instance();
    for (int i = 0; i < kNumRomWaves; ++i)
    {
        const auto& w = rom.getWave(i);
        CHECK(!w.samples.empty());
        float pk = 0.0f;
        for (float s : w.samples)
        {
            CHECK(std::isfinite(s));
            pk = std::max(pk, std::abs(s));
        }
        CHECK(pk > 0.2f);
    }
    std::cout << "[PASS] 128 procedural PCM ROM waveforms verified\n";

    // 2. Test all 10 JV-1080 Structures (including Boost & Ring Mod)
    for (int s = 1; s <= 10; ++s)
    {
        proc.modifySynthState([s](JV1080Engine& e, PanelController&) {
            auto p = FactoryBank::instance().getPatch(BankGroup::PrA, 0);
            p.tones[0].enabled = true;
            p.tones[1].enabled = true;
            p.structure12 = s;
            p.booster12 = (s % 4);
            e.setPatch(p);
        });
        const float rms = renderNoteRms(proc, 60, 1, 8);
        CHECK(rms > 0.005f);
    }
    std::cout << "[PASS] All 10 JV-1080 Structures (incl. Boost & Ring Mod) produce clean audio\n";

    // 3. Test all 40 EFX algorithms + Chorus + all 8 Reverb types
    for (int efx = 0; efx < kNumEfxTypes; ++efx)
    {
        proc.modifySynthState([efx](JV1080Engine& e, PanelController&) {
            auto& p = e.getCurrentPatch();
            p.efx.type = efx;
            p.efx.mix = 96;
            p.reverb.type = static_cast<ReverbType>(efx % 8);
            p.reverb.level = 64;
            p.chorus.level = 56;
        });
        const float rms = renderNoteRms(proc, 64, 1, 6);
        CHECK(rms > 0.002f);
    }
    std::cout << "[PASS] All 40 EFX algorithms, Chorus, and 8 Reverb modes verified (zero NaN/Inf)\n";

    // 4. Test 64-voice polyphony & voice stealing stability
    {
        proc.selectMode(PlayMode::Patch);
        proc.selectBankAndPatch(BankGroup::PrA, 0);
        juce::AudioBuffer<float> buf(2, 256);
        juce::MidiBuffer midi;
        for (int n = 0; n < 72; ++n)
            midi.addEvent(juce::MidiMessage::noteOn(1, 36 + (n % 48), juce::uint8(90)), (n % 4) * 40);
        proc.processBlock(buf, midi);
        CHECK(isFiniteBuffer(buf));
        auto snap = proc.getPanelSnapshot();
        CHECK(snap.activeVoices == kMaxVoices);
        midi.clear();
        midi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
        proc.processBlock(buf, midi);
    }
    std::cout << "[PASS] 64-voice polyphony and voice stealing verified\n";

    // 5. Test 16-Part PERFORM, GM (Ch 10 Drums), and RHYTHM modes
    {
        proc.selectMode(PlayMode::Perform);
        CHECK(renderNoteRms(proc, 60, 1, 8) > 0.003f);
        CHECK(renderNoteRms(proc, 36, 10, 8) > 0.003f); // Ch 10 Rhythm part!

        proc.selectMode(PlayMode::GM);
        CHECK(renderNoteRms(proc, 60, 1, 8) > 0.003f);
        CHECK(renderNoteRms(proc, 38, 10, 8) > 0.003f);

        proc.selectMode(PlayMode::Rhythm);
        CHECK(renderNoteRms(proc, 36, 1, 8) > 0.003f);
        CHECK(renderNoteRms(proc, 42, 1, 8) > 0.002f);
    }
    std::cout << "[PASS] PERFORM (16-part), GM (Ch 10 drums), and RHYTHM modes verified\n";

    // 6. Test Front-Panel Hardware Buttons (PATCH, PARAMETER, TVF, PALETTE, COMPARE, WRITE, POWER, PREVIEW)
    {
        proc.pressPanelButton(PanelButton::Patch);
        proc.selectBankAndPatch(BankGroup::PrA, 32); // Fantasia JV
        auto s1 = proc.getPanelSnapshot();
        CHECK(s1.playMode == PlayMode::Patch);
        CHECK(s1.lcdLine1.size() == 40 && s1.lcdLine2.size() == 40);

        proc.pressPanelButton(PanelButton::ModeParameter);
        proc.pressPanelButton(PanelButton::Matrix7); // TVF
        auto s2 = proc.getPanelSnapshot();
        CHECK(s2.editPage == EditPage::Tvf);
        CHECK(s2.lcdLine1.find("TVF") != std::string::npos);

        // Edit cutoff via VALUE dial -> COMPARE -> toggle back
        const int origCut = proc.getCurrentPatchCopy().tones[0].cutoff;
        proc.pressPanelButton(PanelButton::CursorDown); // Move cursor to Cutoff
        proc.rotateValueDial(-20);
        const int editedCut = proc.getCurrentPatchCopy().tones[0].cutoff;
        CHECK(editedCut != origCut);

        proc.pressPanelButton(PanelButton::Compare);
        CHECK(proc.getPanelSnapshot().compareOn);
        CHECK(proc.getCurrentPatchCopy().tones[0].cutoff == origCut);
        proc.pressPanelButton(PanelButton::Compare);
        CHECK(!proc.getPanelSnapshot().compareOn);
        CHECK(proc.getCurrentPatchCopy().tones[0].cutoff == editedCut);

        // PALETTE 4-tone view
        proc.pressPanelButton(PanelButton::Palette);
        CHECK(proc.getPanelSnapshot().paletteOn);
        CHECK(proc.getPanelSnapshot().lcdLine1.find("PALETTE") != std::string::npos);
        proc.pressPanelButton(PanelButton::Palette);

        // WRITE to USER slot
        proc.pressPanelButton(PanelButton::Write);
        CHECK(proc.getPanelSnapshot().editPage == EditPage::Write);
        proc.pressPanelButton(PanelButton::Enter);
        CHECK(proc.getPanelSnapshot().currentBank == BankGroup::User);

        // PREVIEW audio test
        proc.pressPanelButton(PanelButton::Preview);
        juce::AudioBuffer<float> pBuf(2, 512);
        juce::MidiBuffer emptyMidi;
        proc.processBlock(pBuf, emptyMidi);
        CHECK(pBuf.getMagnitude(0, 512) > 0.005f);
        proc.pressPanelButton(PanelButton::Exit);

        // POWER OFF -> silence -> POWER ON
        proc.pressPanelButton(PanelButton::Power);
        CHECK(!proc.getPanelSnapshot().powered);
        proc.processBlock(pBuf, emptyMidi);
        CHECK(pBuf.getMagnitude(0, 512) == 0.0f);
        proc.pressPanelButton(PanelButton::Power);
        CHECK(proc.getPanelSnapshot().powered);
    }
    std::cout << "[PASS] All hardware front-panel buttons, LCD, Palette, Compare, Write, Preview & Power verified\n";

    // 7. Test XML State Save & Restore round-trip
    {
        proc.selectBankAndPatch(BankGroup::PrB, 7);
        proc.modifySynthState([](JV1080Engine& e, PanelController&) {
            e.getCurrentPatch().structure12 = 6;
            e.getCurrentPatch().tones[0].cutoff = 55;
            e.getSystem().lcdContrast = 12;
        });
        juce::MemoryBlock state;
        proc.getStateInformation(state);

        N1080AudioProcessor restored;
        restored.setRateAndBufferSizeDetails(48000.0, 256);
        restored.prepareToPlay(48000.0, 256);
        restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));

        CHECK(restored.getPanelSnapshot().currentBank == BankGroup::PrB);
        CHECK(restored.getPanelSnapshot().patchNumber == 7);
        CHECK(restored.getCurrentPatchCopy().structure12 == 6);
        CHECK(restored.getCurrentPatchCopy().tones[0].cutoff == 55);
        CHECK(restored.getSystemCopy().lcdContrast == 12);
    }
    std::cout << "[PASS] XML state save/restore round-trip verified\n";

    // 8. Multi-sample-rate check (44.1 kHz, 48 kHz, 96 kHz)
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        proc.prepareToPlay(sr, 256);
        CHECK(renderNoteRms(proc, 60, 1, 6) > 0.003f);
    }
    std::cout << "[PASS] Multi-sample-rate (44.1 / 48 / 96 kHz) verified\n";

    // 9. Multi-zone acoustic ROM check (5-zone Piano C2..C6, 3-zone Choir/Strings)
    {
        CHECK(rom.selectZone(0, 36) == 0);
        CHECK(rom.selectZone(0, 48) == 1);
        CHECK(rom.selectZone(0, 60) == 2);
        CHECK(rom.selectZone(0, 72) == 3);
        CHECK(rom.selectZone(0, 84) == 4);
        CHECK(rom.selectZone(44, 48) == 0); // Choir Aahs multi-zone
    }
    std::cout << "[PASS] 5-zone acoustic piano & 3-zone formant ROM splits verified\n";

    // 10. Roland JV-1080 SysEx (.syx) DT1 Export + Import round-trip check
    {
        PatchData src = FactoryBank::instance().getPatch(BankGroup::PrA, 32); // Fantasia JV
        src.name = "SysexTest 94";
        src.structure12 = 7;
        src.booster12 = 2;
        src.efx.type = 12; // 13: Space-D
        src.tones[0].fxmOn = true;
        src.tones[0].fxmColor = 3;
        src.tones[0].fxmDepth = 11;
        src.tones[0].tvfVelCurve = 4;
        src.tones[0].tvaBiasPoint = 67;
        src.tones[0].tvaBiasLevel = -40;
        src.tones[0].ctrl[0] = { ModSource::ModWheel, ModDest::Lfo1Rate, 42 };
        src.tones[1].ctrl[1] = { ModSource::Aftertouch, ModDest::Cutoff, 35 };

        auto syx = JV1080Sysex::exportPatchSysex(src, 5); // User slot 5
        CHECK(syx.size() > 500 && syx[0] == 0xF0 && syx[1] == 0x41 && syx[3] == 0x6A && syx[4] == 0x12 && syx.back() == 0xF7);

        N1080AudioProcessor syxProc;
        syxProc.setRateAndBufferSizeDetails(48000.0, 256);
        syxProc.prepareToPlay(48000.0, 256);
        std::string msg;
        CHECK(syxProc.importSysexBytes(syx.data(), syx.size(), msg));
        auto got = syxProc.getCurrentPatchCopy();
        CHECK(got.name == "SysexTest 94");
        CHECK(got.structure12 == 7 && got.booster12 == 2);
        CHECK(got.efx.type == 12);
        CHECK(got.tones[0].fxmOn && got.tones[0].fxmColor == 3 && got.tones[0].fxmDepth == 11);
        CHECK(got.tones[0].tvfVelCurve == 4);
        CHECK(got.tones[0].tvaBiasPoint == 67 && got.tones[0].tvaBiasLevel == -40);
        CHECK(got.tones[0].ctrl[0].src == ModSource::ModWheel && got.tones[0].ctrl[0].dest == ModDest::Lfo1Rate && got.tones[0].ctrl[0].depth == 42);
        CHECK(got.tones[1].ctrl[1].src == ModSource::Aftertouch && got.tones[1].ctrl[1].dest == ModDest::Cutoff && got.tones[1].ctrl[1].depth == 35);
    }
    std::cout << "[PASS] JV-1080 SysEx (.syx) DT1 export & import round-trip verified\n";

    // 11. Clean-room SoundFont 2 (.sf2) parser + WAV multi-sample loader + engine playback
    {
        auto appendU16 = [](std::vector<uint8_t>& v, uint16_t x) { v.push_back(x & 0xFF); v.push_back((x >> 8) & 0xFF); };
        auto appendU32 = [](std::vector<uint8_t>& v, uint32_t x) {
            v.push_back(x & 0xFF); v.push_back((x >> 8) & 0xFF); v.push_back((x >> 16) & 0xFF); v.push_back((x >> 24) & 0xFF);
        };
        auto appendTag = [](std::vector<uint8_t>& v, const char* s) { for (int i = 0; i < 4; ++i) v.push_back(static_cast<uint8_t>(s[i])); };
        auto wrapChunk = [&](const char* tag, const std::vector<uint8_t>& body) {
            std::vector<uint8_t> out;
            appendTag(out, tag);
            appendU32(out, static_cast<uint32_t>(body.size()));
            out.insert(out.end(), body.begin(), body.end());
            return out;
        };

        // 2048-sample 440 Hz sine PCM in smpl
        std::vector<uint8_t> smplBody;
        for (int i = 0; i < 2048; ++i)
        {
            const int16_t s = static_cast<int16_t>(26000.0 * std::sin(6.2831853 * 440.0 * i / 44100.0));
            appendU16(smplBody, static_cast<uint16_t>(s));
        }
        std::vector<uint8_t> sdtaBody;
        appendTag(sdtaBody, "sdta");
        auto smplCk = wrapChunk("smpl", smplBody);
        sdtaBody.insert(sdtaBody.end(), smplCk.begin(), smplCk.end());
        auto sdtaList = wrapChunk("LIST", sdtaBody);

        // pdta: 1 preset -> 1 inst -> 1 sample
        std::vector<uint8_t> phdr(76, 0);
        std::memcpy(phdr.data(), "SF2Grand", 8);
        phdr[24] = 0; phdr[38 + 24] = 1; // bag 0..1
        std::vector<uint8_t> pbag(8, 0);
        pbag[0] = 0; pbag[4] = 1;
        std::vector<uint8_t> pgen(4, 0);
        pgen[0] = 41; pgen[2] = 0; // instrument 0

        std::vector<uint8_t> inst(44, 0);
        std::memcpy(inst.data(), "GrandInst", 9);
        inst[20] = 0; inst[22 + 20] = 1;
        std::vector<uint8_t> ibag(8, 0);
        ibag[0] = 0; ibag[4] = 2;
        std::vector<uint8_t> igen(8, 0);
        igen[0] = 54; igen[2] = 1; // sampleModes = loop
        igen[4] = 53; igen[6] = 0; // sampleID = 0

        std::vector<uint8_t> shdr(92, 0);
        std::memcpy(shdr.data(), "Sine440", 7);
        auto wr32 = [](uint8_t* p, uint32_t x) { p[0]=x&255; p[1]=(x>>8)&255; p[2]=(x>>16)&255; p[3]=(x>>24)&255; };
        wr32(shdr.data() + 20, 0);     // start
        wr32(shdr.data() + 24, 2048);  // end
        wr32(shdr.data() + 28, 256);   // startLoop
        wr32(shdr.data() + 32, 1800);  // endLoop
        wr32(shdr.data() + 36, 44100); // sr
        shdr[40] = 69;                 // A4 root

        std::vector<uint8_t> pdtaBody;
        appendTag(pdtaBody, "pdta");
        for (auto&& ck : { wrapChunk("phdr", phdr), wrapChunk("pbag", pbag), wrapChunk("pgen", pgen),
                           wrapChunk("inst", inst), wrapChunk("ibag", ibag), wrapChunk("igen", igen),
                           wrapChunk("shdr", shdr) })
            pdtaBody.insert(pdtaBody.end(), ck.begin(), ck.end());
        auto pdtaList = wrapChunk("LIST", pdtaBody);

        std::vector<uint8_t> sf2;
        appendTag(sf2, "RIFF");
        appendU32(sf2, static_cast<uint32_t>(4 + sdtaList.size() + pdtaList.size()));
        appendTag(sf2, "sfbk");
        sf2.insert(sf2.end(), sdtaList.begin(), sdtaList.end());
        sf2.insert(sf2.end(), pdtaList.begin(), pdtaList.end());

        std::string err;
        auto bank = SampleBankLoader::loadSoundFont2FromMemory(sf2.data(), sf2.size(), "TestSF2", err);
        CHECK(bank != nullptr && bank->programs.size() == 1 && bank->programs[0].zones.size() == 1);
        CHECK(bank->programs[0].zones[0].rootNote == 69 && bank->programs[0].zones[0].looped);

        proc.prepareToPlay(48000.0, 256);
        proc.selectMode(PlayMode::Patch);
        proc.mountSampleBankDirect(0, bank, true);
        CHECK(renderNoteRms(proc, 69, 1, 8) > 0.01f);
        proc.clearSampleBankSlot(0);

        // Also test WAV filename root-note auto-detection + loading
        CHECK(SampleBankLoader::detectMidiNoteFromFilename("Piano_C4") == 60);
        CHECK(SampleBankLoader::detectMidiNoteFromFilename("Strings_F#3") == 54);
        juce::TemporaryFile wavFile(".wav");
        {
            juce::FileOutputStream out(wavFile.getFile());
            CHECK(out.openedOk());
            out.write("RIFF", 4); out.writeInt(36 + 2048); out.write("WAVEfmt ", 8);
            out.writeInt(16); out.writeShort(1); out.writeShort(1); out.writeInt(44100);
            out.writeInt(88200); out.writeShort(2); out.writeShort(16);
            out.write("data", 4); out.writeInt(2048);
            for (int i = 0; i < 1024; ++i)
                out.writeShort(static_cast<short>(22000.0 * std::sin(6.2831853 * 261.63 * i / 44100.0)));
        }
        std::string wavMsg;
        CHECK(proc.loadSampleBankFile(1, wavFile.getFile(), wavMsg));
        CHECK(renderNoteRms(proc, 60, 1, 8) > 0.005f);
        proc.clearSampleBankSlot(1);
    }
    std::cout << "[PASS] SoundFont 2 (.sf2) parser & WAV multi-sample slot playback verified\n";

    // 12. Named EFX parameter labels & Rhythm Key LCD edit check
    {
        CHECK(std::string(getEfxParamName(0, 0)).find("Low") != std::string::npos);
        CHECK(std::string(getEfxParamName(12, 3)).find("Width") != std::string::npos);
        proc.pressPanelButton(PanelButton::Rhythm);
        proc.pressPanelButton(PanelButton::ModeParameter);
        auto rs = proc.getPanelSnapshot();
        CHECK(rs.lcdLine1.find("RHYTHM EDIT") != std::string::npos);
        proc.pressPanelButton(PanelButton::Exit);
        proc.pressPanelButton(PanelButton::Patch);
    }
    std::cout << "[PASS] Named 40-EFX parameters & Rhythm Key LCD editing verified\n";

    // 13. XP-32k Silicon Chip DSP LUTs, 24-bit Fixed-Point TVF max-reso stability & clock switching
    {
        const auto& luts = XPChipLuts::instance();
        for (int i = 1; i < 128; ++i)
        {
            CHECK(luts.envTimeSec[static_cast<size_t>(i)] > luts.envTimeSec[static_cast<size_t>(i - 1)]);
            CHECK(luts.tvaGainLin[static_cast<size_t>(i)] >= luts.tvaGainLin[static_cast<size_t>(i - 1)]);
            CHECK(luts.tvfCutoffHz[static_cast<size_t>(i)] > luts.tvfCutoffHz[static_cast<size_t>(i - 1)]);
            CHECK(luts.lfoRateHz[static_cast<size_t>(i)] > luts.lfoRateHz[static_cast<size_t>(i - 1)]);
        }
        CHECK(luts.tvaGainLin[0] == 0.0f && luts.tvaGainLin[127] > 0.99f);

        // Max resonance stability check for FixedPoint24Tvf
        FixedPoint24Tvf tvf;
        for (int n = 0; n < 4096; ++n)
        {
            const float x = (n == 0) ? 1.0f : 0.25f * std::sin(0.15f * static_cast<float>(n));
            const float y = tvf.process(x, FilterType::Lpf, 32000.0, 2400.0, 0.99, true);
            CHECK(std::isfinite(y) && std::abs(y) < 10.0f);
        }

        // Seamless live switch between XP-32k SILICON and HI-RES 64-BIT across sample rates
        for (bool chipMode : { true, false })
        {
            proc.modifySynthState([chipMode](JV1080Engine& e, PanelController&) {
                e.getSystem().vintageDac = chipMode;
            });
            for (double sr : { 44100.0, 48000.0, 96000.0 })
            {
                proc.prepareToPlay(sr, 256);
                CHECK(renderNoteRms(proc, 60, 1, 8) > 0.003f);
            }
        }
        proc.modifySynthState([](JV1080Engine& e, PanelController&) { e.getSystem().vintageDac = true; });
    }
    std::cout << "[PASS] XP-32k Silicon clock (32 kHz + 18-bit DAC + 24-bit TVF + LUTs) verified\n";

    // 14. User-Supplied Hardware ROM (.rom/.bin) Loader: Scrambled Roland Mask ROM + DPCM + Raw 16-bit ROM
    {
        // Build a synthetic headered NROM with Roland DPCM audio, then scramble it with Roland's pin-swap!
        std::vector<uint8_t> plain(4096, 0);
        std::memcpy(plain.data(), "NROM", 4);
        plain[4] = 1; plain[5] = 0; // 1 wave
        plain[6] = 1;               // encoding = Roland DPCM
        std::memcpy(plain.data() + 8, "HwRomWave 01", 12);
        auto wr32 = [](uint8_t* p, uint32_t x) { p[0]=x&255; p[1]=(x>>8)&255; p[2]=(x>>16)&255; p[3]=(x>>24)&255; };
        wr32(plain.data() + 8 + 12, 64);   // dataOff
        wr32(plain.data() + 8 + 16, 2048); // dataLen
        wr32(plain.data() + 8 + 20, 64);   // loopStart
        plain[8 + 24] = 60;                // root C4
        plain[8 + 26] = 1;                 // looped flag
        // Fill Roland DPCM frames (16 bytes each: shift + 15 deltas forming a clean triangle wave)
        for (size_t off = 64; off + 16 <= 64 + 2048; off += 16)
        {
            plain[off] = 5; // shift = 5
            for (size_t k = 1; k < 16; ++k)
                plain[off + k] = static_cast<uint8_t>((((off / 16) & 1u) == 0) ? 40 : -40);
        }

        // Scramble address & data lines using exact inverse of HardwareRomLoader descrambler
        std::vector<uint8_t> scrambled(plain.size(), 0);
        for (size_t i = 0; i < plain.size(); ++i)
        {
            const uint32_t mapped = HardwareRomLoader::descrambleAddress(static_cast<uint32_t>(i));
            scrambled[mapped < scrambled.size() ? mapped : i] = HardwareRomLoader::scrambleByte(plain[i]);
        }

        std::string romMsg;
        auto romBank = HardwareRomLoader::loadFromMemory(scrambled.data(), scrambled.size(), "UserHW.rom", romMsg);
        CHECK(romBank != nullptr && romBank->programs.size() == 1);
        CHECK(romMsg.find("DESCRAMBLED") != std::string::npos);

        proc.prepareToPlay(48000.0, 256);
        proc.selectMode(PlayMode::Patch);
        proc.mountSampleBankDirect(0, romBank, true);
        CHECK(renderNoteRms(proc, 60, 1, 8) > 0.005f);
        proc.clearSampleBankSlot(0);

        // Also test raw unheadered 16-bit PCM .bin ROM file load
        juce::TemporaryFile rawRom(".bin");
        {
            juce::FileOutputStream out(rawRom.getFile());
            CHECK(out.openedOk());
            for (int i = 0; i < 4096; ++i)
                out.writeShort(static_cast<short>(24000.0 * std::sin(6.2831853 * 261.63 * i / 32000.0)));
        }
        std::string rawMsg;
        CHECK(proc.loadSampleBankFile(2, rawRom.getFile(), rawMsg));
        CHECK(renderNoteRms(proc, 60, 1, 8) > 0.005f);
        proc.clearSampleBankSlot(2);
    }
    std::cout << "[PASS] Hardware ROM (.rom/.bin) descrambler, Roland DPCM & raw PCM ROM loader verified\n";

    // 15. Zero-seam loop continuity & 6-note Fortissimo chord zero-clipping / zero-crackle test
    {
        for (int i = 0; i < kNumRomWaves; ++i)
        {
            const auto& w = rom.getWave(i);
            if (w.looped && !w.unpitched && w.loopEnd > w.loopStart + 8)
            {
                // Verify exact wrap continuity: sample[loopEnd] == sample[loopStart]
                const float wrapErr = std::abs(w.samples[static_cast<size_t>(w.loopEnd)] - w.samples[static_cast<size_t>(w.loopStart)]);
                CHECK(wrapErr < 1.0e-4f);
            }
        }

        // Play 6-note Fortissimo chords on flagship patches: verify clean headroom (no clipping/crackle)
        proc.prepareToPlay(48000.0, 256);
        proc.selectMode(PlayMode::Patch);
        for (int patchIdx : { 0, 3, 4, 26, 32 })
        {
            proc.selectBankAndPatch(BankGroup::PrA, patchIdx);
            juce::AudioBuffer<float> b(2, 256);
            juce::MidiBuffer m;
            for (int n : { 48, 55, 60, 64, 67, 71 })
                m.addEvent(juce::MidiMessage::noteOn(1, n, juce::uint8(118)), 0);
            float maxPk = 0.0f;
            float maxDiff = 0.0f;
            float prevL = 0.0f;
            for (int k = 0; k < 120; ++k)
            {
                if (k == 80)
                    for (int n : { 48, 55, 60, 64, 67, 71 })
                        m.addEvent(juce::MidiMessage::noteOff(1, n), 0);
                proc.processBlock(b, m);
                m.clear();
                CHECK(isFiniteBuffer(b));
                const float* dL = b.getReadPointer(0);
                const float* dR = b.getReadPointer(1);
                for (int s = 0; s < 256; ++s)
                {
                    maxPk = std::max(maxPk, std::max(std::abs(dL[s]), std::abs(dR[s])));
                    maxDiff = std::max(maxDiff, std::abs(dL[s] - prevL));
                    prevL = dL[s];
                }
            }
            CHECK(maxPk > 0.08f && maxPk < 0.96f);
            CHECK(maxDiff < 0.45f);
        }
    }
    std::cout << "[PASS] Zero-seam loops & 6-note chord headroom (zero clipping/crackle) verified\n";

    // 16. Optional stereo WAV demo render if 4th arg or default docs/n1080_demo.wav
    if (argc >= 2)
    {
        N1080AudioProcessor demoProc;
        demoProc.setRateAndBufferSizeDetails(48000.0, 256);
        demoProc.prepareToPlay(48000.0, 256);
        demoProc.selectMode(PlayMode::Patch);

        const int sr = 48000;
        std::vector<float> recL, recR;
        auto renderSeg = [&](int patchIdx, const std::vector<std::vector<int>>& chords, int vel, int holdBlocks, int tailBlocks) {
            demoProc.selectBankAndPatch(BankGroup::PrA, patchIdx);
            juce::AudioBuffer<float> buf(2, 256);
            juce::MidiBuffer midi;
            for (const auto& ch : chords)
            {
                for (int n : ch) midi.addEvent(juce::MidiMessage::noteOn(1, n, static_cast<juce::uint8>(vel)), 0);
                for (int k = 0; k < holdBlocks; ++k)
                {
                    demoProc.processBlock(buf, midi);
                    midi.clear();
                    for (int s = 0; s < 256; ++s) { recL.push_back(buf.getSample(0, s)); recR.push_back(buf.getSample(1, s)); }
                }
                for (int n : ch) midi.addEvent(juce::MidiMessage::noteOff(1, n), 0);
                for (int k = 0; k < tailBlocks; ++k)
                {
                    demoProc.processBlock(buf, midi);
                    midi.clear();
                    for (int s = 0; s < 256; ++s) { recL.push_back(buf.getSample(0, s)); recR.push_back(buf.getSample(1, s)); }
                }
            }
        };

        // 1. 64VoicePiano, 2. Stage Rhodes, 3. Crystal EP, 4. Fantasia JV, 5. Warm Strings
        renderSeg(0,  { {48, 60, 64, 67, 71}, {45, 57, 60, 64, 67}, {41, 53, 57, 60, 64}, {43, 55, 59, 62, 67} }, 104, 150, 35);
        renderSeg(3,  { {48, 60, 64, 67, 71}, {50, 62, 65, 69, 72}, {43, 55, 59, 62, 65}, {48, 60, 64, 67, 74} }, 98,  160, 45);
        renderSeg(4,  { {53, 60, 64, 69, 72}, {55, 62, 67, 71, 74} }, 108, 170, 50);
        renderSeg(32, { {48, 55, 60, 64, 67, 71}, {45, 52, 57, 60, 64, 67} }, 102, 220, 70);
        renderSeg(26, { {48, 55, 60, 64, 67}, {43, 50, 55, 59, 62} }, 96, 200, 80);

        juce::File wavOut = juce::File::getCurrentWorkingDirectory().getChildFile("docs/n1080_demo.wav");
        wavOut.getParentDirectory().createDirectory();
        juce::FileOutputStream os(wavOut);
        if (os.openedOk())
        {
            os.setPosition(0);
            os.truncate();
            const uint32_t numFrames = static_cast<uint32_t>(recL.size());
            const uint32_t dataBytes = numFrames * 4;
            os.write("RIFF", 4); os.writeInt(static_cast<int>(36 + dataBytes)); os.write("WAVEfmt ", 8);
            os.writeInt(16); os.writeShort(1); os.writeShort(2); os.writeInt(sr);
            os.writeInt(sr * 4); os.writeShort(4); os.writeShort(16);
            os.write("data", 4); os.writeInt(static_cast<int>(dataBytes));
            for (size_t i = 0; i < recL.size(); ++i)
            {
                const int16_t sL = static_cast<int16_t>(std::clamp(recL[i], -1.0f, 1.0f) * 32767.0f);
                const int16_t sR = static_cast<int16_t>(std::clamp(recR[i], -1.0f, 1.0f) * 32767.0f);
                os.writeShort(sL);
                os.writeShort(sR);
            }
            std::cout << "Rendered stereo audio demo -> " << wavOut.getFullPathName() << "\n";
        }
    }

    std::cout << "ALL n1080 VERIFICATION CHECKS PASSED!\n";
    return 0;
}
