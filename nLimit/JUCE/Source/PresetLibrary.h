#pragma once

#include <array>

namespace NLimit::presets
{
struct FactoryPreset
{
    const char* category;
    const char* name;
    const char* xml;
};

inline constexpr std::array<FactoryPreset, 16> kFactoryPresets {{
    // 01 Mastering
    { "01 Mastering", "Init Transparent Master",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<nlimit_params>\n"
      "  <PARAM id=\"limitIn\" value=\"1.0\"/>\n"
      "  <PARAM id=\"algorithm\" value=\"0.0\"/>\n"
      "  <PARAM id=\"inputGain\" value=\"0.0\"/>\n"
      "  <PARAM id=\"ceiling\" value=\"-1.0\"/>\n"
      "  <PARAM id=\"lookahead\" value=\"2.0\"/>\n"
      "  <PARAM id=\"attack\" value=\"1.0\"/>\n"
      "  <PARAM id=\"release\" value=\"120.0\"/>\n"
      "  <PARAM id=\"autoRelease\" value=\"1.0\"/>\n"
      "  <PARAM id=\"channelLink\" value=\"100.0\"/>\n"
      "  <PARAM id=\"punch\" value=\"20.0\"/>\n"
      "  <PARAM id=\"truePeak\" value=\"1.0\"/>\n"
      "  <PARAM id=\"dither\" value=\"0.0\"/>\n"
      "  <PARAM id=\"unity\" value=\"0.0\"/>\n"
      "  <PARAM id=\"delta\" value=\"0.0\"/>\n"
      "  <PARAM id=\"oversampling\" value=\"2.0\"/>\n"
      "</nlimit_params>" },

    { "01 Mastering", "Transparent Polish (-1.0 dBTP)",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<nlimit_params>\n"
      "  <PARAM id=\"limitIn\" value=\"1.0\"/>\n"
      "  <PARAM id=\"algorithm\" value=\"0.0\"/>\n"
      "  <PARAM id=\"inputGain\" value=\"4.5\"/>\n"
      "  <PARAM id=\"ceiling\" value=\"-1.0\"/>\n"
      "  <PARAM id=\"lookahead\" value=\"2.5\"/>\n"
      "  <PARAM id=\"attack\" value=\"1.2\"/>\n"
      "  <PARAM id=\"release\" value=\"140.0\"/>\n"
      "  <PARAM id=\"autoRelease\" value=\"1.0\"/>\n"
      "  <PARAM id=\"channelLink\" value=\"100.0\"/>\n"
      "  <PARAM id=\"punch\" value=\"15.0\"/>\n"
      "  <PARAM id=\"truePeak\" value=\"1.0\"/>\n"
      "  <PARAM id=\"dither\" value=\"2.0\"/>\n"
      "  <PARAM id=\"unity\" value=\"0.0\"/>\n"
      "  <PARAM id=\"delta\" value=\"0.0\"/>\n"
      "  <PARAM id=\"oversampling\" value=\"2.0\"/>\n"
      "</nlimit_params>" },

    { "01 Mastering", "Modern Commercial Master",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<nlimit_params>\n"
      "  <PARAM id=\"limitIn\" value=\"1.0\"/>\n"
      "  <PARAM id=\"algorithm\" value=\"2.0\"/>\n"
      "  <PARAM id=\"inputGain\" value=\"7.5\"/>\n"
      "  <PARAM id=\"ceiling\" value=\"-0.3\"/>\n"
      "  <PARAM id=\"lookahead\" value=\"1.8\"/>\n"
      "  <PARAM id=\"attack\" value=\"0.8\"/>\n"
      "  <PARAM id=\"release\" value=\"95.0\"/>\n"
      "  <PARAM id=\"autoRelease\" value=\"1.0\"/>\n"
      "  <PARAM id=\"channelLink\" value=\"90.0\"/>\n"
      "  <PARAM id=\"punch\" value=\"45.0\"/>\n"
      "  <PARAM id=\"truePeak\" value=\"1.0\"/>\n"
      "  <PARAM id=\"dither\" value=\"2.0\"/>\n"
      "  <PARAM id=\"unity\" value=\"0.0\"/>\n"
      "  <PARAM id=\"delta\" value=\"0.0\"/>\n"
      "  <PARAM id=\"oversampling\" value=\"2.0\"/>\n"
      "</nlimit_params>" },

    { "01 Mastering", "Acoustic & Classical Safe",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<nlimit_params>\n"
      "  <PARAM id=\"limitIn\" value=\"1.0\"/>\n"
      "  <PARAM id=\"algorithm\" value=\"4.0\"/>\n"
      "  <PARAM id=\"inputGain\" value=\"2.0\"/>\n"
      "  <PARAM id=\"ceiling\" value=\"-1.0\"/>\n"
      "  <PARAM id=\"lookahead\" value=\"4.0\"/>\n"
      "  <PARAM id=\"attack\" value=\"2.5\"/>\n"
      "  <PARAM id=\"release\" value=\"280.0\"/>\n"
      "  <PARAM id=\"autoRelease\" value=\"1.0\"/>\n"
      "  <PARAM id=\"channelLink\" value=\"100.0\"/>\n"
      "  <PARAM id=\"punch\" value=\"0.0\"/>\n"
      "  <PARAM id=\"truePeak\" value=\"1.0\"/>\n"
      "  <PARAM id=\"dither\" value=\"2.0\"/>\n"
      "  <PARAM id=\"unity\" value=\"0.0\"/>\n"
      "  <PARAM id=\"delta\" value=\"0.0\"/>\n"
      "  <PARAM id=\"oversampling\" value=\"3.0\"/>\n"
      "</nlimit_params>" },

    { "01 Mastering", "CD 16-Bit Final Dither",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<nlimit_params>\n"
      "  <PARAM id=\"limitIn\" value=\"1.0\"/>\n"
      "  <PARAM id=\"algorithm\" value=\"0.0\"/>\n"
      "  <PARAM id=\"inputGain\" value=\"6.0\"/>\n"
      "  <PARAM id=\"ceiling\" value=\"-0.2\"/>\n"
      "  <PARAM id=\"lookahead\" value=\"2.0\"/>\n"
      "  <PARAM id=\"attack\" value=\"1.0\"/>\n"
      "  <PARAM id=\"release\" value=\"110.0\"/>\n"
      "  <PARAM id=\"autoRelease\" value=\"1.0\"/>\n"
      "  <PARAM id=\"channelLink\" value=\"100.0\"/>\n"
      "  <PARAM id=\"punch\" value=\"25.0\"/>\n"
      "  <PARAM id=\"truePeak\" value=\"1.0\"/>\n"
      "  <PARAM id=\"dither\" value=\"1.0\"/>\n"
      "  <PARAM id=\"unity\" value=\"0.0\"/>\n"
      "  <PARAM id=\"delta\" value=\"0.0\"/>\n"
      "  <PARAM id=\"oversampling\" value=\"2.0\"/>\n"
      "</nlimit_params>" },

    // 02 Streaming
    { "02 Streaming", "Apple Digital Masters (-1.0 dBTP)",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<nlimit_params>\n"
      "  <PARAM id=\"limitIn\" value=\"1.0\"/>\n"
      "  <PARAM id=\"algorithm\" value=\"0.0\"/>\n"
      "  <PARAM id=\"inputGain\" value=\"5.0\"/>\n"
      "  <PARAM id=\"ceiling\" value=\"-1.0\"/>\n"
      "  <PARAM id=\"lookahead\" value=\"2.5\"/>\n"
      "  <PARAM id=\"attack\" value=\"1.0\"/>\n"
      "  <PARAM id=\"release\" value=\"130.0\"/>\n"
      "  <PARAM id=\"autoRelease\" value=\"1.0\"/>\n"
      "  <PARAM id=\"channelLink\" value=\"100.0\"/>\n"
      "  <PARAM id=\"punch\" value=\"20.0\"/>\n"
      "  <PARAM id=\"truePeak\" value=\"1.0\"/>\n"
      "  <PARAM id=\"dither\" value=\"2.0\"/>\n"
      "  <PARAM id=\"unity\" value=\"0.0\"/>\n"
      "  <PARAM id=\"delta\" value=\"0.0\"/>\n"
      "  <PARAM id=\"oversampling\" value=\"3.0\"/>\n"
      "</nlimit_params>" },

    { "02 Streaming", "Spotify & YouTube (-1.0 dBTP)",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<nlimit_params>\n"
      "  <PARAM id=\"limitIn\" value=\"1.0\"/>\n"
      "  <PARAM id=\"algorithm\" value=\"2.0\"/>\n"
      "  <PARAM id=\"inputGain\" value=\"6.0\"/>\n"
      "  <PARAM id=\"ceiling\" value=\"-1.0\"/>\n"
      "  <PARAM id=\"lookahead\" value=\"2.0\"/>\n"
      "  <PARAM id=\"attack\" value=\"0.9\"/>\n"
      "  <PARAM id=\"release\" value=\"110.0\"/>\n"
      "  <PARAM id=\"autoRelease\" value=\"1.0\"/>\n"
      "  <PARAM id=\"channelLink\" value=\"95.0\"/>\n"
      "  <PARAM id=\"punch\" value=\"35.0\"/>\n"
      "  <PARAM id=\"truePeak\" value=\"1.0\"/>\n"
      "  <PARAM id=\"dither\" value=\"2.0\"/>\n"
      "  <PARAM id=\"unity\" value=\"0.0\"/>\n"
      "  <PARAM id=\"delta\" value=\"0.0\"/>\n"
      "  <PARAM id=\"oversampling\" value=\"2.0\"/>\n"
      "</nlimit_params>" },

    { "02 Streaming", "Spotify Loud (-2.0 dBTP Safe)",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<nlimit_params>\n"
      "  <PARAM id=\"limitIn\" value=\"1.0\"/>\n"
      "  <PARAM id=\"algorithm\" value=\"2.0\"/>\n"
      "  <PARAM id=\"inputGain\" value=\"8.0\"/>\n"
      "  <PARAM id=\"ceiling\" value=\"-2.0\"/>\n"
      "  <PARAM id=\"lookahead\" value=\"2.0\"/>\n"
      "  <PARAM id=\"attack\" value=\"0.8\"/>\n"
      "  <PARAM id=\"release\" value=\"85.0\"/>\n"
      "  <PARAM id=\"autoRelease\" value=\"1.0\"/>\n"
      "  <PARAM id=\"channelLink\" value=\"90.0\"/>\n"
      "  <PARAM id=\"punch\" value=\"40.0\"/>\n"
      "  <PARAM id=\"truePeak\" value=\"1.0\"/>\n"
      "  <PARAM id=\"dither\" value=\"2.0\"/>\n"
      "  <PARAM id=\"unity\" value=\"0.0\"/>\n"
      "  <PARAM id=\"delta\" value=\"0.0\"/>\n"
      "  <PARAM id=\"oversampling\" value=\"2.0\"/>\n"
      "</nlimit_params>" },

    { "02 Streaming", "Podcast & Broadcast EBU R128",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<nlimit_params>\n"
      "  <PARAM id=\"limitIn\" value=\"1.0\"/>\n"
      "  <PARAM id=\"algorithm\" value=\"4.0\"/>\n"
      "  <PARAM id=\"inputGain\" value=\"5.0\"/>\n"
      "  <PARAM id=\"ceiling\" value=\"-1.0\"/>\n"
      "  <PARAM id=\"lookahead\" value=\"3.5\"/>\n"
      "  <PARAM id=\"attack\" value=\"1.5\"/>\n"
      "  <PARAM id=\"release\" value=\"220.0\"/>\n"
      "  <PARAM id=\"autoRelease\" value=\"1.0\"/>\n"
      "  <PARAM id=\"channelLink\" value=\"100.0\"/>\n"
      "  <PARAM id=\"punch\" value=\"10.0\"/>\n"
      "  <PARAM id=\"truePeak\" value=\"1.0\"/>\n"
      "  <PARAM id=\"dither\" value=\"0.0\"/>\n"
      "  <PARAM id=\"unity\" value=\"0.0\"/>\n"
      "  <PARAM id=\"delta\" value=\"0.0\"/>\n"
      "  <PARAM id=\"oversampling\" value=\"2.0\"/>\n"
      "</nlimit_params>" },

    // 03 Loud & Punchy
    { "03 Loud & Punchy", "Punchy Drum & Pop Master",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<nlimit_params>\n"
      "  <PARAM id=\"limitIn\" value=\"1.0\"/>\n"
      "  <PARAM id=\"algorithm\" value=\"1.0\"/>\n"
      "  <PARAM id=\"inputGain\" value=\"8.5\"/>\n"
      "  <PARAM id=\"ceiling\" value=\"-0.5\"/>\n"
      "  <PARAM id=\"lookahead\" value=\"1.5\"/>\n"
      "  <PARAM id=\"attack\" value=\"2.0\"/>\n"
      "  <PARAM id=\"release\" value=\"75.0\"/>\n"
      "  <PARAM id=\"autoRelease\" value=\"1.0\"/>\n"
      "  <PARAM id=\"channelLink\" value=\"80.0\"/>\n"
      "  <PARAM id=\"punch\" value=\"70.0\"/>\n"
      "  <PARAM id=\"truePeak\" value=\"1.0\"/>\n"
      "  <PARAM id=\"dither\" value=\"0.0\"/>\n"
      "  <PARAM id=\"unity\" value=\"0.0\"/>\n"
      "  <PARAM id=\"delta\" value=\"0.0\"/>\n"
      "  <PARAM id=\"oversampling\" value=\"2.0\"/>\n"
      "</nlimit_params>" },

    { "03 Loud & Punchy", "EDM Club Max Loudness",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<nlimit_params>\n"
      "  <PARAM id=\"limitIn\" value=\"1.0\"/>\n"
      "  <PARAM id=\"algorithm\" value=\"3.0\"/>\n"
      "  <PARAM id=\"inputGain\" value=\"11.0\"/>\n"
      "  <PARAM id=\"ceiling\" value=\"-0.2\"/>\n"
      "  <PARAM id=\"lookahead\" value=\"1.2\"/>\n"
      "  <PARAM id=\"attack\" value=\"0.5\"/>\n"
      "  <PARAM id=\"release\" value=\"55.0\"/>\n"
      "  <PARAM id=\"autoRelease\" value=\"1.0\"/>\n"
      "  <PARAM id=\"channelLink\" value=\"75.0\"/>\n"
      "  <PARAM id=\"punch\" value=\"80.0\"/>\n"
      "  <PARAM id=\"truePeak\" value=\"1.0\"/>\n"
      "  <PARAM id=\"dither\" value=\"0.0\"/>\n"
      "  <PARAM id=\"unity\" value=\"0.0\"/>\n"
      "  <PARAM id=\"delta\" value=\"0.0\"/>\n"
      "  <PARAM id=\"oversampling\" value=\"2.0\"/>\n"
      "</nlimit_params>" },

    { "03 Loud & Punchy", "Hip-Hop 808 Heavy Slam",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<nlimit_params>\n"
      "  <PARAM id=\"limitIn\" value=\"1.0\"/>\n"
      "  <PARAM id=\"algorithm\" value=\"3.0\"/>\n"
      "  <PARAM id=\"inputGain\" value=\"10.0\"/>\n"
      "  <PARAM id=\"ceiling\" value=\"-0.3\"/>\n"
      "  <PARAM id=\"lookahead\" value=\"1.5\"/>\n"
      "  <PARAM id=\"attack\" value=\"1.5\"/>\n"
      "  <PARAM id=\"release\" value=\"65.0\"/>\n"
      "  <PARAM id=\"autoRelease\" value=\"0.0\"/>\n"
      "  <PARAM id=\"channelLink\" value=\"85.0\"/>\n"
      "  <PARAM id=\"punch\" value=\"85.0\"/>\n"
      "  <PARAM id=\"truePeak\" value=\"1.0\"/>\n"
      "  <PARAM id=\"dither\" value=\"0.0\"/>\n"
      "  <PARAM id=\"unity\" value=\"0.0\"/>\n"
      "  <PARAM id=\"delta\" value=\"0.0\"/>\n"
      "  <PARAM id=\"oversampling\" value=\"2.0\"/>\n"
      "</nlimit_params>" },

    { "03 Loud & Punchy", "Rock & Metal Wall of Sound",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<nlimit_params>\n"
      "  <PARAM id=\"limitIn\" value=\"1.0\"/>\n"
      "  <PARAM id=\"algorithm\" value=\"1.0\"/>\n"
      "  <PARAM id=\"inputGain\" value=\"9.0\"/>\n"
      "  <PARAM id=\"ceiling\" value=\"-0.3\"/>\n"
      "  <PARAM id=\"lookahead\" value=\"1.6\"/>\n"
      "  <PARAM id=\"attack\" value=\"1.0\"/>\n"
      "  <PARAM id=\"release\" value=\"70.0\"/>\n"
      "  <PARAM id=\"autoRelease\" value=\"1.0\"/>\n"
      "  <PARAM id=\"channelLink\" value=\"85.0\"/>\n"
      "  <PARAM id=\"punch\" value=\"65.0\"/>\n"
      "  <PARAM id=\"truePeak\" value=\"1.0\"/>\n"
      "  <PARAM id=\"dither\" value=\"0.0\"/>\n"
      "  <PARAM id=\"unity\" value=\"0.0\"/>\n"
      "  <PARAM id=\"delta\" value=\"0.0\"/>\n"
      "  <PARAM id=\"oversampling\" value=\"2.0\"/>\n"
      "</nlimit_params>" },

    // 04 Bus Protection
    { "04 Bus Protection", "Mix Bus Safety Catch",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<nlimit_params>\n"
      "  <PARAM id=\"limitIn\" value=\"1.0\"/>\n"
      "  <PARAM id=\"algorithm\" value=\"4.0\"/>\n"
      "  <PARAM id=\"inputGain\" value=\"0.0\"/>\n"
      "  <PARAM id=\"ceiling\" value=\"-0.5\"/>\n"
      "  <PARAM id=\"lookahead\" value=\"2.0\"/>\n"
      "  <PARAM id=\"attack\" value=\"0.5\"/>\n"
      "  <PARAM id=\"release\" value=\"100.0\"/>\n"
      "  <PARAM id=\"autoRelease\" value=\"1.0\"/>\n"
      "  <PARAM id=\"channelLink\" value=\"100.0\"/>\n"
      "  <PARAM id=\"punch\" value=\"0.0\"/>\n"
      "  <PARAM id=\"truePeak\" value=\"1.0\"/>\n"
      "  <PARAM id=\"dither\" value=\"0.0\"/>\n"
      "  <PARAM id=\"unity\" value=\"0.0\"/>\n"
      "  <PARAM id=\"delta\" value=\"0.0\"/>\n"
      "  <PARAM id=\"oversampling\" value=\"2.0\"/>\n"
      "</nlimit_params>" },

    { "04 Bus Protection", "Drum Bus Transient Tamer",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<nlimit_params>\n"
      "  <PARAM id=\"limitIn\" value=\"1.0\"/>\n"
      "  <PARAM id=\"algorithm\" value=\"1.0\"/>\n"
      "  <PARAM id=\"inputGain\" value=\"3.5\"/>\n"
      "  <PARAM id=\"ceiling\" value=\"-1.0\"/>\n"
      "  <PARAM id=\"lookahead\" value=\"1.0\"/>\n"
      "  <PARAM id=\"attack\" value=\"2.5\"/>\n"
      "  <PARAM id=\"release\" value=\"60.0\"/>\n"
      "  <PARAM id=\"autoRelease\" value=\"0.0\"/>\n"
      "  <PARAM id=\"channelLink\" value=\"90.0\"/>\n"
      "  <PARAM id=\"punch\" value=\"60.0\"/>\n"
      "  <PARAM id=\"truePeak\" value=\"1.0\"/>\n"
      "  <PARAM id=\"dither\" value=\"0.0\"/>\n"
      "  <PARAM id=\"unity\" value=\"0.0\"/>\n"
      "  <PARAM id=\"delta\" value=\"0.0\"/>\n"
      "  <PARAM id=\"oversampling\" value=\"1.0\"/>\n"
      "</nlimit_params>" },

    { "04 Bus Protection", "Low-Latency Tracking Guard",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<nlimit_params>\n"
      "  <PARAM id=\"limitIn\" value=\"1.0\"/>\n"
      "  <PARAM id=\"algorithm\" value=\"4.0\"/>\n"
      "  <PARAM id=\"inputGain\" value=\"0.0\"/>\n"
      "  <PARAM id=\"ceiling\" value=\"-0.5\"/>\n"
      "  <PARAM id=\"lookahead\" value=\"0.5\"/>\n"
      "  <PARAM id=\"attack\" value=\"0.2\"/>\n"
      "  <PARAM id=\"release\" value=\"80.0\"/>\n"
      "  <PARAM id=\"autoRelease\" value=\"1.0\"/>\n"
      "  <PARAM id=\"channelLink\" value=\"100.0\"/>\n"
      "  <PARAM id=\"punch\" value=\"0.0\"/>\n"
      "  <PARAM id=\"truePeak\" value=\"0.0\"/>\n"
      "  <PARAM id=\"dither\" value=\"0.0\"/>\n"
      "  <PARAM id=\"unity\" value=\"0.0\"/>\n"
      "  <PARAM id=\"delta\" value=\"0.0\"/>\n"
      "  <PARAM id=\"oversampling\" value=\"0.0\"/>\n"
      "</nlimit_params>" }
}};
} // namespace NLimit::presets
