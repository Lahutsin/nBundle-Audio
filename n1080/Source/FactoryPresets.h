#pragma once

#include "JV1080Model.h"
#include <array>
#include <string>
#include <vector>

namespace n1080
{

class FactoryBank
{
public:
    static const FactoryBank& instance()
    {
        static const FactoryBank fb;
        return fb;
    }

    const PatchData& getPatch(BankGroup bank, int index) const noexcept
    {
        const int idx = std::clamp(index, 0, 127);
        switch (bank)
        {
            case BankGroup::PrA:  return prA_[static_cast<size_t>(idx)];
            case BankGroup::PrB:  return prB_[static_cast<size_t>(idx)];
            case BankGroup::PrC:  return prC_[static_cast<size_t>(idx)];
            case BankGroup::GM:   return gm_[static_cast<size_t>(idx)];
            case BankGroup::ExpA: return expA_[static_cast<size_t>(idx % 32)];
            case BankGroup::ExpB: return expB_[static_cast<size_t>(idx % 32)];
            case BankGroup::ExpC: return expC_[static_cast<size_t>(idx % 32)];
            case BankGroup::ExpD: return expD_[static_cast<size_t>(idx % 32)];
            case BankGroup::User:
            default:              return prA_[static_cast<size_t>(idx)];
        }
    }

    int getBankSize(BankGroup bank) const noexcept
    {
        switch (bank)
        {
            case BankGroup::ExpA:
            case BankGroup::ExpB:
            case BankGroup::ExpC:
            case BankGroup::ExpD: return 32;
            default: return 128;
        }
    }

    const PerformanceData& getPerformance(int index) const noexcept
    {
        return performances_[static_cast<size_t>(std::clamp(index, 0, 15))];
    }

    const RhythmSetData& getRhythmSet(int index) const noexcept
    {
        return rhythmSets_[static_cast<size_t>(std::clamp(index, 0, 7))];
    }

    static PatchData makeInitPatch()
    {
        PatchData p;
        p.name = "Init Patch  ";
        p.category = "SYN";
        for (int t = 0; t < kNumTones; ++t)
        {
            p.tones[static_cast<size_t>(t)] = ToneParams{};
            p.tones[static_cast<size_t>(t)].enabled = (t == 0);
            p.tones[static_cast<size_t>(t)].waveIndex = 64; // JP-8 Saw
        }
        return p;
    }

private:
    std::array<PatchData, 128> prA_;
    std::array<PatchData, 128> prB_;
    std::array<PatchData, 128> prC_;
    std::array<PatchData, 128> gm_;
    std::array<PatchData, 32>  expA_;
    std::array<PatchData, 32>  expB_;
    std::array<PatchData, 32>  expC_;
    std::array<PatchData, 32>  expD_;
    std::array<PerformanceData, 16> performances_;
    std::array<RhythmSetData, 8> rhythmSets_;

    static std::string pad12(const std::string& s)
    {
        std::string out = s.substr(0, 12);
        while (out.size() < 12) out.push_back(' ');
        return out;
    }

    // Helper to build rich 2..4 tone layered JV-1080 patches concisely
    static PatchData makePatch(const std::string& name, const std::string& cat,
                               int w1, int w2, int w3, int w4,
                               int cutoff, int reso,
                               int att, int dec, int sus, int rel,
                               int efxType, int efxMix, int choLvl, int revLvl,
                               int s12 = 1, int s34 = 1, int boost12 = 0,
                               int detune2 = 6, int oct3 = 0, int panSpread = 22)
    {
        PatchData p;
        p.name = pad12(name);
        p.category = cat;
        p.structure12 = s12;
        p.structure34 = s34;
        p.booster12 = boost12;
        p.efx.type = std::clamp(efxType, 0, kNumEfxTypes - 1);
        p.efx.mix = efxMix;
        p.chorus.level = choLvl;
        p.reverb.level = revLvl;
        p.reverb.type = (revLvl > 60) ? ReverbType::Hall2 : ReverbType::Hall1;

        const std::array<int, 4> ws = { w1, w2, w3, w4 };
        for (int t = 0; t < 4; ++t)
        {
            auto& tn = p.tones[static_cast<size_t>(t)];
            tn.enabled = (ws[static_cast<size_t>(t)] >= 0);
            tn.waveIndex = std::clamp(ws[static_cast<size_t>(t)], 0, 127);
            tn.cutoff = std::clamp(cutoff + (t == 1 ? -6 : (t == 2 ? 8 : 0)), 12, 127);
            tn.resonance = reso;
            tn.tvaEnv = { att, dec, std::min(127, dec + 24), rel, 127, std::max(sus, 88), sus, 0 };
            tn.tvfEnv = { att, std::max(36, dec), std::min(127, dec + 30), rel, 127, 104, std::max(56, sus), 0 };
            tn.tvfEnvDepth = (cutoff < 96) ? 28 : 12;
            tn.level = (t == 0) ? 112 : (t == 1 ? 96 : (t == 2 ? 82 : 76));
            tn.pan = (t == 0) ? -panSpread : (t == 1 ? panSpread : (t == 2 ? -panSpread / 2 : panSpread / 2));
            if (t == 1) tn.fineTune = detune2;
            if (t == 0) tn.fineTune = -detune2 / 2;
            if (t == 2) tn.coarseTune = oct3 * 12;
            if (t == 3) { tn.fineTune = -detune2; tn.coarseTune = (oct3 != 0) ? -oct3 * 12 : 0; }
            tn.chorusSend = choLvl;
            tn.reverbSend = revLvl;
        }
        return p;
    }

