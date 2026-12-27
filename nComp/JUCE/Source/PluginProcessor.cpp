#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace
{
static constexpr std::array<const char*, 45> kObservedParamIds = {
    NComp::params::link,
    NComp::params::input1,
    NComp::params::input2,
    NComp::params::output1,
    NComp::params::output2,
    NComp::params::threshold1,
    NComp::params::threshold2,
    NComp::params::ratio1,
    NComp::params::ratio2,
    NComp::params::attack1,
    NComp::params::attack2,
    NComp::params::release1,
    NComp::params::release2,
    NComp::params::mix,
    NComp::params::character,
    NComp::params::mslr,
    NComp::params::power,
    NComp::params::autoGain,
    NComp::params::autoRelease,
    NComp::params::sidechain,
    NComp::params::sidechainListen,
    NComp::params::linkAmount,
    NComp::params::sidechainHpf,
    NComp::params::sidechainLpf,
    NComp::params::sidechainTilt,
    NComp::params::sidechainFocus,
    NComp::params::sidechainFocusFreq,
    NComp::params::knee,
    NComp::params::range,
    NComp::params::drive,
    NComp::params::lookahead,
    NComp::params::oversampling,
    NComp::params::delta,
    NComp::params::softClip,
    NComp::params::meterMode,
    NComp::params::kTube.mode, NComp::params::kTube.voice, NComp::params::kTube.headroom,
    NComp::params::kTube.balance, NComp::params::kTube.inputIron, NComp::params::kTube.outputIron,
    NComp::params::kTube.nfb, NComp::params::kTube.tran, NComp::params::kTube.tone, NComp::params::kTube.freq,
};

static constexpr std::array<std::pair<const char*, const char*>, 6> kLinkedPairs = {
    std::pair { NComp::params::input1, NComp::params::input2 },
    std::pair { NComp::params::output1, NComp::params::output2 },
    std::pair { NComp::params::threshold1, NComp::params::threshold2 },
    std::pair { NComp::params::ratio1, NComp::params::ratio2 },
    std::pair { NComp::params::attack1, NComp::params::attack2 },
    std::pair { NComp::params::release1, NComp::params::release2 }
};

static constexpr const char* kStateRootType = "NCOMP_STATE";
static constexpr const char* kStateRoleProperty = "__NComp_role";
static constexpr const char* kStateRoleCurrent = "current";
static constexpr const char* kStateProgramProperty = "__NComp_programIndex";
static constexpr const char* kStatePresetKindProperty = "__NComp_presetKind";
static constexpr const char* kStatePresetPathProperty = "__NComp_presetPath";
static constexpr const char* kStatePresetDirtyProperty = "__NComp_presetDirty";
static constexpr const char* kPresetFileExtension = ".ncompreset";
static constexpr const char* kApvtsValueNodeType = "PARAM";
static constexpr const char* kApvtsValueProperty = "value";
static constexpr const char* kApvtsIdProperty = "id";

static constexpr std::array<const char*, 48> kPresetParamIds = {
    NComp::params::input1,
    NComp::params::input2,
    NComp::params::output1,
    NComp::params::output2,
    NComp::params::threshold1,
    NComp::params::threshold2,
    NComp::params::ratio1,
    NComp::params::ratio2,
    NComp::params::attack1,
    NComp::params::attack2,
    NComp::params::release1,
    NComp::params::release2,
    NComp::params::mix,
    NComp::params::character,
    NComp::params::linkAmount,
    NComp::params::sidechainHpf,
    NComp::params::sidechainLpf,
    NComp::params::sidechainTilt,
    NComp::params::sidechainFocus,
    NComp::params::sidechainFocusFreq,
    NComp::params::knee,
    NComp::params::range,
    NComp::params::drive,
    NComp::params::lookahead,
    NComp::params::link,
    NComp::params::mslr,
    NComp::params::power,
    NComp::params::autoGain,
    NComp::params::autoRelease,
    NComp::params::ab,
    NComp::params::sidechain,
    NComp::params::sidechainListen,
    NComp::params::oversampling,
    NComp::params::delta,
    NComp::params::softClip,
    NComp::params::meterMode,
    NComp::params::kTube.mode, NComp::params::kTube.voice, NComp::params::kTube.headroom,
    NComp::params::kTube.balance, NComp::params::kTube.inputIron, NComp::params::kTube.outputIron,
    NComp::params::kTube.nfb, NComp::params::kTube.tran, NComp::params::kTube.tone, NComp::params::kTube.freq,
    NComp::params::meterL,
    NComp::params::meterR,
};

struct FactoryPresetSpec
{
    const char* category;
    const char* name;
    int character;      // 0=STD, 1=VCA, 2=FET, 3=OPTO, 4=MU, 5=TUBE
    int link;           // 0=On, 1=Off
    int mslr;           // 0=L/R, 1=M/S
    int sidechain;      // 0=Int, 1=Ext
    int autoGain;       // 0=Off, 1=On
    int softClip;       // 0=Off, 1=On
    int oversampling;   // 0=1x, 1=2x, 2=4x, 3=8x
    float in1, in2;
    float out1, out2;
    float thr1, thr2;
    float rat1, rat2;
    float att1, att2;
    float rel1, rel2;
    float mix;
    float linkAmount;
    float scHpf;
    float scTilt;
    float scFocus;
    float knee;
    float range;
    float drive;
    float lookahead;
    nbundle::tube::Settings tube {};
};

// New programs are appended so old DAW program numbers keep their meaning.
static constexpr std::array<FactoryPresetSpec, 48> kFactoryPresets = {{
    // 01 MASTERING (7)
    { "01 Mastering", "Invisible 20dB Leveler",6, 0, 0, 0, 1, 0, 2,  0.0f, 0.0f,  0.0f, 0.0f, -34.0f, -34.0f,  6.0f,  6.0f, 45.0f, 45.0f, 750.0f, 750.0f, 100.0f, 100.0f, 100.0f,  0.0f,  0.0f, 22.0f, 36.0f,  0.0f, 2.5f },
    { "01 Mastering", "Transparent Glue",      0, 0, 0, 0, 0, 0, 2,  0.0f, 0.0f,  0.5f, 0.5f, -15.0f, -15.0f,  1.4f,  1.4f, 30.0f, 30.0f, 250.0f, 250.0f, 100.0f, 100.0f,  85.0f,  0.0f,  0.0f, 10.0f,  4.0f,  5.0f, 0.5f },
    { "01 Mastering", "Vari-Mu Silk",          4, 0, 0, 0, 0, 0, 2,  0.3f, 0.3f,  0.7f, 0.7f, -16.0f, -16.0f,  1.8f,  1.8f, 40.0f, 40.0f, 450.0f, 450.0f, 100.0f, 100.0f,  90.0f, -0.8f,  0.0f, 14.0f,  5.0f, 22.0f, 0.3f },
    { "01 Mastering", "M/S Focus & Width",     1, 1, 1, 0, 0, 0, 2,  0.0f, 0.0f,  0.4f, 1.2f, -14.0f, -18.0f,  1.8f,  1.4f, 25.0f, 45.0f, 180.0f, 320.0f, 100.0f, 100.0f, 100.0f, -0.3f,  0.0f,  8.0f,  6.0f, 15.0f, 0.3f },
    { "01 Mastering", "Analog Finish",         5, 0, 0, 0, 0, 1, 2,  0.6f, 0.6f,  0.4f, 0.4f, -15.5f, -15.5f,  1.6f,  1.6f, 35.0f, 35.0f, 350.0f, 350.0f, 100.0f, 100.0f,  80.0f, -0.4f,  0.0f, 12.0f,  6.0f, 32.0f, 0.3f },
    { "01 Mastering", "Transparent Peak Catch",0, 0, 0, 0, 0, 1, 2,  0.0f, 0.0f,  0.8f, 0.8f,  -8.0f,  -8.0f,  6.0f,  6.0f,  0.2f,  0.2f,  60.0f,  60.0f, 100.0f, 100.0f,  30.0f,  0.0f,  0.0f,  3.0f,  4.0f,  0.0f, 2.0f },
    { "01 Mastering", "Loudness Polish",       1, 0, 0, 0, 1, 1, 2,  1.0f, 1.0f,  0.0f, 0.0f, -14.0f, -14.0f,  2.0f,  2.0f, 20.0f, 20.0f, 160.0f, 160.0f, 100.0f, 100.0f,  95.0f,  0.2f,  0.0f,  8.0f,  6.0f, 18.0f, 0.5f },

    // 02 MIX BUS (6)
    { "02 Mix Bus",   "Classic VCA Glue",      1, 0, 0, 0, 0, 0, 1,  0.5f, 0.5f,  0.8f, 0.8f, -14.0f, -14.0f,  2.0f,  2.0f, 30.0f, 30.0f, 120.0f, 120.0f, 100.0f, 100.0f, 110.0f,  0.3f,  0.0f,  6.0f, 36.0f, 18.0f, 0.3f },
    { "02 Mix Bus",   "Open & Punchy",         1, 0, 0, 0, 0, 0, 1,  1.0f, 1.0f,  0.9f, 0.9f, -16.0f, -16.0f,  4.0f,  4.0f, 30.0f, 30.0f, 100.0f, 100.0f,  80.0f,  92.0f, 125.0f,  0.4f,  0.0f,  5.0f, 36.0f, 22.0f, 0.2f },
    { "02 Mix Bus",   "Warm Vari-Mu Console",  4, 0, 0, 0, 0, 0, 1,  0.8f, 0.8f,  0.9f, 0.9f, -15.0f, -15.0f,  2.5f,  2.5f, 35.0f, 35.0f, 380.0f, 380.0f, 100.0f, 100.0f,  90.0f, -0.7f,  0.0f, 12.0f, 36.0f, 30.0f, 0.3f },
    { "02 Mix Bus",   "Parallel Tube Lift",    5, 0, 0, 0, 0, 0, 1,  3.5f, 3.5f, -0.5f,-0.5f, -24.0f, -24.0f,  5.0f,  5.0f, 10.0f, 10.0f, 140.0f, 140.0f,  35.0f,  88.0f,  95.0f,  0.4f,  0.0f,  8.0f, 36.0f, 55.0f, 0.3f },
    { "02 Mix Bus",   "Modern Pop Density",    1, 0, 0, 0, 0, 1, 1,  1.2f, 1.2f,  1.1f, 1.1f, -18.0f, -18.0f,  3.0f,  3.0f, 10.0f, 10.0f,  90.0f,  90.0f, 100.0f,  95.0f, 115.0f,  0.5f,  0.5f,  5.0f,  6.0f, 22.0f, 0.3f },
    { "02 Mix Bus",   "Wide M/S Bus Glue",     4, 1, 1, 0, 0, 0, 1,  0.4f, 0.4f,  0.5f, 1.1f, -15.0f, -19.0f,  2.2f,  1.6f, 30.0f, 50.0f, 280.0f, 400.0f, 100.0f, 100.0f,  95.0f, -0.5f,  0.0f, 12.0f, 36.0f, 26.0f, 0.3f },

    // 03 DRUMS & PERCUSSION (7)
    { "03 Drums",     "Drum Bus Punch",        1, 0, 0, 0, 0, 0, 1,  1.5f, 1.5f,  1.2f, 1.2f, -17.0f, -17.0f,  4.0f,  4.0f, 15.0f, 15.0f,  80.0f,  80.0f,  90.0f,  88.0f, 130.0f,  0.8f,  0.0f,  4.0f, 36.0f, 25.0f, 0.0f },
    { "03 Drums",     "Parallel FET Smash",    2, 0, 0, 0, 0, 0, 2,  4.0f, 4.0f,  0.0f, 0.0f, -28.0f, -28.0f, 12.0f, 12.0f,  0.3f,  0.3f,  50.0f,  50.0f,  40.0f,  70.0f, 140.0f,  1.5f,  1.5f,  2.0f, 36.0f, 65.0f, 0.0f },
    { "03 Drums",     "Snare Crack",           2, 0, 0, 0, 0, 0, 1,  1.5f, 1.5f,  1.4f, 1.4f, -18.0f, -18.0f,  6.0f,  6.0f,  6.0f,  6.0f,  60.0f,  60.0f, 100.0f, 100.0f, 110.0f,  1.0f,  3.0f,  2.0f, 36.0f, 45.0f, 0.0f },
    { "03 Drums",     "Room Explode",          2, 0, 0, 0, 0, 1, 2,  4.5f, 4.5f,  0.5f, 0.5f, -30.0f, -30.0f, 20.0f, 20.0f,  0.2f,  0.2f,  90.0f,  90.0f,  75.0f,  60.0f,  80.0f,  1.2f,  0.0f,  1.0f, 36.0f, 75.0f, 0.0f },
    { "03 Drums",     "Kick Tightener",        1, 0, 0, 0, 0, 0, 1,  1.0f, 1.0f,  1.0f, 1.0f, -16.0f, -16.0f,  4.0f,  4.0f, 12.0f, 12.0f,  70.0f,  70.0f, 100.0f, 100.0f,  40.0f, -1.2f,  0.0f,  3.0f, 36.0f, 20.0f, 0.0f },
    { "03 Drums",     "Overhead Smooth",       3, 0, 0, 0, 0, 0, 1,  0.0f, 0.0f,  1.1f, 1.1f, -18.0f, -18.0f,  3.0f,  3.0f, 20.0f, 20.0f, 280.0f, 280.0f, 100.0f,  85.0f, 180.0f,  1.0f,  0.0f, 10.0f, 36.0f, 20.0f, 0.3f },
    { "03 Drums",     "M/S Punch & Air",       1, 1, 1, 0, 0, 0, 1,  1.0f, 1.0f,  1.2f, 1.5f, -16.0f, -22.0f,  4.0f,  2.5f, 12.0f, 25.0f,  80.0f, 180.0f,  90.0f, 100.0f, 115.0f,  0.6f,  0.0f,  5.0f, 36.0f, 28.0f, 0.2f },

    // 04 VOCALS (6)
    { "04 Vocals",    "Silky Opto Leveller",   3, 0, 0, 0, 0, 0, 1,  0.0f, 0.0f,  2.0f, 2.0f, -20.0f, -20.0f,  3.0f,  3.0f, 25.0f, 25.0f, 350.0f, 350.0f, 100.0f, 100.0f,  90.0f,  0.2f,  0.0f, 12.0f, 36.0f, 22.0f, 0.3f },
    { "04 Vocals",    "Upfront Pop FET",       2, 0, 0, 0, 0, 0, 1,  1.2f, 1.2f,  1.8f, 1.8f, -19.0f, -19.0f,  4.0f,  4.0f,  1.5f,  1.5f,  70.0f,  70.0f, 100.0f, 100.0f, 110.0f,  1.0f,  2.0f,  3.0f, 36.0f, 35.0f, 0.2f },
    { "04 Vocals",    "Warm Tube Lead",        5, 0, 0, 0, 0, 0, 1,  1.0f, 1.0f,  1.6f, 1.6f, -19.0f, -19.0f,  3.5f,  3.5f, 12.0f, 12.0f, 200.0f, 200.0f, 100.0f, 100.0f,  85.0f, -0.2f,  0.5f,  9.0f, 36.0f, 42.0f, 0.3f },
    { "04 Vocals",    "De-Harsh Air",          3, 0, 0, 0, 0, 0, 1,  0.0f, 0.0f,  1.2f, 1.2f, -18.0f, -18.0f,  3.5f,  3.5f,  8.0f,  8.0f, 180.0f, 180.0f, 100.0f, 100.0f, 120.0f,  2.8f,  3.5f,  8.0f, 10.0f, 18.0f, 0.4f },
    { "04 Vocals",    "Aggressive Rap Bite",   2, 0, 0, 0, 0, 1, 2,  2.0f, 2.0f,  2.2f, 2.2f, -22.0f, -22.0f,  8.0f,  8.0f,  0.5f,  0.5f,  55.0f,  55.0f,  90.0f, 100.0f, 115.0f,  1.4f,  2.5f,  2.0f, 36.0f, 55.0f, 0.0f },
    { "04 Vocals",    "Gentle Intimate",       4, 0, 0, 0, 0, 0, 1,  0.2f, 0.2f,  1.4f, 1.4f, -21.0f, -21.0f,  2.2f,  2.2f, 20.0f, 20.0f, 320.0f, 320.0f, 100.0f, 100.0f,  80.0f, -0.4f,  0.0f, 14.0f, 36.0f, 18.0f, 0.3f },

    // 05 BASS & LOW END (5)
    { "05 Bass",      "DI Bass Lock",          2, 0, 0, 0, 0, 0, 1,  1.5f, 1.5f,  1.5f, 1.5f, -20.0f, -20.0f,  6.0f,  6.0f,  4.0f,  4.0f,  75.0f,  75.0f, 100.0f, 100.0f,  35.0f, -0.5f,  0.0f,  4.0f, 36.0f, 40.0f, 0.0f },
    { "05 Bass",      "Sub-Safe Bus Glue",     1, 0, 0, 0, 0, 0, 1,  0.8f, 0.8f,  1.0f, 1.0f, -17.0f, -17.0f,  3.5f,  3.5f, 18.0f, 18.0f, 110.0f, 110.0f, 100.0f, 100.0f,  95.0f, -1.0f,  0.0f,  6.0f, 36.0f, 20.0f, 0.2f },
    { "05 Bass",      "Thick Tube Weight",     5, 0, 0, 0, 0, 0, 1,  1.8f, 1.8f,  1.2f, 1.2f, -18.0f, -18.0f,  3.0f,  3.0f, 15.0f, 15.0f, 220.0f, 220.0f, 100.0f, 100.0f,  40.0f, -1.5f,  0.0f, 10.0f, 36.0f, 55.0f, 0.3f },
    { "05 Bass",      "Clean Synth Control",   0, 0, 0, 0, 0, 0, 1,  0.0f, 0.0f,  1.2f, 1.2f, -16.0f, -16.0f,  4.0f,  4.0f,  3.0f,  3.0f,  90.0f,  90.0f, 100.0f, 100.0f,  30.0f,  0.0f,  0.0f,  4.0f, 36.0f,  0.0f, 0.8f },
    { "05 Bass",      "Vari-Mu Roundness",     4, 0, 0, 0, 0, 0, 1,  0.6f, 0.6f,  1.0f, 1.0f, -18.0f, -18.0f,  2.8f,  2.8f, 22.0f, 22.0f, 280.0f, 280.0f, 100.0f, 100.0f,  50.0f, -0.8f,  0.0f, 12.0f, 36.0f, 35.0f, 0.3f },

    // 06 INSTRUMENTS (7)
    { "06 Instruments","Acoustic Guitar Tame", 3, 0, 0, 0, 0, 0, 1,  0.0f, 0.0f,  1.2f, 1.2f, -19.0f, -19.0f,  3.0f,  3.0f, 18.0f, 18.0f, 260.0f, 260.0f, 100.0f, 100.0f, 110.0f,  0.6f,  0.5f, 10.0f, 36.0f, 20.0f, 0.3f },
    { "06 Instruments","Electric Crunch Glue", 1, 0, 0, 0, 0, 0, 1,  0.8f, 0.8f,  1.0f, 1.0f, -17.0f, -17.0f,  3.5f,  3.5f, 12.0f, 12.0f, 100.0f, 100.0f, 100.0f,  90.0f, 100.0f,  0.4f,  1.5f,  5.0f, 36.0f, 28.0f, 0.2f },
    { "06 Instruments","Dual-Mono Wide Guitars",5,1, 0, 0, 0, 0, 1,  1.0f, 1.0f,  1.0f, 1.0f, -18.0f, -18.0f,  3.0f,  3.0f, 14.0f, 14.0f, 180.0f, 180.0f, 100.0f,   0.0f,  95.0f,  0.0f,  0.0f,  8.0f, 36.0f, 38.0f, 0.2f },
    { "06 Instruments","Piano Body & Sustain", 4, 0, 0, 0, 0, 0, 1,  0.2f, 0.2f,  1.0f, 1.0f, -19.0f, -19.0f,  2.5f,  2.5f, 25.0f, 25.0f, 380.0f, 380.0f, 100.0f, 100.0f,  65.0f, -0.4f,  0.0f, 13.0f, 36.0f, 24.0f, 0.3f },
    { "06 Instruments","Keys M/S Velvet",      3, 1, 1, 0, 0, 0, 1,  0.0f, 0.0f,  0.4f, 1.4f, -17.0f, -21.0f,  2.8f,  2.0f, 25.0f, 40.0f, 300.0f, 420.0f, 100.0f, 100.0f,  80.0f, -0.2f,  0.0f, 11.0f, 36.0f, 22.0f, 0.3f },
    { "06 Instruments","Strings & Pads Silk",  4, 0, 0, 0, 1, 0, 1,  0.0f, 0.0f,  0.0f, 0.0f, -20.0f, -20.0f,  2.0f,  2.0f, 45.0f, 45.0f, 600.0f, 600.0f, 100.0f, 100.0f,  90.0f, -0.6f,  0.0f, 16.0f, 36.0f, 20.0f, 0.4f },
    { "06 Instruments","Funk Guitar Snap",     2, 0, 0, 0, 0, 0, 1,  1.0f, 1.0f,  1.4f, 1.4f, -18.0f, -18.0f,  5.0f,  5.0f,  8.0f,  8.0f,  50.0f,  50.0f, 100.0f, 100.0f, 120.0f,  1.0f,  2.0f,  3.0f, 36.0f, 32.0f, 0.0f },

    // 07 SIDECHAIN & CREATIVE (5)
    { "07 Sidechain", "Clean Kick Duck",       0, 0, 0, 1, 0, 0, 1,  0.0f, 0.0f,  0.0f, 0.0f, -24.0f, -24.0f,  6.0f,  6.0f,  0.5f,  0.5f,  95.0f,  95.0f, 100.0f, 100.0f, 120.0f,  0.0f,  0.0f,  3.0f, 36.0f,  0.0f, 0.5f },
    { "07 Sidechain", "Pumping House Groove",  1, 0, 0, 1, 0, 0, 1,  0.0f, 0.0f,  0.0f, 0.0f, -28.0f, -28.0f,  8.0f,  8.0f,  1.0f,  1.0f, 140.0f, 140.0f, 100.0f, 100.0f, 100.0f,  0.4f,  0.0f,  4.0f, 36.0f, 15.0f, 0.3f },
    { "07 Sidechain", "Vocal-Keyed Bed Duck",  3, 0, 0, 1, 0, 0, 1,  0.0f, 0.0f,  0.0f, 0.0f, -26.0f, -26.0f,  3.5f,  3.5f, 15.0f, 15.0f, 280.0f, 280.0f, 100.0f, 100.0f, 140.0f,  0.5f,  1.0f, 10.0f,  6.0f, 10.0f, 0.3f },
    { "07 Creative",  "Heavy Transformer Color",5,0, 0, 0, 0, 1, 2,  2.5f, 2.5f, -1.5f,-1.5f,  -6.0f,  -6.0f,  1.2f,  1.2f, 40.0f, 40.0f, 300.0f, 300.0f,  85.0f, 100.0f,  60.0f, -0.5f,  0.0f, 12.0f, 36.0f, 90.0f, 0.0f },
    { "07 Creative",  "Parallel Energy Boost", 2, 0, 0, 0, 0, 0, 2,  3.5f, 3.5f,  0.2f, 0.2f, -26.0f, -26.0f, 10.0f, 10.0f,  2.0f,  2.0f,  75.0f,  75.0f,  30.0f,  80.0f, 110.0f,  1.0f,  1.0f,  3.0f, 36.0f, 60.0f, 0.0f },
    { "08 Tube", "Vari-Mu Mix Bus", 4, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, -17, -17, 2, 2, 30, 30, 200, 200, 100, 100, 90, 0, 0, 9, 4, 28, 0.3f,
      { nbundle::tube::colour, nbundle::tube::stock, 28, 3, -25, 30, 25 } },
    { "08 Tube", "Vocal Velvet", 3, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, -21, -21, 3, 3, 12, 12, 165, 165, 100, 100, 100, 0, 0, 8, 8, 42, 0.5f,
      { nbundle::tube::colour, nbundle::tube::vintage, 42, 2, -58, 22, 34 } },
    { "08 Tube", "Line Amp", 5, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, -18, -18, 2, 2, 20, 20, 180, 180, 100, 100, 80, 0, 0, 6, 8, 45, 0,
      { nbundle::tube::line, nbundle::tube::vintage, 45, -1, -38, 60, 55 } },
    { "08 Tube", "Broadcast 6A Slam", 4, 0, 0, 0, 0, 0, 2, 1.5f, 1.5f, 0.5f, 0.5f, -21, -21, 4.5f, 4.5f, 18, 18, 240, 240, 100, 100, 85, 0, 0, 10, 14, 52, 0.2f,
      { nbundle::tube::colour, nbundle::tube::vintage, 52, -2, -42, 62, 54, 1, 35, -1.8f, 340 } },
    { "08 Tube", "MEQ Vocal Presence", 4, 0, 0, 0, 0, 0, 2, 0.5f, 0.5f, 1.2f, 1.2f, -20, -20, 3.0f, 3.0f, 22, 22, 260, 260, 100, 100, 95, 0, 0, 12, 12, 38, 0.3f,
      { nbundle::tube::colour, nbundle::tube::vintage, 38, 1.5f, -65, 35, 40, 0, -45, 2.8f, 2400 } },
}};

static constexpr int kNumFactoryPresets = static_cast<int>(kFactoryPresets.size());

juce::File normalisePresetFile(const juce::File& file)
{
    if (file.hasFileExtension(kPresetFileExtension))
        return file;

    return file.withFileExtension(kPresetFileExtension);
}

juce::File defaultPresetDirectory()
{
    return juce::File::getSpecialLocation(juce::File::userMusicDirectory)
        .getChildFile("Audio Music Apps")
        .getChildFile("nComp")
        .getChildFile("Presets");
}

juce::String presetDisplayName(const juce::File& presetFile)
{
    const auto presetDirectory = defaultPresetDirectory();
    auto relativePath = presetFile.getRelativePathFrom(presetDirectory);

    if (relativePath.isEmpty())
        relativePath = presetFile.getFileName();

    if (relativePath.endsWithIgnoreCase(kPresetFileExtension))
        relativePath = relativePath.dropLastCharacters(juce::String(kPresetFileExtension).length());

    return relativePath.replaceCharacter('\\', '/');
}

juce::String getPresetNameForIndex(int index)
{
    if (index <= 0)
        return "Manual";

    const int presetIdx = index - 1;
    if (presetIdx >= 0 && presetIdx < kNumFactoryPresets)
    {
        const auto& p = kFactoryPresets[static_cast<size_t>(presetIdx)];
        return juce::String(p.category).fromFirstOccurrenceOf(" ", false, false) + " / " + p.name;
    }

    return "Manual";
}

template <typename SetFloatFn, typename SetChoiceFn>
void applyPresetValues(int index, SetFloatFn&& setFloat, SetChoiceFn&& setChoice)
{
    const int presetIdx = index - 1;
    if (presetIdx < 0 || presetIdx >= kNumFactoryPresets)
        return;

    const auto& p = kFactoryPresets[static_cast<size_t>(presetIdx)];

    setChoice(NComp::params::power, 0);
    setChoice(NComp::params::sidechainListen, 0);
    setChoice(NComp::params::delta, 0);
    setChoice(NComp::params::link, p.link);
    setChoice(NComp::params::mslr, p.mslr);
    setChoice(NComp::params::sidechain, p.sidechain);
    setChoice(NComp::params::autoGain, p.autoGain);
    setChoice(NComp::params::autoRelease, 1);
    setChoice(NComp::params::softClip, p.softClip);
    setChoice(NComp::params::oversampling, p.oversampling);

    setFloat(NComp::params::character, static_cast<float>(p.character));
    setFloat(NComp::params::input1, p.in1);
    setFloat(NComp::params::input2, p.in2);
    setFloat(NComp::params::output1, p.out1);
    setFloat(NComp::params::output2, p.out2);
    setFloat(NComp::params::threshold1, p.thr1);
    setFloat(NComp::params::threshold2, p.thr2);
    setFloat(NComp::params::ratio1, p.rat1);
    setFloat(NComp::params::ratio2, p.rat2);
    setFloat(NComp::params::attack1, p.att1);
    setFloat(NComp::params::attack2, p.att2);
    setFloat(NComp::params::release1, p.rel1);
    setFloat(NComp::params::release2, p.rel2);
    setFloat(NComp::params::mix, p.mix);
    setFloat(NComp::params::linkAmount, p.linkAmount);
    setFloat(NComp::params::sidechainHpf, p.scHpf);
    setFloat(NComp::params::sidechainLpf, 20000.0f);
    setFloat(NComp::params::sidechainTilt, p.scTilt);
    setFloat(NComp::params::sidechainFocus, p.scFocus);
    setFloat(NComp::params::sidechainFocusFreq, 2500.0f);
    setFloat(NComp::params::knee, p.knee);
    setFloat(NComp::params::range, p.range);
    setFloat(NComp::params::drive, p.drive);
    setFloat(NComp::params::lookahead, p.lookahead);
    nbundle::tube::forEach(NComp::params::kTube, p.tube, false, setFloat);
}

bool isFlatPresetState(const juce::ValueTree& tree)
{
    if (!tree.isValid() || tree.getNumChildren() != 0)
        return false;

    return std::any_of(kPresetParamIds.begin(), kPresetParamIds.end(), [&tree] (const char* paramId)
    {
        return tree.hasProperty(paramId);
    });
}

juce::ValueTree convertFlatPresetState(const juce::ValueTree& flatState)
{
    juce::ValueTree converted(flatState.getType());

    for (int propertyIndex = 0; propertyIndex < flatState.getNumProperties(); ++propertyIndex)
    {
        const auto propertyName = flatState.getPropertyName(propertyIndex);
        const auto propertyNameString = propertyName.toString();
        const auto isParameterProperty = std::find_if(kPresetParamIds.begin(), kPresetParamIds.end(), [&propertyNameString] (const char* paramId)
        {
            return propertyNameString == paramId;
        }) != kPresetParamIds.end();

        if (isParameterProperty)
            continue;

        converted.setProperty(propertyName, flatState.getProperty(propertyName), nullptr);
    }

    for (const auto* paramId : kPresetParamIds)
    {
        if (!flatState.hasProperty(paramId))
            continue;

        juce::ValueTree paramNode(kApvtsValueNodeType);
        paramNode.setProperty(kApvtsIdProperty, paramId, nullptr);
        paramNode.setProperty(kApvtsValueProperty, flatState.getProperty(paramId), nullptr);
        converted.appendChild(paramNode, nullptr);
    }

    return converted;
}

} // namespace

