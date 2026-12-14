#pragma once

#include <array>

namespace NSub::presets
{
struct FactoryPreset
{
    const char* name;
    const char* category;
    const char* xml;
};

inline constexpr std::array<FactoryPreset, 16> kFactoryPresets {{
    {
        "Init Sub Enhancer",
        "808 & Trap",
        R"(<nsub_params>
          <PARAM id="bypass" value="0.0"/>
          <PARAM id="xover_freq" value="80.0"/>
          <PARAM id="sub_level" value="40.0"/>
          <PARAM id="sub_lp" value="72.0"/>
          <PARAM id="harmonics" value="45.0"/>
          <PARAM id="odd_even" value="-20.0"/>
          <PARAM id="harm_cutoff" value="280.0"/>
          <PARAM id="punch" value="30.0"/>
          <PARAM id="sub_mono" value="1.0"/>
          <PARAM id="hpf_on" value="1.0"/>
          <PARAM id="hpf_freq" value="28.0"/>
          <PARAM id="solo_low" value="0.0"/>
          <PARAM id="auto_gain" value="0.0"/>
          <PARAM id="delta" value="0.0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </nsub_params>)"
    },
    {
        "Deep 808 Sub Weight",
        "808 & Trap",
        R"(<nsub_params>
          <PARAM id="bypass" value="0.0"/>
          <PARAM id="xover_freq" value="72.0"/>
          <PARAM id="sub_level" value="68.0"/>
          <PARAM id="sub_lp" value="62.0"/>
          <PARAM id="harmonics" value="58.0"/>
          <PARAM id="odd_even" value="35.0"/>
          <PARAM id="harm_cutoff" value="260.0"/>
          <PARAM id="punch" value="42.0"/>
          <PARAM id="sub_mono" value="1.0"/>
          <PARAM id="hpf_on" value="1.0"/>
          <PARAM id="hpf_freq" value="24.0"/>
          <PARAM id="solo_low" value="0.0"/>
          <PARAM id="auto_gain" value="1.0"/>
          <PARAM id="delta" value="0.0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </nsub_params>)"
    },
    {
        "Trap 808 Growl & Cut",
        "808 & Trap",
        R"(<nsub_params>
          <PARAM id="bypass" value="0.0"/>
          <PARAM id="xover_freq" value="95.0"/>
          <PARAM id="sub_level" value="52.0"/>
          <PARAM id="sub_lp" value="75.0"/>
          <PARAM id="harmonics" value="78.0"/>
          <PARAM id="odd_even" value="72.0"/>
          <PARAM id="harm_cutoff" value="380.0"/>
          <PARAM id="punch" value="55.0"/>
          <PARAM id="sub_mono" value="1.0"/>
          <PARAM id="hpf_on" value="1.0"/>
          <PARAM id="hpf_freq" value="26.0"/>
          <PARAM id="solo_low" value="0.0"/>
          <PARAM id="auto_gain" value="1.0"/>
          <PARAM id="delta" value="0.0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </nsub_params>)"
    },
    {
        "Kick Chest & Sub Thump",
        "Kick & Drums",
        R"(<nsub_params>
          <PARAM id="bypass" value="0.0"/>
          <PARAM id="xover_freq" value="85.0"/>
          <PARAM id="sub_level" value="62.0"/>
          <PARAM id="sub_lp" value="68.0"/>
          <PARAM id="harmonics" value="38.0"/>
          <PARAM id="odd_even" value="20.0"/>
          <PARAM id="harm_cutoff" value="240.0"/>
          <PARAM id="punch" value="76.0"/>
          <PARAM id="sub_mono" value="1.0"/>
          <PARAM id="hpf_on" value="1.0"/>
          <PARAM id="hpf_freq" value="30.0"/>
          <PARAM id="solo_low" value="0.0"/>
          <PARAM id="auto_gain" value="0.0"/>
          <PARAM id="delta" value="0.0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </nsub_params>)"
    },
    {
        "Tight Acoustic Kick",
        "Kick & Drums",
        R"(<nsub_params>
          <PARAM id="bypass" value="0.0"/>
          <PARAM id="xover_freq" value="90.0"/>
          <PARAM id="sub_level" value="44.0"/>
          <PARAM id="sub_lp" value="70.0"/>
          <PARAM id="harmonics" value="32.0"/>
          <PARAM id="odd_even" value="-40.0"/>
          <PARAM id="harm_cutoff" value="220.0"/>
          <PARAM id="punch" value="68.0"/>
          <PARAM id="sub_mono" value="1.0"/>
          <PARAM id="hpf_on" value="1.0"/>
          <PARAM id="hpf_freq" value="32.0"/>
          <PARAM id="solo_low" value="0.0"/>
          <PARAM id="auto_gain" value="0.0"/>
          <PARAM id="delta" value="0.0"/>
          <PARAM id="mix" value="85.0"/>
          <PARAM id="output" value="0.0"/>
        </nsub_params>)"
    },
    {
        "Drum Bus Low-End Glue",
        "Kick & Drums",
        R"(<nsub_params>
          <PARAM id="bypass" value="0.0"/>
          <PARAM id="xover_freq" value="78.0"/>
          <PARAM id="sub_level" value="28.0"/>
          <PARAM id="sub_lp" value="65.0"/>
          <PARAM id="harmonics" value="35.0"/>
          <PARAM id="odd_even" value="-30.0"/>
          <PARAM id="harm_cutoff" value="250.0"/>
          <PARAM id="punch" value="52.0"/>
          <PARAM id="sub_mono" value="1.0"/>
          <PARAM id="hpf_on" value="1.0"/>
          <PARAM id="hpf_freq" value="28.0"/>
          <PARAM id="solo_low" value="0.0"/>
          <PARAM id="auto_gain" value="1.0"/>
          <PARAM id="delta" value="0.0"/>
          <PARAM id="mix" value="75.0"/>
          <PARAM id="output" value="0.0"/>
        </nsub_params>)"
    },
    {
        "Warm Analog Bass Guitar",
        "Bass Guitar & Synth",
        R"(<nsub_params>
          <PARAM id="bypass" value="0.0"/>
          <PARAM id="xover_freq" value="105.0"/>
          <PARAM id="sub_level" value="32.0"/>
          <PARAM id="sub_lp" value="78.0"/>
          <PARAM id="harmonics" value="64.0"/>
          <PARAM id="odd_even" value="-65.0"/>
          <PARAM id="harm_cutoff" value="340.0"/>
          <PARAM id="punch" value="38.0"/>
          <PARAM id="sub_mono" value="1.0"/>
          <PARAM id="hpf_on" value="1.0"/>
          <PARAM id="hpf_freq" value="30.0"/>
          <PARAM id="solo_low" value="0.0"/>
          <PARAM id="auto_gain" value="1.0"/>
          <PARAM id="delta" value="0.0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </nsub_params>)"
    },
    {
        "Reese & Synth Sub Foundation",
        "Bass Guitar & Synth",
        R"(<nsub_params>
          <PARAM id="bypass" value="0.0"/>
          <PARAM id="xover_freq" value="88.0"/>
          <PARAM id="sub_level" value="58.0"/>
          <PARAM id="sub_lp" value="66.0"/>
          <PARAM id="harmonics" value="50.0"/>
          <PARAM id="odd_even" value="45.0"/>
          <PARAM id="harm_cutoff" value="310.0"/>
          <PARAM id="punch" value="24.0"/>
          <PARAM id="sub_mono" value="1.0"/>
          <PARAM id="hpf_on" value="1.0"/>
          <PARAM id="hpf_freq" value="25.0"/>
          <PARAM id="solo_low" value="0.0"/>
          <PARAM id="auto_gain" value="1.0"/>
          <PARAM id="delta" value="0.0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </nsub_params>)"
    },
    {
        "Moog Octave Fatness",
        "Bass Guitar & Synth",
        R"(<nsub_params>
          <PARAM id="bypass" value="0.0"/>
          <PARAM id="xover_freq" value="110.0"/>
          <PARAM id="sub_level" value="54.0"/>
          <PARAM id="sub_lp" value="82.0"/>
          <PARAM id="harmonics" value="55.0"/>
          <PARAM id="odd_even" value="-50.0"/>
          <PARAM id="harm_cutoff" value="320.0"/>
          <PARAM id="punch" value="35.0"/>
          <PARAM id="sub_mono" value="1.0"/>
          <PARAM id="hpf_on" value="1.0"/>
          <PARAM id="hpf_freq" value="24.0"/>
          <PARAM id="solo_low" value="0.0"/>
          <PARAM id="auto_gain" value="0.0"/>
          <PARAM id="delta" value="0.0"/>
          <PARAM id="mix" value="90.0"/>
          <PARAM id="output" value="0.0"/>
        </nsub_params>)"
    },
    {
        "Laptop & Phone Translation",
        "Small Speaker Translation",
        R"(<nsub_params>
          <PARAM id="bypass" value="0.0"/>
          <PARAM id="xover_freq" value="92.0"/>
          <PARAM id="sub_level" value="15.0"/>
          <PARAM id="sub_lp" value="70.0"/>
          <PARAM id="harmonics" value="74.0"/>
          <PARAM id="odd_even" value="-15.0"/>
          <PARAM id="harm_cutoff" value="360.0"/>
          <PARAM id="punch" value="32.0"/>
          <PARAM id="sub_mono" value="1.0"/>
          <PARAM id="hpf_on" value="1.0"/>
          <PARAM id="hpf_freq" value="34.0"/>
          <PARAM id="solo_low" value="0.0"/>
          <PARAM id="auto_gain" value="1.0"/>
          <PARAM id="delta" value="0.0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </nsub_params>)"
    },
    {
        "Nearfield Bass Focus",
        "Small Speaker Translation",
        R"(<nsub_params>
          <PARAM id="bypass" value="0.0"/>
          <PARAM id="xover_freq" value="84.0"/>
          <PARAM id="sub_level" value="25.0"/>
          <PARAM id="sub_lp" value="68.0"/>
          <PARAM id="harmonics" value="58.0"/>
          <PARAM id="odd_even" value="-35.0"/>
          <PARAM id="harm_cutoff" value="290.0"/>
          <PARAM id="punch" value="40.0"/>
          <PARAM id="sub_mono" value="1.0"/>
          <PARAM id="hpf_on" value="1.0"/>
          <PARAM id="hpf_freq" value="30.0"/>
          <PARAM id="solo_low" value="0.0"/>
          <PARAM id="auto_gain" value="1.0"/>
          <PARAM id="delta" value="0.0"/>
          <PARAM id="mix" value="90.0"/>
          <PARAM id="output" value="0.0"/>
        </nsub_params>)"
    },
    {
        "Club PA Sub Extension",
        "Mastering",
        R"(<nsub_params>
          <PARAM id="bypass" value="0.0"/>
          <PARAM id="xover_freq" value="64.0"/>
          <PARAM id="sub_level" value="38.0"/>
          <PARAM id="sub_lp" value="56.0"/>
          <PARAM id="harmonics" value="28.0"/>
          <PARAM id="odd_even" value="-25.0"/>
          <PARAM id="harm_cutoff" value="210.0"/>
          <PARAM id="punch" value="26.0"/>
          <PARAM id="sub_mono" value="1.0"/>
          <PARAM id="hpf_on" value="1.0"/>
          <PARAM id="hpf_freq" value="24.0"/>
          <PARAM id="solo_low" value="0.0"/>
          <PARAM id="auto_gain" value="1.0"/>
          <PARAM id="delta" value="0.0"/>
          <PARAM id="mix" value="80.0"/>
          <PARAM id="output" value="0.0"/>
        </nsub_params>)"
    },
    {
        "Mastering Low-End Polish",
        "Mastering",
        R"(<nsub_params>
          <PARAM id="bypass" value="0.0"/>
          <PARAM id="xover_freq" value="76.0"/>
          <PARAM id="sub_level" value="20.0"/>
          <PARAM id="sub_lp" value="64.0"/>
          <PARAM id="harmonics" value="26.0"/>
          <PARAM id="odd_even" value="-45.0"/>
          <PARAM id="harm_cutoff" value="220.0"/>
          <PARAM id="punch" value="22.0"/>
          <PARAM id="sub_mono" value="1.0"/>
          <PARAM id="hpf_on" value="1.0"/>
          <PARAM id="hpf_freq" value="26.0"/>
          <PARAM id="solo_low" value="0.0"/>
          <PARAM id="auto_gain" value="1.0"/>
          <PARAM id="delta" value="0.0"/>
          <PARAM id="mix" value="65.0"/>
          <PARAM id="output" value="0.0"/>
        </nsub_params>)"
    },
    {
        "Vinyl Mono Sub Clean",
        "Mastering",
        R"(<nsub_params>
          <PARAM id="bypass" value="0.0"/>
          <PARAM id="xover_freq" value="115.0"/>
          <PARAM id="sub_level" value="12.0"/>
          <PARAM id="sub_lp" value="72.0"/>
          <PARAM id="harmonics" value="22.0"/>
          <PARAM id="odd_even" value="-60.0"/>
          <PARAM id="harm_cutoff" value="240.0"/>
          <PARAM id="punch" value="18.0"/>
          <PARAM id="sub_mono" value="1.0"/>
          <PARAM id="hpf_on" value="1.0"/>
          <PARAM id="hpf_freq" value="32.0"/>
          <PARAM id="solo_low" value="0.0"/>
          <PARAM id="auto_gain" value="1.0"/>
          <PARAM id="delta" value="0.0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </nsub_params>)"
    },
    {
        "PLL 808 Sub Lock",
        "808 & Trap",
        R"(<nsub_params>
          <PARAM id="bypass" value="0.0"/>
          <PARAM id="xover_freq" value="88.0"/>
          <PARAM id="sub_level" value="62.0"/>
          <PARAM id="sub_lp" value="68.0"/>
          <PARAM id="sub_mode" value="1.0"/>
          <PARAM id="harmonics" value="54.0"/>
          <PARAM id="odd_even" value="25.0"/>
          <PARAM id="harm_shape" value="25.0"/>
          <PARAM id="harm_cutoff" value="300.0"/>
          <PARAM id="punch" value="44.0"/>
          <PARAM id="sub_tight" value="22.0"/>
          <PARAM id="sub_limit" value="-3.0"/>
          <PARAM id="sub_mono" value="1.0"/>
          <PARAM id="hpf_on" value="1.0"/>
          <PARAM id="hpf_freq" value="25.0"/>
          <PARAM id="solo_low" value="0.0"/>
          <PARAM id="auto_gain" value="1.0"/>
          <PARAM id="delta" value="0.0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </nsub_params>)"
    },
    {
        "Phone & Club Cut-Through",
        "Small Speaker Translation",
        R"(<nsub_params>
          <PARAM id="bypass" value="0.0"/>
          <PARAM id="xover_freq" value="96.0"/>
          <PARAM id="sub_level" value="34.0"/>
          <PARAM id="sub_lp" value="72.0"/>
          <PARAM id="sub_mode" value="1.0"/>
          <PARAM id="harmonics" value="72.0"/>
          <PARAM id="odd_even" value="15.0"/>
          <PARAM id="harm_shape" value="65.0"/>
          <PARAM id="harm_cutoff" value="380.0"/>
          <PARAM id="punch" value="36.0"/>
          <PARAM id="sub_tight" value="18.0"/>
          <PARAM id="sub_limit" value="-2.0"/>
          <PARAM id="sub_mono" value="1.0"/>
          <PARAM id="hpf_on" value="1.0"/>
          <PARAM id="hpf_freq" value="30.0"/>
          <PARAM id="solo_low" value="0.0"/>
          <PARAM id="auto_gain" value="1.0"/>
          <PARAM id="delta" value="0.0"/>
          <PARAM id="mix" value="100.0"/>
          <PARAM id="output" value="0.0"/>
        </nsub_params>)"
    }
}};
} // namespace NSub::presets
