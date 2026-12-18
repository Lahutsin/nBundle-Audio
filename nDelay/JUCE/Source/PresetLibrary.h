#pragma once

#include <array>

namespace NDelay::presets
{
struct FactoryPreset
{
    const char* category;
    const char* name;
    const char* xml;
};

// Mode enum: 0=TAPE, 1=BBD, 2=DIGITAL, 3=PING-PONG, 4=DUAL
// Div enum (nbundle::dsp::kSyncDivNames):
//   0=1/32, 1=1/16T, 2=1/16, 3=1/16D, 4=1/8T, 5=1/8, 6=1/8D, 7=1/4T, 8=1/4, 9=1/4D, 10=1/2, 11=1/1
inline constexpr std::array<FactoryPreset, 34> kFactoryPresets {{
    // 01 Vocals
    {
        "01 Vocals",
        "Studio Vocal Quarter",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="0.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="timeL" value="375.0"/>
  <PARAM id="timeR" value="500.0"/>
  <PARAM id="divL" value="8.0"/>
  <PARAM id="divR" value="6.0"/>
  <PARAM id="offset" value="4.0"/>
  <PARAM id="feedback" value="14.1"/>
  <PARAM id="drive" value="22.0"/>
  <PARAM id="hpf" value="240.0"/>
  <PARAM id="lpf" value="6200.0"/>
  <PARAM id="modRate" value="0.65"/>
  <PARAM id="modDepth" value="18.0"/>
  <PARAM id="duck" value="38.0"/>
  <PARAM id="duckRel" value="220.0"/>
  <PARAM id="width" value="125.0"/>
  <PARAM id="mix" value="30.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },
    {
        "01 Vocals",
        "Classic Rockabilly Slap",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="0.0"/>
  <PARAM id="sync" value="0.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="timeL" value="105.0"/>
  <PARAM id="timeR" value="118.0"/>
  <PARAM id="divL" value="2.0"/>
  <PARAM id="divR" value="2.0"/>
  <PARAM id="offset" value="0.0"/>
  <PARAM id="feedback" value="14.0"/>
  <PARAM id="drive" value="34.0"/>
  <PARAM id="hpf" value="180.0"/>
  <PARAM id="lpf" value="4800.0"/>
  <PARAM id="modRate" value="0.45"/>
  <PARAM id="modDepth" value="14.0"/>
  <PARAM id="duck" value="15.0"/>
  <PARAM id="duckRel" value="140.0"/>
  <PARAM id="width" value="85.0"/>
  <PARAM id="mix" value="34.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },
    {
        "01 Vocals",
        "Silky Ballad Vocal Throw",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="2.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="1.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="sendShape" value="2.0"/>
  <PARAM id="cleanFirstTap" value="1.0"/>
  <PARAM id="bypassKeep" value="1.0"/>
  <PARAM id="timeL" value="500.0"/>
  <PARAM id="timeR" value="500.0"/>
  <PARAM id="divL" value="10.0"/>
  <PARAM id="divR" value="10.0"/>
  <PARAM id="offset" value="3.5"/>
  <PARAM id="feedback" value="15.2"/>
  <PARAM id="drive" value="12.0"/>
  <PARAM id="hpf" value="320.0"/>
  <PARAM id="lpf" value="5400.0"/>
  <PARAM id="envToLpf" value="28.0"/>
  <PARAM id="modRate" value="0.50"/>
  <PARAM id="modDepth" value="24.0"/>
  <PARAM id="duck" value="55.0"/>
  <PARAM id="duckRel" value="340.0"/>
  <PARAM id="width" value="140.0"/>
  <PARAM id="mix" value="35.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },
    {
        "01 Vocals",
        "Wide Vocal Doubler",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="4.0"/>
  <PARAM id="sync" value="0.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="timeL" value="18.0"/>
  <PARAM id="timeR" value="31.0"/>
  <PARAM id="divL" value="0.0"/>
  <PARAM id="divR" value="0.0"/>
  <PARAM id="offset" value="0.0"/>
  <PARAM id="feedback" value="5.0"/>
  <PARAM id="drive" value="10.0"/>
  <PARAM id="hpf" value="150.0"/>
  <PARAM id="lpf" value="11000.0"/>
  <PARAM id="modRate" value="0.85"/>
  <PARAM id="modDepth" value="22.0"/>
  <PARAM id="duck" value="0.0"/>
  <PARAM id="duckRel" value="150.0"/>
  <PARAM id="width" value="165.0"/>
  <PARAM id="mix" value="28.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },

    // 02 Tape & Vintage
    {
        "02 Tape & Vintage",
        "Vintage Space Tape",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="0.0"/>
  <PARAM id="sync" value="0.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="timeL" value="320.0"/>
  <PARAM id="timeR" value="480.0"/>
  <PARAM id="divL" value="8.0"/>
  <PARAM id="divR" value="9.0"/>
  <PARAM id="offset" value="2.5"/>
  <PARAM id="feedback" value="15.5"/>
  <PARAM id="drive" value="48.0"/>
  <PARAM id="hpf" value="160.0"/>
  <PARAM id="lpf" value="5200.0"/>
  <PARAM id="modRate" value="0.55"/>
  <PARAM id="modDepth" value="32.0"/>
  <PARAM id="duck" value="24.0"/>
  <PARAM id="duckRel" value="240.0"/>
  <PARAM id="width" value="115.0"/>
  <PARAM id="mix" value="38.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },
    {
        "02 Tape & Vintage",
        "Saturated Tape Echo",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="0.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="1.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="timeL" value="375.0"/>
  <PARAM id="timeR" value="375.0"/>
  <PARAM id="divL" value="6.0"/>
  <PARAM id="divR" value="6.0"/>
  <PARAM id="offset" value="-3.0"/>
  <PARAM id="feedback" value="16.2"/>
  <PARAM id="drive" value="76.0"/>
  <PARAM id="hpf" value="220.0"/>
  <PARAM id="lpf" value="3800.0"/>
  <PARAM id="modRate" value="0.72"/>
  <PARAM id="modDepth" value="38.0"/>
  <PARAM id="duck" value="28.0"/>
  <PARAM id="duckRel" value="200.0"/>
  <PARAM id="width" value="105.0"/>
  <PARAM id="mix" value="40.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },
    {
        "02 Tape & Vintage",
        "Warm BBD Analog Echo",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="1.0"/>
  <PARAM id="sync" value="0.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="timeL" value="265.0"/>
  <PARAM id="timeR" value="295.0"/>
  <PARAM id="divL" value="5.0"/>
  <PARAM id="divR" value="5.0"/>
  <PARAM id="offset" value="0.0"/>
  <PARAM id="feedback" value="15.0"/>
  <PARAM id="drive" value="42.0"/>
  <PARAM id="hpf" value="140.0"/>
  <PARAM id="lpf" value="3200.0"/>
  <PARAM id="modRate" value="1.15"/>
  <PARAM id="modDepth" value="28.0"/>
  <PARAM id="duck" value="18.0"/>
  <PARAM id="duckRel" value="190.0"/>
  <PARAM id="width" value="110.0"/>
  <PARAM id="mix" value="36.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },
    {
        "02 Tape & Vintage",
        "Dark BBD Chorus Delay",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="1.0"/>
  <PARAM id="sync" value="0.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="timeL" value="185.0"/>
  <PARAM id="timeR" value="215.0"/>
  <PARAM id="divL" value="5.0"/>
  <PARAM id="divR" value="5.0"/>
  <PARAM id="offset" value="5.0"/>
  <PARAM id="feedback" value="14.6"/>
  <PARAM id="drive" value="30.0"/>
  <PARAM id="hpf" value="110.0"/>
  <PARAM id="lpf" value="2200.0"/>
  <PARAM id="modRate" value="1.85"/>
  <PARAM id="modDepth" value="52.0"/>
  <PARAM id="duck" value="10.0"/>
  <PARAM id="duckRel" value="180.0"/>
  <PARAM id="width" value="150.0"/>
  <PARAM id="mix" value="42.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },

    // 03 Rhythmic
    {
        "03 Rhythmic",
        "Dotted Eighth Ping-Pong",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="3.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="1.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="timeL" value="375.0"/>
  <PARAM id="timeR" value="375.0"/>
  <PARAM id="divL" value="6.0"/>
  <PARAM id="divR" value="6.0"/>
  <PARAM id="offset" value="0.0"/>
  <PARAM id="feedback" value="15.4"/>
  <PARAM id="drive" value="15.0"/>
  <PARAM id="hpf" value="210.0"/>
  <PARAM id="lpf" value="8800.0"/>
  <PARAM id="modRate" value="0.60"/>
  <PARAM id="modDepth" value="16.0"/>
  <PARAM id="duck" value="35.0"/>
  <PARAM id="duckRel" value="210.0"/>
  <PARAM id="width" value="135.0"/>
  <PARAM id="mix" value="36.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },
    {
        "03 Rhythmic",
        "Swung Dual Polyrhythm",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="4.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="timeL" value="333.3"/>
  <PARAM id="timeR" value="375.0"/>
  <PARAM id="divL" value="7.0"/>
  <PARAM id="divR" value="6.0"/>
  <PARAM id="offset" value="8.0"/>
  <PARAM id="feedback" value="15.0"/>
  <PARAM id="drive" value="14.0"/>
  <PARAM id="hpf" value="180.0"/>
  <PARAM id="lpf" value="9500.0"/>
  <PARAM id="modRate" value="0.90"/>
  <PARAM id="modDepth" value="14.0"/>
  <PARAM id="duck" value="28.0"/>
  <PARAM id="duckRel" value="180.0"/>
  <PARAM id="width" value="145.0"/>
  <PARAM id="mix" value="38.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },
    {
        "03 Rhythmic",
        "Crisp Digital 1/8 Bounce",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="3.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="1.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="timeL" value="250.0"/>
  <PARAM id="timeR" value="250.0"/>
  <PARAM id="divL" value="5.0"/>
  <PARAM id="divR" value="5.0"/>
  <PARAM id="offset" value="0.0"/>
  <PARAM id="feedback" value="14.4"/>
  <PARAM id="drive" value="0.0"/>
  <PARAM id="hpf" value="120.0"/>
  <PARAM id="lpf" value="16000.0"/>
  <PARAM id="modRate" value="0.40"/>
  <PARAM id="modDepth" value="0.0"/>
  <PARAM id="duck" value="25.0"/>
  <PARAM id="duckRel" value="150.0"/>
  <PARAM id="width" value="120.0"/>
  <PARAM id="mix" value="32.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },
    {
        "03 Rhythmic",
        "Wide Synth 1/16 Arpeggiator",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="3.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="timeL" value="125.0"/>
  <PARAM id="timeR" value="375.0"/>
  <PARAM id="divL" value="2.0"/>
  <PARAM id="divR" value="6.0"/>
  <PARAM id="offset" value="-5.0"/>
  <PARAM id="feedback" value="15.5"/>
  <PARAM id="drive" value="20.0"/>
  <PARAM id="hpf" value="260.0"/>
  <PARAM id="lpf" value="12000.0"/>
  <PARAM id="modRate" value="1.30"/>
  <PARAM id="modDepth" value="20.0"/>
  <PARAM id="duck" value="18.0"/>
  <PARAM id="duckRel" value="160.0"/>
  <PARAM id="width" value="170.0"/>
  <PARAM id="mix" value="40.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },

    // 04 Ambient & Dub
    {
        "04 Ambient & Dub",
        "Roots Dub Siren",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="0.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="1.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="routingAlgo" value="1.0"/>
  <PARAM id="cleanFirstTap" value="1.0"/>
  <PARAM id="bypassKeep" value="1.0"/>
  <PARAM id="timeL" value="375.0"/>
  <PARAM id="timeR" value="375.0"/>
  <PARAM id="divL" value="6.0"/>
  <PARAM id="divR" value="6.0"/>
  <PARAM id="offset" value="4.0"/>
  <PARAM id="feedback" value="18.0"/>
  <PARAM id="drive" value="68.0"/>
  <PARAM id="hpf" value="380.0"/>
  <PARAM id="lpf" value="2400.0"/>
  <PARAM id="modShape" value="2.0"/>
  <PARAM id="modRate" value="0.48"/>
  <PARAM id="modDepth" value="36.0"/>
  <PARAM id="duck" value="32.0"/>
  <PARAM id="duckRel" value="280.0"/>
  <PARAM id="width" value="130.0"/>
  <PARAM id="mix" value="48.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },
    {
        "04 Ambient & Dub",
        "Infinite Tape Wash",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="0.0"/>
  <PARAM id="sync" value="0.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="routingAlgo" value="2.0"/>
  <PARAM id="diffusion" value="40.0"/>
  <PARAM id="bypassKeep" value="1.0"/>
  <PARAM id="timeL" value="640.0"/>
  <PARAM id="timeR" value="910.0"/>
  <PARAM id="divL" value="9.0"/>
  <PARAM id="divR" value="10.0"/>
  <PARAM id="offset" value="6.0"/>
  <PARAM id="feedback" value="18.0"/>
  <PARAM id="drive" value="44.0"/>
  <PARAM id="hpf" value="260.0"/>
  <PARAM id="lpf" value="3900.0"/>
  <PARAM id="modRate" value="0.32"/>
  <PARAM id="modDepth" value="45.0"/>
  <PARAM id="duck" value="42.0"/>
  <PARAM id="duckRel" value="420.0"/>
  <PARAM id="width" value="160.0"/>
  <PARAM id="mix" value="52.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },
    {
        "04 Ambient & Dub",
        "Modulated Cloud Swell",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="4.0"/>
  <PARAM id="sync" value="0.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="timeL" value="520.0"/>
  <PARAM id="timeR" value="785.0"/>
  <PARAM id="divL" value="8.0"/>
  <PARAM id="divR" value="9.0"/>
  <PARAM id="offset" value="-6.0"/>
  <PARAM id="feedback" value="17.2"/>
  <PARAM id="drive" value="24.0"/>
  <PARAM id="hpf" value="200.0"/>
  <PARAM id="lpf" value="6400.0"/>
  <PARAM id="modRate" value="0.42"/>
  <PARAM id="modDepth" value="64.0"/>
  <PARAM id="duck" value="30.0"/>
  <PARAM id="duckRel" value="380.0"/>
  <PARAM id="width" value="185.0"/>
  <PARAM id="mix" value="55.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },
    {
        "04 Ambient & Dub",
        "Init Clean Studio Delay",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="2.0"/>
  <PARAM id="sync" value="0.0"/>
  <PARAM id="link" value="1.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="timeL" value="350.0"/>
  <PARAM id="timeR" value="350.0"/>
  <PARAM id="divL" value="8.0"/>
  <PARAM id="divR" value="8.0"/>
  <PARAM id="offset" value="0.0"/>
  <PARAM id="feedback" value="13.4"/>
  <PARAM id="drive" value="0.0"/>
  <PARAM id="hpf" value="20.0"/>
  <PARAM id="lpf" value="20000.0"/>
  <PARAM id="modRate" value="0.50"/>
  <PARAM id="modDepth" value="0.0"/>
  <PARAM id="duck" value="0.0"/>
  <PARAM id="duckRel" value="180.0"/>
  <PARAM id="width" value="100.0"/>
  <PARAM id="mix" value="30.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },
    {
        "04 Ambient & Dub",
        "Crystal Pitch Shimmer",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="2.0"/>
  <PARAM id="pingPong" value="0.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="timeMode" value="1.0"/>
  <PARAM id="tapPattern" value="1.0"/>
  <PARAM id="pitchFb" value="1.0"/>
  <PARAM id="msMode" value="0.0"/>
  <PARAM id="timeL" value="375.0"/>
  <PARAM id="timeR" value="500.0"/>
  <PARAM id="divL" value="6.0"/>
  <PARAM id="divR" value="8.0"/>
  <PARAM id="offset" value="2.0"/>
  <PARAM id="feedback" value="15.5"/>
  <PARAM id="crossFb" value="18.0"/>
  <PARAM id="drive" value="12.0"/>
  <PARAM id="hpf" value="260.0"/>
  <PARAM id="lpf" value="9500.0"/>
  <PARAM id="diffusion" value="55.0"/>
  <PARAM id="modRate" value="0.55"/>
  <PARAM id="modDepth" value="26.0"/>
  <PARAM id="duck" value="35.0"/>
  <PARAM id="duckThr" value="-24.0"/>
  <PARAM id="duckRel" value="260.0"/>
  <PARAM id="width" value="145.0"/>
  <PARAM id="mix" value="44.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },
    {
        "03 Rhythmic",
        "Golden Multi-Tap M/S",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="4.0"/>
  <PARAM id="pingPong" value="0.0"/>
  <PARAM id="sync" value="0.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="freeze" value="0.0"/>
  <PARAM id="timeMode" value="1.0"/>
  <PARAM id="tapPattern" value="3.0"/>
  <PARAM id="pitchFb" value="4.0"/>
  <PARAM id="msMode" value="1.0"/>
  <PARAM id="timeL" value="115.0"/>
  <PARAM id="timeR" value="460.0"/>
  <PARAM id="divL" value="2.0"/>
  <PARAM id="divR" value="8.0"/>
  <PARAM id="offset" value="0.0"/>
  <PARAM id="feedback" value="15.0"/>
  <PARAM id="crossFb" value="0.0"/>
  <PARAM id="drive" value="16.0"/>
  <PARAM id="hpf" value="180.0"/>
  <PARAM id="lpf" value="8800.0"/>
  <PARAM id="diffusion" value="35.0"/>
  <PARAM id="modRate" value="0.70"/>
  <PARAM id="modDepth" value="20.0"/>
  <PARAM id="duck" value="28.0"/>
  <PARAM id="duckThr" value="-24.0"/>
  <PARAM id="duckRel" value="200.0"/>
  <PARAM id="width" value="135.0"/>
  <PARAM id="mix" value="42.0"/>
  <PARAM id="output" value="0.0"/>
</ndelay_params>)"
    },

    // 05 Clock & Looper
    {
        "05 Clock & Looper",
        "Clock-Down Dub 2X",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="0.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="divL" value="5.0"/>
  <PARAM id="divR" value="6.0"/>
  <PARAM id="multiply" value="1.0"/>
  <PARAM id="routingAlgo" value="1.0"/>
  <PARAM id="feedback" value="16.5"/>
  <PARAM id="cleanFirstTap" value="1.0"/>
  <PARAM id="drive" value="42.0"/>
  <PARAM id="hpf" value="190.0"/>
  <PARAM id="lpf" value="3400.0"/>
  <PARAM id="modShape" value="1.0"/>
  <PARAM id="modRate" value="0.85"/>
  <PARAM id="modDepth" value="22.0"/>
  <PARAM id="mix" value="38.0"/>
</ndelay_params>)"
    },
    {
        "05 Clock & Looper",
        "Criss-X Diffused Wash",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="2.0"/>
  <PARAM id="sync" value="0.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="primeSteps" value="1.0"/>
  <PARAM id="timeL" value="127.0"/>
  <PARAM id="timeR" value="251.0"/>
  <PARAM id="routingAlgo" value="5.0"/>
  <PARAM id="fbLink" value="0.0"/>
  <PARAM id="feedback" value="16.9"/>
  <PARAM id="fbR" value="16.1"/>
  <PARAM id="cleanFirstTap" value="1.0"/>
  <PARAM id="hpf" value="160.0"/>
  <PARAM id="lpf" value="6800.0"/>
  <PARAM id="diffusion" value="32.0"/>
  <PARAM id="modShape" value="1.0"/>
  <PARAM id="modRate" value="0.45"/>
  <PARAM id="modDepth" value="18.0"/>
  <PARAM id="mix" value="40.0"/>
</ndelay_params>)"
    },
    {
        "05 Clock & Looper",
        "Series Cascade Echo",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="1.0"/>
  <PARAM id="sync" value="0.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="timeL" value="149.0"/>
  <PARAM id="timeR" value="307.0"/>
  <PARAM id="routingAlgo" value="3.0"/>
  <PARAM id="feedback" value="15.4"/>
  <PARAM id="drive" value="28.0"/>
  <PARAM id="hpf" value="140.0"/>
  <PARAM id="lpf" value="5400.0"/>
  <PARAM id="panL" value="-75.0"/>
  <PARAM id="panR" value="75.0"/>
  <PARAM id="mix" value="36.0"/>
</ndelay_params>)"
    },
    {
        "05 Clock & Looper",
        "Audio-Rate Ring Delay",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="2.0"/>
  <PARAM id="sync" value="0.0"/>
  <PARAM id="link" value="1.0"/>
  <PARAM id="timeL" value="47.0"/>
  <PARAM id="routingAlgo" value="2.0"/>
  <PARAM id="feedback" value="17.2"/>
  <PARAM id="phaseInv" value="2.0"/>
  <PARAM id="modShape" value="2.0"/>
  <PARAM id="modRate" value="78.0"/>
  <PARAM id="modDepth" value="14.0"/>
  <PARAM id="hpf" value="120.0"/>
  <PARAM id="lpf" value="9500.0"/>
  <PARAM id="mix" value="34.0"/>
</ndelay_params>)"
    },
    {
        "05 Clock & Looper",
        "Lo-Fi 4X Tape Drone",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="0.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="divL" value="6.0"/>
  <PARAM id="divR" value="8.0"/>
  <PARAM id="multiply" value="2.0"/>
  <PARAM id="delayAdjust" value="1.15"/>
  <PARAM id="routingAlgo" value="2.0"/>
  <PARAM id="feedback" value="17.4"/>
  <PARAM id="drive" value="36.0"/>
  <PARAM id="hpf" value="150.0"/>
  <PARAM id="lpf" value="4200.0"/>
  <PARAM id="diffusion" value="48.0"/>
  <PARAM id="modShape" value="1.0"/>
  <PARAM id="modSync" value="1.0"/>
  <PARAM id="modDiv" value="10.0"/>
  <PARAM id="modDepth" value="26.0"/>
  <PARAM id="bypassKeep" value="1.0"/>
  <PARAM id="width" value="145.0"/>
  <PARAM id="mix" value="46.0"/>
</ndelay_params>)"
    },
    {
        "05 Clock & Looper",
        "Sub-Octave 8X Abyss",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="1.0"/>
  <PARAM id="sync" value="0.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="primeSteps" value="1.0"/>
  <PARAM id="timeL" value="277.0"/>
  <PARAM id="timeR" value="373.0"/>
  <PARAM id="multiply" value="3.0"/>
  <PARAM id="routingAlgo" value="1.0"/>
  <PARAM id="cleanFirstTap" value="1.0"/>
  <PARAM id="feedback" value="17.0"/>
  <PARAM id="drive" value="52.0"/>
  <PARAM id="hpf" value="110.0"/>
  <PARAM id="lpf" value="3600.0"/>
  <PARAM id="diffusion" value="30.0"/>
  <PARAM id="modShape" value="2.0"/>
  <PARAM id="modRate" value="0.38"/>
  <PARAM id="modDepth" value="30.0"/>
  <PARAM id="bypassKeep" value="1.0"/>
  <PARAM id="mix" value="44.0"/>
</ndelay_params>)"
    },
    {
        "05 Clock & Looper",
        "Grid Stutter Looper",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="2.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="1.0"/>
  <PARAM id="divL" value="8.0"/>
  <PARAM id="divR" value="8.0"/>
  <PARAM id="feedback" value="13.4"/>
  <PARAM id="cleanFirstTap" value="1.0"/>
  <PARAM id="hpf" value="100.0"/>
  <PARAM id="lpf" value="14000.0"/>
  <PARAM id="gridLock" value="1.0"/>
  <PARAM id="gridDiv" value="2.0"/>
  <PARAM id="loopSnap" value="1.0"/>
  <PARAM id="loopCutRel" value="1.0"/>
  <PARAM id="loopTrimStart" value="0.0"/>
  <PARAM id="loopTrimEnd" value="0.50"/>
  <PARAM id="trigSolo" value="1.0"/>
  <PARAM id="trigFx" value="1.0"/>
  <PARAM id="trigGain" value="1.5"/>
  <PARAM id="bypassKeep" value="1.0"/>
  <PARAM id="mix" value="45.0"/>
</ndelay_params>)"
    },
    {
        "05 Clock & Looper",
        "Reverse Swell Sampler",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="0.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="divL" value="8.0"/>
  <PARAM id="divR" value="9.0"/>
  <PARAM id="routingAlgo" value="2.0"/>
  <PARAM id="feedback" value="15.9"/>
  <PARAM id="drive" value="24.0"/>
  <PARAM id="hpf" value="180.0"/>
  <PARAM id="lpf" value="7600.0"/>
  <PARAM id="diffusion" value="45.0"/>
  <PARAM id="loopRev" value="1.0"/>
  <PARAM id="loopPitch" value="7.0"/>
  <PARAM id="loopSnap" value="0.0"/>
  <PARAM id="trigFx" value="1.0"/>
  <PARAM id="trigGain" value="2.0"/>
  <PARAM id="bypassKeep" value="1.0"/>
  <PARAM id="width" value="140.0"/>
  <PARAM id="mix" value="46.0"/>
</ndelay_params>)"
    },

    // 06 Creative & FX
    {
        "06 Creative & FX",
        "Comb Flanger Phase Inv",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="2.0"/>
  <PARAM id="sync" value="0.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="primeSteps" value="1.0"/>
  <PARAM id="timeL" value="11.0"/>
  <PARAM id="timeR" value="17.0"/>
  <PARAM id="fbLink" value="0.0"/>
  <PARAM id="feedback" value="17.4"/>
  <PARAM id="fbR" value="16.9"/>
  <PARAM id="phaseInv" value="2.0"/>
  <PARAM id="drive" value="18.0"/>
  <PARAM id="hpf" value="120.0"/>
  <PARAM id="lpf" value="11000.0"/>
  <PARAM id="modShape" value="1.0"/>
  <PARAM id="modRate" value="0.35"/>
  <PARAM id="modDepth" value="38.0"/>
  <PARAM id="panL" value="-85.0"/>
  <PARAM id="panR" value="85.0"/>
  <PARAM id="mix" value="42.0"/>
</ndelay_params>)"
    },
    {
        "06 Creative & FX",
        "Sidechain AUX Ghost Echo",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="0.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="1.0"/>
  <PARAM id="divL" value="6.0"/>
  <PARAM id="divR" value="6.0"/>
  <PARAM id="routingAlgo" value="4.0"/>
  <PARAM id="cleanFirstTap" value="1.0"/>
  <PARAM id="feedback" value="16.1"/>
  <PARAM id="drive" value="26.0"/>
  <PARAM id="hpf" value="220.0"/>
  <PARAM id="lpf" value="6400.0"/>
  <PARAM id="modShape" value="3.0"/>
  <PARAM id="modSync" value="1.0"/>
  <PARAM id="modDiv" value="5.0"/>
  <PARAM id="modDepth" value="12.0"/>
  <PARAM id="extSc" value="1.0"/>
  <PARAM id="extScMode" value="1.0"/>
  <PARAM id="bypassKeep" value="1.0"/>
  <PARAM id="width" value="150.0"/>
  <PARAM id="mix" value="38.0"/>
</ndelay_params>)"
    },
    {
        "06 Creative & FX",
        "Live Reverse Cloud",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="0.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="divL" value="8.0"/>
  <PARAM id="divR" value="9.0"/>
  <PARAM id="liveRev" value="1.0"/>
  <PARAM id="routingAlgo" value="2.0"/>
  <PARAM id="feedback" value="16.3"/>
  <PARAM id="drive" value="22.0"/>
  <PARAM id="hpf" value="200.0"/>
  <PARAM id="lpf" value="7200.0"/>
  <PARAM id="diffusion" value="52.0"/>
  <PARAM id="modRate" value="0.45"/>
  <PARAM id="modDepth" value="24.0"/>
  <PARAM id="width" value="155.0"/>
  <PARAM id="mix" value="48.0"/>
</ndelay_params>)"
    },
    {
        "06 Creative & FX",
        "Spiral Freq-Shift Echo",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="2.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="divL" value="5.0"/>
  <PARAM id="divR" value="6.0"/>
  <PARAM id="routingAlgo" value="5.0"/>
  <PARAM id="pitchFb" value="5.0"/>
  <PARAM id="feedback" value="16.7"/>
  <PARAM id="cleanFirstTap" value="1.0"/>
  <PARAM id="hpf" value="180.0"/>
  <PARAM id="lpf" value="8200.0"/>
  <PARAM id="filterQ" value="1.85"/>
  <PARAM id="diffusion" value="28.0"/>
  <PARAM id="width" value="160.0"/>
  <PARAM id="mix" value="40.0"/>
</ndelay_params>)"
    },
    {
        "06 Creative & FX",
        "Wide Stereo Freq Halo",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="2.0"/>
  <PARAM id="sync" value="0.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="primeSteps" value="1.0"/>
  <PARAM id="timeL" value="131.0"/>
  <PARAM id="timeR" value="199.0"/>
  <PARAM id="pitchFb" value="7.0"/>
  <PARAM id="feedback" value="15.9"/>
  <PARAM id="hpf" value="220.0"/>
  <PARAM id="lpf" value="9800.0"/>
  <PARAM id="diffusion" value="38.0"/>
  <PARAM id="width" value="175.0"/>
  <PARAM id="mix" value="36.0"/>
</ndelay_params>)"
    },
    {
        "06 Creative & FX",
        "Bouncing Ball Warp",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="2.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="1.0"/>
  <PARAM id="divL" value="10.0"/>
  <PARAM id="divR" value="10.0"/>
  <PARAM id="tapPattern" value="4.0"/>
  <PARAM id="tapWarp" value="75.0"/>
  <PARAM id="sendShape" value="1.0"/>
  <PARAM id="feedback" value="15.2"/>
  <PARAM id="hpf" value="240.0"/>
  <PARAM id="lpf" value="8500.0"/>
  <PARAM id="filterQ" value="1.45"/>
  <PARAM id="mix" value="44.0"/>
</ndelay_params>)"
    },
    {
        "06 Creative & FX",
        "Resonant Dub Filter Sweep",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="0.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="1.0"/>
  <PARAM id="divL" value="6.0"/>
  <PARAM id="divR" value="6.0"/>
  <PARAM id="routingAlgo" value="1.0"/>
  <PARAM id="cleanFirstTap" value="1.0"/>
  <PARAM id="feedback" value="17.2"/>
  <PARAM id="drive" value="46.0"/>
  <PARAM id="hpf" value="260.0"/>
  <PARAM id="lpf" value="1800.0"/>
  <PARAM id="filterQ" value="2.80"/>
  <PARAM id="envToLpf" value="82.0"/>
  <PARAM id="modRate" value="0.55"/>
  <PARAM id="modDepth" value="22.0"/>
  <PARAM id="mix" value="42.0"/>
</ndelay_params>)"
    },
    {
        "01 Vocals",
        "Momentary Vocal Throw Rig",
        R"(<?xml version="1.0" encoding="UTF-8"?>
<ndelay_params>
  <PARAM id="power" value="1.0"/>
  <PARAM id="mode" value="0.0"/>
  <PARAM id="sync" value="1.0"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="divL" value="8.0"/>
  <PARAM id="divR" value="6.0"/>
  <PARAM id="throwMode" value="1.0"/>
  <PARAM id="sendShape" value="2.0"/>
  <PARAM id="cleanFirstTap" value="1.0"/>
  <PARAM id="bypassKeep" value="1.0"/>
  <PARAM id="feedback" value="15.9"/>
  <PARAM id="drive" value="24.0"/>
  <PARAM id="hpf" value="280.0"/>
  <PARAM id="lpf" value="5800.0"/>
  <PARAM id="diffusion" value="24.0"/>
  <PARAM id="duck" value="35.0"/>
  <PARAM id="width" value="135.0"/>
  <PARAM id="mix" value="40.0"/>
</ndelay_params>)"
    }
}};
} // namespace NDelay::presets