NCompAudioProcessor::NCompAudioProcessor()
    : juce::AudioProcessor(BusesProperties()
                               .withInput("Main Input", juce::AudioChannelSet::stereo(), true)
                               .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)
                               .withOutput("Output", juce::AudioChannelSet::stereo(), true))
    , apvts(*this, &undoManager, "ncomp_params", NComp::params::createLayout())
{
    dsp.bindParameters(apvts);
    for (const auto* id : kObservedParamIds)
        apvts.addParameterListener(id, this);

    initialiseABSlotsFromCurrentState();
}

NCompAudioProcessor::~NCompAudioProcessor()
{
    cancelPendingUpdate();

    for (const auto* id : kObservedParamIds)
        apvts.removeParameterListener(id, this);
}

void NCompAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    const auto layout = getBusesLayout();
    cachedMainInChannels = layout.getMainInputChannels();
    cachedMainOutChannels = layout.getMainOutputChannels();
    cachedHasSidechain = (layout.inputBuses.size() > 1 && !layout.inputBuses[1].isDisabled());

    juce::dsp::ProcessSpec spec{};
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32>(juce::jmax(1, samplesPerBlock));
    spec.numChannels = static_cast<juce::uint32>(juce::jmax(1, cachedMainOutChannels));
    dsp.bindParameters(apvts);
    dsp.prepare(spec);
    safetyGuard.prepare(sampleRate);
    meterL.store(0.0f);
    meterR.store(0.0f);
    transferInputDb.store(-60.0f);
    transferOutputDb.store(-60.0f);
    transferReductionDb.store(0.0f);

    latencyReporter.reportImmediate(dsp.getLatencySamples());
}

