#pragma once

#include <array>

namespace NClip::presets
{
struct FactoryPreset
{
    const char* name;
    const char* category;
    const char* xml;
};

inline constexpr std::array<FactoryPreset, 14> kFactoryPresets {{
    {
        "Init Transparent Clip",
        "01_Mastering",
        R"(<nclip_params>
  <PARAM id="bypass" value="0"/>
  <PARAM id="clip_mode" value="0"/>
  <PARAM id="oversampling" value="2"/>
  <PARAM id="input_drive" value="0.0"/>
  <PARAM id="ceiling" value="-0.3"/>
  <PARAM id="knee" value="10.0"/>
  <PARAM id="low_drive" value="0.0"/>
  <PARAM id="mid_drive" value="0.0"/>
  <PARAM id="high_drive" value="0.0"/>
  <PARAM id="low_xover" value="160.0"/>
  <PARAM id="high_xover" value="3200.0"/>
  <PARAM id="mix" value="100.0"/>
  <PARAM id="output_gain" value="0.0"/>
  <PARAM id="auto_gain" value="0"/>
  <PARAM id="delta" value="0"/>
</nclip_params>)"
    },
    {
        "Mastering Peak Shave",
        "01_Mastering",
        R"(<nclip_params>
  <PARAM id="bypass" value="0"/>
  <PARAM id="clip_mode" value="0"/>
  <PARAM id="oversampling" value="2"/>
  <PARAM id="input_drive" value="3.5"/>
  <PARAM id="ceiling" value="-0.3"/>
  <PARAM id="knee" value="18.0"/>
  <PARAM id="low_drive" value="0.0"/>
  <PARAM id="mid_drive" value="0.0"/>
  <PARAM id="high_drive" value="0.0"/>
  <PARAM id="low_xover" value="160.0"/>
  <PARAM id="high_xover" value="3200.0"/>
  <PARAM id="mix" value="100.0"/>
  <PARAM id="output_gain" value="0.0"/>
  <PARAM id="auto_gain" value="0"/>
  <PARAM id="delta" value="0"/>
</nclip_params>)"
    },
    {
        "Multiband Loud Master",
        "01_Mastering",
        R"(<nclip_params>
  <PARAM id="bypass" value="0"/>
  <PARAM id="clip_mode" value="4"/>
  <PARAM id="oversampling" value="2"/>
  <PARAM id="input_drive" value="5.5"/>
  <PARAM id="ceiling" value="-0.3"/>
  <PARAM id="knee" value="22.0"/>
  <PARAM id="low_drive" value="-1.5"/>
  <PARAM id="mid_drive" value="2.5"/>
  <PARAM id="high_drive" value="1.5"/>
  <PARAM id="low_xover" value="140.0"/>
  <PARAM id="high_xover" value="3400.0"/>
  <PARAM id="mix" value="100.0"/>
  <PARAM id="output_gain" value="0.0"/>
  <PARAM id="auto_gain" value="0"/>
  <PARAM id="delta" value="0"/>
</nclip_params>)"
    },
    {
        "Warm Tube Master",
        "01_Mastering",
        R"(<nclip_params>
  <PARAM id="bypass" value="0"/>
  <PARAM id="clip_mode" value="2"/>
  <PARAM id="oversampling" value="3"/>
  <PARAM id="input_drive" value="4.0"/>
  <PARAM id="ceiling" value="-0.5"/>
  <PARAM id="knee" value="45.0"/>
  <PARAM id="low_drive" value="0.0"/>
  <PARAM id="mid_drive" value="0.0"/>
  <PARAM id="high_drive" value="0.0"/>
  <PARAM id="low_xover" value="160.0"/>
  <PARAM id="high_xover" value="3200.0"/>
  <PARAM id="mix" value="85.0"/>
  <PARAM id="output_gain" value="0.0"/>
  <PARAM id="auto_gain" value="0"/>
  <PARAM id="delta" value="0"/>
</nclip_params>)"
    },
    {
        "Drum Bus Smack",
        "02_Drum Bus",
        R"(<nclip_params>
  <PARAM id="bypass" value="0"/>
  <PARAM id="clip_mode" value="0"/>
  <PARAM id="oversampling" value="2"/>
  <PARAM id="input_drive" value="7.5"/>
  <PARAM id="ceiling" value="-1.0"/>
  <PARAM id="knee" value="12.0"/>
  <PARAM id="low_drive" value="0.0"/>
  <PARAM id="mid_drive" value="0.0"/>
  <PARAM id="high_drive" value="0.0"/>
  <PARAM id="low_xover" value="150.0"/>
  <PARAM id="high_xover" value="3000.0"/>
  <PARAM id="mix" value="100.0"/>
  <PARAM id="output_gain" value="0.0"/>
  <PARAM id="auto_gain" value="0"/>
  <PARAM id="delta" value="0"/>
</nclip_params>)"
    },
    {
        "Multiband Drum Punch",
        "02_Drum Bus",
        R"(<nclip_params>
  <PARAM id="bypass" value="0"/>
  <PARAM id="clip_mode" value="4"/>
  <PARAM id="oversampling" value="2"/>
  <PARAM id="input_drive" value="6.5"/>
  <PARAM id="ceiling" value="-0.8"/>
  <PARAM id="knee" value="25.0"/>
  <PARAM id="low_drive" value="-2.0"/>
  <PARAM id="mid_drive" value="4.0"/>
  <PARAM id="high_drive" value="2.5"/>
  <PARAM id="low_xover" value="130.0"/>
  <PARAM id="high_xover" value="2800.0"/>
  <PARAM id="mix" value="100.0"/>
  <PARAM id="output_gain" value="0.0"/>
  <PARAM id="auto_gain" value="0"/>
  <PARAM id="delta" value="0"/>
</nclip_params>)"
    },
    {
        "Analog Drum Soft Glue",
        "02_Drum Bus",
        R"(<nclip_params>
  <PARAM id="bypass" value="0"/>
  <PARAM id="clip_mode" value="1"/>
  <PARAM id="oversampling" value="2"/>
  <PARAM id="input_drive" value="5.0"/>
  <PARAM id="ceiling" value="-1.5"/>
  <PARAM id="knee" value="60.0"/>
  <PARAM id="low_drive" value="0.0"/>
  <PARAM id="mid_drive" value="0.0"/>
  <PARAM id="high_drive" value="0.0"/>
  <PARAM id="low_xover" value="160.0"/>
  <PARAM id="high_xover" value="3200.0"/>
  <PARAM id="mix" value="80.0"/>
  <PARAM id="output_gain" value="0.0"/>
  <PARAM id="auto_gain" value="0"/>
  <PARAM id="delta" value="0"/>
</nclip_params>)"
    },
    {
        "Kick Sub Shaper",
        "03_Kick & Snare",
        R"(<nclip_params>
  <PARAM id="bypass" value="0"/>
  <PARAM id="clip_mode" value="3"/>
  <PARAM id="oversampling" value="2"/>
  <PARAM id="input_drive" value="8.0"/>
  <PARAM id="ceiling" value="-1.0"/>
  <PARAM id="knee" value="40.0"/>
  <PARAM id="low_drive" value="0.0"/>
  <PARAM id="mid_drive" value="0.0"/>
  <PARAM id="high_drive" value="0.0"/>
  <PARAM id="low_xover" value="120.0"/>
  <PARAM id="high_xover" value="3000.0"/>
  <PARAM id="mix" value="100.0"/>
  <PARAM id="output_gain" value="0.0"/>
  <PARAM id="auto_gain" value="0"/>
  <PARAM id="delta" value="0"/>
</nclip_params>)"
    },
    {
        "Snare Crack Clipper",
        "03_Kick & Snare",
        R"(<nclip_params>
  <PARAM id="bypass" value="0"/>
  <PARAM id="clip_mode" value="0"/>
  <PARAM id="oversampling" value="2"/>
  <PARAM id="input_drive" value="9.5"/>
  <PARAM id="ceiling" value="-1.2"/>
  <PARAM id="knee" value="8.0"/>
  <PARAM id="low_drive" value="0.0"/>
  <PARAM id="mid_drive" value="0.0"/>
  <PARAM id="high_drive" value="0.0"/>
  <PARAM id="low_xover" value="180.0"/>
  <PARAM id="high_xover" value="3500.0"/>
  <PARAM id="mix" value="100.0"/>
  <PARAM id="output_gain" value="0.0"/>
  <PARAM id="auto_gain" value="0"/>
  <PARAM id="delta" value="0"/>
</nclip_params>)"
    },
    {
        "808 Cubic Crunch",
        "03_Kick & Snare",
        R"(<nclip_params>
  <PARAM id="bypass" value="0"/>
  <PARAM id="clip_mode" value="3"/>
  <PARAM id="oversampling" value="3"/>
  <PARAM id="input_drive" value="11.0"/>
  <PARAM id="ceiling" value="-0.5"/>
  <PARAM id="knee" value="55.0"/>
  <PARAM id="low_drive" value="0.0"/>
  <PARAM id="mid_drive" value="0.0"/>
  <PARAM id="high_drive" value="0.0"/>
  <PARAM id="low_xover" value="110.0"/>
  <PARAM id="high_xover" value="2600.0"/>
  <PARAM id="mix" value="90.0"/>
  <PARAM id="output_gain" value="-1.0"/>
  <PARAM id="auto_gain" value="0"/>
  <PARAM id="delta" value="0"/>
</nclip_params>)"
    },
    {
        "Mix Bus Safety Ceiling",
        "04_Mix Bus",
        R"(<nclip_params>
  <PARAM id="bypass" value="0"/>
  <PARAM id="clip_mode" value="1"/>
  <PARAM id="oversampling" value="2"/>
  <PARAM id="input_drive" value="2.5"/>
  <PARAM id="ceiling" value="-0.5"/>
  <PARAM id="knee" value="35.0"/>
  <PARAM id="low_drive" value="0.0"/>
  <PARAM id="mid_drive" value="0.0"/>
  <PARAM id="high_drive" value="0.0"/>
  <PARAM id="low_xover" value="160.0"/>
  <PARAM id="high_xover" value="3200.0"/>
  <PARAM id="mix" value="100.0"/>
  <PARAM id="output_gain" value="0.0"/>
  <PARAM id="auto_gain" value="0"/>
  <PARAM id="delta" value="0"/>
</nclip_params>)"
    },
    {
        "Parallel Soft Density",
        "04_Mix Bus",
        R"(<nclip_params>
  <PARAM id="bypass" value="0"/>
  <PARAM id="clip_mode" value="2"/>
  <PARAM id="oversampling" value="2"/>
  <PARAM id="input_drive" value="8.5"/>
  <PARAM id="ceiling" value="-1.0"/>
  <PARAM id="knee" value="50.0"/>
  <PARAM id="low_drive" value="0.0"/>
  <PARAM id="mid_drive" value="0.0"/>
  <PARAM id="high_drive" value="0.0"/>
  <PARAM id="low_xover" value="160.0"/>
  <PARAM id="high_xover" value="3200.0"/>
  <PARAM id="mix" value="42.0"/>
  <PARAM id="output_gain" value="0.0"/>
  <PARAM id="auto_gain" value="1"/>
  <PARAM id="delta" value="0"/>
</nclip_params>)"
    },
    {
        "Aggressive Hard Crush",
        "05_Creative",
        R"(<nclip_params>
  <PARAM id="bypass" value="0"/>
  <PARAM id="clip_mode" value="0"/>
  <PARAM id="oversampling" value="3"/>
  <PARAM id="input_drive" value="16.0"/>
  <PARAM id="ceiling" value="-1.5"/>
  <PARAM id="knee" value="0.0"/>
  <PARAM id="low_drive" value="0.0"/>
  <PARAM id="mid_drive" value="0.0"/>
  <PARAM id="high_drive" value="0.0"/>
  <PARAM id="low_xover" value="160.0"/>
  <PARAM id="high_xover" value="3200.0"/>
  <PARAM id="mix" value="100.0"/>
  <PARAM id="output_gain" value="-1.5"/>
  <PARAM id="auto_gain" value="0"/>
  <PARAM id="delta" value="0"/>
</nclip_params>)"
    },
    {
        "Triode Harmonic Smash",
        "05_Creative",
        R"(<nclip_params>
  <PARAM id="bypass" value="0"/>
  <PARAM id="clip_mode" value="2"/>
  <PARAM id="oversampling" value="3"/>
  <PARAM id="input_drive" value="14.0"/>
  <PARAM id="ceiling" value="-0.5"/>
  <PARAM id="knee" value="70.0"/>
  <PARAM id="low_drive" value="0.0"/>
  <PARAM id="mid_drive" value="0.0"/>
  <PARAM id="high_drive" value="0.0"/>
  <PARAM id="low_xover" value="160.0"/>
  <PARAM id="high_xover" value="3200.0"/>
  <PARAM id="mix" value="85.0"/>
  <PARAM id="output_gain" value="-1.0"/>
  <PARAM id="auto_gain" value="0"/>
  <PARAM id="delta" value="0"/>
</nclip_params>)"
    }
}};
} // namespace NClip::presets
