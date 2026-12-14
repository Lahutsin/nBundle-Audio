#pragma once

#include <array>

namespace NMod::presets
{
struct FactoryPreset
{
    const char* name;
    const char* category;
    const char* xml;
};

inline constexpr std::array<FactoryPreset, 17> kFactoryPresets {{
    {
        "Juno 60 Lush Chorus",
        "Chorus & Dimension",
        R"xml(<nmod_params>
  <PARAM id="power" value="1"/>
  <PARAM id="mode" value="0"/>
  <PARAM id="sync" value="0"/>
  <PARAM id="rate" value="0.55"/>
  <PARAM id="syncDiv" value="8"/>
  <PARAM id="depth" value="62"/>
  <PARAM id="feedback" value="14"/>
  <PARAM id="voices" value="1"/>
  <PARAM id="spread" value="110"/>
  <PARAM id="warmth" value="42"/>
  <PARAM id="hpf" value="95"/>
  <PARAM id="width" value="120"/>
  <PARAM id="mix" value="50"/>
  <PARAM id="output" value="0"/>
</nmod_params>)xml"
    },
    {
        "Dimension D Studio Wide",
        "Chorus & Dimension",
        R"xml(<nmod_params>
  <PARAM id="power" value="1"/>
  <PARAM id="mode" value="1"/>
  <PARAM id="sync" value="0"/>
  <PARAM id="rate" value="0.42"/>
  <PARAM id="syncDiv" value="8"/>
  <PARAM id="depth" value="56"/>
  <PARAM id="feedback" value="8"/>
  <PARAM id="voices" value="1"/>
  <PARAM id="spread" value="180"/>
  <PARAM id="warmth" value="28"/>
  <PARAM id="hpf" value="110"/>
  <PARAM id="width" value="145"/>
  <PARAM id="mix" value="48"/>
  <PARAM id="output" value="0"/>
</nmod_params>)xml"
    },
    {
        "8-Voice Dream Ensemble",
        "Chorus & Dimension",
        R"xml(<nmod_params>
  <PARAM id="power" value="1"/>
  <PARAM id="mode" value="0"/>
  <PARAM id="sync" value="0"/>
  <PARAM id="rate" value="0.34"/>
  <PARAM id="syncDiv" value="10"/>
  <PARAM id="depth" value="76"/>
  <PARAM id="feedback" value="22"/>
  <PARAM id="voices" value="3"/>
  <PARAM id="spread" value="135"/>
  <PARAM id="warmth" value="58"/>
  <PARAM id="hpf" value="120"/>
  <PARAM id="width" value="150"/>
  <PARAM id="mix" value="62"/>
  <PARAM id="output" value="0"/>
</nmod_params>)xml"
    },
    {
        "Through-Zero Tape Jet",
        "Flanger & Jet",
        R"xml(<nmod_params>
  <PARAM id="power" value="1"/>
  <PARAM id="mode" value="2"/>
  <PARAM id="sync" value="0"/>
  <PARAM id="rate" value="0.22"/>
  <PARAM id="syncDiv" value="11"/>
  <PARAM id="depth" value="80"/>
  <PARAM id="feedback" value="68"/>
  <PARAM id="voices" value="0"/>
  <PARAM id="spread" value="45"/>
  <PARAM id="warmth" value="46"/>
  <PARAM id="hpf" value="100"/>
  <PARAM id="width" value="125"/>
  <PARAM id="mix" value="50"/>
  <PARAM id="output" value="0"/>
</nmod_params>)xml"
    },
    {
        "Hollow Metallic Negative",
        "Flanger & Jet",
        R"xml(<nmod_params>
  <PARAM id="power" value="1"/>
  <PARAM id="mode" value="2"/>
  <PARAM id="sync" value="0"/>
  <PARAM id="rate" value="0.48"/>
  <PARAM id="syncDiv" value="10"/>
  <PARAM id="depth" value="68"/>
  <PARAM id="feedback" value="-74"/>
  <PARAM id="voices" value="1"/>
  <PARAM id="spread" value="95"/>
  <PARAM id="warmth" value="24"/>
  <PARAM id="hpf" value="130"/>
  <PARAM id="width" value="135"/>
  <PARAM id="mix" value="54"/>
  <PARAM id="output" value="0"/>
</nmod_params>)xml"
    },
    {
        "Synced 1/2 Bar Sweeper",
        "Flanger & Jet",
        R"xml(<nmod_params>
  <PARAM id="power" value="1"/>
  <PARAM id="mode" value="2"/>
  <PARAM id="sync" value="1"/>
  <PARAM id="rate" value="0.50"/>
  <PARAM id="syncDiv" value="10"/>
  <PARAM id="depth" value="74"/>
  <PARAM id="feedback" value="56"/>
  <PARAM id="voices" value="1"/>
  <PARAM id="spread" value="120"/>
  <PARAM id="warmth" value="38"/>
  <PARAM id="hpf" value="85"/>
  <PARAM id="width" value="140"/>
  <PARAM id="mix" value="52"/>
  <PARAM id="output" value="0"/>
</nmod_params>)xml"
    },
    {
        "Small Stone 6-Stage Swirl",
        "Phaser & Swirl",
        R"xml(<nmod_params>
  <PARAM id="power" value="1"/>
  <PARAM id="mode" value="3"/>
  <PARAM id="sync" value="0"/>
  <PARAM id="rate" value="0.38"/>
  <PARAM id="syncDiv" value="10"/>
  <PARAM id="depth" value="72"/>
  <PARAM id="feedback" value="62"/>
  <PARAM id="voices" value="1"/>
  <PARAM id="spread" value="95"/>
  <PARAM id="warmth" value="48"/>
  <PARAM id="hpf" value="90"/>
  <PARAM id="width" value="130"/>
  <PARAM id="mix" value="65"/>
  <PARAM id="output" value="0"/>
</nmod_params>)xml"
    },
    {
        "12-Stage Deep Psychedelic",
        "Phaser & Swirl",
        R"xml(<nmod_params>
  <PARAM id="power" value="1"/>
  <PARAM id="mode" value="3"/>
  <PARAM id="sync" value="0"/>
  <PARAM id="rate" value="0.18"/>
  <PARAM id="syncDiv" value="11"/>
  <PARAM id="depth" value="86"/>
  <PARAM id="feedback" value="78"/>
  <PARAM id="voices" value="3"/>
  <PARAM id="spread" value="150"/>
  <PARAM id="warmth" value="55"/>
  <PARAM id="hpf" value="75"/>
  <PARAM id="width" value="155"/>
  <PARAM id="mix" value="75"/>
  <PARAM id="output" value="0"/>
</nmod_params>)xml"
    },
    {
        "4-Stage Rhodes Shimmer",
        "Phaser & Swirl",
        R"xml(<nmod_params>
  <PARAM id="power" value="1"/>
  <PARAM id="mode" value="3"/>
  <PARAM id="sync" value="0"/>
  <PARAM id="rate" value="0.72"/>
  <PARAM id="syncDiv" value="8"/>
  <PARAM id="depth" value="44"/>
  <PARAM id="feedback" value="-36"/>
  <PARAM id="voices" value="0"/>
  <PARAM id="spread" value="80"/>
  <PARAM id="warmth" value="34"/>
  <PARAM id="hpf" value="110"/>
  <PARAM id="width" value="115"/>
  <PARAM id="mix" value="48"/>
  <PARAM id="output" value="0"/>
</nmod_params>)xml"
    },
    {
        "Vintage Optical Tremolo",
        "Tremolo & Auto-Pan",
        R"xml(<nmod_params>
  <PARAM id="power" value="1"/>
  <PARAM id="mode" value="4"/>
  <PARAM id="sync" value="0"/>
  <PARAM id="rate" value="4.20"/>
  <PARAM id="syncDiv" value="5"/>
  <PARAM id="depth" value="66"/>
  <PARAM id="feedback" value="18"/>
  <PARAM id="voices" value="0"/>
  <PARAM id="spread" value="0"/>
  <PARAM id="warmth" value="44"/>
  <PARAM id="hpf" value="60"/>
  <PARAM id="width" value="100"/>
  <PARAM id="mix" value="100"/>
  <PARAM id="output" value="0"/>
</nmod_params>)xml"
    },
    {
        "Hypnotic 1/8 Stereo Auto-Pan",
        "Tremolo & Auto-Pan",
        R"xml(<nmod_params>
  <PARAM id="power" value="1"/>
  <PARAM id="mode" value="4"/>
  <PARAM id="sync" value="1"/>
  <PARAM id="rate" value="2.00"/>
  <PARAM id="syncDiv" value="5"/>
  <PARAM id="depth" value="84"/>
  <PARAM id="feedback" value="10"/>
  <PARAM id="voices" value="2"/>
  <PARAM id="spread" value="180"/>
  <PARAM id="warmth" value="22"/>
  <PARAM id="hpf" value="80"/>
  <PARAM id="width" value="125"/>
  <PARAM id="mix" value="100"/>
  <PARAM id="output" value="0"/>
</nmod_params>)xml"
    },
    {
        "Warm Tube Bias Pulse",
        "Tremolo & Auto-Pan",
        R"xml(<nmod_params>
  <PARAM id="power" value="1"/>
  <PARAM id="mode" value="4"/>
  <PARAM id="sync" value="0"/>
  <PARAM id="rate" value="2.80"/>
  <PARAM id="syncDiv" value="8"/>
  <PARAM id="depth" value="58"/>
  <PARAM id="feedback" value="35"/>
  <PARAM id="voices" value="1"/>
  <PARAM id="spread" value="65"/>
  <PARAM id="warmth" value="72"/>
  <PARAM id="hpf" value="70"/>
  <PARAM id="width" value="110"/>
  <PARAM id="mix" value="88"/>
  <PARAM id="output" value="0"/>
</nmod_params>)xml"
    },
    {
        "80s Clean Guitar Chorus",
        "Synth & Guitars",
        R"xml(<nmod_params>
  <PARAM id="power" value="1"/>
  <PARAM id="mode" value="0"/>
  <PARAM id="sync" value="0"/>
  <PARAM id="rate" value="0.85"/>
  <PARAM id="syncDiv" value="8"/>
  <PARAM id="depth" value="56"/>
  <PARAM id="feedback" value="12"/>
  <PARAM id="voices" value="0"/>
  <PARAM id="spread" value="125"/>
  <PARAM id="warmth" value="36"/>
  <PARAM id="hpf" value="140"/>
  <PARAM id="width" value="130"/>
  <PARAM id="mix" value="46"/>
  <PARAM id="output" value="0"/>
</nmod_params>)xml"
    },
    {
        "Bass-Safe Sub Chorus",
        "Synth & Guitars",
        R"xml(<nmod_params>
  <PARAM id="power" value="1"/>
  <PARAM id="mode" value="1"/>
  <PARAM id="sync" value="0"/>
  <PARAM id="rate" value="0.62"/>
  <PARAM id="syncDiv" value="8"/>
  <PARAM id="depth" value="64"/>
  <PARAM id="feedback" value="6"/>
  <PARAM id="voices" value="1"/>
  <PARAM id="spread" value="160"/>
  <PARAM id="warmth" value="30"/>
  <PARAM id="hpf" value="240"/>
  <PARAM id="width" value="135"/>
  <PARAM id="mix" value="52"/>
  <PARAM id="output" value="0"/>
</nmod_params>)xml"
    },
    {
        "Init Clean Modulator",
        "Synth & Guitars",
        R"xml(<nmod_params>
  <PARAM id="power" value="1"/>
  <PARAM id="mode" value="0"/>
  <PARAM id="sync" value="0"/>
  <PARAM id="rate" value="0.50"/>
  <PARAM id="syncDiv" value="8"/>
  <PARAM id="depth" value="50"/>
  <PARAM id="feedback" value="0"/>
  <PARAM id="voices" value="1"/>
  <PARAM id="spread" value="90"/>
  <PARAM id="warmth" value="0"/>
  <PARAM id="hpf" value="20"/>
  <PARAM id="width" value="100"/>
  <PARAM id="mix" value="50"/>
  <PARAM id="output" value="0"/>
</nmod_params>)xml"
    },
    {
        "Infinite Barberpole Ascent",
        "Phaser & Swirl",
        R"xml(<nmod_params>
  <PARAM id="power" value="1"/>
  <PARAM id="mode" value="3"/>
  <PARAM id="barberpole" value="1"/>
  <PARAM id="sync" value="0"/>
  <PARAM id="rate" value="0.28"/>
  <PARAM id="syncDiv" value="10"/>
  <PARAM id="depth" value="78"/>
  <PARAM id="feedback" value="64"/>
  <PARAM id="envMod" value="0"/>
  <PARAM id="envInvert" value="0"/>
  <PARAM id="extSc" value="0"/>
  <PARAM id="voices" value="2"/>
  <PARAM id="centerFreq" value="52"/>
  <PARAM id="spread" value="90"/>
  <PARAM id="warmth" value="46"/>
  <PARAM id="hpf" value="85"/>
  <PARAM id="width" value="145"/>
  <PARAM id="mix" value="72"/>
  <PARAM id="output" value="0"/>
</nmod_params>)xml"
    },
    {
        "Sidechain Ducking Chorus",
        "Synth & Guitars",
        R"xml(<nmod_params>
  <PARAM id="power" value="1"/>
  <PARAM id="mode" value="0"/>
  <PARAM id="barberpole" value="0"/>
  <PARAM id="sync" value="0"/>
  <PARAM id="rate" value="0.65"/>
  <PARAM id="syncDiv" value="8"/>
  <PARAM id="depth" value="74"/>
  <PARAM id="feedback" value="18"/>
  <PARAM id="envMod" value="85"/>
  <PARAM id="envInvert" value="1"/>
  <PARAM id="extSc" value="1"/>
  <PARAM id="voices" value="2"/>
  <PARAM id="centerFreq" value="50"/>
  <PARAM id="spread" value="130"/>
  <PARAM id="warmth" value="64"/>
  <PARAM id="hpf" value="110"/>
  <PARAM id="width" value="140"/>
  <PARAM id="mix" value="58"/>
  <PARAM id="output" value="0"/>
</nmod_params>)xml"
    }
}};
} // namespace NMod::presets