void NCompAudioProcessor::releaseResources()
{
}

int NCompAudioProcessor::getNumPrograms()
{
    return kNumFactoryPresets + 1;
}

int NCompAudioProcessor::getCurrentProgram()
{
    return currentProgramIndex.load();
}

void NCompAudioProcessor::setCurrentProgram(int index)
{
    const int clampedIndex = juce::jlimit(0, getNumPrograms() - 1, index);

    if (clampedIndex == 0)
    {
        setCurrentPresetInfo(PresetKind::manual, 0, {}, false);
        return;
    }

    auto setFloat = [this](const char* id, float value)
    {
        if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(apvts.getParameter(id)))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    };

    auto setChoice = [this](const char* id, int value)
    {
        if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(apvts.getParameter(id)))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(static_cast<float>(value)));
    };

    suppressCallbacks.store(true);
    applyingFactoryPreset.store(true);
    applyPresetValues(clampedIndex, setFloat, setChoice);
    applyingFactoryPreset.store(false);
    suppressCallbacks.store(false);
    initialiseABSlotsFromCurrentState();
    setCurrentPresetInfo(PresetKind::factory, clampedIndex, {}, false);
}

const juce::String NCompAudioProcessor::getProgramName(int index)
{
    return getPresetNameForIndex(juce::jlimit(0, getNumPrograms() - 1, index));
}

