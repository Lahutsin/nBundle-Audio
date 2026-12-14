#pragma once

#include <array>

namespace NDeEss::presets
{
struct FactoryPreset
{
    const char* name;
    const char* category;
    const char* xml;
};

inline constexpr std::array<FactoryPreset, 16> kFactoryPresets {{
    {
        "Init Vocal De-Esser",
        "Vocals",
        R"(<ndeess_params>
          <PARAM id="bypass" value="0"/>
          <PARAM id="mode" value="0"/>
          <PARAM id="freq" value="6500.0"/>
          <PARAM id="width" value="1.6"/>
          <PARAM id="threshold" value="-20.0"/>
          <PARAM id="range" value="10.0"/>
          <PARAM id="sharpness" value="55.0"/>
          <PARAM id="attack" value="1.5"/>
          <PARAM id="release" value="65.0"/>
          <PARAM id="lookahead" value="1.5"/>
          <PARAM id="relative" value="1"/>
          <PARAM id="delta" value="0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </ndeess_params>)"
    },
    {
        "Pop Lead Silk",
        "Vocals",
        R"(<ndeess_params>
          <PARAM id="bypass" value="0"/>
          <PARAM id="mode" value="0"/>
          <PARAM id="freq" value="7200.0"/>
          <PARAM id="width" value="1.85"/>
          <PARAM id="threshold" value="-24.0"/>
          <PARAM id="range" value="12.0"/>
          <PARAM id="sharpness" value="62.0"/>
          <PARAM id="attack" value="0.9"/>
          <PARAM id="release" value="55.0"/>
          <PARAM id="lookahead" value="2.0"/>
          <PARAM id="relative" value="1"/>
          <PARAM id="delta" value="0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </ndeess_params>)"
    },
    {
        "Intimate Female Vocal",
        "Vocals",
        R"(<ndeess_params>
          <PARAM id="bypass" value="0"/>
          <PARAM id="mode" value="1"/>
          <PARAM id="freq" value="6800.0"/>
          <PARAM id="width" value="1.35"/>
          <PARAM id="threshold" value="-23.0"/>
          <PARAM id="range" value="12.0"/>
          <PARAM id="sharpness" value="68.0"/>
          <PARAM id="attack" value="1.2"/>
          <PARAM id="release" value="60.0"/>
          <PARAM id="lookahead" value="1.8"/>
          <PARAM id="relative" value="1"/>
          <PARAM id="delta" value="0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </ndeess_params>)"
    },
    {
        "Crisp Male Vocal",
        "Vocals",
        R"(<ndeess_params>
          <PARAM id="bypass" value="0"/>
          <PARAM id="mode" value="0"/>
          <PARAM id="freq" value="5200.0"/>
          <PARAM id="width" value="1.5"/>
          <PARAM id="threshold" value="-21.5"/>
          <PARAM id="range" value="11.0"/>
          <PARAM id="sharpness" value="50.0"/>
          <PARAM id="attack" value="1.4"/>
          <PARAM id="release" value="70.0"/>
          <PARAM id="lookahead" value="1.5"/>
          <PARAM id="relative" value="1"/>
          <PARAM id="delta" value="0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </ndeess_params>)"
    },
    {
        "Broadcast & Podcast",
        "Vocals",
        R"(<ndeess_params>
          <PARAM id="bypass" value="0"/>
          <PARAM id="mode" value="3"/>
          <PARAM id="freq" value="5600.0"/>
          <PARAM id="width" value="1.2"/>
          <PARAM id="threshold" value="-22.0"/>
          <PARAM id="range" value="14.0"/>
          <PARAM id="sharpness" value="45.0"/>
          <PARAM id="attack" value="1.0"/>
          <PARAM id="release" value="55.0"/>
          <PARAM id="lookahead" value="2.0"/>
          <PARAM id="relative" value="1"/>
          <PARAM id="delta" value="0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </ndeess_params>)"
    },
    {
        "Aggressive Rap Sibilance",
        "Vocals",
        R"(<ndeess_params>
          <PARAM id="bypass" value="0"/>
          <PARAM id="mode" value="2"/>
          <PARAM id="freq" value="6200.0"/>
          <PARAM id="width" value="1.45"/>
          <PARAM id="threshold" value="-25.0"/>
          <PARAM id="range" value="12.0"/>
          <PARAM id="sharpness" value="60.0"/>
          <PARAM id="attack" value="0.4"/>
          <PARAM id="release" value="42.0"/>
          <PARAM id="lookahead" value="2.5"/>
          <PARAM id="relative" value="1"/>
          <PARAM id="delta" value="0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </ndeess_params>)"
    },
    {
        "Resonance Tamer 16-Band",
        "Harshness & Synths",
        R"(<ndeess_params>
          <PARAM id="bypass" value="0"/>
          <PARAM id="mode" value="1"/>
          <PARAM id="freq" value="4200.0"/>
          <PARAM id="width" value="1.15"/>
          <PARAM id="threshold" value="-22.0"/>
          <PARAM id="range" value="14.0"/>
          <PARAM id="sharpness" value="75.0"/>
          <PARAM id="attack" value="1.5"/>
          <PARAM id="release" value="75.0"/>
          <PARAM id="lookahead" value="1.8"/>
          <PARAM id="relative" value="1"/>
          <PARAM id="delta" value="0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </ndeess_params>)"
    },
    {
        "Harsh Synth Leads",
        "Harshness & Synths",
        R"(<ndeess_params>
          <PARAM id="bypass" value="0"/>
          <PARAM id="mode" value="1"/>
          <PARAM id="freq" value="3500.0"/>
          <PARAM id="width" value="1.25"/>
          <PARAM id="threshold" value="-23.0"/>
          <PARAM id="range" value="15.0"/>
          <PARAM id="sharpness" value="82.0"/>
          <PARAM id="attack" value="1.0"/>
          <PARAM id="release" value="85.0"/>
          <PARAM id="lookahead" value="1.5"/>
          <PARAM id="relative" value="1"/>
          <PARAM id="delta" value="0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </ndeess_params>)"
    },
    {
        "Guitar Fizz Control",
        "Harshness & Synths",
        R"(<ndeess_params>
          <PARAM id="bypass" value="0"/>
          <PARAM id="mode" value="3"/>
          <PARAM id="freq" value="4800.0"/>
          <PARAM id="width" value="1.5"/>
          <PARAM id="threshold" value="-20.5"/>
          <PARAM id="range" value="11.0"/>
          <PARAM id="sharpness" value="50.0"/>
          <PARAM id="attack" value="2.0"/>
          <PARAM id="release" value="90.0"/>
          <PARAM id="lookahead" value="1.0"/>
          <PARAM id="relative" value="1"/>
          <PARAM id="delta" value="0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </ndeess_params>)"
    },
    {
        "Acoustic String Squeak",
        "Harshness & Synths",
        R"(<ndeess_params>
          <PARAM id="bypass" value="0"/>
          <PARAM id="mode" value="1"/>
          <PARAM id="freq" value="3200.0"/>
          <PARAM id="width" value="1.8"/>
          <PARAM id="threshold" value="-21.0"/>
          <PARAM id="range" value="12.0"/>
          <PARAM id="sharpness" value="72.0"/>
          <PARAM id="attack" value="0.8"/>
          <PARAM id="release" value="55.0"/>
          <PARAM id="lookahead" value="2.0"/>
          <PARAM id="relative" value="1"/>
          <PARAM id="delta" value="0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </ndeess_params>)"
    },
    {
        "Cymbal & Overhead Soothe",
        "Drums & Overheads",
        R"(<ndeess_params>
          <PARAM id="bypass" value="0"/>
          <PARAM id="mode" value="1"/>
          <PARAM id="freq" value="7600.0"/>
          <PARAM id="width" value="1.15"/>
          <PARAM id="threshold" value="-21.0"/>
          <PARAM id="range" value="11.0"/>
          <PARAM id="sharpness" value="65.0"/>
          <PARAM id="attack" value="0.7"/>
          <PARAM id="release" value="85.0"/>
          <PARAM id="lookahead" value="1.5"/>
          <PARAM id="relative" value="1"/>
          <PARAM id="delta" value="0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </ndeess_params>)"
    },
    {
        "Hi-Hat & Tambourine Tame",
        "Drums & Overheads",
        R"(<ndeess_params>
          <PARAM id="bypass" value="0"/>
          <PARAM id="mode" value="3"/>
          <PARAM id="freq" value="8500.0"/>
          <PARAM id="width" value="1.4"/>
          <PARAM id="threshold" value="-19.0"/>
          <PARAM id="range" value="12.0"/>
          <PARAM id="sharpness" value="55.0"/>
          <PARAM id="attack" value="0.5"/>
          <PARAM id="release" value="48.0"/>
          <PARAM id="lookahead" value="1.8"/>
          <PARAM id="relative" value="1"/>
          <PARAM id="delta" value="0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </ndeess_params>)"
    },
    {
        "Master Bus Air Polish",
        "Mastering",
        R"(<ndeess_params>
          <PARAM id="bypass" value="0"/>
          <PARAM id="mode" value="4"/>
          <PARAM id="freq" value="8200.0"/>
          <PARAM id="width" value="0.85"/>
          <PARAM id="threshold" value="-18.0"/>
          <PARAM id="range" value="5.5"/>
          <PARAM id="sharpness" value="40.0"/>
          <PARAM id="attack" value="4.0"/>
          <PARAM id="release" value="120.0"/>
          <PARAM id="lookahead" value="1.5"/>
          <PARAM id="relative" value="1"/>
          <PARAM id="delta" value="0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </ndeess_params>)"
    },
    {
        "Mix Bus Harshness Glue",
        "Mastering",
        R"(<ndeess_params>
          <PARAM id="bypass" value="0"/>
          <PARAM id="mode" value="1"/>
          <PARAM id="freq" value="4600.0"/>
          <PARAM id="width" value="0.95"/>
          <PARAM id="threshold" value="-19.5"/>
          <PARAM id="range" value="6.5"/>
          <PARAM id="sharpness" value="52.0"/>
          <PARAM id="attack" value="3.0"/>
          <PARAM id="release" value="110.0"/>
          <PARAM id="lookahead" value="1.5"/>
          <PARAM id="relative" value="1"/>
          <PARAM id="delta" value="0"/>
          <PARAM id="mix" value="85.0"/>
          <PARAM id="output" value="0.0"/>
        </ndeess_params>)"
    },
    {
        "Spectral Vocal Silk",
        "Vocals",
        R"(<ndeess_params>
          <PARAM id="bypass" value="0"/>
          <PARAM id="mode" value="5"/>
          <PARAM id="freq" value="5800.0"/>
          <PARAM id="width" value="1.15"/>
          <PARAM id="threshold" value="-22.0"/>
          <PARAM id="range" value="12.0"/>
          <PARAM id="sharpness" value="78.0"/>
          <PARAM id="attack" value="2.0"/>
          <PARAM id="release" value="70.0"/>
          <PARAM id="lookahead" value="1.5"/>
          <PARAM id="relative" value="1"/>
          <PARAM id="delta" value="0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
          <PARAM id="sensLow" value="-2.0"/>
          <PARAM id="sensMid" value="2.5"/>
          <PARAM id="sensHigh" value="1.0"/>
        </ndeess_params>)"
    },
    {
        "Spectral Harshness Surgeon",
        "Harshness & Synths",
        R"(<ndeess_params>
          <PARAM id="bypass" value="0"/>
          <PARAM id="mode" value="5"/>
          <PARAM id="freq" value="4400.0"/>
          <PARAM id="width" value="0.95"/>
          <PARAM id="threshold" value="-24.0"/>
          <PARAM id="range" value="15.0"/>
          <PARAM id="sharpness" value="88.0"/>
          <PARAM id="attack" value="1.2"/>
          <PARAM id="release" value="80.0"/>
          <PARAM id="lookahead" value="1.5"/>
          <PARAM id="relative" value="1"/>
          <PARAM id="delta" value="0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
          <PARAM id="sensLow" value="0.0"/>
          <PARAM id="sensMid" value="3.0"/>
          <PARAM id="sensHigh" value="-1.5"/>
        </ndeess_params>)"
    }
}};
} // namespace NDeEss::presets
