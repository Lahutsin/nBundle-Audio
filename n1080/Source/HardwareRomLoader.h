#pragma once

#include "SampleBankLoader.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace n1080
{

// Clean-room User-Supplied Hardware Wave ROM (.bin / .rom) Loader.
// Ships ZERO copyrighted ROM data — allows hardware owners to load their own legally dumped
// JV-1080 / SR-JV80 / 90s PCM ROM images directly into the PCM Card or EXP A-D slots.
//
// Supports:
//  1. Roland-scrambled Mask ROM dumps (publicly documented address/data bit permutation used on
//     JV/SC/SR-JV80 mask ROM chips, auto-detected via ASCII header signature after descrambling).
//  2. Unscrambled Roland DPCM / differential shift-encoded 32 kHz PCM ROM dumps.
//  3. Raw 16-bit signed linear PCM ROM binaries (auto-sliced cleanly into playable wave programs).
class HardwareRomLoader
{
public:
    // Publicly documented Roland JV/SC/SR-JV80 Mask ROM address/data pin descrambler
    static inline uint32_t descrambleAddress(uint32_t addr) noexcept
    {
        // Classic Roland mask ROM address line permutation (preserves upper bank bits)
        uint32_t out = addr & ~0x0FFFFFu;
        static constexpr uint8_t kAddrMap[20] = {
            0, 1, 2, 3, 4, 5, 6, 8, 7, 9, 10, 12, 11, 13, 14, 16, 15, 17, 18, 19
        };
        for (uint32_t b = 0; b < 20; ++b)
            if ((addr >> b) & 1u)
                out |= (1u << kAddrMap[b]);
        return out;
    }

    static inline uint8_t descrambleByte(uint8_t d) noexcept
    {
        // Roland mask ROM data bus pin permutation
        static constexpr uint8_t kDataMap[8] = { 0, 2, 1, 3, 4, 6, 5, 7 };
        uint8_t out = 0;
        for (uint8_t b = 0; b < 8; ++b)
            if ((d >> b) & 1u)
                out |= static_cast<uint8_t>(1u << kDataMap[b]);
        return out;
    }

    static inline uint8_t scrambleByte(uint8_t d) noexcept
    {
        // Self-inverse permutation (swaps bits 1<->2 and 5<->6)
        return descrambleByte(d);
    }

    // Decodes Roland-style 8-bit/frame differential shift-encoded DPCM stream to float PCM
    static std::vector<float> decodeRolandDpcm(const uint8_t* data, size_t byteCount)
    {
        std::vector<float> out;
        if (!data || byteCount < 16) return out;
        out.reserve(byteCount);
        int32_t acc = 0;
        // Every 16-byte block: byte 0 = exponent shift (0..7), bytes 1..15 = signed 8-bit deltas
        for (size_t i = 0; i + 16 <= byteCount; i += 16)
        {
            const int shift = std::clamp<int>(data[i] & 0x07, 0, 7);
            for (size_t k = 1; k < 16; ++k)
            {
                const int8_t delta = static_cast<int8_t>(data[i + k]);
                acc = std::clamp<int32_t>(acc + (static_cast<int32_t>(delta) << shift), -32768, 32767);
                out.push_back(static_cast<float>(acc) * (1.0f / 32768.0f));
            }
        }
        return out;
    }

    static std::shared_ptr<SampleBank> loadFromFile(const juce::File& file, std::string& messageOut)
    {
        if (!file.existsAsFile())
        {
            messageOut = "ROM file not found";
            return nullptr;
        }
        juce::MemoryBlock mb;
        if (!file.loadFileAsData(mb) || mb.getSize() < 256)
        {
            messageOut = "ROM file is empty or unreadable";
            return nullptr;
        }
        auto bank = loadFromMemory(static_cast<const uint8_t*>(mb.getData()), mb.getSize(),
                                   file.getFileNameWithoutExtension().toStdString(), messageOut);
        if (bank) bank->sourcePath = file.getFullPathName().toStdString();
        return bank;
    }

    // Parses a user-supplied .rom / .bin file (supports custom headered ROM, scrambled Roland ROM, or raw 16-bit PCM ROM)
    static std::shared_ptr<SampleBank> loadFromMemory(const uint8_t* raw, size_t size,
                                                      const std::string& displayName, std::string& messageOut)
    {
        if (!raw || size < 256)
        {
            messageOut = "ROM buffer too small";
            return nullptr;
        }

        // 1. Check if ROM is scrambled (check for known ASCII markers "NROM", "SR-JV", "JV-1080", "PCM" after descrambling)
        auto hasAsciiSig = [](const uint8_t* buf, size_t len) -> bool {
            const size_t scanLen = std::min<size_t>(len, 4096);
            auto contains = [&](const char* sig) {
                const size_t sl = std::strlen(sig);
                if (scanLen < sl) return false;
                for (size_t i = 0; i + sl <= scanLen; ++i)
                    if (std::memcmp(buf + i, sig, sl) == 0) return true;
                return false;
            };
            return contains("NROM") || contains("SR-JV") || contains("JV-1080") || contains("XP-ROM");
        };

        std::vector<uint8_t> working;
        const uint8_t* bytes = raw;
        bool wasScrambled = false;

        if (!hasAsciiSig(raw, size))
        {
            // Probe first 4 KB descrambled
            const size_t probeLen = std::min<size_t>(size, 4096);
            std::vector<uint8_t> probe(probeLen);
            for (size_t i = 0; i < probeLen; ++i)
            {
                const uint32_t mapped = descrambleAddress(static_cast<uint32_t>(i));
                const uint8_t srcByte = (mapped < size) ? raw[mapped] : raw[i];
                probe[i] = descrambleByte(srcByte);
            }
            if (hasAsciiSig(probe.data(), probe.size()))
            {
                wasScrambled = true;
                working.resize(size);
                for (size_t i = 0; i < size; ++i)
                {
                    const uint32_t mapped = descrambleAddress(static_cast<uint32_t>(i));
                    working[i] = descrambleByte(mapped < size ? raw[mapped] : raw[i]);
                }
                bytes = working.data();
            }
        }

        auto bank = std::make_shared<SampleBank>();
        bank->displayName = displayName.substr(0, 16);

        // 2. Check for structured Wave Table header ("NROM" or "XP-ROM" 32-byte wave directory)
        //    Format: [0..3]="NROM", [4..5]=numWaves(u16LE), [6]=encoding(0=16bit LE, 1=Roland DPCM),
        //    followed by numWaves x 28-byte entries: name[12], start(u32), len(u32), loopStart(u32), root(u8), srDiv(u8), flags(u16)
        if (size >= 64 && std::memcmp(bytes, "NROM", 4) == 0)
        {
            auto rdU16 = [&](size_t o) -> uint16_t { return static_cast<uint16_t>(bytes[o] | (bytes[o + 1] << 8)); };
            auto rdU32 = [&](size_t o) -> uint32_t {
                return static_cast<uint32_t>(bytes[o] | (bytes[o + 1] << 8)
                                             | (bytes[o + 2] << 16) | (bytes[o + 3] << 24));
            };
            const uint16_t numWaves = std::min<uint16_t>(rdU16(4), 256);
            const uint8_t encoding = bytes[6];
            for (uint16_t w = 0; w < numWaves; ++w)
            {
                const size_t eo = 8 + static_cast<size_t>(w) * 28;
                if (eo + 28 > size) break;
                char nm[13] {};
                std::memcpy(nm, bytes + eo, 12);
                const uint32_t dataOff = rdU32(eo + 12);
                const uint32_t dataLen = rdU32(eo + 16);
                const uint32_t loopSt  = rdU32(eo + 20);
                const uint8_t root     = std::clamp<uint8_t>(bytes[eo + 24], 24, 96);
                const uint16_t flags   = rdU16(eo + 26);

                if (dataOff >= size || dataLen < 16) continue;
                const size_t avail = std::min<size_t>(dataLen, size - dataOff);

                SampleZone z;
                z.keyLow = 0; z.keyHigh = 127;
                z.velLow = 0; z.velHigh = 127;
                z.rootNote = root;
                z.sampleRate = 32000.0;

                if (encoding == 1)
                {
                    z.samples = decodeRolandDpcm(bytes + dataOff, avail);
                }
                else
                {
                    const size_t nSmp = avail / 2;
                    z.samples.resize(nSmp);
                    for (size_t k = 0; k < nSmp; ++k)
                    {
                        const int16_t s = static_cast<int16_t>(bytes[dataOff + k * 2] | (bytes[dataOff + k * 2 + 1] << 8));
                        z.samples[k] = static_cast<float>(s) * (1.0f / 32768.0f);
                    }
                }

                if ((flags & 1u) != 0 && loopSt + 8 < z.samples.size())
                {
                    z.looped = true;
                    z.loopStart = static_cast<int>(loopSt);
                    z.loopEnd = static_cast<int>(z.samples.size()) - 4;
                }

                if (z.samples.size() >= 8)
                {
                    SampleProgram prog;
                    prog.name = nm;
                    prog.preset = w;
                    prog.zones.push_back(std::move(z));
                    bank->programs.push_back(std::move(prog));
                }
            }
            if (!bank->programs.empty())
            {
                messageOut = std::string(wasScrambled ? "DESCRAMBLED ROM: " : "ROM LOADED: ")
                           + std::to_string(bank->programs.size()) + " waves";
                return bank;
            }
        }

        // 3. Generic Raw 32 kHz 16-bit Signed Linear ROM Slicer (handles arbitrary .bin / .rom dumps cleanly!)
        //    Slices up to 64 playable 32 kHz wave chunks from the ROM image, auto-skipping silent header regions.
        const size_t totalSamples = size / 2;
        const size_t maxSliceSamples = 32000; // ~1.0 s per ROM wave slice at 32 kHz
        const size_t sliceSamples = std::clamp<size_t>(totalSamples / 16, 1024, maxSliceSamples);
        const size_t maxSlices = std::min<size_t>(64, std::max<size_t>(1, totalSamples / sliceSamples));

        for (size_t s = 0; s < maxSlices; ++s)
        {
            const size_t startSmp = s * sliceSamples;
            const size_t count = std::min(sliceSamples, totalSamples - startSmp);
            if (count < 64) break;

            SampleZone z;
            z.keyLow = 0; z.keyHigh = 127;
            z.velLow = 0; z.velHigh = 127;
            z.rootNote = 60;
            z.sampleRate = 32000.0;
            z.samples.resize(count);

            float peak = 0.0f;
            for (size_t k = 0; k < count; ++k)
            {
                const size_t o = (startSmp + k) * 2;
                const int16_t smp = static_cast<int16_t>(bytes[o] | (bytes[o + 1] << 8));
                const float f = static_cast<float>(smp) * (1.0f / 32768.0f);
                z.samples[k] = f;
                peak = std::max(peak, std::abs(f));
            }
            if (peak < 0.005f) continue;

            // Normalize & add seamless loop over last half of slice
            const float norm = 0.90f / peak;
            for (float& v : z.samples) v *= norm;
            if (count > 512)
            {
                z.looped = true;
                z.loopStart = static_cast<int>(count / 2);
                z.loopEnd = static_cast<int>(count - 8);
            }

            SampleProgram prog;
            prog.name = "ROM Wave " + std::to_string(s + 1);
            prog.preset = static_cast<int>(s);
            prog.zones.push_back(std::move(z));
            bank->programs.push_back(std::move(prog));
        }

        if (bank->programs.empty())
        {
            messageOut = "No playable audio slices found in ROM";
            return nullptr;
        }
        messageOut = std::string(wasScrambled ? "DESCRAMBLED RAW ROM: " : "RAW ROM: ")
                   + std::to_string(bank->programs.size()) + " waves";
        return bank;
    }
};

} // namespace n1080