NCompAudioProcessor::FactoryPresetMeta NCompAudioProcessor::getFactoryPresetMeta(int programIndex) const noexcept
{
    const int idx = programIndex - 1;
    if (idx >= 0 && idx < kNumFactoryPresets)
    {
        const auto& p = kFactoryPresets[static_cast<size_t>(idx)];
        return { p.category, p.name };
    }
    return { "", "Manual" };
}

NCompAudioProcessor::PresetKind NCompAudioProcessor::getCurrentPresetKind() const noexcept
{
    return presetKindFromInt(currentPresetKind.load());
}

juce::String NCompAudioProcessor::getCurrentPresetName() const
{
    switch (getCurrentPresetKind())
    {
        case PresetKind::factory:
            return getPresetNameForIndex(currentProgramIndex.load());

        case PresetKind::user:
        {
            const juce::ScopedLock lock(stateLock);
            auto presetFile = juce::File(currentUserPresetPath);
            return presetFile.existsAsFile() || presetFile.getFullPathName().isNotEmpty()
                ? presetDisplayName(presetFile)
                : juce::String("User Preset");
        }

        case PresetKind::manual:
        default:
            return "Manual";
    }
}

juce::File NCompAudioProcessor::getCurrentPresetFile() const
{
    const juce::ScopedLock lock(stateLock);
    return juce::File(currentUserPresetPath);
}

