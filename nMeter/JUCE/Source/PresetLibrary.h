#pragma once

#include <array>

namespace NMeter::presets
{
struct FactoryPreset
{
    const char* name;
    const char* category;
    const char* xml;
};

inline constexpr std::array<FactoryPreset, 12> kFactoryPresets {{
    // 1. Streaming Targets
    {
        "Spotify -14 LUFS",
        "Streaming Targets",
        R"(<nmeter_params>
          <PARAM id="power" value="1"/>
          <PARAM id="tonalTarget" value="0"/>
          <PARAM id="fftSlope" value="2"/>
          <PARAM id="fftSpeed" value="1"/>
          <PARAM id="peakHold" value="1"/>
          <PARAM id="targetLufs" value="-14.0"/>
          <PARAM id="auditionBand" value="0"/>
          <PARAM id="refAb" value="0"/>
          <PARAM id="refPlay" value="1"/>
          <PARAM id="refLoop" value="1"/>
          <PARAM id="refMatch" value="1"/>
          <PARAM id="refGain" value="0.0"/>
          <PARAM id="showRefSpec" value="1"/>
        </nmeter_params>)"
    },
    {
        "Apple Music -16 LUFS",
        "Streaming Targets",
        R"(<nmeter_params>
          <PARAM id="power" value="1"/>
          <PARAM id="tonalTarget" value="1"/>
          <PARAM id="fftSlope" value="2"/>
          <PARAM id="fftSpeed" value="1"/>
          <PARAM id="peakHold" value="1"/>
          <PARAM id="targetLufs" value="-16.0"/>
          <PARAM id="auditionBand" value="0"/>
          <PARAM id="refAb" value="0"/>
          <PARAM id="refPlay" value="1"/>
          <PARAM id="refLoop" value="1"/>
          <PARAM id="refMatch" value="1"/>
          <PARAM id="refGain" value="0.0"/>
          <PARAM id="showRefSpec" value="1"/>
        </nmeter_params>)"
    },
    {
        "YouTube -14 LUFS",
        "Streaming Targets",
        R"(<nmeter_params>
          <PARAM id="power" value="1"/>
          <PARAM id="tonalTarget" value="0"/>
          <PARAM id="fftSlope" value="1"/>
          <PARAM id="fftSpeed" value="1"/>
          <PARAM id="peakHold" value="1"/>
          <PARAM id="targetLufs" value="-14.0"/>
          <PARAM id="auditionBand" value="0"/>
          <PARAM id="refAb" value="0"/>
          <PARAM id="refPlay" value="1"/>
          <PARAM id="refLoop" value="1"/>
          <PARAM id="refMatch" value="1"/>
          <PARAM id="refGain" value="0.0"/>
          <PARAM id="showRefSpec" value="1"/>
        </nmeter_params>)"
    },

    // 2. Mastering
    {
        "Modern Commercial Master",
        "Mastering",
        R"(<nmeter_params>
          <PARAM id="power" value="1"/>
          <PARAM id="tonalTarget" value="0"/>
          <PARAM id="fftSlope" value="2"/>
          <PARAM id="fftSpeed" value="1"/>
          <PARAM id="peakHold" value="1"/>
          <PARAM id="targetLufs" value="-9.0"/>
          <PARAM id="auditionBand" value="0"/>
          <PARAM id="refAb" value="0"/>
          <PARAM id="refPlay" value="1"/>
          <PARAM id="refLoop" value="1"/>
          <PARAM id="refMatch" value="1"/>
          <PARAM id="refGain" value="0.0"/>
          <PARAM id="showRefSpec" value="1"/>
        </nmeter_params>)"
    },
    {
        "Transparent Acoustic Master",
        "Mastering",
        R"(<nmeter_params>
          <PARAM id="power" value="1"/>
          <PARAM id="tonalTarget" value="1"/>
          <PARAM id="fftSlope" value="1"/>
          <PARAM id="fftSpeed" value="2"/>
          <PARAM id="peakHold" value="1"/>
          <PARAM id="targetLufs" value="-14.0"/>
          <PARAM id="auditionBand" value="0"/>
          <PARAM id="refAb" value="0"/>
          <PARAM id="refPlay" value="1"/>
          <PARAM id="refLoop" value="1"/>
          <PARAM id="refMatch" value="1"/>
          <PARAM id="refGain" value="0.0"/>
          <PARAM id="showRefSpec" value="1"/>
        </nmeter_params>)"
    },
    {
        "Warm Analog / Vinyl",
        "Mastering",
        R"(<nmeter_params>
          <PARAM id="power" value="1"/>
          <PARAM id="tonalTarget" value="3"/>
          <PARAM id="fftSlope" value="1"/>
          <PARAM id="fftSpeed" value="2"/>
          <PARAM id="peakHold" value="1"/>
          <PARAM id="targetLufs" value="-12.0"/>
          <PARAM id="auditionBand" value="0"/>
          <PARAM id="refAb" value="0"/>
          <PARAM id="refPlay" value="1"/>
          <PARAM id="refLoop" value="1"/>
          <PARAM id="refMatch" value="1"/>
          <PARAM id="refGain" value="0.0"/>
          <PARAM id="showRefSpec" value="1"/>
        </nmeter_params>)"
    },

    // 3. Club & Bass
    {
        "Club / EDM -7 LUFS",
        "Club & Bass",
        R"(<nmeter_params>
          <PARAM id="power" value="1"/>
          <PARAM id="tonalTarget" value="2"/>
          <PARAM id="fftSlope" value="2"/>
          <PARAM id="fftSpeed" value="0"/>
          <PARAM id="peakHold" value="1"/>
          <PARAM id="targetLufs" value="-7.0"/>
          <PARAM id="auditionBand" value="0"/>
          <PARAM id="refAb" value="0"/>
          <PARAM id="refPlay" value="1"/>
          <PARAM id="refLoop" value="1"/>
          <PARAM id="refMatch" value="1"/>
          <PARAM id="refGain" value="0.0"/>
          <PARAM id="showRefSpec" value="1"/>
        </nmeter_params>)"
    },
    {
        "Sub-Bass Focus Check",
        "Club & Bass",
        R"(<nmeter_params>
          <PARAM id="power" value="1"/>
          <PARAM id="tonalTarget" value="2"/>
          <PARAM id="fftSlope" value="2"/>
          <PARAM id="fftSpeed" value="0"/>
          <PARAM id="peakHold" value="1"/>
          <PARAM id="targetLufs" value="-8.0"/>
          <PARAM id="auditionBand" value="1"/>
          <PARAM id="refAb" value="0"/>
          <PARAM id="refPlay" value="1"/>
          <PARAM id="refLoop" value="1"/>
          <PARAM id="refMatch" value="1"/>
          <PARAM id="refGain" value="0.0"/>
          <PARAM id="showRefSpec" value="1"/>
        </nmeter_params>)"
    },
    {
        "Mono Compatibility Check",
        "Club & Bass",
        R"(<nmeter_params>
          <PARAM id="power" value="1"/>
          <PARAM id="tonalTarget" value="2"/>
          <PARAM id="fftSlope" value="1"/>
          <PARAM id="fftSpeed" value="1"/>
          <PARAM id="peakHold" value="1"/>
          <PARAM id="targetLufs" value="-9.0"/>
          <PARAM id="auditionBand" value="4"/>
          <PARAM id="refAb" value="0"/>
          <PARAM id="refPlay" value="1"/>
          <PARAM id="refLoop" value="1"/>
          <PARAM id="refMatch" value="1"/>
          <PARAM id="refGain" value="0.0"/>
          <PARAM id="showRefSpec" value="1"/>
        </nmeter_params>)"
    },

    // 4. Broadcast
    {
        "EBU R128 -23 LUFS",
        "Broadcast",
        R"(<nmeter_params>
          <PARAM id="power" value="1"/>
          <PARAM id="tonalTarget" value="1"/>
          <PARAM id="fftSlope" value="1"/>
          <PARAM id="fftSpeed" value="2"/>
          <PARAM id="peakHold" value="1"/>
          <PARAM id="targetLufs" value="-23.0"/>
          <PARAM id="auditionBand" value="0"/>
          <PARAM id="refAb" value="0"/>
          <PARAM id="refPlay" value="1"/>
          <PARAM id="refLoop" value="1"/>
          <PARAM id="refMatch" value="1"/>
          <PARAM id="refGain" value="0.0"/>
          <PARAM id="showRefSpec" value="1"/>
        </nmeter_params>)"
    },
    {
        "ATSC A/85 -24 LUFS",
        "Broadcast",
        R"(<nmeter_params>
          <PARAM id="power" value="1"/>
          <PARAM id="tonalTarget" value="1"/>
          <PARAM id="fftSlope" value="1"/>
          <PARAM id="fftSpeed" value="2"/>
          <PARAM id="peakHold" value="1"/>
          <PARAM id="targetLufs" value="-24.0"/>
          <PARAM id="auditionBand" value="0"/>
          <PARAM id="refAb" value="0"/>
          <PARAM id="refPlay" value="1"/>
          <PARAM id="refLoop" value="1"/>
          <PARAM id="refMatch" value="1"/>
          <PARAM id="refGain" value="0.0"/>
          <PARAM id="showRefSpec" value="1"/>
        </nmeter_params>)"
    },
    {
        "Podcast / Dialogue -16",
        "Broadcast",
        R"(<nmeter_params>
          <PARAM id="power" value="1"/>
          <PARAM id="tonalTarget" value="3"/>
          <PARAM id="fftSlope" value="1"/>
          <PARAM id="fftSpeed" value="1"/>
          <PARAM id="peakHold" value="0"/>
          <PARAM id="targetLufs" value="-16.0"/>
          <PARAM id="auditionBand" value="2"/>
          <PARAM id="refAb" value="0"/>
          <PARAM id="refPlay" value="1"/>
          <PARAM id="refLoop" value="1"/>
          <PARAM id="refMatch" value="1"/>
          <PARAM id="refGain" value="0.0"/>
          <PARAM id="showRefSpec" value="1"/>
        </nmeter_params>)"
    }
}};
} // namespace NMeter::presets
