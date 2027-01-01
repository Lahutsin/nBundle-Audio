#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace n1080
{

constexpr int kNumTones = 4;
constexpr int kNumParts = 16;
constexpr int kMaxVoices = 64;
constexpr int kNumEfxTypes = 40;
constexpr int kNumStructures = 10;
constexpr int kNumUserPatches = 128;
constexpr int kNumRhythmKeys = 64; // MIDI notes 35..98 (B1..D7)
constexpr int kRhythmBaseNote = 35;

enum class PlayMode : int
{
    Perform = 0,
    Patch   = 1,
    GM      = 2,
    Rhythm  = 3
};

enum class BankGroup : int
{
    User = 0,
    PrA  = 1,
    PrB  = 2,
    PrC  = 3,
    GM   = 4,
    ExpA = 5,
    ExpB = 6,
    ExpC = 7,
    ExpD = 8
};

enum class MatrixMode : int
{
    GroupSelect = 0, // Play mode: 1-8 Bank/Group, 9-16 Patch bank/number quick jump
    ToneSwitch  = 1, // Patch: 1-4 Tone On/Off, 5-8 Tone Select; Perform: 1-16 Part Mute
    ToneSelect  = 2, // Patch: 1-4 Tone Select; Perform: 1-16 Part Select
    Parameter   = 3  // Parameter Edit groups (COMMON, EFX, CONTROL, WAVE, LFO, PITCH, TVF, TVA, ...)
};

enum class EditPage : int
{
    None    = 0,
    Common  = 1,
    Effects = 2,
    Control = 3,
    Wave    = 4,
    Lfo     = 5,
    Pitch   = 6,
    Tvf     = 7,
    Tva     = 8,
    Chorus  = 9,
    Reverb  = 10,
    Key     = 11,
    Part    = 12,
    Midi    = 13,
    System  = 14,
    Utility = 15,
    Write   = 16,
    Info    = 17
};

enum class FilterType : int
{
    Off = 0,
    Lpf = 1,
    Bpf = 2,
    Hpf = 3,
    Pkg = 4
};

enum class LfoWave : int
{
    Tri = 0,
    Sin = 1,
    Saw = 2,
    Sqr = 3,
    Trp = 4,
    SH  = 5,
    Rnd = 6,
    Chs = 7
};

enum class ModSource : int
{
    Off        = 0,
    ModWheel   = 1,
    PitchBend  = 2,
    Aftertouch = 3,
    Velocity   = 4,
    KeyFollow  = 5,
    Lfo1       = 6,
    Lfo2       = 7,
    SysCtrl1   = 8
};

enum class ModDest : int
{
    Off      = 0,
    Pitch    = 1,
    Cutoff   = 2,
    Reso     = 3,
    Level    = 4,
    Pan      = 5,
    Lfo1Rate = 6,
    Lfo2Rate = 7,
    FxmDepth = 8
};

enum class ReverbType : int
{
    Room1    = 0,
    Room2    = 1,
    Stage1   = 2,
    Stage2   = 3,
    Hall1    = 4,
    Hall2    = 5,
    Delay    = 6,
    PanDelay = 7
};

// 4-stage JV-1080 Envelope (T1..T4, L1..L4)
struct JVEnvelope
{
    int t1 { 0 };   // 0..127 Attack time
    int t2 { 32 };  // 0..127 Decay 1 time
    int t3 { 48 };  // 0..127 Decay 2 time
    int t4 { 28 };  // 0..127 Release time
    int l1 { 127 }; // 0..127 (or -63..+63 for pitch)
    int l2 { 96 };
    int l3 { 80 };  // Sustain level
    int l4 { 0 };   // End level (Pitch/TVF)
};

struct LfoParams
{
    LfoWave wave { LfoWave::Tri };
    int rate { 56 };      // 0..127
    int delay { 0 };      // 0..127
    int fade { 0 };       // 0..127
    bool keySync { false };
    int pitchDepth { 0 }; // -63..+63
    int tvfDepth { 0 };   // -63..+63
    int tvaDepth { 0 };   // -63..+63
    int panDepth { 0 };   // -63..+63
};

struct ControlSlot
{
    ModSource src { ModSource::Off };
    ModDest dest { ModDest::Off };
    int depth { 0 }; // -63..+63
};

struct ToneParams
{
    bool enabled { true };

    // Wave Generator (WG)
    int waveIndex { 0 };       // 0..127 in procedural ROM
    int waveGainDb { 0 };      // -6, 0, +6, +12
    bool fxmOn { false };
    int fxmColor { 1 };        // 1..4
    int fxmDepth { 0 };        // 0..16

    // Key & Velocity range
    int keyLow { 0 };          // 0..127
    int keyHigh { 127 };       // 0..127
    int velLow { 1 };          // 1..127
    int velHigh { 127 };       // 1..127

    // Pitch
    int coarseTune { 0 };      // -48..+48 semitones
    int fineTune { 0 };        // -50..+50 cents
    int randomPitch { 0 };     // 0..32 cents
    int pitchKeyFollow { 100 }; // 0..200% (100 = standard chromatic)
    int pitchEnvDepth { 0 };   // -12..+12 semitones
    JVEnvelope pitchEnv { 0, 20, 40, 20, 0, 0, 0, 0 };

    // TVF (Time Variant Filter)
    FilterType filterType { FilterType::Lpf };
    int cutoff { 112 };        // 0..127
    int resonance { 10 };      // 0..127
    int cutoffKeyFollow { 0 }; // -100..+100
    int tvfEnvDepth { 24 };    // -63..+63
    int tvfVelSens { 18 };     // -63..+63
    int tvfVelCurve { 1 };     // 1..7 authentic JV-1080 velocity curve
    int tvfEnvTimeKf { 0 };    // -100..+100 envelope time keyfollow
    JVEnvelope tvfEnv { 0, 40, 64, 36, 127, 88, 64, 0 };

    // TVA (Time Variant Amplifier)
    int level { 108 };         // 0..127
    int tvaVelSens { 32 };     // -63..+63
    int tvaVelCurve { 1 };     // 1..7
    int tvaEnvTimeKf { 0 };    // -100..+100
    int tvaBiasPoint { 60 };   // 0..127 (C4)
    int tvaBiasLevel { 0 };    // -100..+100
    int pan { 0 };             // -64..+63 (0 = center)
    int randomPan { 0 };       // 0..63
    int altPan { 0 };          // -63..+63
    JVEnvelope tvaEnv { 0, 32, 54, 28, 127, 108, 86, 0 };

    // Per-Tone 4-Slot Matrix Control (authentic JV-1080 per-tone control matrix!)
    std::array<ControlSlot, 4> ctrl {{
        { ModSource::ModWheel, ModDest::Pitch, 10 },
        { ModSource::Aftertouch, ModDest::Cutoff, 22 },
        { ModSource::Velocity, ModDest::Cutoff, 14 },
        { ModSource::ModWheel, ModDest::Lfo1Rate, 18 }
    }};

    // Optional User / Expansion Sample Slot override (-1 = use internal WaveRom waveIndex)
    // 0 = PCM Card, 1 = EXP-A, 2 = EXP-B, 3 = EXP-C, 4 = EXP-D
    int userSampleSlot { -1 };
    int userSampleProgram { 0 };

    // Dual LFOs
    LfoParams lfo1;
    LfoParams lfo2;

    // Routing
    int outputMode { 0 };      // 0=EFX, 1=DRY
    int chorusSend { 28 };     // 0..127
    int reverbSend { 36 };     // 0..127
};

struct EfxParams
{
    int type { 10 };           // 0..39 (1..40 on LCD, default 11: Hexa-Chorus)
    int param1 { 64 };         // 0..127 (64 = neutral center for EQ/bipolar)
    int param2 { 64 };         // 0..127
    int param3 { 64 };         // 0..127
    int param4 { 64 };         // 0..127
    int mix { 56 };            // 0..127 (Dry/Wet balance)
    int chorusSend { 12 };     // 0..127
    int reverbSend { 24 };     // 0..127
};

struct ChorusParams
{
    int level { 48 };          // 0..127
    int rate { 34 };           // 0..127
    int depth { 52 };          // 0..127
    int preDelay { 18 };       // 0..127
    int feedback { 20 };       // 0..127
    int output { 2 };          // 0=MIX, 1=REV, 2=MIX+REV
};

struct ReverbParams
{
    ReverbType type { ReverbType::Hall1 };
    int level { 56 };          // 0..127
    int time { 74 };           // 0..127
    int hfDamp { 64 };         // 0..127
    int feedback { 36 };       // 0..127 (for Delay/PanDelay)
};

struct PatchData
{
    std::string name { "Init Patch  " }; // 12-char JV-1080 patch name
    std::string category { "SYN" };      // 3-char category tag

    // Common
    int structure12 { 1 };     // 1..10
    int structure34 { 1 };     // 1..10
    int booster12 { 0 };       // 0=0dB, 1=+6dB, 2=+12dB, 3=+18dB
    int booster34 { 0 };       // 0..3
    int patchLevel { 112 };    // 0..127
    int patchPan { 0 };        // -64..+63
    int octaveShift { 0 };     // -3..+3
    int analogFeel { 8 };      // 0..127
    int bendUp { 2 };          // 0..12
    int bendDown { 2 };        // 0..12
    bool monoMode { false };
    bool legato { false };
    bool portaOn { false };
    int portaTime { 24 };      // 0..127

    // Control Matrix (4 patch-level routing slots)
    std::array<ControlSlot, 4> ctrl {{
        { ModSource::ModWheel, ModDest::Pitch, 12 },
        { ModSource::Aftertouch, ModDest::Cutoff, 24 },
        { ModSource::Velocity, ModDest::Cutoff, 16 },
        { ModSource::ModWheel, ModDest::Cutoff, 18 }
    }};

    // Effects
    EfxParams efx;
    ChorusParams chorus;
    ReverbParams reverb;

    // 4 Tones
    std::array<ToneParams, kNumTones> tones;
};

struct RhythmKeyParams
{
    std::string label { "Kick  " };
    int waveIndex { 96 };      // Drum wave index
    int coarseTune { 0 };      // -24..+24
    int level { 116 };         // 0..127
    int pan { 0 };             // -64..+63
    int cutoff { 120 };        // 0..127
    int resonance { 8 };       // 0..127
    int decay { 52 };          // 0..127
    int reverbSend { 28 };     // 0..127
    int chorusSend { 0 };      // 0..127
    int muteGroup { 0 };       // 0=none, 1=hihat choke, etc.
};

struct RhythmSetData
{
    std::string name { "Pop Drum Set" };
    int level { 118 };
    ReverbParams reverb;
    std::array<RhythmKeyParams, kNumRhythmKeys> keys;
};

struct PerformancePart
{
    bool enabled { true };
    bool muted { false };
    bool soloed { false };
    int midiChannel { 0 };     // 0..15 (Ch 1..16)
    BankGroup bank { BankGroup::PrA };
    int patchNumber { 0 };     // 0..127
    bool isRhythm { false };
    int rhythmSet { 0 };
    int level { 100 };         // 0..127
    int pan { 0 };             // -64..+63
    int coarseTune { 0 };      // -24..+24
    int keyLow { 0 };
    int keyHigh { 127 };
    int voiceReserve { 4 };
    int chorusSend { 32 };
    int reverbSend { 40 };
    bool efxEnable { true };
};

struct PerformanceData
{
    std::string name { "Seq:Template" };
    int efxSourcePart { 0 };
    EfxParams efx;
    ChorusParams chorus;
    ReverbParams reverb;
    std::array<PerformancePart, kNumParts> parts;
};

struct SystemSettings
{
    float masterTuneHz { 440.0f }; // 415.3..466.2 Hz
    int keyShift { 0 };            // -24..+24
    int lcdContrast { 8 };         // 1..16
    bool vintageDac { true };      // Authentic 32kHz JV-1080 warmth vs Hi-Res
    int previewMode { 1 };         // 0=Single, 1=Chord, 2=Phrase
    int previewKey { 60 };         // C4
    bool efxSwitch { true };
    bool chorusSwitch { true };
    bool reverbSwitch { true };
    int patchMidiCh { 0 };         // 0=Omni, 1..16=Ch
};

inline const char* getBankGroupName(BankGroup g) noexcept
{
    switch (g)
    {
        case BankGroup::User: return "USER";
        case BankGroup::PrA:  return "PR-A";
        case BankGroup::PrB:  return "PR-B";
        case BankGroup::PrC:  return "PR-C";
        case BankGroup::GM:   return "GM  ";
        case BankGroup::ExpA: return "XP-A";
        case BankGroup::ExpB: return "XP-B";
        case BankGroup::ExpC: return "XP-C";
        case BankGroup::ExpD: return "XP-D";
    }
    return "PR-A";
}

inline const char* getPlayModeName(PlayMode m) noexcept
{
    switch (m)
    {
        case PlayMode::Perform: return "PERFORM";
        case PlayMode::Patch:   return "PATCH";
        case PlayMode::GM:      return "GM";
        case PlayMode::Rhythm:  return "RHYTHM";
    }
    return "PATCH";
}

inline const char* getFilterTypeName(FilterType t) noexcept
{
    switch (t)
    {
        case FilterType::Off: return "OFF";
        case FilterType::Lpf: return "LPF";
        case FilterType::Bpf: return "BPF";
        case FilterType::Hpf: return "HPF";
        case FilterType::Pkg: return "PKG";
    }
    return "LPF";
}

inline const char* getLfoWaveName(LfoWave w) noexcept
{
    switch (w)
    {
        case LfoWave::Tri: return "TRI";
        case LfoWave::Sin: return "SIN";
        case LfoWave::Saw: return "SAW";
        case LfoWave::Sqr: return "SQR";
        case LfoWave::Trp: return "TRP";
        case LfoWave::SH:  return "S&H";
        case LfoWave::Rnd: return "RND";
        case LfoWave::Chs: return "CHS";
    }
    return "TRI";
}

inline const char* getModSourceName(ModSource s) noexcept
{
    switch (s)
    {
        case ModSource::Off:        return "OFF ";
        case ModSource::ModWheel:   return "MOD ";
        case ModSource::PitchBend:  return "BEND";
        case ModSource::Aftertouch: return "AFT ";
        case ModSource::Velocity:   return "VEL ";
        case ModSource::KeyFollow:  return "KEY ";
        case ModSource::Lfo1:       return "LFO1";
        case ModSource::Lfo2:       return "LFO2";
        case ModSource::SysCtrl1:   return "SYS1";
    }
    return "OFF ";
}

inline const char* getModDestName(ModDest d) noexcept
{
    switch (d)
    {
        case ModDest::Off:      return "OFF  ";
        case ModDest::Pitch:    return "PITCH";
        case ModDest::Cutoff:   return "CUTOF";
        case ModDest::Reso:     return "RESO ";
        case ModDest::Level:    return "LEVEL";
        case ModDest::Pan:      return "PAN  ";
        case ModDest::Lfo1Rate: return "LFO1R";
        case ModDest::Lfo2Rate: return "LFO2R";
        case ModDest::FxmDepth: return "FXM  ";
    }
    return "OFF  ";
}

inline const char* getReverbTypeName(ReverbType t) noexcept
{
    switch (t)
    {
        case ReverbType::Room1:    return "ROOM 1  ";
        case ReverbType::Room2:    return "ROOM 2  ";
        case ReverbType::Stage1:   return "STAGE 1 ";
        case ReverbType::Stage2:   return "STAGE 2 ";
        case ReverbType::Hall1:    return "HALL 1  ";
        case ReverbType::Hall2:    return "HALL 2  ";
        case ReverbType::Delay:    return "DELAY   ";
        case ReverbType::PanDelay: return "PAN-DLY ";
    }
    return "HALL 1  ";
}

inline const char* getEfxTypeName(int idx) noexcept
{
    static constexpr const char* kNames[kNumEfxTypes] = {
        "01:Stereo-EQ    ", "02:Overdrive    ", "03:Distortion   ", "04:Phaser       ",
        "05:Spectrum     ", "06:Enhancer     ", "07:Auto-Wah     ", "08:Rotary       ",
        "09:Compressor   ", "10:Limiter      ", "11:Hexa-Chorus  ", "12:Tremolo Cho  ",
        "13:Space-D      ", "14:Stereo Chorus", "15:Stereo Flangr", "16:Step Flanger ",
        "17:Stereo Delay ", "18:Mod Delay    ", "19:TripleTap Dly", "20:QuadTap Delay",
        "21:TimeCtrl Dly ", "22:2V PitchShift", "23:FB PitchShift", "24:Reverb (Ins) ",
        "25:Gate Reverb  ", "26:OD->Chorus   ", "27:OD->Flanger  ", "28:OD->Delay    ",
        "29:Dist->Chorus ", "30:Dist->Flanger", "31:Dist->Delay  ", "32:Enh->Chorus  ",
        "33:Enh->Flanger ", "34:Enh->Delay   ", "35:Cho->Delay   ", "36:Flg->Delay   ",
        "37:Cho->Flanger ", "38:Cho/Delay Par", "39:Flg/Delay Par", "40:Cho/Flg Par  "
    };
    return kNames[std::clamp(idx, 0, kNumEfxTypes - 1)];
}

inline const char* getEfxParamName(int efxType, int paramIdx) noexcept
{
    static constexpr const char* kParams[kNumEfxTypes][4] = {
        { "Low Gain", "Mid Gain", "Mid Freq", "Hi Gain " }, // 01 Stereo-EQ
        { "Drive   ", "Tone    ", "Amp Cab ", "Level   " }, // 02 Overdrive
        { "Distort ", "Tone    ", "Amp Cab ", "Level   " }, // 03 Distortion
        { "Rate    ", "Depth   ", "Resonanc", "Manual  " }, // 04 Phaser
        { "Band Lo ", "Band Mid", "PeakFreq", "Band Hi " }, // 05 Spectrum
        { "Sens    ", "Mix     ", "Lo Boost", "Hi Boost" }, // 06 Enhancer
        { "Sens    ", "Peak Q  ", "LFO Rate", "Manual  " }, // 07 Auto-Wah
        { "Speed   ", "Depth   ", "Horn Lvl", "RotorLvl" }, // 08 Rotary
        { "Thresh  ", "Ratio   ", "Attack  ", "Makeup  " }, // 09 Compressor
        { "Ceiling ", "Release ", "SoftClip", "Makeup  " }, // 10 Limiter
        { "Rate    ", "Depth   ", "PreDelay", "Spread  " }, // 11 Hexa-Chorus
        { "Cho Rate", "ChoDepth", "PreDelay", "TremRate" }, // 12 Tremolo Cho
        { "Rate    ", "Depth   ", "Phase   ", "Width   " }, // 13 Space-D
        { "Rate    ", "Depth   ", "PreDelay", "Feedback" }, // 14 Stereo Chorus
        { "Rate    ", "Depth   ", "Feedback", "Manual  " }, // 15 Stereo Flanger
        { "StepRate", "Depth   ", "Feedback", "StepRnd " }, // 16 Step Flanger
        { "Dly Time", "Feedback", "Spread  ", "HF Damp " }, // 17 Stereo Delay
        { "Dly Time", "Feedback", "Mod Rate", "ModDepth" }, // 18 Mod Delay
        { "Tap Time", "Feedback", "Tap Bal ", "HF Damp " }, // 19 Triple Tap
        { "Tap Time", "Feedback", "Tap Pat ", "HF Damp " }, // 20 Quad Tap
        { "TimeCtrl", "Feedback", "Glide   ", "HF Damp " }, // 21 TimeCtrl Dly
        { "Pitch A ", "Fine/Det", "Pitch B ", "Balance " }, // 22 2V PitchShift
        { "Pitch   ", "Feedback", "PreDelay", "Balance " }, // 23 FB PitchShift
        { "Rev Time", "HF Damp ", "PreDelay", "Density " }, // 24 Reverb (Ins)
        { "Rev Time", "HF Damp ", "Gate Thr", "Balance " }, // 25 Gate Reverb
        { "OD Drive", "OD Tone ", "Cho Rate", "ChoDepth" }, // 26 OD->Chorus
        { "OD Drive", "OD Tone ", "Flg Rate", "FlgDepth" }, // 27 OD->Flanger
        { "OD Drive", "OD Tone ", "Dly Time", "Dly FB  " }, // 28 OD->Delay
        { "DistDrv ", "DistTone", "Cho Rate", "ChoDepth" }, // 29 Dist->Chorus
        { "DistDrv ", "DistTone", "Flg Rate", "FlgDepth" }, // 30 Dist->Flanger
        { "DistDrv ", "DistTone", "Dly Time", "Dly FB  " }, // 31 Dist->Delay
        { "Enh Sens", "Enh Mix ", "Cho Rate", "ChoDepth" }, // 32 Enh->Chorus
        { "Enh Sens", "Enh Mix ", "Flg Rate", "FlgDepth" }, // 33 Enh->Flanger
        { "Enh Sens", "Enh Mix ", "Dly Time", "Dly FB  " }, // 34 Enh->Delay
        { "Cho Rate", "ChoDepth", "Dly Time", "Dly FB  " }, // 35 Cho->Delay
        { "Flg Rate", "FlgDepth", "Dly Time", "Dly FB  " }, // 36 Flg->Delay
        { "Cho Rate", "ChoDepth", "Flg Rate", "FlgDepth" }, // 37 Cho->Flanger
        { "Cho Rate", "ChoDepth", "Dly Time", "Dly FB  " }, // 38 Cho/Delay Par
        { "Flg Rate", "FlgDepth", "Dly Time", "Dly FB  " }, // 39 Flg/Delay Par
        { "Cho Rate", "ChoDepth", "Flg Rate", "FlgDepth" }  // 40 Cho/Flg Par
    };
    return kParams[std::clamp(efxType, 0, kNumEfxTypes - 1)][std::clamp(paramIdx, 0, 3)];
}

inline const char* getStructureShortDesc(int s) noexcept
{
    switch (std::clamp(s, 1, 10))
    {
        case 1:  return "S01: Par  (WG1>F1>A1)+(WG2>F2>A2)";
        case 2:  return "S02: Mix  (WG1+WG2)>BST>F1>A1";
        case 3:  return "S03: Ser  (WG1>F1)+WG2>BST>F2>A2";
        case 4:  return "S04: Dual (WG1>F1)+(WG2>F2)>BST>A2";
        case 5:  return "S05: RM+P (WG1xWG2)>F1>A1 + WG2>F2>A2";
        case 6:  return "S06: RM1  (WG1xWG2)>BST>F1>A1";
        case 7:  return "S07: RM2  (WG1>F1)xWG2>F2>A2";
        case 8:  return "S08: RM3  (WG1>F1)x(WG2>F2)>BST>A2";
        case 9:  return "S09: RM+M (A1 x A2) + Dry Mix";
        case 10: return "S10: RM4  (WG1>F1>A1)x(WG2>F2>A2)>BST";
    }
    return "S01: Parallel";
}

} // namespace n1080