juce::File NCompAudioProcessor::getUserPresetDirectory() const
{
    return defaultPresetDirectory();
}

std::vector<juce::File> NCompAudioProcessor::getUserPresetFiles() const
{
    auto presetDirectory = getUserPresetDirectory();
    std::vector<juce::File> presetFiles;

    if (!presetDirectory.exists())
        return presetFiles;

    auto files = presetDirectory.findChildFiles(juce::File::findFiles, true, juce::String("*") + kPresetFileExtension);
    presetFiles.assign(files.begin(), files.end());

    std::sort(presetFiles.begin(), presetFiles.end(), [] (const juce::File& lhs, const juce::File& rhs)
    {
        return presetDisplayName(lhs).compareIgnoreCase(presetDisplayName(rhs)) < 0;
    });

    return presetFiles;
}

bool NCompAudioProcessor::loadPresetFromFile(const juce::File& file, juce::String* errorMessage)
{
    juce::ValueTree presetState;
    juce::String message;
    auto presetFile = normalisePresetFile(file);

    if (!readPresetStateFromFile(presetFile, presetState, message))
    {
        if (errorMessage != nullptr)
            *errorMessage = message;
        return false;
    }

    applyPresetMetadata(presetState, PresetKind::user, 0, presetFile, false);

    suppressCallbacks.store(true);
    nbundle::tube::migrate(presetState, NComp::params::kTube, false);
    apvts.replaceState(presetState);
    suppressCallbacks.store(false);

    initialiseABSlotsFromCurrentState();
    setCurrentPresetInfo(PresetKind::user, 0, presetFile, false);
    return true;
}