    FactoryBank()
    {
        buildPresetA();
        buildPresetB();
        buildPresetC();
        buildGeneralMidi();
        buildExpansions();
        buildRhythmSets();
        buildPerformances();
    }

    void buildPresetA()
    {
        // Iconic JV-1080 PR-A archetypes — tuned directly against real hardware audio!
        // Note: Piano/EP/Pluck PCMs already have full 2.2-3.2s physical string decay, so TVA sustain stays open
        // while held and damps smoothly on note-off via Release (rel = 44..54)!
        std::vector<PatchData> seeds = {
            // 001: 64VoicePiano (Sparkling 5-zone acoustic grand, full singing sustain while held, clean Hall1)
            makePatch("64VoicePiano", "PNO", 0, 1, -1, -1, 124, 2,  0, 96, 86, 46, 0,  22, 12, 48, 1, 1, 0, 2,  0, 24),
            // 002: Bright Grand (Sparkling pop grand)
            makePatch("Bright Grand", "PNO", 1, 0, -1, -1, 127, 2,  0, 94, 84, 44, 0,  26, 16, 52, 1, 1, 0, 2,  0, 26),
            // 003: 90s HousePno (Punchy bright percussive chord piano)
            makePatch("90s HousePno", "PNO", 2, 1, -1, -1, 127, 4,  0, 82, 72, 34, 8,  34, 16, 42, 1, 1, 0, 3,  0, 20),
            // 004: Stage Rhodes (Silky Roland SA Rhodes Mk1 + velocity-switched Stage Tine bark, Space-D + Hall1!)
            makePatch("Stage Rhodes", "EP ", 3, 4, -1, -1, 118, 4,  0, 98, 92, 50, 12, 42, 38, 52, 1, 1, 0, 2,  0, 28),
            // 005: Crystal EP (Glassy SA/DX bell-tine EP + sparkling Fantasia bell layer, Space-D + Hall2!)
            makePatch("Crystal EP  ", "EP ", 5, 4, 75, -1, 124, 4,  0, 98, 92, 54, 12, 46, 44, 60, 1, 1, 0, 3,  0, 32),
            // 006: MKS-20 Balld (Classic warm Roland ballad EP, Space-D + lush Hall2)
            makePatch("MKS-20 Balld", "EP ", 7, 3, -1, -1, 120, 4,  0, 98, 90, 50, 12, 48, 46, 56, 1, 1, 0, 2,  0, 30),
            // 007: Wurli Trem (Warm Wurlitzer reed EP + gentle tremolo chorus)
            makePatch("Wurli Trem  ", "EP ", 6, 3, -1, -1, 112, 6,  0, 88, 80, 40, 11, 40, 24, 38, 1, 1, 0, 2,  0, 18),
            // 008: Funky Clav (Snappy percussive Clavinet + Auto-Wah)
            makePatch("Funky Clav  ", "KEY", 8, 9, -1, -1, 116, 20, 0, 74, 60, 24, 6,  40, 12, 28, 1, 1, 0, 2,  0, 14),
            makePatch("Harpsichord ", "KEY", 9, 9, -1, -1, 124, 6,  0, 78, 64, 28, 0,  18, 12, 40, 1, 1, 0, 2,  1, 24),
            makePatch("60s B3 Organ", "ORG", 12, 14, -1, -1, 114, 6, 0, 16, 122, 18, 7, 46, 18, 40, 1, 1, 0, 2, 0, 18),
            makePatch("Full Rock B3", "ORG", 13, 12, 14, -1, 116, 8, 0, 12, 124, 20, 25, 42, 22, 42, 2, 1, 1, 3, 0, 22),
            makePatch("90s HouseOrg", "ORG", 15, 14, -1, -1, 118, 8,  0, 36, 92,  20, 13, 34, 28, 36, 1, 1, 0, 2,  0, 18),
            makePatch("CathedralOrg", "ORG", 16, 17, 16, -1, 110, 6,  10, 24, 122, 46, 23, 44, 30, 76, 1, 1, 0, 3, 1, 30),
            makePatch("Nylon Solo  ", "GTR", 20, 21, -1, -1, 114, 4,  0, 92, 84, 42, 13, 24, 20, 48, 1, 1, 0, 2,  0, 18),
            makePatch("12-Str Folk ", "GTR", 22, 21, -1, -1, 122, 6,  0, 94, 86, 46, 12, 40, 34, 50, 1, 1, 0, 4,  1, 32),
            makePatch("Warm JazzGtr", "GTR", 23, 20, -1, -1, 96,  6,  0, 88, 80, 38, 13, 28, 22, 40, 1, 1, 0, 2,  0, 14),
            makePatch("Clean Strat ", "GTR", 24, 23, -1, -1, 116, 8,  0, 86, 78, 34, 12, 38, 32, 38, 1, 1, 0, 2,  0, 22),
            makePatch("Crunch Drive", "GTR", 26, 24, -1, -1, 108, 12, 0, 86, 78, 28, 27, 48, 16, 38, 2, 1, 1, 3,  0, 20),
            makePatch("Heavy LeadGt", "GTR", 27, 26, -1, -1, 110, 14, 0, 88, 92, 30, 30, 56, 18, 44, 2, 1, 2, 4,  0, 26),
            makePatch("Acoustic Bs ", "BAS", 28, 35, -1, -1, 92,  6,  0, 86, 76, 32, 0,  18, 0,  18, 1, 1, 0, 1,  0, 6),
            makePatch("StudioFingBs", "BAS", 29, 35, -1, -1, 96,  8,  0, 86, 76, 28, 8,  28, 6,  16, 1, 1, 0, 1,  0, 6),
            makePatch("Slap & Pop  ", "BAS", 32, 30, -1, -1, 116, 14, 0, 80, 70, 24, 8,  36, 14, 24, 1, 1, 0, 2,  0, 12),
            makePatch("Fretless Bs ", "BAS", 31, 29, -1, -1, 98,  10, 6, 88, 80, 34, 13, 32, 28, 36, 1, 1, 0, 3,  0, 14),
            makePatch("SH-101 Bass ", "BAS", 33, 66, -1, -1, 80,  30, 0, 44, 56, 22, 1,  26, 14, 18, 2, 1, 1, 3,  0, 8),
            makePatch("Acid 303 Bs ", "BAS", 34, 64, -1, -1, 66,  54, 0, 38, 42, 20, 2,  36, 8,  20, 2, 1, 1, 2,  0, 8),
            makePatch("Deep Sub 808", "BAS", 35, 70, -1, -1, 72,  6,  0, 64, 76, 34, 0,  16, 0,  12, 1, 1, 0, 0,  0, 0),
            // 027: Warm Strings (Rock-steady silky stereo ensemble, gentle ±3 cent detune, lush Hall2!)
            makePatch("Warm Strings", "STR", 36, 37, 42, -1, 102, 4,  48, 60, 118, 64, 12, 38, 36, 72, 1, 1, 0, 3, 0, 38),
            makePatch("JV CinemaStr", "STR", 37, 36, 41, 40, 108, 6,  50, 62, 120, 68, 12, 44, 40, 78, 1, 1, 0, 4, 0, 42),
            makePatch("Marcato Str ", "STR", 38, 37, -1, -1, 114, 6,  14, 48, 112, 46, 13, 32, 26, 62, 1, 1, 0, 3, 0, 30),
            makePatch("Pizzicato   ", "STR", 39, 49, -1, -1, 114, 4,  0,  68, 56,  24, 17, 24, 16, 52, 1, 1, 0, 2, 0, 20),
            makePatch("Choir Aahs  ", "VOX", 44, 45, 47, -1, 102, 6,  44, 56, 118, 64, 12, 42, 38, 76, 1, 1, 0, 3, 0, 38),
            makePatch("Heavenly Vox", "VOX", 47, 46, 88, 75, 108, 6,  54, 64, 118, 74, 12, 48, 46, 84, 1, 1, 0, 4, 0, 44),
            // 033: Fantasia JV (Iconic sparkling glassy D-50/JV bell + rock-steady blooming stereo warm pad!)
            makePatch("Fantasia JV ", "BEL", 75, 76, 88, 46, 118, 4,  4,  90, 104, 68, 12, 46, 44, 82, 1, 1, 0, 3, 0, 42),
            makePatch("Crystal Bell", "BEL", 76, 75, 89, -1, 122, 6,  0,  92, 86,  66, 18, 44, 40, 76, 1, 1, 0, 3, 0, 38),
            makePatch("Brass Sect  ", "BRS", 50, 54, 63, -1, 112, 8,  10, 40, 112, 32, 13, 30, 22, 48, 1, 1, 0, 3, 0, 28),
            makePatch("French Horns", "BRS", 54, 53, 50, -1, 98,  6,  26, 48, 114, 48, 12, 34, 24, 66, 1, 1, 0, 3, 0, 26),
            makePatch("JP-8000 Brs ", "BRS", 63, 65, 64, -1, 108, 12, 12, 46, 110, 40, 12, 42, 36, 54, 1, 1, 0, 5, 0, 36),
            makePatch("Solo Trumpet", "BRS", 51, 52, -1, -1, 114, 8,  8,  32, 114, 26, 0,  18, 10, 44, 1, 1, 0, 1, 0, 8),
            makePatch("Smooth Alto ", "WND", 55, 56, -1, -1, 106, 8,  12, 40, 112, 30, 13, 26, 20, 48, 1, 1, 0, 1, 0, 12),
            makePatch("Shakuhachi  ", "WND", 61, 95, -1, -1, 112, 6,  14, 46, 104, 40, 17, 34, 24, 66, 1, 1, 0, 2, 0, 22),
            makePatch("Pan Flute   ", "WND", 60, 59, 95, -1, 108, 6,  16, 48, 106, 44, 17, 38, 28, 68, 1, 1, 0, 2, 0, 24),
            makePatch("SuperSaw Ld ", "LD ", 65, 64, 67, -1, 116, 14, 0,  40, 118, 32, 14, 40, 36, 48, 1, 1, 0, 5, 0, 34),
            makePatch("Sync Screamr", "LD ", 71, 64, -1, -1, 110, 24, 0,  36, 112, 28, 27, 44, 20, 42, 2, 1, 1, 4, 0, 20),
            makePatch("Warm AnaPad ", "PAD", 88, 42, 65, -1, 90,  10, 56, 70, 118, 76, 12, 48, 44, 80, 1, 1, 0, 4, 0, 42),
            makePatch("Sweep Motion", "PAD", 90, 65, 89, 88, 82,  20, 58, 74, 114, 78, 3,  48, 44, 80, 1, 1, 0, 5, 0, 46),
            makePatch("RingMod Bell", "FX ", 92, 76, 91, -1, 112, 14, 4,  84, 78,  66, 18, 50, 40, 76, 6, 1, 0, 5, 0, 40),
            makePatch("Cyber FXM   ", "FX ", 93, 71, 92, -1, 100, 22, 12, 70, 92,  60, 15, 50, 38, 70, 8, 1, 1, 6, 0, 44),
            makePatch("90s OrchHit ", "HIT", 115, 50, 38, -1, 120, 6,  0,  72, 60,  28, 24, 40, 18, 62, 1, 1, 0, 3, 0, 24),
        };

        // Fine-tune signature patches to mirror real JV-1080 velocity dynamics & layering!
        // 64VoicePiano: expressive velocity-to-cutoff, Bright layer blooms on medium-to-hard touch, silky Hall1
        seeds[0].tones[0].tvfVelSens = 24;
        seeds[0].tones[1].tvfVelSens = 30;
        seeds[0].tones[1].velLow = 40;
        seeds[0].tones[1].level = 84;
        seeds[0].efx.param4 = 74;      // Gentle +2 dB sparkling piano presence shelf
        seeds[0].chorus.rate = 18;     // Slow silky chorus

        // Stage Rhodes: soft velocity = warm tine body; hard velocity = glassy Roland SA bark!
        seeds[3].tones[0].tvfVelSens = 22;
        seeds[3].tones[1].velLow = 58;
        seeds[3].tones[1].level = 92;
        seeds[3].chorus.rate = 20;
        seeds[3].chorus.depth = 34;

        // Crystal EP: shimmering bell layer blooms gently on upper velocity
        seeds[4].tones[2].velLow = 44;
        seeds[4].tones[2].level = 78;
        seeds[4].chorus.rate = 22;
        seeds[4].chorus.depth = 36;

        // Fantasia JV: T1/T2 sparkling bells ring naturally over T3/T4 silky stereo pads!
        seeds[32].tones[0].tvaEnv = { 0, 96, 110, 62, 127, 94, 72, 0 };
        seeds[32].tones[1].tvaEnv = { 0, 98, 112, 66, 127, 90, 68, 0 };
        seeds[32].tones[2].tvaEnv = { 52, 64, 80, 74, 127, 118, 112, 0 };
        seeds[32].tones[3].tvaEnv = { 58, 68, 84, 78, 127, 116, 110, 0 };
        seeds[32].tones[0].lfo1.rate = 18;
        seeds[32].tones[0].lfo1.panDepth = 10;
        seeds[32].chorus.rate = 16;
        seeds[32].chorus.depth = 32;

        // Warm Strings: ultra-smooth slow stereo wash (zero wobble!)
        seeds[26].chorus.rate = 14;
        seeds[26].chorus.depth = 28;
        seeds[26].efx.param1 = 22; // Space-D slow rate
        seeds[26].efx.param2 = 34; // Space-D gentle depth

        // Pads & Leads
        seeds[31].tones[0].lfo1.tvfDepth = 10;
        seeds[44].tones[0].lfo1.tvfDepth = 18;
        seeds[44].tones[0].lfo1.rate = 20;
        seeds[46].tones[0].fxmOn = true;
        seeds[46].tones[0].fxmColor = 3;
        seeds[46].tones[0].fxmDepth = 7;
        seeds[42].monoMode = true;
        seeds[42].portaOn = true;
        seeds[42].portaTime = 28;
        seeds[24].monoMode = true;
        seeds[24].portaOn = true;
        seeds[24].portaTime = 18;

        // Fill all 128 PR-A slots with curated variations so every slot 001..128 is unique & musical
        for (int i = 0; i < 128; ++i)
        {
            PatchData p = seeds[static_cast<size_t>(i % static_cast<int>(seeds.size()))];
            if (i >= static_cast<int>(seeds.size()))
            {
                const int var = i / static_cast<int>(seeds.size());
                p.name = pad12(p.name.substr(0, 9) + (var == 1 ? " II" : " LX"));
                p.efx.type = (p.efx.type + var * 5) % kNumEfxTypes;
                for (auto& t : p.tones)
                {
                    if (t.enabled)
                    {
                        t.cutoff = std::clamp(t.cutoff + (var == 1 ? -14 : 10), 24, 127);
                        t.fineTune = std::clamp(t.fineTune + var * 4, -50, 50);
                    }
                }
            }
            prA_[static_cast<size_t>(i)] = p;
        }
    }

