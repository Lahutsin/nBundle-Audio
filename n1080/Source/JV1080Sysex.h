#pragma once

#include "JV1080Model.h"
#include "WaveRom.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace n1080
{

// Authentic Roland JV-1080 SysEx DT1 (.syx) Importer & Exporter.
// Format: F0 41 <devId> 6A 12 <addr0> <addr1> <addr2> <addr3> <payload...> <checksum> F7
class JV1080Sysex
{
public:
    struct ImportResult
    {
        bool ok { false };
        int patchesImported { 0 };
        std::vector<std::pair<int, PatchData>> patches; // (slotIndex -1=temp or 0..127=User, PatchData)
        std::string message;
    };

    static uint8_t rolandChecksum(const uint8_t* data, size_t len) noexcept
    {
        uint32_t sum = 0;
        for (size_t i = 0; i < len; ++i) sum += data[i];
        return static_cast<uint8_t>((128u - (sum & 0x7Fu)) & 0x7Fu);
    }

    // Semantic mapping from real 448-wave JV-1080 Internal ROM (INT-A 0..254, INT-B 0..192)
    // to our 128-wave clean-room n1080 WaveRom so imported .syx patches keep accurate instrument families!
    static int mapJvWaveToN1080(int waveGroupType, int waveGroupId, int jvWaveNum) noexcept
    {
        // Expansion boards (waveGroupType == 2)
        if (waveGroupType == 2)
            return 116 + (std::abs(waveGroupId * 3 + jvWaveNum) % 12);

        if (waveGroupId == 0) // INT-A (0..254: Pianos, EPs, Organs, Guitars, Basses, Strings, Choirs, Brass, Winds)
        {
            const int w = std::clamp(jvWaveNum, 0, 254);
            if (w <= 15)  return w % 3;            // Acoustic Pianos
            if (w <= 34)  return 3 + (w % 5);      // Rhodes / Tine / DX / Wurli / MKS-20
            if (w <= 44)  return 8 + (w % 4);      // Clav / Harpsi / Celesta
            if (w <= 68)  return 12 + (w % 8);     // Organs / Accordion / Harmonica
            if (w <= 105) return 20 + (w % 8);     // Guitars
            if (w <= 145) return 28 + (w % 8);     // Basses
            if (w <= 178) return 36 + (w % 8);     // Strings
            if (w <= 198) return 44 + (w % 6);     // Choirs & Harp
            if (w <= 228) return 50 + (w % 5);     // Brass
            return 55 + (w % 9);                   // Sax / Winds / Synth Brass
        }
        else // INT-B (0..192: Synths, Bells, Mallets, Ethnic, Pads, Drums, SFX)
        {
            const int w = std::clamp(jvWaveNum, 0, 192);
            if (w <= 45)  return 64 + (w % 8);     // Synth oscillators (Saw, SuperSaw, Square, Pulse, Tri, Sine, Sync)
            if (w <= 65)  return 72 + (w % 3);     // Noises
            if (w <= 100) return 75 + (w % 9);     // Bells & Mallets
            if (w <= 125) return 84 + (w % 4);     // Ethnic Plucks (Koto, Sitar, Banjo, Shamisen)
            if (w <= 155) return 88 + (w % 8);     // Pads & Atmospheric
            return 96 + (w % 20);                  // Drums & Hits
        }
    }

    static ImportResult importSysexBytes(const uint8_t* bytes, size_t size)
    {
        ImportResult res;
        if (!bytes || size < 12)
        {
            res.message = "Empty or too short SysEx data";
            return res;
        }

        // Accumulate partial SysEx DT1 packets per patch slot (-1 = Temp Patch, 0..127 = User Patch)
        struct PatchBuf
        {
            std::array<uint8_t, 72> common {};
            bool hasCommon { false };
            std::array<std::array<uint8_t, 129>, 4> tones {};
            std::array<bool, 4> hasTone { false, false, false, false };
        };
        std::map<int, PatchBuf> collected;

        size_t pos = 0;
        while (pos < size)
        {
            // Find F0 start
            while (pos < size && bytes[pos] != 0xF0) ++pos;
            if (pos >= size) break;
            size_t end = pos + 1;
            while (end < size && bytes[end] != 0xF7) ++end;
            if (end >= size) break;

            const size_t msgLen = end - pos + 1;
            // Verify Roland JV-1080 DT1 header: F0 41 <dev> 6A 12 <a0> <a1> <a2> <a3> <data...> <cs> F7
            if (msgLen >= 12 && bytes[pos + 1] == 0x41 && bytes[pos + 3] == 0x6A && bytes[pos + 4] == 0x12)
            {
                const uint8_t a0 = bytes[pos + 5];
                const uint8_t a1 = bytes[pos + 6];
                const uint8_t a2 = bytes[pos + 7];
                const uint8_t a3 = bytes[pos + 8];
                const uint8_t* payload = bytes + pos + 9;
                const size_t payloadLen = msgLen - 11; // minus header(9) + checksum(1) + F7(1)

                int slot = -999;
                if (a0 == 0x03 && a1 == 0x00) slot = -1;            // Temporary Patch
                else if (a0 == 0x11 && a1 <= 0x7F) slot = a1;       // User Patch 1..128

                if (slot != -999)
                {
                    auto& pb = collected[slot];
                    if (a2 == 0x00) // Patch Common
                    {
                        pb.hasCommon = true;
                        for (size_t i = 0; i < payloadLen && (a3 + i) < pb.common.size(); ++i)
                            pb.common[a3 + i] = payload[i];
                    }
                    else if (a2 == 0x10 || a2 == 0x12 || a2 == 0x14 || a2 == 0x16)
                    {
                        const int tIdx = (a2 - 0x10) / 2;
                        pb.hasTone[static_cast<size_t>(tIdx)] = true;
                        for (size_t i = 0; i < payloadLen && (a3 + i) < pb.tones[static_cast<size_t>(tIdx)].size(); ++i)
                            pb.tones[static_cast<size_t>(tIdx)][a3 + i] = payload[i];
                    }
                }
            }
            pos = end + 1;
        }

        for (const auto& [slot, pb] : collected)
        {
            if (!pb.hasCommon && !pb.hasTone[0]) continue;
            PatchData p;
            if (pb.hasCommon) decodePatchCommon(pb.common, p);
            for (int t = 0; t < 4; ++t)
                if (pb.hasTone[static_cast<size_t>(t)])
                    decodeTone(pb.tones[static_cast<size_t>(t)], p.tones[static_cast<size_t>(t)]);
            res.patches.emplace_back(slot, std::move(p));
        }

        res.patchesImported = static_cast<int>(res.patches.size());
        res.ok = (res.patchesImported > 0);
        res.message = res.ok
            ? ("Imported " + std::to_string(res.patchesImported) + " JV-1080 SysEx patch(es)")
            : "No valid JV-1080 DT1 (Model 6A) patches found";
        return res;
    }

    // Export a PatchData into valid Roland JV-1080 SysEx DT1 packets (Common + 4 Tones)
    static std::vector<uint8_t> exportPatchSysex(const PatchData& p, int userSlot = -1, uint8_t devId = 0x10)
    {
        std::vector<uint8_t> out;
        const uint8_t a0 = (userSlot >= 0 && userSlot < 128) ? 0x11 : 0x03;
        const uint8_t a1 = (userSlot >= 0 && userSlot < 128) ? static_cast<uint8_t>(userSlot) : 0x00;

        auto emitPacket = [&](uint8_t a2, const uint8_t* payload, size_t len) {
            out.push_back(0xF0);
            out.push_back(0x41);
            out.push_back(devId & 0x7F);
            out.push_back(0x6A);
            out.push_back(0x12);
            const size_t csStart = out.size();
            out.push_back(a0);
            out.push_back(a1);
            out.push_back(a2);
            out.push_back(0x00);
            for (size_t i = 0; i < len; ++i) out.push_back(payload[i] & 0x7F);
            out.push_back(rolandChecksum(out.data() + csStart, out.size() - csStart));
            out.push_back(0xF7);
        };

        std::array<uint8_t, 72> c {};
        encodePatchCommon(p, c);
        emitPacket(0x00, c.data(), c.size());

        for (int t = 0; t < 4; ++t)
        {
            std::array<uint8_t, 129> tb {};
            encodeTone(p.tones[static_cast<size_t>(t)], tb);
            emitPacket(static_cast<uint8_t>(0x10 + t * 2), tb.data(), tb.size());
        }
        return out;
    }

private:
    static void decodePatchCommon(const std::array<uint8_t, 72>& c, PatchData& p)
    {
        p.name.clear();
        for (int i = 0; i < 12; ++i)
        {
            const char ch = (c[static_cast<size_t>(i)] >= 32 && c[static_cast<size_t>(i)] <= 126)
                          ? static_cast<char>(c[static_cast<size_t>(i)]) : ' ';
            p.name.push_back(ch);
        }
        p.category = "SYX";
        p.efx.type       = std::clamp<int>(c[12], 0, kNumEfxTypes - 1);
        p.efx.param1     = std::clamp<int>(c[13], 0, 127);
        p.efx.param2     = std::clamp<int>(c[14], 0, 127);
        p.efx.param3     = std::clamp<int>(c[15], 0, 127);
        p.efx.param4     = std::clamp<int>(c[16], 0, 127);
        p.efx.mix        = std::clamp<int>(c[26], 0, 127);
        p.efx.chorusSend = std::clamp<int>(c[27], 0, 127);
        p.efx.reverbSend = std::clamp<int>(c[28], 0, 127);

        p.chorus.level    = std::clamp<int>(c[31], 0, 127);
        p.chorus.rate     = std::clamp<int>(c[32], 0, 127);
        p.chorus.depth    = std::clamp<int>(c[33], 0, 127);
        p.chorus.preDelay = std::clamp<int>(c[34], 0, 127);
        p.chorus.feedback = std::clamp<int>(c[35], 0, 127);
        p.chorus.output   = std::clamp<int>(c[36], 0, 2);

        p.reverb.type     = static_cast<ReverbType>(std::clamp<int>(c[37], 0, 7));
        p.reverb.level    = std::clamp<int>(c[38], 0, 127);
        p.reverb.time     = std::clamp<int>(c[39], 0, 127);
        p.reverb.hfDamp   = std::clamp<int>(c[40], 0, 127);
        p.reverb.feedback = std::clamp<int>(c[41], 0, 127);

        p.patchLevel  = std::clamp<int>(c[44], 0, 127);
        p.patchPan    = std::clamp<int>(static_cast<int>(c[45]) - 64, -64, 63);
        p.analogFeel  = std::clamp<int>(c[46], 0, 127);
        p.bendUp      = std::clamp<int>(c[47], 0, 12);
        p.bendDown    = std::clamp<int>(c[48], 0, 12);
        p.monoMode    = (c[49] != 0);
        p.legato      = (c[50] != 0);
        p.portaOn     = (c[51] != 0);
        p.portaTime   = std::clamp<int>(c[53], 0, 127);

        p.structure12 = std::clamp<int>(c[62] + 1, 1, 10);
        p.booster12   = std::clamp<int>(c[63], 0, 3);
        p.structure34 = std::clamp<int>(c[64] + 1, 1, 10);
        p.booster34   = std::clamp<int>(c[65], 0, 3);
        p.octaveShift = std::clamp<int>(static_cast<int>(c[68]) - 64, -3, 3);
    }

    static void encodePatchCommon(const PatchData& p, std::array<uint8_t, 72>& c)
    {
        for (int i = 0; i < 12; ++i)
            c[static_cast<size_t>(i)] = (i < static_cast<int>(p.name.size())) ? static_cast<uint8_t>(p.name[static_cast<size_t>(i)]) : ' ';
        c[12] = static_cast<uint8_t>(std::clamp(p.efx.type, 0, 39));
        c[13] = static_cast<uint8_t>(std::clamp(p.efx.param1, 0, 127));
        c[14] = static_cast<uint8_t>(std::clamp(p.efx.param2, 0, 127));
        c[15] = static_cast<uint8_t>(std::clamp(p.efx.param3, 0, 127));
        c[16] = static_cast<uint8_t>(std::clamp(p.efx.param4, 0, 127));
        c[26] = static_cast<uint8_t>(std::clamp(p.efx.mix, 0, 127));
        c[27] = static_cast<uint8_t>(std::clamp(p.efx.chorusSend, 0, 127));
        c[28] = static_cast<uint8_t>(std::clamp(p.efx.reverbSend, 0, 127));
        c[31] = static_cast<uint8_t>(std::clamp(p.chorus.level, 0, 127));
        c[32] = static_cast<uint8_t>(std::clamp(p.chorus.rate, 0, 127));
        c[33] = static_cast<uint8_t>(std::clamp(p.chorus.depth, 0, 127));
        c[34] = static_cast<uint8_t>(std::clamp(p.chorus.preDelay, 0, 127));
        c[35] = static_cast<uint8_t>(std::clamp(p.chorus.feedback, 0, 127));
        c[36] = static_cast<uint8_t>(std::clamp(p.chorus.output, 0, 2));
        c[37] = static_cast<uint8_t>(std::clamp(static_cast<int>(p.reverb.type), 0, 7));
        c[38] = static_cast<uint8_t>(std::clamp(p.reverb.level, 0, 127));
        c[39] = static_cast<uint8_t>(std::clamp(p.reverb.time, 0, 127));
        c[40] = static_cast<uint8_t>(std::clamp(p.reverb.hfDamp, 0, 127));
        c[41] = static_cast<uint8_t>(std::clamp(p.reverb.feedback, 0, 127));
        c[44] = static_cast<uint8_t>(std::clamp(p.patchLevel, 0, 127));
        c[45] = static_cast<uint8_t>(std::clamp(p.patchPan + 64, 0, 127));
        c[46] = static_cast<uint8_t>(std::clamp(p.analogFeel, 0, 127));
        c[47] = static_cast<uint8_t>(std::clamp(p.bendUp, 0, 12));
        c[48] = static_cast<uint8_t>(std::clamp(p.bendDown, 0, 12));
        c[49] = p.monoMode ? 1 : 0;
        c[50] = p.legato ? 1 : 0;
        c[51] = p.portaOn ? 1 : 0;
        c[53] = static_cast<uint8_t>(std::clamp(p.portaTime, 0, 127));
        c[62] = static_cast<uint8_t>(std::clamp(p.structure12 - 1, 0, 9));
        c[63] = static_cast<uint8_t>(std::clamp(p.booster12, 0, 3));
        c[64] = static_cast<uint8_t>(std::clamp(p.structure34 - 1, 0, 9));
        c[65] = static_cast<uint8_t>(std::clamp(p.booster34, 0, 3));
        c[68] = static_cast<uint8_t>(std::clamp(p.octaveShift + 64, 61, 67));
    }

    static void decodeTone(const std::array<uint8_t, 129>& b, ToneParams& t)
    {
        t.enabled = (b[0] != 0);
        const int jvWave = ((b[3] & 0x0F) << 4) | (b[4] & 0x0F);
        t.waveIndex = mapJvWaveToN1080(b[1], b[2], jvWave);
        static constexpr int kGainMap[4] = { -6, 0, 6, 12 };
        t.waveGainDb = kGainMap[std::clamp<int>(b[5], 0, 3)];
        t.fxmOn    = (b[6] != 0);
        t.fxmColor = std::clamp<int>(b[7] + 1, 1, 4);
        t.fxmDepth = std::clamp<int>(b[8], 0, 16);

        t.keyLow  = std::clamp<int>(b[12], 0, 127);
        t.keyHigh = std::clamp<int>(b[13], 0, 127);
        t.velLow  = std::clamp<int>(b[14], 1, 127);
        t.velHigh = std::clamp<int>(b[15], 1, 127);

        // 4 Per-Tone Control Matrix Slots
        for (int s = 0; s < 4; ++s)
        {
            const size_t o = 17 + static_cast<size_t>(s) * 3;
            t.ctrl[static_cast<size_t>(s)].src   = static_cast<ModSource>(std::clamp<int>(b[o], 0, 8));
            t.ctrl[static_cast<size_t>(s)].dest  = static_cast<ModDest>(std::clamp<int>(b[o + 1], 0, 8));
            t.ctrl[static_cast<size_t>(s)].depth = std::clamp<int>(static_cast<int>(b[o + 2]) - 64, -63, 63);
        }

        // LFO 1 & 2
        auto decLfo = [&](size_t o, LfoParams& lf) {
            lf.wave       = static_cast<LfoWave>(std::clamp<int>(b[o], 0, 7));
            lf.rate       = std::clamp<int>(b[o + 1], 0, 127);
            lf.delay      = std::clamp<int>(b[o + 2], 0, 127);
            lf.fade       = std::clamp<int>(b[o + 3], 0, 127);
            lf.keySync    = (b[o + 4] != 0);
            lf.pitchDepth = std::clamp<int>(static_cast<int>(b[o + 5]) - 64, -63, 63);
            lf.tvfDepth   = std::clamp<int>(static_cast<int>(b[o + 6]) - 64, -63, 63);
            lf.tvaDepth   = std::clamp<int>(static_cast<int>(b[o + 7]) - 64, -63, 63);
            lf.panDepth   = std::clamp<int>(static_cast<int>(b[o + 8]) - 64, -63, 63);
        };
        decLfo(29, t.lfo1);
        decLfo(39, t.lfo2);

        // Pitch
        t.coarseTune     = std::clamp<int>(static_cast<int>(b[50]) - 64, -48, 48);
        t.fineTune       = std::clamp<int>(static_cast<int>(b[51]) - 64, -50, 50);
        t.randomPitch    = std::clamp<int>(b[52], 0, 32);
        t.pitchKeyFollow = std::clamp<int>(static_cast<int>(b[53]) * 2, 0, 200);
        t.pitchEnvDepth  = std::clamp<int>(static_cast<int>(b[54]) - 64, -12, 12);
        t.pitchEnv.t1 = b[56]; t.pitchEnv.t2 = b[57]; t.pitchEnv.t3 = b[58]; t.pitchEnv.t4 = b[59];
        t.pitchEnv.l1 = static_cast<int>(b[60]) - 64;
        t.pitchEnv.l2 = static_cast<int>(b[61]) - 64;
        t.pitchEnv.l3 = static_cast<int>(b[62]) - 64;
        t.pitchEnv.l4 = static_cast<int>(b[63]) - 64;

        // TVF
        t.filterType      = static_cast<FilterType>(std::clamp<int>(b[70], 0, 4));
        t.cutoff          = std::clamp<int>(b[71], 0, 127);
        t.cutoffKeyFollow = std::clamp<int>((static_cast<int>(b[72]) - 64) * 2, -100, 100);
        t.resonance       = std::clamp<int>(b[73], 0, 127);
        t.tvfEnvDepth     = std::clamp<int>(static_cast<int>(b[75]) - 64, -63, 63);
        t.tvfVelCurve     = std::clamp<int>(b[76] + 1, 1, 7);
        t.tvfVelSens      = std::clamp<int>(static_cast<int>(b[77]) - 64, -63, 63);
        t.tvfEnvTimeKf    = std::clamp<int>((static_cast<int>(b[78]) - 64) * 2, -100, 100);
        t.tvfEnv.t1 = b[80]; t.tvfEnv.t2 = b[81]; t.tvfEnv.t3 = b[82]; t.tvfEnv.t4 = b[83];
        t.tvfEnv.l1 = b[84]; t.tvfEnv.l2 = b[85]; t.tvfEnv.l3 = b[86]; t.tvfEnv.l4 = b[87];

        // TVA
        t.level        = std::clamp<int>(b[95], 0, 127);
        t.tvaVelCurve  = std::clamp<int>(b[96] + 1, 1, 7);
        t.tvaVelSens   = std::clamp<int>(static_cast<int>(b[97]) - 64, -63, 63);
        t.tvaBiasPoint = std::clamp<int>(b[99], 0, 127);
        t.tvaBiasLevel = std::clamp<int>((static_cast<int>(b[100]) - 64) * 2, -100, 100);
        t.tvaEnvTimeKf = std::clamp<int>((static_cast<int>(b[101]) - 64) * 2, -100, 100);
        t.tvaEnv.t1 = b[103]; t.tvaEnv.t2 = b[104]; t.tvaEnv.t3 = b[105]; t.tvaEnv.t4 = b[106];
        t.tvaEnv.l1 = b[107]; t.tvaEnv.l2 = b[108]; t.tvaEnv.l3 = b[109];
        t.pan        = std::clamp<int>(static_cast<int>(b[112]) - 64, -64, 63);
        t.randomPan  = std::clamp<int>(b[114], 0, 63);
        t.altPan     = std::clamp<int>(static_cast<int>(b[115]) - 64, -63, 63);
        t.outputMode = (b[116] == 0) ? 0 : 1;
        t.chorusSend = std::clamp<int>(b[118], 0, 127);
        t.reverbSend = std::clamp<int>(b[119], 0, 127);
    }

    static void encodeTone(const ToneParams& t, std::array<uint8_t, 129>& b)
    {
        b[0] = t.enabled ? 1 : 0;
        b[1] = 0; // INT
        b[2] = (t.waveIndex >= 64) ? 1 : 0;
        const int w = std::clamp(t.waveIndex, 0, 127);
        b[3] = static_cast<uint8_t>((w >> 4) & 0x0F);
        b[4] = static_cast<uint8_t>(w & 0x0F);
        b[5] = static_cast<uint8_t>(t.waveGainDb < 0 ? 0 : (t.waveGainDb == 0 ? 1 : (t.waveGainDb <= 6 ? 2 : 3)));
        b[6] = t.fxmOn ? 1 : 0;
        b[7] = static_cast<uint8_t>(std::clamp(t.fxmColor - 1, 0, 3));
        b[8] = static_cast<uint8_t>(std::clamp(t.fxmDepth, 0, 16));
        b[12] = static_cast<uint8_t>(std::clamp(t.keyLow, 0, 127));
        b[13] = static_cast<uint8_t>(std::clamp(t.keyHigh, 0, 127));
        b[14] = static_cast<uint8_t>(std::clamp(t.velLow, 1, 127));
        b[15] = static_cast<uint8_t>(std::clamp(t.velHigh, 1, 127));

        for (int s = 0; s < 4; ++s)
        {
            const size_t o = 17 + static_cast<size_t>(s) * 3;
            b[o]     = static_cast<uint8_t>(std::clamp(static_cast<int>(t.ctrl[static_cast<size_t>(s)].src), 0, 8));
            b[o + 1] = static_cast<uint8_t>(std::clamp(static_cast<int>(t.ctrl[static_cast<size_t>(s)].dest), 0, 8));
            b[o + 2] = static_cast<uint8_t>(std::clamp(t.ctrl[static_cast<size_t>(s)].depth + 64, 1, 127));
        }

        auto encLfo = [&](size_t o, const LfoParams& lf) {
            b[o]     = static_cast<uint8_t>(std::clamp(static_cast<int>(lf.wave), 0, 7));
            b[o + 1] = static_cast<uint8_t>(std::clamp(lf.rate, 0, 127));
            b[o + 2] = static_cast<uint8_t>(std::clamp(lf.delay, 0, 127));
            b[o + 3] = static_cast<uint8_t>(std::clamp(lf.fade, 0, 127));
            b[o + 4] = lf.keySync ? 1 : 0;
            b[o + 5] = static_cast<uint8_t>(std::clamp(lf.pitchDepth + 64, 1, 127));
            b[o + 6] = static_cast<uint8_t>(std::clamp(lf.tvfDepth + 64, 1, 127));
            b[o + 7] = static_cast<uint8_t>(std::clamp(lf.tvaDepth + 64, 1, 127));
            b[o + 8] = static_cast<uint8_t>(std::clamp(lf.panDepth + 64, 1, 127));
        };
        encLfo(29, t.lfo1);
        encLfo(39, t.lfo2);

        b[50] = static_cast<uint8_t>(std::clamp(t.coarseTune + 64, 16, 112));
        b[51] = static_cast<uint8_t>(std::clamp(t.fineTune + 64, 14, 114));
        b[52] = static_cast<uint8_t>(std::clamp(t.randomPitch, 0, 32));
        b[53] = static_cast<uint8_t>(std::clamp(t.pitchKeyFollow / 2, 0, 100));
        b[54] = static_cast<uint8_t>(std::clamp(t.pitchEnvDepth + 64, 52, 76));
        b[56] = static_cast<uint8_t>(t.pitchEnv.t1); b[57] = static_cast<uint8_t>(t.pitchEnv.t2);
        b[58] = static_cast<uint8_t>(t.pitchEnv.t3); b[59] = static_cast<uint8_t>(t.pitchEnv.t4);
        b[60] = static_cast<uint8_t>(std::clamp(t.pitchEnv.l1 + 64, 1, 127));
        b[61] = static_cast<uint8_t>(std::clamp(t.pitchEnv.l2 + 64, 1, 127));
        b[62] = static_cast<uint8_t>(std::clamp(t.pitchEnv.l3 + 64, 1, 127));
        b[63] = static_cast<uint8_t>(std::clamp(t.pitchEnv.l4 + 64, 1, 127));

        b[70] = static_cast<uint8_t>(std::clamp(static_cast<int>(t.filterType), 0, 4));
        b[71] = static_cast<uint8_t>(std::clamp(t.cutoff, 0, 127));
        b[72] = static_cast<uint8_t>(std::clamp(t.cutoffKeyFollow / 2 + 64, 14, 114));
        b[73] = static_cast<uint8_t>(std::clamp(t.resonance, 0, 127));
        b[75] = static_cast<uint8_t>(std::clamp(t.tvfEnvDepth + 64, 1, 127));
        b[76] = static_cast<uint8_t>(std::clamp(t.tvfVelCurve - 1, 0, 6));
        b[77] = static_cast<uint8_t>(std::clamp(t.tvfVelSens + 64, 1, 127));
        b[78] = static_cast<uint8_t>(std::clamp(t.tvfEnvTimeKf / 2 + 64, 14, 114));
        b[80] = static_cast<uint8_t>(t.tvfEnv.t1); b[81] = static_cast<uint8_t>(t.tvfEnv.t2);
        b[82] = static_cast<uint8_t>(t.tvfEnv.t3); b[83] = static_cast<uint8_t>(t.tvfEnv.t4);
        b[84] = static_cast<uint8_t>(t.tvfEnv.l1); b[85] = static_cast<uint8_t>(t.tvfEnv.l2);
        b[86] = static_cast<uint8_t>(t.tvfEnv.l3); b[87] = static_cast<uint8_t>(t.tvfEnv.l4);

        b[95] = static_cast<uint8_t>(std::clamp(t.level, 0, 127));
        b[96] = static_cast<uint8_t>(std::clamp(t.tvaVelCurve - 1, 0, 6));
        b[97] = static_cast<uint8_t>(std::clamp(t.tvaVelSens + 64, 1, 127));
        b[99] = static_cast<uint8_t>(std::clamp(t.tvaBiasPoint, 0, 127));
        b[100] = static_cast<uint8_t>(std::clamp(t.tvaBiasLevel / 2 + 64, 14, 114));
        b[101] = static_cast<uint8_t>(std::clamp(t.tvaEnvTimeKf / 2 + 64, 14, 114));
        b[103] = static_cast<uint8_t>(t.tvaEnv.t1); b[104] = static_cast<uint8_t>(t.tvaEnv.t2);
        b[105] = static_cast<uint8_t>(t.tvaEnv.t3); b[106] = static_cast<uint8_t>(t.tvaEnv.t4);
        b[107] = static_cast<uint8_t>(t.tvaEnv.l1); b[108] = static_cast<uint8_t>(t.tvaEnv.l2);
        b[109] = static_cast<uint8_t>(t.tvaEnv.l3);
        b[112] = static_cast<uint8_t>(std::clamp(t.pan + 64, 0, 127));
        b[114] = static_cast<uint8_t>(std::clamp(t.randomPan, 0, 63));
        b[115] = static_cast<uint8_t>(std::clamp(t.altPan + 64, 1, 127));
        b[116] = static_cast<uint8_t>(t.outputMode == 0 ? 0 : 1);
        b[118] = static_cast<uint8_t>(std::clamp(t.chorusSend, 0, 127));
        b[119] = static_cast<uint8_t>(std::clamp(t.reverbSend, 0, 127));
    }
};

} // namespace n1080