bool NCompAudioProcessor::savePresetToFile(const juce::File& file, juce::String* errorMessage)
{
    auto presetFile = normalisePresetFile(file);
    auto parentDirectory = presetFile.getParentDirectory();

    if (!parentDirectory.exists() && !parentDirectory.createDirectory())
    {
        if (errorMessage != nullptr)
            *errorMessage = "Unable to create preset directory.";
        return false;
    }

    auto presetState = apvts.copyState();
    applyPresetMetadata(presetState, PresetKind::user, 0, presetFile, false);

    auto xml = presetState.createXml();
    if (xml == nullptr || !presetFile.replaceWithText(xml->toString()))
    {
        if (errorMessage != nullptr)
            *errorMessage = "Unable to write preset file.";
        return false;
    }

    setCurrentPresetInfo(PresetKind::user, 0, presetFile, false);
    return true;
}

bool NCompAudioProcessor::deletePresetFile(const juce::File& file, juce::String* errorMessage)
{
    auto presetFile = normalisePresetFile(file);
    if (!presetFile.existsAsFile())
    {
        if (errorMessage != nullptr)
            *errorMessage = "Preset file does not exist.";
        return false;
    }

    if (!presetFile.deleteFile())
    {
        if (errorMessage != nullptr)
            *errorMessage = "Unable to delete preset file.";
        return false;
    }

    if (getCurrentPresetKind() == PresetKind::user && getCurrentPresetFile() == presetFile)
        markCurrentStateAsManual();

    return true;
}