    void buildPresetB()
    {
        // PR-B: Pads, Vintage Synths, Ethnic, Bells, Textures
        static constexpr const char* kNames[16] = {
            "Glass Heaven", "Velvet Pad  ", "AnalogPoly8 ", "Juno Strings",
            "Space Choir ", "Koto Pluck  ", "Sitar Drone ", "Kalimba Mist",
            "Steel Pan   ", "TubularBell ", "Vibraphone  ", "Marimba Wood",
            "Rave Chord94", "Hoover Dark ", "Ring Lead   ", "SciFi Sweep "
        };
        static constexpr int kW1[16] = { 89, 88, 65, 42, 46, 84, 85, 81, 82, 77, 79, 80, 94, 125, 92, 93 };
        static constexpr int kW2[16] = { 76, 36, 67, 43, 47, 49, 84, 78, 76, 75, 70, 81, 65, 64,  71, 90 };
        static constexpr int kEfx[16] = { 10, 12, 13, 10, 18, 17, 3, 17, 13, 23, 11, 17, 34, 28, 15, 22 };
        static constexpr int kStr[16] = { 1, 1, 1, 1, 1, 1, 2, 1, 1, 5, 1, 1, 2, 3, 7, 9 };

        for (int i = 0; i < 128; ++i)
        {
            const int b = i % 16;
            const int v = i / 16;
            std::string nm = kNames[b];
            if (v > 0) nm = nm.substr(0, 9) + " " + std::to_string(v + 1);
            const bool pad = (b <= 4 || b == 15);
            PatchData p = makePatch(nm, pad ? "PAD" : "SYN",
                                    kW1[b], kW2[b], (v % 2 == 1 ? 88 : -1), -1,
                                    std::clamp(88 + (v * 5) - (b % 3) * 6, 40, 124),
                                    std::clamp(12 + (v * 4), 4, 58),
                                    pad ? 46 : 0, 48, pad ? 114 : 68, pad ? 68 : 38,
                                    (kEfx[b] + v * 3) % kNumEfxTypes, 56, 48, 62,
                                    kStr[b], 1, (kStr[b] >= 2 ? 1 : 0), 8 + v, 0, 34);
            prB_[static_cast<size_t>(i)] = p;
        }
    }

