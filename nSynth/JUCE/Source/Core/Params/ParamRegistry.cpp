#include "ParamRegistry.h"
#include "../DSP/Wavetables.h"

namespace nsynth
{
namespace
{
ParamSpec F (const char* suffix, const char* name, Section s, float lo, float hi, float def,
             Mapping m, float centre, const char* unit, int cc, const char*, const char* notes = "")
{
    ParamSpec p { suffix, name, s, Kind::floatParam };
    p.minValue = lo; p.maxValue = hi; p.defaultValue = def; p.mapping = m; p.skewCentre = centre;
    p.unit = unit; p.midiCC = cc; p.notes = notes;
    return p;
}

ParamSpec C (const char* suffix, const char* name, Section s, juce::StringArray choices, int def,
             int cc, const char*, const char* notes = "")
{
    ParamSpec p { suffix, name, s, Kind::choiceParam };
    p.minValue = 0.0f; p.maxValue = (float) (choices.size() - 1); p.defaultValue = (float) def;
    p.choices = std::move (choices); p.midiCC = cc; p.notes = notes;
    return p;
}

ParamSpec I (const char* suffix, const char* name, Section s, int lo, int hi, int def,
             const char* unit, int cc, const char*, const char* notes = "")
{
    ParamSpec p { suffix, name, s, Kind::intParam };
    p.minValue = (float) lo; p.maxValue = (float) hi; p.defaultValue = (float) def;
    p.unit = unit; p.midiCC = cc; p.notes = notes;
    return p;
}

ParamSpec B (const char* suffix, const char* name, Section s, bool def, int cc, const char*, const char* notes = "")
{
    ParamSpec p { suffix, name, s, Kind::boolParam };
    p.minValue = 0.0f; p.maxValue = 1.0f; p.defaultValue = def ? 1.0f : 0.0f;
    p.midiCC = cc; p.notes = notes;
    return p;
}

constexpr auto Lin = Mapping::linear;
constexpr auto Exp = Mapping::exponential;
constexpr auto Skw = Mapping::skewed;

const juce::StringArray tri3 { "Off", "1/2", "On" };
const juce::StringArray msegDivisions { "1/16", "1/8", "1/4", "1/2", "1 Bar", "2 Bars", "4 Bars", "8 Bars" };
const juce::StringArray msegModes { "Env", "Loop", "Free" };
constexpr const char* msegModeNotes =
    "Env: plays once from note-on and holds the end; Loop: restarts at note-on and repeats; Free: repeats on the layer clock.";

// Suffixes and names of the MSEG parameters, built once (ParamSpec keeps plain pointers to them).
struct MsegParameterNames
{
    std::array<std::array<std::string, 4>, kMaxMsegs> suffixes, names;
};

const MsegParameterNames& msegParameterNames()
{
    static const MsegParameterNames table = []
    {
        MsegParameterNames t;
        const char* suffixes[] = { "mode", "sync", "time", "div" };
        const char* names[] = { "Mode", "Sync", "Time", "Length" };
        for (int m = 0; m < kMaxMsegs; ++m)
            for (int f = 0; f < 4; ++f)
            {
                t.suffixes[(size_t) m][(size_t) f] = "mseg" + std::to_string (m + 1) + "_" + suffixes[f];
                t.names[(size_t) m][(size_t) f] = "MSEG" + std::to_string (m + 1) + " " + names[f];
            }
        return t;
    }();
    return table;
}

const char* msegName (int index, MsegField field)
{
    return msegParameterNames().names[(size_t) index][(size_t) field].c_str();
}
const juce::StringArray oscTarget { "DDS 1", "1 + 2", "DDS 2" };

std::vector<ParamSpec> buildLayerSpecs()
{
    using S = Section;
    return {
        // ---------------------------------------------------------------- DDS 1
        C (pid::dds1Wave, "DDS1 Waveform", S::dds1, { "Sine", "Sawtooth", "Square", "Triangle", "Noise", "Alt" }, 1, 29, "",
           "Saw: slightly convex analog ramp, Square: with AC-coupled plateau droop, Triangle: rounded tips; SUPER = 7-oscillator super saw."),
        C (pid::dds1Range, "DDS1 Range", S::dds1, { "64'", "32'", "16'", "8'", "4'", "2'" }, 3, 30, "p.33", "8' = concert pitch."),
        C (pid::dds1AltA, "DDS1 Alt Wave A", S::dds1, WaveBank::altWaveNames(), 0, -1, "p.33-34",
           "Alt waveform A: FM = 4-operator FM, PD = phase distortion, DG = digital spectra, WT = wavetable style."),
        C (pid::dds1AltB, "DDS1 Alt Wave B", S::dds1, WaveBank::altWaveNames(), 1, -1, "p.33-34",
           "Alt waveform B; PWM/WAVE morphs A->B."),

        // ---------------------------------------------------------------- DDS 2
        C (pid::dds2Wave, "DDS2 Waveform", S::dds2, { "Sine", "Sawtooth", "Square", "Triangle", "Noise", "Pulse" }, 1, 31, "p.36"),
        C (pid::dds2Range, "DDS2 Range", S::dds2, { "LFO", "32'", "16'", "8'", "4'", "2'" }, 3, 106, "p.36, 38",
           "LFO: DDS2 leaves the audio path, TUNE sets ~0.1-100 Hz."),
        F (pid::dds2Tune, "DDS2 Tune", S::dds2, -7.0f, 7.0f, 0.0f, Lin, 0, "st", 35, "p.36"),
        C (pid::dds2Mode, "DDS2 Mode", S::dds2, { "Norm / Sub Off", "Ring / Sub Square", "Sync / Sub Sine" }, 0, 36, "p.36-39",
           "Range=LFO: selects the sub oscillator (1 oct below DDS1)."),

        // ---------------------------------------------------------------- Mixer
        F (pid::mix, "Oscillator Mix", S::mixer, 0.0f, 1.0f, 0.0f, Lin, 0, "", 37, "p.40", "0 = DDS1 only, 1 = DDS2/Sub only."),
        F (pid::pan, "Layer Pan", S::mixer, -1.0f, 1.0f, 0.0f, Lin, 0, "", 10, "p.40", "Shift function of MIX."),

        // ---------------------------------------------------------------- DDS Modulator
        F (pid::modLfo1, "DDS Mod LFO1 Amount", S::ddsMod, 0.0f, 1.0f, 0.0f, Lin, 0, "", 21, "p.60", "Pitch mod depth (quadratic, max +/-12 st)."),
        F (pid::modEnv1, "DDS Mod ENV1 Amount", S::ddsMod, 0.0f, 1.0f, 0.0f, Lin, 0, "", 22, "p.60", "Pitch mod depth (quadratic, max +48 st)."),
        C (pid::modDest, "DDS Mod Destination", S::ddsMod, oscTarget, 1, 23, "p.60"),
        C (pid::superMode, "Super Mode", S::ddsMod, { "Off", "1/2", "On" }, 0, 24, "p.61"),
        F (pid::pwDetune, "PW / Detune", S::ddsMod, 0.0f, 1.0f, 0.0f, Lin, 0, "", 25, "p.62"),
        F (pid::pwmWave, "PWM / Wave", S::ddsMod, 0.0f, 1.0f, 0.0f, Lin, 0, "", 26, "p.62"),
        C (pid::pwmSource, "PWM / Wave Source", S::ddsMod, { "Manual", "LFO 1", "ENV 1" }, 0, 27, "p.62"),
        F (pid::crossMod, "Cross Mod", S::ddsMod, 0.0f, 1.0f, 0.0f, Lin, 0, "", 28, "p.63", "Exponential FM, max 4 octaves deviation."),
        F (pid::drift, "Drift", S::ddsMod, 0.0f, 1.0f, 0.0f, Lin, 0, "", 94, "p.62", "Shift function of PW/DETUNE."),

        // ---------------------------------------------------------------- VCF
        F (pid::hpf, "HPF Cutoff", S::vcf, 10.0f, 4000.0f, 10.0f, Exp, 0, "Hz", 95, "p.42", "1-pole 6 dB/oct."),
        F (pid::lpf, "LPF Cutoff", S::vcf, 15.0f, 25000.0f, 25000.0f, Exp, 0, "Hz", 74, "p.42", "Low-pass cutoff (see VCF Type)."),
        F (pid::res, "Resonance", S::vcf, 0.0f, 1.0f, 0.0f, Lin, 0, "", 71, "p.42", "Self-oscillates near max."),
        C (pid::vcfType, "VCF Type", S::vcf, { "Ladder 24", "Ladder 12", "Cascade 24", "SVF 12" }, 0, -1, "-",
           "Ladder 24/12: transistor ladder; Cascade 24: OTA cascade; SVF 12: state-variable filter."),
        C (pid::vcfDrive, "VCF Drive", S::vcf, { "Off", "1", "2" }, 0, 41, "p.42"),
        F (pid::vcfEnv, "VCF Env Amount", S::vcf, 0.0f, 1.0f, 0.0f, Lin, 0, "", 45, "p.42", "Max +8 octaves."),
        C (pid::vcfEnvSource, "VCF Env Source", S::vcf, { "ENV 1", "1 + 2", "ENV 2" }, 0, 44, "p.42"),
        F (pid::vcfLfo1, "VCF LFO1 Amount", S::vcf, 0.0f, 1.0f, 0.0f, Lin, 0, "", 46, "p.42", "Max +/-4 octaves."),
        F (pid::vcfDds2, "VCF DDS2 Amount", S::vcf, 0.0f, 1.0f, 0.0f, Lin, 0, "", 47, "p.42", "Audio-rate, max +/-4 octaves."),
        C (pid::vcfKeytrack, "VCF Keytrack", S::vcf, tri3, 0, 43, "p.43"),

        // ---------------------------------------------------------------- VCA
        F (pid::vcaEnv, "VCA Env Level", S::vca, 0.0f, 1.0f, 0.75f, Lin, 0, "", 7, "p.45",
           "Layer level; factory patches are matched in loudness with it."),
        F (pid::vcaLfo1, "VCA LFO1 Amount", S::vca, 0.0f, 1.0f, 0.0f, Lin, 0, "", 92, "p.45"),
        F (pid::vcaDds2, "VCA DDS2 Amount", S::vca, 0.0f, 1.0f, 0.0f, Lin, 0, "", 109, "p.45"),
        C (pid::vcaEnvMode, "VCA Env Mode", S::vca, { "ENV 2", "Fixed 1 (Gate)", "Fixed 2 (Gate+Rel)" }, 0, 49, "p.45"),

        // ---------------------------------------------------------------- ENV 1
        F (pid::env1AttackHold, "ENV1 Attack Hold", S::env1, 0.0f, 10.0f, 0.0f, Skw, 1.0f, "s", 52, "p.47"),
        F (pid::env1Attack, "ENV1 Attack", S::env1, 0.001f, 10.0f, 0.001f, Exp, 0, "s", 53, "p.47"),
        F (pid::env1DecayHold, "ENV1 Decay Hold", S::env1, 0.0f, 10.0f, 0.0f, Skw, 1.0f, "s", 32, "p.47"),
        F (pid::env1Decay, "ENV1 Decay", S::env1, 0.001f, 10.0f, 0.5f, Exp, 0, "s", 54, "p.48"),
        F (pid::env1Sustain, "ENV1 Sustain", S::env1, 0.0f, 1.0f, 0.5f, Lin, 0, "", 55, "p.48"),
        F (pid::env1Release, "ENV1 Release", S::env1, 0.001f, 10.0f, 0.3f, Exp, 0, "s", 56, "p.48"),
        C (pid::env1Mode, "ENV1 Mode", S::env1, { "Normal", "Inverted", "Loop" }, 0, 50, "p.48"),
        C (pid::env1Keytrack, "ENV1 Keytrack", S::env1, tri3, 0, 51, "p.49", "Shortens decay/release up the keyboard."),

        // ---------------------------------------------------------------- ENV 2
        F (pid::env2Attack, "ENV2 Attack", S::env2, 0.001f, 10.0f, 0.001f, Exp, 0, "s", 73, "p.52"),
        F (pid::env2DecayHold, "ENV2 Decay Hold", S::env2, 0.0f, 10.0f, 0.0f, Skw, 1.0f, "s", 33, "p.52"),
        F (pid::env2Decay, "ENV2 Decay", S::env2, 0.001f, 10.0f, 0.5f, Exp, 0, "s", 57, "p.52"),
        F (pid::env2Sustain, "ENV2 Sustain", S::env2, 0.0f, 1.0f, 1.0f, Lin, 0, "", 58, "p.53"),
        F (pid::env2Release, "ENV2 Release", S::env2, 0.001f, 10.0f, 0.1f, Exp, 0, "s", 72, "p.53"),

        // ---------------------------------------------------------------- LFO 1
        C (pid::lfo1Wave, "LFO1 Waveform", S::lfo1, { "Triangle", "Rev Sawtooth", "Sample & Hold", "Square", "HF", "HF TRK" }, 0, 16, "p.58-59"),
        F (pid::lfo1Rate, "LFO1 Rate", S::lfo1, 0.0f, 1.0f, 0.5f, Lin, 0, "", 17, "p.55",
           "LF: 0.05-30 Hz exp; SYNC: 16 divisions; HF: 20 Hz-20 kHz; HF TRK: note x 2^(+/-4 oct)."),
        F (pid::lfo1Delay, "LFO1 Delay", S::lfo1, 0.0f, 5.0f, 0.0f, Skw, 0.5f, "s", 18, "p.56", "Linear fade-in time after note-on."),
        F (pid::lfo1LrPhase, "LFO1 LR Phase / Spread", S::lfo1, 0.0f, 1.0f, 0.0f, Lin, 0, "", 19, "p.56-58", "0..1 = 0..2pi; non-binaural: pan spread."),
        C (pid::lfo1Mode, "LFO1 Mode", S::lfo1, { "Free / Norm", "Once / DDS 1", "Reset / DDS 2" }, 0, 20, "p.59"),
        B (pid::lfo1Sync, "LFO1 Clock Sync", S::lfo1, false, 81, "p.92", "LF rates snap to 16 tempo divisions."),

        // ---------------------------------------------------------------- Performance control (per layer)
        C (pid::lfo2Wave, "LFO2 Waveform", S::perfControl, { "Sine", "Rev Sawtooth", "Sample & Hold", "Square", "Sawtooth", "Noise" }, 0, 105, "p.70"),
        F (pid::lfo2Rate, "LFO2 Rate", S::perfControl, 0.0f, 1.0f, 0.5f, Lin, 0, "", 62, "p.71", "0.05-30 Hz exponential."),
        F (pid::lfo2Delay, "LFO2 Delay", S::perfControl, 0.0f, 5.0f, 0.0f, Skw, 0.5f, "s", 63, "p.71"),
        C (pid::lfo2Trigger, "LFO2 Trigger", S::perfControl, { "Trig", "AT + Trig", "On (AT->Bend)" }, 0, 60, "p.71"),
        F (pid::lfo2RateMod, "LFO2 Rate Mod", S::perfControl, 0.0f, 1.0f, 0.0f, Lin, 0, "", 110, "p.71", "Bender-up/AT speeds LFO2 up to +3 oct."),
        F (pid::lfo2Dds, "LFO2 DDS Amount", S::perfControl, 0.0f, 1.0f, 0.0f, Lin, 0, "", 70, "p.71", "Quadratic, max +/-12 st."),
        F (pid::lfo2Vcf, "LFO2 VCF Amount", S::perfControl, 0.0f, 1.0f, 0.0f, Lin, 0, "", 75, "p.71", "Max +/-4 octaves."),
        F (pid::lfo2Vca, "LFO2 VCA Amount", S::perfControl, 0.0f, 1.0f, 0.0f, Lin, 0, "", 42, "p.72"),
        C (pid::perfDest, "Bender/LFO2 Osc Destination", S::perfControl, oscTarget, 1, 61, "p.72"),
        F (pid::bendDds, "Bend DDS Amount", S::perfControl, 0.0f, 12.0f, 2.0f, Lin, 0, "st", 76, "p.69, 73"),
        F (pid::bendVcf, "Bend VCF Amount", S::perfControl, 0.0f, 1.0f, 0.0f, Lin, 0, "", 77, "p.69", "Max +/-10 octaves."),
        F (pid::portamento, "Portamento", S::perfControl, 0.0f, 1.0f, 0.0f, Lin, 0, "", 5, "p.74", "0 = off; 1 = 10 s per octave (cubic taper)."),
        I (pid::octave, "Octave", S::perfControl, -2, 2, 0, "oct", 67, "p.75"),

        // ---------------------------------------------------------------- Voice assign / velocity
        C (pid::voiceMode, "Voice Assign Mode", S::voiceAssign, { "Solo", "Legato", "Poly 1", "Poly 2" }, 2, 78, "p.90"),
        B (pid::unison, "Unison", S::voiceAssign, false, -1, "p.90"),
        C (pid::unisonSize, "Unison Size", S::voiceAssign, { "Half", "All", "Octave", "Fifth + Octave" }, 1, 79, "p.91"),
        C (pid::binaural, "Binaural", S::voiceAssign, { "Off", "x1", "x2" }, 2, 80, "p.91",
           "x1: one voice per ear; x2: a detuned pair per ear (4 voices per note) for a wider, denser sound."),
        F (pid::binauralDetune, "Binaural Detune", S::voiceAssign, 0.0f, 25.0f, 7.0f, Lin, 0, "ct", -1, "-",
           "x2: mirrored detune between the two voices of each ear. UNISON: stacked voices spread over +/- 1.5 x this."),
        F (pid::stereoWidth, "Stereo Width", S::voiceAssign, 0.0f, 1.0f, 0.65f, Lin, 0, "", -1, "-",
           "Binaural: how far apart the left and right voices sit (1 = hard left/right, 0 = mono). UNISON: stereo fan-out of the stack."),
        B (pid::hold, "Hold", S::voiceAssign, false, 87, "p.81"),
        C (pid::velMode, "Velocity Mode", S::voiceAssign, { "Dynamic", "Static" }, 1, -1, "-",
           "Static (default): every note uses STATIC VEL. Dynamic: played velocity through VEL CURVE."),
        I (pid::velFixed, "Static Velocity", S::voiceAssign, 1, 127, 100, "", -1, "-", "Velocity of every note in Static mode."),
        F (pid::velCurve, "Velocity Curve", S::voiceAssign, -1.0f, 1.0f, 0.0f, Lin, 0, "", -1, "-",
           "Dynamic mode: < 0 soft (light touch is louder), 0 linear, > 0 hard."),
        F (pid::velSens, "Velocity Sensitivity", S::voiceAssign, 0.0f, 1.0f, 0.5f, Lin, 0, "", 48, "p.45",
           "Velocity -> VCA level and LPF brightness (0 = velocity ignored)."),

        // ---------------------------------------------------------------- Chorus
        C (pid::chorus, "Chorus", S::fx, { "Off", "I", "II", "I + II" }, 0, 93, "p.64",
           "Modulated voices per side: I = 1, II = 2, I + II = 3."),
        F (pid::chorusRate, "Chorus Rate", S::fx, 0.05f, 10.0f, 0.5f, Exp, 0, "Hz", 102, "-"),
        F (pid::chorusDepth, "Chorus Depth", S::fx, 0.0f, 1.0f, 0.5f, Lin, 0, "", 103, "-", "Modulation depth relative to DELAY."),
        F (pid::chorusDelay, "Chorus Delay", S::fx, 1.0f, 20.0f, 3.5f, Exp, 0, "ms", -1, "-", "Centre delay of the modulated voices."),
        F (pid::chorusFeedback, "Chorus Feedback", S::fx, 0.0f, 0.9f, 0.0f, Lin, 0, "", -1, "-"),
        F (pid::chorusWidth, "Chorus Width", S::fx, 0.0f, 1.0f, 1.0f, Lin, 0, "", -1, "-", "0 = mono, 1 = opposite LFO phase left/right."),
        F (pid::chorusMix, "Chorus Mix", S::fx, 0.0f, 1.0f, 0.5f, Lin, 0, "", 104, "-"),

        // ---------------------------------------------------------------- Delay
        B (pid::delaySync, "Delay Sync", S::delay, true, 82, "p.65", "On: TIME follows the tempo division; off: milliseconds."),
        F (pid::delayMs, "Delay Time", S::delay, 1.0f, 2000.0f, 350.0f, Exp, 0, "ms", 12, "p.65"),
        C (pid::delayDivision, "Delay Division", S::delay,
           { "1/64", "1/32 T", "1/32", "1/16 T", "1/32 D", "1/16", "1/8 T", "1/16 D", "1/8",
             "1/4 T", "1/8 D", "1/4", "1/2 T", "1/4 D", "1/2", "1/2 D", "1/1" }, 11, 86, "p.65"),
        F (pid::delayFeedback, "Delay Feedback", S::delay, 0.0f, 1.0f, 0.35f, Lin, 0, "", 13, "p.66", "1.0 = infinite repeats, no degradation."),
        F (pid::delayMix, "Delay Mix", S::delay, 0.0f, 1.0f, 0.0f, Lin, 0, "", 85, "p.67",
           "0-50 %: echoes fade in under the full dry signal; 50-100 %: the dry signal fades out."),
        B (pid::delayPingPong, "Delay Ping-Pong", S::delay, false, 83, "-", "Echoes alternate between left and right."),
        B (pid::delayFreeze, "Delay Freeze", S::delay, false, 69, "p.67"),
        F (pid::delayLowCut, "Delay Low Cut", S::delay, 20.0f, 2000.0f, 120.0f, Exp, 0, "Hz", -1, "-", "High-pass in the echo path."),
        F (pid::delayHighCut, "Delay High Cut", S::delay, 1000.0f, 20000.0f, 9000.0f, Exp, 0, "Hz", -1, "-", "Low-pass in the echo path."),

        // ---------------------------------------------------------------- Reverb
        F (pid::reverbMix, "Reverb Mix", S::reverb, 0.0f, 1.0f, 0.0f, Lin, 0, "", 91, "-",
           "0-50 %: the tail fades in under the full dry signal; 50-100 %: the dry signal fades out."),
        F (pid::reverbSize, "Reverb Size", S::reverb, 0.0f, 1.0f, 0.6f, Lin, 0, "", 89, "-"),
        F (pid::reverbDecay, "Reverb Decay", S::reverb, 0.2f, 20.0f, 2.5f, Exp, 0, "s", 90, "-", "RT60 of the low/mid band."),
        F (pid::reverbPreDelay, "Reverb Pre-Delay", S::reverb, 0.1f, 250.0f, 15.0f, Skw, 50.0f, "ms", -1, "-"),
        F (pid::reverbDamping, "Reverb High Cut", S::reverb, 1000.0f, 20000.0f, 9000.0f, Exp, 0, "Hz", -1, "-",
           "High frequencies above this decay faster."),
        F (pid::reverbLowCut, "Reverb Low Cut", S::reverb, 20.0f, 1000.0f, 150.0f, Exp, 0, "Hz", -1, "-"),
        F (pid::reverbWidth, "Reverb Width", S::reverb, 0.0f, 1.0f, 1.0f, Lin, 0, "", -1, "-"),
        F (pid::reverbModulation, "Reverb Modulation", S::reverb, 0.0f, 1.0f, 0.3f, Lin, 0, "", -1, "-",
           "Slow delay-line modulation that smooths metallic ringing."),
    };
}

// Parameters added in version 2. They follow every version 1 parameter, so the processing order
// and the hosts' parameter indices of the original set stay unchanged.
std::vector<ParamSpec> buildLayerSpecsV2()
{
    using S = Section;
    std::vector<ParamSpec> specs {
        // ---------------------------------------------------------------- Macros
        F (pid::macro1, "Macro 1", S::macros, 0.0f, 1.0f, 0.0f, Lin, 0, "", -1, "-", "Modulation source; assign it in the MOD page."),
        F (pid::macro2, "Macro 2", S::macros, 0.0f, 1.0f, 0.0f, Lin, 0, "", -1, "-", "Modulation source; assign it in the MOD page."),
        F (pid::macro3, "Macro 3", S::macros, 0.0f, 1.0f, 0.0f, Lin, 0, "", -1, "-", "Modulation source; assign it in the MOD page."),
        F (pid::macro4, "Macro 4", S::macros, 0.0f, 1.0f, 0.0f, Lin, 0, "", -1, "-", "Modulation source; assign it in the MOD page."),
        F (pid::macro5, "Macro 5", S::macros, 0.0f, 1.0f, 0.0f, Lin, 0, "", -1, "-", "Modulation source; assign it in the MOD page."),
        F (pid::macro6, "Macro 6", S::macros, 0.0f, 1.0f, 0.0f, Lin, 0, "", -1, "-", "Modulation source; assign it in the MOD page."),
        F (pid::macro7, "Macro 7", S::macros, 0.0f, 1.0f, 0.0f, Lin, 0, "", -1, "-", "Modulation source; assign it in the MOD page."),
        F (pid::macro8, "Macro 8", S::macros, 0.0f, 1.0f, 0.0f, Lin, 0, "", -1, "-", "Modulation source; assign it in the MOD page."),

        // ---------------------------------------------------------------- MSEG 1 / 2
        C (pid::mseg1Mode, "MSEG1 Mode", S::mseg, msegModes, 0, -1, "-",
           msegModeNotes),
        B (pid::mseg1Sync, "MSEG1 Sync", S::mseg, false, -1, "-", "On: the cycle length follows the tempo."),
        F (pid::mseg1Time, "MSEG1 Time", S::mseg, 0.01f, 30.0f, 1.0f, Exp, 0, "s", -1, "-", "Length of one pass through the shape."),
        C (pid::mseg1Division, "MSEG1 Length", S::mseg, msegDivisions, 4, -1, "-"),
        C (pid::mseg2Mode, "MSEG2 Mode", S::mseg, msegModes, 1, -1, "-",
           msegModeNotes),
        B (pid::mseg2Sync, "MSEG2 Sync", S::mseg, true, -1, "-", "On: the cycle length follows the tempo."),
        F (pid::mseg2Time, "MSEG2 Time", S::mseg, 0.01f, 30.0f, 1.0f, Exp, 0, "s", -1, "-", "Length of one pass through the shape."),
        C (pid::mseg2Division, "MSEG2 Length", S::mseg, msegDivisions, 4, -1, "-"),

        // ---------------------------------------------------------------- Filter 2
        C (pid::filter2Routing, "Filter 2 Routing", S::filter2, { "Off", "Serial", "Parallel" }, 0, -1, "-",
           "Serial: FILTER 2 after the VCF; Parallel: both filters get the oscillators, MIX blends them."),
        C (pid::filter2Type, "Filter 2 Type", S::filter2,
           { "LP 12", "LP 24", "HP 12", "HP 24", "Band Pass", "Notch", "Comb +", "Comb -", "Formant" }, 0, -1, "-",
           "Comb: CUTOFF tunes the comb, RESONANCE is its feedback; Formant: CUTOFF morphs the vowel A-E-I-O-U."),
        F (pid::filter2Cutoff, "Filter 2 Cutoff", S::filter2, 20.0f, 20000.0f, 2000.0f, Exp, 0, "Hz", -1, "-"),
        F (pid::filter2Res, "Filter 2 Resonance", S::filter2, 0.0f, 1.0f, 0.2f, Lin, 0, "", -1, "-"),
        F (pid::filter2Env, "Filter 2 Env Amount", S::filter2, -1.0f, 1.0f, 0.0f, Lin, 0, "", -1, "-", "Max +/-8 octaves."),
        C (pid::filter2EnvSource, "Filter 2 Env Source", S::filter2, { "ENV 1", "1 + 2", "ENV 2" }, 2, -1, "-"),
        F (pid::filter2Keytrack, "Filter 2 Keytrack", S::filter2, 0.0f, 1.0f, 0.0f, Lin, 0, "", -1, "-"),
        F (pid::filter2Drive, "Filter 2 Drive", S::filter2, 0.0f, 1.0f, 0.0f, Lin, 0, "", -1, "-"),
        F (pid::filter2Mix, "Filter 2 Mix", S::filter2, 0.0f, 1.0f, 1.0f, Lin, 0, "", -1, "-",
           "Serial: dry/wet of FILTER 2; Parallel: 0 = VCF only, 1 = FILTER 2 only."),

        // ---------------------------------------------------------------- Delay / reverb additions
        B (pid::delayOn, "Delay On", S::delay, true, -1, "-"),
        F (pid::delayDuck, "Delay Duck", S::delay, 0.0f, 1.0f, 0.0f, Lin, 0, "", -1, "-", "Lowers the echoes while the dry signal plays."),
        B (pid::reverbOn, "Reverb On", S::reverb, true, -1, "-"),
        F (pid::reverbDuck, "Reverb Duck", S::reverb, 0.0f, 1.0f, 0.0f, Lin, 0, "", -1, "-", "Lowers the tail while the dry signal plays."),

        // ---------------------------------------------------------------- Distortion
        B (pid::distOn, "Distortion On", S::fxDistortion, false, -1, "-"),
        C (pid::distType, "Distortion Type", S::fxDistortion, { "Soft", "Hard", "Tube", "Fold", "Crush" }, 0, -1, "-",
           "Soft/Hard: anti-aliased clipping; Tube: asymmetric; Fold: wave folder; Crush: bit and rate reduction."),
        F (pid::distDrive, "Distortion Drive", S::fxDistortion, 0.0f, 1.0f, 0.3f, Lin, 0, "", -1, "-", "Up to +36 dB into the shaper."),
        F (pid::distTone, "Distortion Tone", S::fxDistortion, 0.0f, 1.0f, 0.7f, Lin, 0, "", -1, "-", "Low-pass after the shaper."),
        F (pid::distMix, "Distortion Mix", S::fxDistortion, 0.0f, 1.0f, 1.0f, Lin, 0, "", -1, "-"),

        // ---------------------------------------------------------------- EQ
        B (pid::eqOn, "EQ On", S::fxEq, false, -1, "-"),
        F (pid::eqLowFreq, "EQ Low Freq", S::fxEq, 30.0f, 1000.0f, 150.0f, Exp, 0, "Hz", -1, "-", "Low shelf."),
        F (pid::eqLowGain, "EQ Low Gain", S::fxEq, -15.0f, 15.0f, 0.0f, Lin, 0, "dB", -1, "-"),
        F (pid::eqMidFreq, "EQ Mid Freq", S::fxEq, 100.0f, 10000.0f, 1000.0f, Exp, 0, "Hz", -1, "-", "Peak."),
        F (pid::eqMidGain, "EQ Mid Gain", S::fxEq, -15.0f, 15.0f, 0.0f, Lin, 0, "dB", -1, "-"),
        F (pid::eqMidQ, "EQ Mid Q", S::fxEq, 0.3f, 6.0f, 0.7f, Exp, 0, "Q", -1, "-"),
        F (pid::eqHighFreq, "EQ High Freq", S::fxEq, 1000.0f, 18000.0f, 6000.0f, Exp, 0, "Hz", -1, "-", "High shelf."),
        F (pid::eqHighGain, "EQ High Gain", S::fxEq, -15.0f, 15.0f, 0.0f, Lin, 0, "dB", -1, "-"),

        // ---------------------------------------------------------------- Compressor
        B (pid::compOn, "Compressor On", S::fxCompressor, false, -1, "-"),
        F (pid::compThreshold, "Comp Threshold", S::fxCompressor, -48.0f, 0.0f, -18.0f, Lin, 0, "dB", -1, "-"),
        F (pid::compRatio, "Comp Ratio", S::fxCompressor, 1.0f, 20.0f, 4.0f, Skw, 4.0f, ":1", -1, "-"),
        F (pid::compAttack, "Comp Attack", S::fxCompressor, 0.1f, 100.0f, 5.0f, Exp, 0, "ms", -1, "-"),
        F (pid::compRelease, "Comp Release", S::fxCompressor, 10.0f, 1000.0f, 120.0f, Exp, 0, "ms", -1, "-"),
        F (pid::compMakeup, "Comp Makeup", S::fxCompressor, 0.0f, 24.0f, 0.0f, Lin, 0, "dB", -1, "-"),
        C (pid::compKey, "Comp Key", S::fxCompressor, { "Self", "Other Layer" }, 0, -1, "-",
           "Other Layer: the other layer's dry signal ducks this one (sidechain pumping in Dual/Split)."),
        F (pid::compMix, "Comp Mix", S::fxCompressor, 0.0f, 1.0f, 1.0f, Lin, 0, "", -1, "-", "Parallel compression."),

        // ---------------------------------------------------------------- Phaser
        B (pid::phaserOn, "Phaser On", S::fxPhaser, false, -1, "-"),
        F (pid::phaserRate, "Phaser Rate", S::fxPhaser, 0.02f, 10.0f, 0.4f, Exp, 0, "Hz", -1, "-"),
        F (pid::phaserDepth, "Phaser Depth", S::fxPhaser, 0.0f, 1.0f, 0.6f, Lin, 0, "", -1, "-"),
        F (pid::phaserFeedback, "Phaser Feedback", S::fxPhaser, -0.95f, 0.95f, 0.4f, Lin, 0, "", -1, "-"),
        F (pid::phaserMix, "Phaser Mix", S::fxPhaser, 0.0f, 1.0f, 0.5f, Lin, 0, "", -1, "-"),

        // ---------------------------------------------------------------- Flanger
        B (pid::flangerOn, "Flanger On", S::fxFlanger, false, -1, "-"),
        F (pid::flangerRate, "Flanger Rate", S::fxFlanger, 0.02f, 10.0f, 0.25f, Exp, 0, "Hz", -1, "-"),
        F (pid::flangerDepth, "Flanger Depth", S::fxFlanger, 0.0f, 1.0f, 0.6f, Lin, 0, "", -1, "-"),
        F (pid::flangerFeedback, "Flanger Feedback", S::fxFlanger, -0.95f, 0.95f, 0.5f, Lin, 0, "", -1, "-"),
        F (pid::flangerMix, "Flanger Mix", S::fxFlanger, 0.0f, 1.0f, 0.5f, Lin, 0, "", -1, "-"),
    };
    for (auto& spec : specs)
        spec.version = 2;
    return specs;
}

// Parameters added in version 3, after every version 2 parameter.
std::vector<ParamSpec> buildLayerSpecsV3()
{
    using S = Section;
    std::vector<ParamSpec> specs {
        F (pid::analog, "Analog", S::ddsMod, 0.0f, 1.0f, 0.0f, Lin, 0, "", -1, "-",
           "Component spread between voices and oscillator pitch noise. Each voice keeps its own tuning (DDS1 and DDS2 "
           "+/-4 ct), cutoff (+/-0.12 oct), resonance (+/-6 %), level (+/-0.4 dB) and envelope times (+/-8 %); the "
           "oscillators wander by ~1.5 ct RMS (1/f noise, 1.5-35 Hz). 0 = every voice identical."),
        C (pid::crossModMode, "Cross Mod Mode", S::ddsMod, { "Exp", "Linear" }, 0, -1, "-",
           "Exp: exponential FM (CROSS MOD = up to 4 octaves deviation; the pitch rises with the depth). Linear: "
           "through-zero linear FM (index up to 8), stays in tune; the modulator is AC-coupled."),
    };
    for (auto& spec : specs)
        spec.version = 3;
    return specs;
}

// Parameters added in version 4: the EQ shelves' Q and the settings of MSEG 3..16.
std::vector<ParamSpec> buildLayerSpecsV4()
{
    using S = Section;
    std::vector<ParamSpec> specs {
        F (pid::eqLowQ, "EQ Low Q", S::fxEq, 0.3f, 4.0f, 0.7071068f, Exp, 0, "Q", -1, "-",
           "Low shelf slope: 0.707 = smooth, higher adds a dip and a bump around the corner."),
        F (pid::eqHighQ, "EQ High Q", S::fxEq, 0.3f, 4.0f, 0.7071068f, Exp, 0, "Q", -1, "-",
           "High shelf slope: 0.707 = smooth, higher adds a dip and a bump around the corner."),
    };
    for (int m = 2; m < kMaxMsegs; ++m)
    {
        specs.push_back (C (msegSuffix (m, MsegField::mode), msegName (m, MsegField::mode), S::mseg, msegModes, 1, -1, "-", msegModeNotes));
        specs.push_back (B (msegSuffix (m, MsegField::sync), msegName (m, MsegField::sync), S::mseg, true, -1, "-",
                            "On: the cycle length follows the tempo."));
        specs.push_back (F (msegSuffix (m, MsegField::time), msegName (m, MsegField::time), S::mseg, 0.01f, 30.0f, 1.0f, Exp, 0, "s", -1, "-",
                            "Length of one pass through the shape."));
        specs.push_back (C (msegSuffix (m, MsegField::division), msegName (m, MsegField::division), S::mseg, msegDivisions, 4, -1, "-"));
    }
    for (auto& spec : specs)
        spec.version = 4;
    return specs;
}

// Parameters added in version 5: DDS1 wave scan & phase warp, mono note priority, and per-layer arpeggiator.
std::vector<ParamSpec> buildLayerSpecsV5()
{
    using S = Section;
    static const juce::StringArray arpDivisions {
        "1/32", "1/16 T", "1/32 D", "1/16", "1/8 T", "1/16 D", "1/8",
        "1/4 T", "1/8 D", "1/4", "1/2 T", "1/4 D", "1/2", "1/2 D", "1/1"
    };
    std::vector<ParamSpec> specs {
        C (pid::dds1WaveScan, "Wave Scan", S::dds1, { "Off", "8 Fr", "16 Fr" }, 0, -1, "-",
           "Off: morphs between Alt A and Alt B. 8 Fr / 16 Fr: smoothly scans across 8 or 16 contiguous alt wavetable frames starting at Alt A."),
        C (pid::dds1WarpMode, "Warp Mode", S::dds1, { "Bend", "Fold", "Sync" }, 0, -1, "-",
           "Phase warp shape applied to DDS1 before wavetable lookup (Bend: smooth asymmetry, Fold: phase folder, Sync: windowed hard-sync)."),
        F (pid::dds1Warp, "Phase Warp", S::dds1, -1.0f, 1.0f, 0.0f, Lin, 0, "", -1, "-",
           "DDS1 phase warp amount (-100%..+100%). 0% = bypass."),
        C (pid::monoPriority, "Mono Priority", S::voiceAssign, { "Last", "Low", "High" }, 0, -1, "-",
           "Note priority in Solo and Legato mono modes."),
        B (pid::arpEnabled, "Arp On", S::arp, false, -1, "-",
           "Enable the per-layer tempo-synced arpeggiator."),
        B (pid::arpLatch, "Arp Latch", S::arp, false, -1, "-",
           "Hold arpeggiated notes after keys are released until a new chord is played."),
        C (pid::arpMode, "Arp Mode", S::arp, { "Up", "Down", "Up-Down", "Random", "Played", "Chord" }, 0, -1, "-",
           "Arpeggio playback order."),
        I (pid::arpOctaves, "Arp Octaves", S::arp, 1, 4, 1, "oct", -1, "-",
           "Number of octaves spanned by the arpeggio (1..4)."),
        C (pid::arpDivision, "Arp Rate", S::arp, arpDivisions, toInt (ArpDivision::d1_8), -1, "-",
           "Tempo-synced arpeggiator step division."),
        F (pid::arpGate, "Arp Gate", S::arp, 0.10f, 1.0f, 0.70f, Lin, 0, "", -1, "-",
           "Arpeggiated note length as a fraction of the step duration."),
        F (pid::arpSwing, "Arp Swing", S::arp, 0.0f, 0.66f, 0.0f, Lin, 0, "", -1, "-",
           "Delays every second arpeggiator step (0% = straight, 66% = heavy shuffle)."),
    };
    for (auto& spec : specs)
        spec.version = 5;
    return specs;
}

// Parameters added in version 6: 3-Band OTT Multiband Compressor mode.
std::vector<ParamSpec> buildLayerSpecsV6()
{
    using S = Section;
    std::vector<ParamSpec> specs {
        C (pid::compMode, "Comp Mode", S::fxCompressor, { "Single", "OTT 3-Band" }, 0, -1, "-",
           "Single: classic broadband stereo compressor. OTT 3-Band: Linkwitz-Riley 3-band upward + downward multiband compressor."),
    };
    for (auto& spec : specs)
        spec.version = 6;
    return specs;
}

std::vector<ParamSpec> buildPerformanceSpecs()
{
    using S = Section;
    return {
        C (pid::kbdMode, "Keyboard Mode", S::performance, { "Single", "Dual", "Split" }, 0, -1, "p.82"),
        C (pid::singleLayer, "Single Mode Layer", S::performance, { "Upper", "Lower" }, 0, -1, "p.82"),
        I (pid::splitPoint, "Split Point", S::performance, 0, 127, 60, "note", -1, "p.82", "First note of the upper layer (C4 = 60)."),
        F (pid::lowerDetune, "Lower Layer Detune", S::performance, -7.0f, 7.0f, 0.0f, Lin, 0, "st", 108, "p.80"),
        F (pid::perfDetune, "Performance Detune", S::performance, -7.0f, 7.0f, 0.0f, Lin, 0, "st", 111, "p.80"),
        I (pid::transpose, "Transpose", S::performance, -12, 12, 0, "st", -1, "p.75"),
        F (pid::fineTune, "Fine Tune", S::performance, -100.0f, 100.0f, 0.0f, Lin, 0, "ct", -1, "p.76"),
        F (pid::tempo, "Tempo", S::performance, 30.0f, 300.0f, 120.0f, Lin, 0, "BPM", 3, "p.79", "Used when the host provides no tempo."),
        F (pid::masterVolume, "Master Volume", S::performance, -60.0f, 4.0f, 0.0f, Skw, -12.0f, "dB", -1, "p.79"),
        F (pid::ribbon, "Ribbon", S::performance, -1.0f, 1.0f, 0.0f, Lin, 0, "", 2, "p.77-78", "Relative displacement from touch point."),
        F (pid::modLever, "Mod Lever (Bender Up)", S::performance, 0.0f, 1.0f, 0.0f, Lin, 0, "", 1, "p.69"),
        F (pid::expression, "Expression", S::performance, 0.0f, 1.0f, 0.0f, Lin, 0, "", 11, "p.29"),
        C (pid::midiRouting, "MIDI Routing", S::performance, { "Keyboard Mode", "Ch N Upper / N+1 Lower" }, 0, -1, "p.99"),
        B (pid::dualPedal, "Dual Sustain Pedal", S::performance, false, -1, "-", "When enabled, CC64 channel 1 sustains UPPER and channel 2 sustains LOWER."),
        B (pid::hardwareCCMap, "Hardware CC Map", S::performance, false, -1, "", "Receive external MIDI CC and 14-bit NRPN parameter mappings."),
    };
}
} // namespace

const std::vector<ParamSpec>& getLayerParamSpecs()
{
    static const auto specs = []
    {
        auto all = buildLayerSpecs();
        for (auto& spec : buildLayerSpecsV2())
            all.push_back (std::move (spec));
        for (auto& spec : buildLayerSpecsV3())
            all.push_back (std::move (spec));
        for (auto& spec : buildLayerSpecsV4())
            all.push_back (std::move (spec));
        for (auto& spec : buildLayerSpecsV5())
            all.push_back (std::move (spec));
        for (auto& spec : buildLayerSpecsV6())
            all.push_back (std::move (spec));
        return all;
    }();
    return specs;
}

const std::vector<ParamSpec>& getPerformanceParamSpecs()
{
    static const auto specs = buildPerformanceSpecs();
    return specs;
}

const ParamSpec* findLayerSpec (const juce::String& suffix)
{
    for (auto& s : getLayerParamSpecs())
        if (suffix == s.suffix)
            return &s;
    return nullptr;
}

int findLayerSpecIndex (const juce::String& suffix)
{
    const auto& specs = getLayerParamSpecs();
    for (size_t i = 0; i < specs.size(); ++i)
        if (suffix == specs[i].suffix)
            return (int) i;
    return -1;
}

juce::String layerPrefix (Layer layer) { return layer == Layer::upper ? "up_" : "lo_"; }
juce::String layerParamId (Layer layer, const char* suffix) { return layerPrefix (layer) + suffix; }
juce::String perfParamId (const char* suffix) { return juce::String ("perf_") + suffix; }

juce::String sectionName (Section s)
{
    switch (s)
    {
        case Section::dds1:        return "DDS 1";
        case Section::dds2:        return "DDS 2";
        case Section::mixer:       return "Mixer";
        case Section::ddsMod:      return "DDS Modulator";
        case Section::vcf:         return "VCF";
        case Section::vca:         return "VCA";
        case Section::env1:        return "ENV 1";
        case Section::env2:        return "ENV 2";
        case Section::lfo1:        return "LFO 1";
        case Section::perfControl: return "Performance Control";
        case Section::voiceAssign: return "Voice / Velocity";
        case Section::fx:          return "Chorus";
        case Section::delay:       return "Delay";
        case Section::reverb:      return "Reverb";
        case Section::performance: return "Performance";
        case Section::macros:      return "Macros";
        case Section::mseg:        return "MSEG";
        case Section::filter2:     return "Filter 2";
        case Section::fxDistortion: return "Distortion";
        case Section::fxEq:        return "EQ";
        case Section::fxCompressor: return "Compressor";
        case Section::fxPhaser:    return "Phaser";
        case Section::fxFlanger:   return "Flanger";
        case Section::arp:         return "Arpeggiator";
    }
    return {};
}

const char* msegSuffix (int index, MsegField field)
{
    return msegParameterNames().suffixes[(size_t) juce::jlimit (0, kMaxMsegs - 1, index)][(size_t) field].c_str();
}

juce::NormalisableRange<float> makeRange (const ParamSpec& spec)
{
    const float lo = spec.minValue, hi = spec.maxValue;

    switch (spec.kind)
    {
        case Kind::choiceParam:
        case Kind::intParam:
        case Kind::boolParam:
            return { lo, hi, 1.0f };
        case Kind::floatParam:
            break;
    }

    if (spec.mapping == Mapping::exponential)
    {
        jassert (lo > 0.0f);
        return { lo, hi,
                 [] (float start, float end, float x) { return start * std::pow (end / start, x); },
                 [] (float start, float end, float v) { return std::log (v / start) / std::log (end / start); },
                 [] (float start, float end, float v) { return juce::jlimit (start, end, v); } };
    }

    juce::NormalisableRange<float> r { lo, hi };
    if (spec.mapping == Mapping::skewed)
        r.setSkewForCentre (spec.skewCentre);
    return r;
}

const juce::NormalisableRange<float>& getLayerParamRange (int index)
{
    static const auto ranges = []
    {
        std::vector<juce::NormalisableRange<float>> all;
        for (const auto& spec : getLayerParamSpecs())
            all.push_back (makeRange (spec));
        return all;
    }();
    return ranges[(size_t) juce::jlimit (0, (int) ranges.size() - 1, index)];
}

juce::String formatValue (const ParamSpec& spec, float v)
{
    const juce::String unit (spec.unit);
    if (unit == "Hz")  return v < 1000.0f ? juce::String (v, v < 10.0f ? 2 : v < 100.0f ? 1 : 0) + " Hz" : juce::String (v / 1000.0f, 2) + " kHz";
    if (unit == "s")   return v < 1.0f ? juce::String (v * 1000.0f, v < 0.01f ? 1 : 0) + " ms" : juce::String (v, 2) + " s";
    if (unit == "ms")  return v < 1000.0f ? juce::String (v, v < 10.0f ? 1 : 0) + " ms" : juce::String (v / 1000.0f, 2) + " s";
    if (unit == "st")  return (v > 0.0f ? "+" : "") + juce::String (v, 2) + " st";
    if (unit == "dB")  return v <= -59.9f ? juce::String ("-inf dB")
                                          : (spec.minValue < 0.0f && spec.maxValue > 0.0f && v > 0.05f ? "+" : "") + juce::String (v, 1) + " dB";
    if (unit == "ct")  return (v > 0.0f ? "+" : "") + juce::String (juce::roundToInt (v)) + " ct";
    if (unit == "BPM") return juce::String (v, 1) + " BPM";
    if (unit == ":1")  return juce::String (v, v < 10.0f ? 1 : 0) + " : 1";
    if (unit == "Q")   return "Q " + juce::String (v, 2);
    if (spec.minValue < 0.0f) return (v > 0.0f ? "+" : "") + juce::String (juce::roundToInt (v * 100.0f)) + " %";
    return juce::String (juce::roundToInt (v * 100.0f)) + " %";
}

float parseValue (const ParamSpec& spec, const juce::String& text)
{
    const juce::String unit (spec.unit);
    const auto t = (unit == ":1" ? text.upToFirstOccurrenceOf (":", false, false) : text).trim().toLowerCase();
    float v = t.retainCharacters ("+-.0123456789").getFloatValue();
    if (unit == "Hz" && t.contains ("k")) v *= 1000.0f;
    else if (unit == "s" && t.endsWith ("ms")) v *= 0.001f;
    else if (unit == "ms" && t.endsWith ("s") && ! t.endsWith ("ms")) v *= 1000.0f;
    else if (unit.isEmpty()) v *= 0.01f; // percent
    return juce::jlimit (spec.minValue, spec.maxValue, v);
}

namespace
{
std::unique_ptr<juce::RangedAudioParameter> makeParameter (const juce::String& id, const juce::String& name, const ParamSpec& spec)
{
    const juce::ParameterID pid { id, spec.version };

    switch (spec.kind)
    {
        case Kind::choiceParam:
            return std::make_unique<juce::AudioParameterChoice> (pid, name, spec.choices, (int) spec.defaultValue);
        case Kind::intParam:
        {
            auto attributes = juce::AudioParameterIntAttributes().withLabel (spec.unit);
            if (juce::String (spec.unit) == "note") // MIDI note names, middle C = C4
                attributes = attributes.withStringFromValueFunction ([] (int v, int) { return juce::MidiMessage::getMidiNoteName (v, true, true, 4); });
            return std::make_unique<juce::AudioParameterInt> (pid, name, (int) spec.minValue, (int) spec.maxValue, (int) spec.defaultValue, attributes);
        }
        case Kind::boolParam:
            return std::make_unique<juce::AudioParameterBool> (pid, name, spec.defaultValue > 0.5f);
        case Kind::floatParam:
            break;
    }

    return std::make_unique<juce::AudioParameterFloat> (
        pid, name, makeRange (spec), spec.defaultValue,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction ([spec] (float v, int) { return formatValue (spec, v); })
            .withValueFromStringFunction ([spec] (const juce::String& t) { return parseValue (spec, t); }));
}
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    for (auto layer : { Layer::upper, Layer::lower })
    {
        const juce::String layerName = layer == Layer::upper ? "Upper " : "Lower ";
        for (auto& spec : getLayerParamSpecs())
            layout.add (makeParameter (layerParamId (layer, spec.suffix), layerName + spec.name, spec));
    }

    for (auto& spec : getPerformanceParamSpecs())
        layout.add (makeParameter (perfParamId (spec.suffix), spec.name, spec));

    return layout;
}
} // namespace nsynth