void NCompAudioProcessor::markCurrentStateAsManual()
{
    setCurrentPresetInfo(PresetKind::manual, 0, {}, false);
}

void NCompAudioProcessor::copyActiveABSlotToInactive()
{
    const juce::ScopedLock lock(stateLock);
    const int sourceSlot = juce::jlimit(0, 1, currentABSlot);
    const int targetSlot = 1 - sourceSlot;

    captureABSlot(sourceSlot);

    auto copiedState = abSlots[static_cast<size_t>(sourceSlot)].isValid()
        ? abSlots[static_cast<size_t>(sourceSlot)].createCopy()
        : apvts.copyState();

    abSlots[static_cast<size_t>(targetSlot)] = copiedState;
    updateHostDisplay();
}

void NCompAudioProcessor::selectABSlot(int slot)
{
    const int targetSlot = juce::jlimit(0, 1, slot);

    if (targetSlot == currentABSlot)
        return;

    const juce::ScopedLock lock(stateLock);
    suppressCallbacks.store(true);
    captureABSlot(currentABSlot);
    restoreABSlot(targetSlot);
    currentABSlot = targetSlot;
    suppressCallbacks.store(false);
    updateHostDisplay();
}

bool NCompAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainOut = layouts.getMainOutputChannelSet();
    const auto mainIn = layouts.getMainInputChannelSet();

    const bool validOut = (mainOut == juce::AudioChannelSet::stereo() || mainOut == juce::AudioChannelSet::mono());
    const bool validIn = (mainIn == mainOut)
                      || (mainIn == juce::AudioChannelSet::mono() && mainOut == juce::AudioChannelSet::stereo());
    if (!validOut || !validIn)
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto side = layouts.inputBuses[1];
        if (!side.isDisabled()
            && side != juce::AudioChannelSet::stereo()
            && side != juce::AudioChannelSet::mono())
            return false;
    }

    return true;
}

void NCompAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0)
        return;

    auto mainInput = getBusBuffer(buffer, true, 0);
    auto mainOutput = getBusBuffer(buffer, false, 0);

    const int inCh = mainInput.getNumChannels();
    const int outCh = mainOutput.getNumChannels();

    if (inCh == 1 && outCh >= 2)
    {
        if (mainOutput.getWritePointer(0) != mainInput.getReadPointer(0))
            mainOutput.copyFrom(0, 0, mainInput.getReadPointer(0), numSamples);
        for (int ch = 1; ch < outCh; ++ch)
            mainOutput.copyFrom(ch, 0, mainInput.getReadPointer(0), numSamples);
    }
    else if (inCh >= outCh && outCh > 0)
    {
        for (int ch = 0; ch < outCh; ++ch)
        {
            if (mainOutput.getWritePointer(ch) != mainInput.getReadPointer(ch))
                mainOutput.copyFrom(ch, 0, mainInput.getReadPointer(ch), numSamples);
        }
    }
    else
    {
        mainOutput.clear();
    }

    juce::AudioBuffer<float>* scBuffer = nullptr;
    juce::AudioBuffer<float> scView;

    if (cachedHasSidechain && getBusCount(true) > 1)
    {
        scView = getBusBuffer(buffer, true, 1);
        if (scView.getNumChannels() > 0)
            scBuffer = &scView;
    }

    dsp.process(mainOutput, scBuffer, apvts, meterL, meterR, transferInputDb, transferOutputDb, transferReductionDb);
    safetyGuard.process(mainOutput);
    latencyReporter.report(dsp.getLatencySamples());
}

void NCompAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    juce::ValueTree root(kStateRootType);
    root.setProperty(kStateProgramProperty, currentProgramIndex.load(), nullptr);
    root.setProperty(kStatePresetKindProperty, currentPresetKind.load(), nullptr);
    root.setProperty(kStatePresetDirtyProperty, currentPresetDirty.load(), nullptr);
    root.setProperty(kStatePresetPathProperty, getCurrentPresetFile().getFullPathName(), nullptr);

    {
        const juce::ScopedLock lock(stateLock);
        auto current = apvts.copyState();
        applyPresetMetadata(current,
                            getCurrentPresetKind(),
                            currentProgramIndex.load(),
                            juce::File(currentUserPresetPath),
                            currentPresetDirty.load());
        current.setProperty(kStateRoleProperty, kStateRoleCurrent, nullptr);
        root.addChild(current, -1, nullptr);
    }

    juce::MemoryOutputStream mos(destData, false);
    root.writeToStream(mos);
}

void NCompAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto tree = juce::ValueTree::readFromData(data, sizeInBytes); tree.isValid())
    {
        if (tree.hasType(kStateRootType))
        {
            juce::ValueTree current;

            for (int i = 0; i < tree.getNumChildren(); ++i)
            {
                auto child = tree.getChild(i);
                if (child.getProperty(kStateRoleProperty).toString() == kStateRoleCurrent)
                    current = child;
            }

            if (!current.isValid() && tree.getNumChildren() > 0)
                current = tree.getChild(0);

            if (current.isValid())
            {
                nbundle::tube::migrate(current, NComp::params::kTube, false);
                apvts.replaceState(current);
                restorePresetMetadata(current);
                initialiseABSlotsFromCurrentState();
            }
            return;
        }

        // Legacy format compatibility: APVTS state was stored directly.
        nbundle::tube::migrate(tree, NComp::params::kTube, false);
        apvts.replaceState(tree);
        restorePresetMetadata(tree);
        initialiseABSlotsFromCurrentState();
    }
}

void NCompAudioProcessor::parameterChanged(const juce::String& parameterID, float)
{
    if (suppressCallbacks.load())
        return;

    const auto markPresetDirty = [this]()
    {
        if (!applyingFactoryPreset.load())
            currentPresetDirty.store(true);
    };

    if (parameterID == NComp::params::link)
    {
        markPresetDirty();

        if (!isLinkOn())
            return;

        pendingLinkSyncAll.store(true);
        triggerAsyncUpdate();
        return;
    }

    if (!isLinkOn())
    {
        markPresetDirty();
        return;
    }

    for (size_t index = 0; index < kLinkedPairs.size(); ++index)
    {
        const auto& pair = kLinkedPairs[index];

        if (parameterID == pair.first)
        {
            markPresetDirty();
            pendingMirrorPairIndex.store(static_cast<int>(index));
            pendingMirrorDirection.store(1);
            triggerAsyncUpdate();
            return;
        }
        else if (parameterID == pair.second)
        {
            markPresetDirty();
            pendingMirrorPairIndex.store(static_cast<int>(index));
            pendingMirrorDirection.store(2);
            triggerAsyncUpdate();
            return;
        }
    }

    markPresetDirty();
}