    void buildPresetC()
    {
        // PR-C: Basses, Leads, Organs, Guitars, Brass, Winds
        static constexpr const char* kNames[16] = {
            "Sub Moog Bs ", "Juno Bass   ", "Pick RockBs ", "Jazz Organ  ",
            "Gospel B3   ", "Accordion   ", "Harmonica   ", "Solo Violin ",
            "Solo Cello  ", "Oboe Chamber", "Clarinet    ", "ConcertFlute",
            "Trombone    ", "Tenor Sax   ", "Banjo Pick  ", "Shamisen    "
        };
        static constexpr int kW1[16] = { 33, 66, 30, 12, 13, 18, 19, 40, 41, 57, 58, 59, 53, 56, 86, 87 };
        static constexpr int kW2[16] = { 35, 64, 29, 14, 15, 17, 18, 36, 36, 58, 59, 95, 54, 55, 21, 84 };
        static constexpr int kEfx[16] = { 1, 25, 8, 7, 25, 13, 27, 13, 13, 0, 0, 17, 0, 13, 0, 17 };

        for (int i = 0; i < 128; ++i)
        {
            const int b = i % 16;
            const int v = i / 16;
            std::string nm = kNames[b];
            if (v > 0) nm = nm.substr(0, 9) + " " + std::to_string(v + 1);
            PatchData p = makePatch(nm, b < 3 ? "BAS" : "INS",
                                    kW1[b], kW2[b], -1, -1,
                                    std::clamp(94 + (v * 4), 48, 126),
                                    std::clamp(10 + (b < 2 ? 18 : 4), 4, 48),
                                    (b == 7 || b == 8) ? 18 : 0, 44, b < 3 ? 64 : 104, 30,
                                    (kEfx[b] + v * 2) % kNumEfxTypes, 42, 26, 44,
                                    1, 1, 0, 5 + (v % 4), 0, 18);
            prC_[static_cast<size_t>(i)] = p;
        }
    }

    void buildGeneralMidi()
    {
        // Full 128-program General MIDI bank (GM 001..128)
        static constexpr const char* kGmNames[128] = {
            "AcousticGrnd","BrightAcoust","ElectricGrnd","Honky-Tonk  ","El.Piano 1  ","El.Piano 2  ","Harpsichord ","Clavi       ",
            "Celesta     ","Glockenspiel","Music Box   ","Vibraphone  ","Marimba     ","Xylophone   ","TubularBells","Dulcimer    ",
            "DrawbarOrgan","Perc.Organ  ","Rock Organ  ","Church Organ","Reed Organ  ","Accordion   ","Harmonica   ","Tango Accord",
            "Nylon Guitar","Steel Guitar","Jazz Guitar ","Clean Guitar","Muted Guitar","OverdriveGtr","DistortionGt","GtrHarmonics",
            "AcousticBass","Finger Bass ","Pick Bass   ","FretlessBass","Slap Bass 1 ","Slap Bass 2 ","Synth Bass 1","Synth Bass 2",
            "Violin      ","Viola       ","Cello       ","Contrabass  ","Tremolo Str ","PizzicatoStr","Orch Harp   ","Timpani     ",
            "String Ens 1","String Ens 2","SynthStr 1  ","SynthStr 2  ","Choir Aahs  ","Voice Oohs  ","Synth Voice ","OrchestraHit",
            "Trumpet     ","Trombone    ","Tuba        ","MutedTrumpet","French Horn ","BrassSection","SynthBrass 1","SynthBrass 2",
            "Soprano Sax ","Alto Sax    ","Tenor Sax   ","Baritone Sax","Oboe        ","English Horn","Bassoon     ","Clarinet    ",
            "Piccolo     ","Flute       ","Recorder    ","Pan Flute   ","Blown Bottle","Shakuhachi  ","Whistle     ","Ocarina     ",
            "Lead1 Square","Lead2 Saw   ","Lead3 Callio","Lead4 Chiff ","Lead5 Charng","Lead6 Voice ","Lead7 Fifths","Lead8 Bs+Ld ",
            "Pad1 New Age","Pad2 Warm   ","Pad3 Polysyn","Pad4 Choir  ","Pad5 Bowed  ","Pad6 Metal  ","Pad7 Halo   ","Pad8 Sweep  ",
            "FX1 Rain    ","FX2 Soundtrk","FX3 Crystal ","FX4 Atmosphr","FX5 Bright  ","FX6 Goblins ","FX7 Echoes  ","FX8 Sci-Fi  ",
            "Sitar       ","Banjo       ","Shamisen    ","Koto        ","Kalimba     ","Bag Pipe    ","Fiddle      ","Shanai      ",
            "Tinkle Bell ","Agogo       ","Steel Drums ","Woodblock   ","Taiko Drum  ","Melodic Tom ","Synth Drum  ","Reverse Cymb",
            "GtrFretNoise","Breath Noise","Seashore    ","Bird Tweet  ","Telephone   ","Helicopter  ","Applause    ","Gunshot     "
        };
        static constexpr int kGmWaves[128] = {
            0,1,2,11,3,5,9,8, 10,78,83,79,80,80,77,49, 12,14,13,16,17,18,19,18, 20,21,23,24,25,26,27,76,
            28,29,30,31,32,32,33,34, 40,40,41,28,37,39,49,109, 36,37,42,43,44,45,46,115, 51,53,54,52,54,50,63,63,
            55,55,56,56,57,57,58,58, 59,59,62,60,60,61,59,62, 66,64,60,95,26,46,65,33, 75,88,65,47,36,92,89,90,
            76,88,76,91,75,92,90,93, 85,86,87,84,81,18,40,57, 78,112,82,102,109,110,111,107, 72,95,73,78,77,74,73,96
        };

        for (int i = 0; i < 128; ++i)
        {
            const bool isPad = (i >= 88 && i <= 103) || (i >= 48 && i <= 54);
            const bool isBass = (i >= 32 && i <= 39);
            const int w = kGmWaves[i];
            gm_[static_cast<size_t>(i)] = makePatch(
                kGmNames[i], "GM ", w, isPad ? 88 : -1, -1, -1,
                isBass ? 86 : 112, isBass ? 14 : 8,
                isPad ? 34 : 0, 48, isPad ? 114 : 74, isPad ? 58 : 28,
                isPad ? 10 : 0, isPad ? 48 : 20, isPad ? 42 : 16, 40,
                1, 1, 0, 6, 0, isPad ? 28 : 12);
        }
    }