void NCompAudioProcessor::handleAsyncUpdate()
{
    if (pendingLinkSyncAll.exchange(false) && isLinkOn())
    {
        suppressCallbacks.store(true);
        for (const auto& pair : kLinkedPairs)
            mirrorParameterValue(pair.first, pair.second);
        suppressCallbacks.store(false);
    }

    const int pendingPair = pendingMirrorPairIndex.exchange(-1);
    const int pendingDirection = pendingMirrorDirection.exchange(0);

    if (!isLinkOn() || pendingPair < 0 || pendingPair >= static_cast<int>(kLinkedPairs.size()) || pendingDirection == 0)
        return;

    const auto& pair = kLinkedPairs[static_cast<size_t>(pendingPair)];
    suppressCallbacks.store(true);

    if (pendingDirection == 1)
        mirrorParameterValue(pair.first, pair.second);
    else if (pendingDirection == 2)
        mirrorParameterValue(pair.second, pair.first);

    suppressCallbacks.store(false);
}

void NCompAudioProcessor::mirrorParameterValue(const char* sourceId, const char* targetId)
{
    auto* source = apvts.getParameter(sourceId);
    auto* target = apvts.getParameter(targetId);

    if (source == nullptr || target == nullptr)
        return;

    if (std::abs(source->getValue() - target->getValue()) < 1.0e-6f)
        return;

    target->setValueNotifyingHost(source->getValue());
}

bool NCompAudioProcessor::isLinkOn() const
{
    return getChoiceIndex(NComp::params::link) == 0;
}

int NCompAudioProcessor::getChoiceIndex(const char* id) const
{
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(apvts.getParameter(id)))
        return choice->getIndex();
    return 0;
}

NCompAudioProcessor::PresetKind NCompAudioProcessor::presetKindFromInt(int value) noexcept
{
    switch (value)
    {
        case static_cast<int>(PresetKind::factory): return PresetKind::factory;
        case static_cast<int>(PresetKind::user): return PresetKind::user;
        case static_cast<int>(PresetKind::manual):
        default: return PresetKind::manual;
    }
}

void NCompAudioProcessor::setCurrentPresetInfo(PresetKind kind, int factoryIndex, const juce::File& userPresetFile, bool dirty)
{
    currentProgramIndex.store(kind == PresetKind::factory ? juce::jlimit(0, getNumPrograms() - 1, factoryIndex) : 0);
    currentPresetKind.store(static_cast<int>(kind));
    currentPresetDirty.store(dirty);

    const juce::ScopedLock lock(stateLock);
    currentUserPresetPath = kind == PresetKind::user ? userPresetFile.getFullPathName() : juce::String();
}

void NCompAudioProcessor::applyPresetMetadata(juce::ValueTree& state,
                                              PresetKind kind,
                                              int factoryIndex,
                                              const juce::File& userPresetFile,
                                              bool dirty) const
{
    state.setProperty(kStateProgramProperty, kind == PresetKind::factory ? factoryIndex : 0, nullptr);
    state.setProperty(kStatePresetKindProperty, static_cast<int>(kind), nullptr);
    state.setProperty(kStatePresetPathProperty, kind == PresetKind::user ? userPresetFile.getFullPathName() : juce::String(), nullptr);
    state.setProperty(kStatePresetDirtyProperty, dirty, nullptr);
}

void NCompAudioProcessor::restorePresetMetadata(const juce::ValueTree& state)
{
    const auto kind = presetKindFromInt(static_cast<int>(state.getProperty(kStatePresetKindProperty, static_cast<int>(PresetKind::manual))));
    const int factoryIndex = static_cast<int>(state.getProperty(kStateProgramProperty, 0));
    const auto presetPath = state.getProperty(kStatePresetPathProperty).toString();
    const bool dirty = static_cast<bool>(state.getProperty(kStatePresetDirtyProperty, false));

    setCurrentPresetInfo(kind, factoryIndex, juce::File(presetPath), dirty);
}

void NCompAudioProcessor::captureABSlot(int slot)
{
    if (slot < 0 || slot > 1)
        return;

    abSlots[static_cast<size_t>(slot)] = apvts.copyState();
}

void NCompAudioProcessor::restoreABSlot(int slot)
{
    if (slot < 0 || slot > 1)
        return;

    auto toRestore = abSlots[static_cast<size_t>(slot)].isValid() ? abSlots[static_cast<size_t>(slot)].createCopy()
                                                                   : apvts.copyState();
    applyPresetMetadata(toRestore,
                        getCurrentPresetKind(),
                        currentProgramIndex.load(),
                        juce::File(currentUserPresetPath),
                        currentPresetDirty.load());
    apvts.replaceState(toRestore);
}

void NCompAudioProcessor::initialiseABSlotsFromCurrentState()
{
    const juce::ScopedLock lock(stateLock);
    abSlots[0] = apvts.copyState();
    abSlots[1] = apvts.copyState();
    currentABSlot = 0;
}

bool NCompAudioProcessor::readPresetStateFromFile(const juce::File& file, juce::ValueTree& outState, juce::String& errorMessage)
{
    if (!file.existsAsFile())
    {
        errorMessage = "Preset file does not exist.";
        return false;
    }

    auto xml = juce::XmlDocument::parse(file);
    if (xml == nullptr)
    {
        errorMessage = "Preset file could not be parsed.";
        return false;
    }

    auto tree = juce::ValueTree::fromXml(*xml);
    if (!tree.isValid())
    {
        errorMessage = "Preset file does not contain valid state data.";
        return false;
    }

    if (tree.hasType(kStateRootType))
    {
        for (int i = 0; i < tree.getNumChildren(); ++i)
        {
            auto child = tree.getChild(i);
            if (child.getProperty(kStateRoleProperty).toString() == kStateRoleCurrent)
            {
                outState = child;
                return true;
            }
        }

        if (tree.getNumChildren() > 0)
        {
            outState = tree.getChild(0);
            return true;
        }

        errorMessage = "Preset state is empty.";
        return false;
    }

    outState = isFlatPresetState(tree) ? convertFlatPresetState(tree) : tree;
    return true;
}

juce::AudioProcessorEditor* NCompAudioProcessor::createEditor()
{
    return new NCompAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NCompAudioProcessor();
}