    void buildExpansions()
    {
        for (int i = 0; i < 32; ++i)
        {
            // EXP-A: Orchestral
            expA_[static_cast<size_t>(i)] = makePatch(
                "Orch Exp " + std::to_string(i + 1), "ORC",
                116 + (i % 3), (i % 2 == 0) ? 36 : 54, 49, -1,
                104, 8, 28 + (i % 4) * 8, 52, 114, 62, 12, 48, 38, 76, 1, 1, 0, 7, 0, 36);
            // EXP-B: Vintage Synth
            expB_[static_cast<size_t>(i)] = makePatch(
                "Vint Syn " + std::to_string(i + 1), "VNT",
                119 + (i % 3), 64 + (i % 5), -1, -1,
                84 + (i % 5) * 8, 24 + (i % 4) * 10, (i % 3 == 0) ? 30 : 0, 44, 102, 44,
                (i % 2 == 0) ? 10 : 14, 58, 54, 56, 1 + (i % 4), 1, (i % 3 == 2 ? 1 : 0), 10, 0, 34);
            // EXP-C: Session
            expC_[static_cast<size_t>(i)] = makePatch(
                "Session  " + std::to_string(i + 1), "SES",
                122 + (i % 3), (i % 2 == 0) ? 3 : 21, -1, -1,
                112, 8, 0, 48, 56, 34, 11, 46, 36, 46, 1, 1, 0, 5, 0, 22);
            // EXP-D: Techno / Dance
            expD_[static_cast<size_t>(i)] = makePatch(
                "Techno   " + std::to_string(i + 1), "DNC",
                125 + (i % 3), 65, 94, -1,
                92 + (i % 4) * 8, 34 + (i % 4) * 12, 0, 32, 84, 24,
                (i % 2 == 0) ? 28 : 34, 62, 42, 48, 2 + (i % 5), 1, 2, 12, 0, 30);
        }
    }

    void buildRhythmSets()
    {
        static constexpr const char* kKitNames[8] = {
            "Pop Drum Set", "90s Dance909", "Vintage 808 ", "Studio Rock ",
            "Jazz Kit    ", "Electro FX  ", "OrchestraKit", "Latin Perc  "
        };

        for (int k = 0; k < 8; ++k)
        {
            RhythmSetData set;
            set.name = pad12(kKitNames[k]);
            set.reverb.type = ReverbType::Room2;
            set.reverb.level = 36;
            set.reverb.time = 48;

            const int kickW  = (k == 1 || k == 5) ? 98 : ((k == 2) ? 97 : 96);
            const int snareW = (k == 1 || k == 5) ? 101 : ((k == 2) ? 100 : 99);

            for (int n = 0; n < kNumRhythmKeys; ++n)
            {
                const int midiNote = kRhythmBaseNote + n;
                RhythmKeyParams kp;
                kp.waveIndex = kickW;
                kp.label = "Perc  ";
                kp.decay = 64;
                kp.cutoff = 122;

                switch (midiNote)
                {
                    case 35: kp.label = "Kick 2"; kp.waveIndex = 96;  kp.coarseTune = -2; break;
                    case 36: kp.label = "Kick 1"; kp.waveIndex = kickW; break;
                    case 37: kp.label = "RimSht"; kp.waveIndex = 102; kp.pan = -10; break;
                    case 38: kp.label = "Snare1"; kp.waveIndex = snareW; kp.reverbSend = 38; break;
                    case 39: kp.label = "Clap  "; kp.waveIndex = 103; kp.pan = 8; kp.reverbSend = 42; break;
                    case 40: kp.label = "Snare2"; kp.waveIndex = (snareW == 99 ? 101 : 99); kp.reverbSend = 36; break;
                    case 41: kp.label = "LoTom2"; kp.waveIndex = 109; kp.coarseTune = -3; kp.pan = -28; break;
                    case 42: kp.label = "ClHat "; kp.waveIndex = 104; kp.pan = 16; kp.muteGroup = 1; kp.reverbSend = 18; break;
                    case 43: kp.label = "LoTom1"; kp.waveIndex = 109; kp.pan = -18; break;
                    case 44: kp.label = "PedHat"; kp.waveIndex = 105; kp.pan = 16; kp.muteGroup = 1; kp.reverbSend = 20; break;
                    case 45: kp.label = "MidTom"; kp.waveIndex = 110; kp.pan = -6; break;
                    case 46: kp.label = "OpHat "; kp.waveIndex = 106; kp.pan = 16; kp.muteGroup = 1; kp.reverbSend = 28; break;
                    case 47: kp.label = "HiTom2"; kp.waveIndex = 110; kp.coarseTune = 3; kp.pan = 8; break;
                    case 48: kp.label = "HiTom1"; kp.waveIndex = 111; kp.pan = 18; break;
                    case 49: kp.label = "Crash1"; kp.waveIndex = 107; kp.pan = -24; kp.reverbSend = 50; kp.decay = 96; break;
                    case 50: kp.label = "HiTom+"; kp.waveIndex = 111; kp.coarseTune = 4; kp.pan = 26; break;
                    case 51: kp.label = "Ride 1"; kp.waveIndex = 108; kp.pan = 24; kp.reverbSend = 44; kp.decay = 88; break;
                    case 54: kp.label = "Tambor"; kp.waveIndex = 113; kp.pan = 20; break;
                    case 55: kp.label = "OrchHt"; kp.waveIndex = 115; kp.reverbSend = 54; break;
                    case 56: kp.label = "Cowbel"; kp.waveIndex = 112; kp.pan = -14; break;
                    case 57: kp.label = "Crash2"; kp.waveIndex = 107; kp.coarseTune = 3; kp.pan = 28; kp.decay = 96; break;
                    case 60: kp.label = "HiBngo"; kp.waveIndex = 114; kp.coarseTune = 6; kp.pan = -16; break;
                    case 61: kp.label = "LoBngo"; kp.waveIndex = 114; kp.coarseTune = 2; kp.pan = -8; break;
                    case 62: kp.label = "HiCnga"; kp.waveIndex = 114; kp.coarseTune = 0; kp.pan = 10; break;
                    case 63: kp.label = "LoCnga"; kp.waveIndex = 114; kp.coarseTune = -4; kp.pan = 18; break;
                    default:
                        kp.waveIndex = 96 + (n % 20);
                        kp.coarseTune = ((n % 7) - 3) * 2;
                        kp.pan = ((n % 5) - 2) * 14;
                        break;
                }
                if (k == 4) kp.cutoff = 92; // Jazz warmer
                if (k == 5) kp.coarseTune += 3; // Electro brighter/higher
                set.keys[static_cast<size_t>(n)] = kp;
            }
            rhythmSets_[static_cast<size_t>(k)] = set;
        }
    }

    void buildPerformances()
    {
        static constexpr const char* kPerfNames[16] = {
            "Seq:Template", "Piano+StrLyr", "Split Bs+EP ", "90s HouseSet",
            "Cinema Score", "AmbientDrift", "Rock Band   ", "Jazz Trio   ",
            "Synthwave84 ", "Rave Stack  ", "Choir+Bells ", "Brass+Organ ",
            "Latin Groove", "Techno Live ", "Orch Full16 ", "GM 16-Part  "
        };

        for (int i = 0; i < 16; ++i)
        {
            PerformanceData perf;
            perf.name = pad12(kPerfNames[i]);
            perf.efx.type = 10; // Hexa-Chorus
            perf.efx.mix = 44;
            perf.chorus.level = 42;
            perf.reverb.type = ReverbType::Hall1;
            perf.reverb.level = 52;

            static constexpr int kDefaultPatches[16] = {
                0, 3, 20, 26, 30, 34, 41, 14, 9, 0, 32, 43, 39, 17, 24, 33
            };

            for (int p = 0; p < kNumParts; ++p)
            {
                auto& part = perf.parts[static_cast<size_t>(p)];
                part.midiChannel = p; // Ch 1..16
                part.bank = (i == 15) ? BankGroup::GM : BankGroup::PrA;
                part.patchNumber = kDefaultPatches[p];
                part.isRhythm = (p == 9); // Ch 10 = Drums!
                part.rhythmSet = i % 8;
                part.level = (p == 9) ? 112 : 98;
                part.pan = 0;
                part.enabled = true;
            }

            // Layer & Split special performances on Ch 1 so playing a single MIDI keyboard sounds HUGE!
            if (i == 1) // Piano + Strings Layer
            {
                perf.parts[0].midiChannel = 0; perf.parts[0].patchNumber = 0;  perf.parts[0].level = 112;
                perf.parts[1].midiChannel = 0; perf.parts[1].patchNumber = 26; perf.parts[1].level = 84;
                perf.parts[2].midiChannel = 0; perf.parts[2].patchNumber = 32; perf.parts[2].level = 58;
            }
            else if (i == 2) // Split Bass + EP
            {
                perf.parts[0].midiChannel = 0; perf.parts[0].patchNumber = 20; perf.parts[0].keyLow = 0;  perf.parts[0].keyHigh = 59;
                perf.parts[1].midiChannel = 0; perf.parts[1].patchNumber = 3;  perf.parts[1].keyLow = 60; perf.parts[1].keyHigh = 127;
            }
            else if (i == 4) // Cinema Score Layer
            {
                perf.parts[0].midiChannel = 0; perf.parts[0].patchNumber = 27; perf.parts[0].level = 104;
                perf.parts[1].midiChannel = 0; perf.parts[1].patchNumber = 30; perf.parts[1].level = 86;
                perf.parts[2].midiChannel = 0; perf.parts[2].patchNumber = 35; perf.parts[2].level = 76;
            }
            else if (i == 5) // Ambient Drift Layer
            {
                perf.parts[0].midiChannel = 0; perf.parts[0].patchNumber = 43; perf.parts[0].level = 96;
                perf.parts[1].midiChannel = 0; perf.parts[1].patchNumber = 31; perf.parts[1].level = 88;
                perf.parts[2].midiChannel = 0; perf.parts[2].patchNumber = 33; perf.parts[2].level = 72;
            }

            performances_[static_cast<size_t>(i)] = perf;
        }
    }
};

} // namespace n1080
