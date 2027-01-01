#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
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

constexpr int kNumSampleSlots = 5; // 0 = PCM Card, 1..4 = EXP-A..EXP-D

struct SampleZone
{
    int keyLow { 0 };
    int keyHigh { 127 };
    int velLow { 0 };
    int velHigh { 127 };
    int rootNote { 60 };
    int coarseTune { 0 };
    int fineTuneCents { 0 };
    double sampleRate { 44100.0 };
    bool looped { false };
    int loopStart { 0 };
    int loopEnd { 0 };
    std::vector<float> samples; // Mono float PCM
};

struct SampleProgram
{
    std::string name;
    int bank { 0 };
    int preset { 0 };
    std::vector<SampleZone> zones;

    const SampleZone* findZone(int note, int vel) const noexcept
    {
        for (const auto& z : zones)
            if (note >= z.keyLow && note <= z.keyHigh && vel >= z.velLow && vel <= z.velHigh)
                return &z;
        // Fallback to closest key zone
        const SampleZone* best = nullptr;
        int bestDist = 999;
        for (const auto& z : zones)
        {
            const int mid = (z.keyLow + z.keyHigh) / 2;
            const int d = std::abs(note - mid);
            if (d < bestDist)
            {
                bestDist = d;
                best = &z;
            }
        }
        return best;
    }
};

struct SampleBank
{
    std::string sourcePath;
    std::string displayName;
    std::vector<SampleProgram> programs;

    // 4-point Hermite cubic interpolation reader for any loaded SampleZone
    static inline float readZoneSample(const SampleZone& z, double& phase, double inc, bool& finished) noexcept
    {
        const int len = static_cast<int>(z.samples.size());
        if (len < 4)
        {
            finished = true;
            return 0.0f;
        }
        if (z.looped && z.loopEnd > z.loopStart + 4)
        {
            while (phase >= static_cast<double>(z.loopEnd))
                phase -= static_cast<double>(z.loopEnd - z.loopStart);
        }
        else if (phase >= static_cast<double>(len - 2))
        {
            finished = true;
            return 0.0f;
        }

        const int i0 = static_cast<int>(phase);
        const float frac = static_cast<float>(phase - static_cast<double>(i0));
        auto at = [&](int idx) noexcept -> float {
            if (z.looped && z.loopEnd > z.loopStart + 4)
            {
                if (idx >= z.loopEnd)
                    idx = z.loopStart + ((idx - z.loopStart) % (z.loopEnd - z.loopStart));
                else if (idx < 0)
                    idx = 0;
            }
            else
            {
                idx = std::clamp(idx, 0, len - 1);
            }
            return z.samples[static_cast<size_t>(idx)];
        };

        const float y0 = at(i0 - 1), y1 = at(i0), y2 = at(i0 + 1), y3 = at(i0 + 2);
        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        phase += inc;
        return ((c3 * frac + c2) * frac + c1) * frac + c0;
    }
};

// Clean-room SoundFont 2 (.sf2) + WAV/AIFF/FLAC single & folder multi-sample loader
class SampleBankLoader
{
public:
    static std::shared_ptr<SampleBank> loadFromFile(const juce::File& file, std::string& errorOut)
    {
        if (!file.exists())
        {
            errorOut = "File does not exist";
            return nullptr;
        }
        if (file.isDirectory())
            return loadFolderMultiSample(file, errorOut);

        const auto ext = file.getFileExtension().toLowerCase();
        if (ext == ".sf2")
            return loadSoundFont2(file, errorOut);

        return loadSingleAudioFile(file, errorOut);
    }

    static std::shared_ptr<SampleBank> loadSoundFont2FromMemory(const void* data, size_t size,
                                                                const std::string& name, std::string& errorOut)
    {
        const auto* bytes = static_cast<const uint8_t*>(data);
        if (size < 32 || std::memcmp(bytes, "RIFF", 4) != 0 || std::memcmp(bytes + 8, "sfbk", 4) != 0)
        {
            errorOut = "Invalid SF2 RIFF/sfbk header";
            return nullptr;
        }

        auto rdU16 = [&](size_t off) -> uint16_t {
            if (off + 2 > size) return 0;
            return static_cast<uint16_t>(bytes[off] | (bytes[off + 1] << 8));
        };
        auto rdI16 = [&](size_t off) -> int16_t { return static_cast<int16_t>(rdU16(off)); };
        auto rdU32 = [&](size_t off) -> uint32_t {
            if (off + 4 > size) return 0;
            return static_cast<uint32_t>(bytes[off] | (bytes[off + 1] << 8)
                                         | (bytes[off + 2] << 16) | (bytes[off + 3] << 24));
        };

        struct ChunkSpan { size_t off { 0 }; size_t len { 0 }; };
        ChunkSpan smpl, phdr, pbag, pgen, inst, ibag, igen, shdr;

        // Walk top-level LIST chunks (INFO, sdta, pdta)
        size_t pos = 12;
        while (pos + 8 <= size)
        {
            const uint32_t ckSize = rdU32(pos + 4);
            const size_t body = pos + 8;
            const size_t next = body + ckSize + (ckSize & 1u);
            if (body + 4 <= size && std::memcmp(bytes + pos, "LIST", 4) == 0)
            {
                size_t sub = body + 4;
                const size_t listEnd = std::min(size, body + ckSize);
                while (sub + 8 <= listEnd)
                {
                    const uint32_t subSz = rdU32(sub + 4);
                    const size_t subBody = sub + 8;
                    const size_t subLen = std::min(static_cast<size_t>(subSz), listEnd - std::min(listEnd, subBody));
                    if (std::memcmp(bytes + sub, "smpl", 4) == 0) smpl = { subBody, subLen };
                    else if (std::memcmp(bytes + sub, "phdr", 4) == 0) phdr = { subBody, subLen };
                    else if (std::memcmp(bytes + sub, "pbag", 4) == 0) pbag = { subBody, subLen };
                    else if (std::memcmp(bytes + sub, "pgen", 4) == 0) pgen = { subBody, subLen };
                    else if (std::memcmp(bytes + sub, "inst", 4) == 0) inst = { subBody, subLen };
                    else if (std::memcmp(bytes + sub, "ibag", 4) == 0) ibag = { subBody, subLen };
                    else if (std::memcmp(bytes + sub, "igen", 4) == 0) igen = { subBody, subLen };
                    else if (std::memcmp(bytes + sub, "shdr", 4) == 0) shdr = { subBody, subLen };
                    sub = subBody + subSz + (subSz & 1u);
                }
            }
            if (next <= pos) break;
            pos = next;
        }

        if (smpl.len < 4 || shdr.len < 46)
        {
            errorOut = "SF2 missing smpl or shdr chunks";
            return nullptr;
        }

        const size_t numSamplesTotal = smpl.len / 2;
        struct SfShdr
        {
            std::string name;
            uint32_t start, end, startLoop, endLoop, sr;
            uint8_t origPitch;
            int8_t pitchCorr;
        };
        const size_t shdrCount = shdr.len / 46;
        std::vector<SfShdr> shdrs;
        for (size_t i = 0; i + 1 < shdrCount; ++i) // Last entry is EOS
        {
            const size_t o = shdr.off + i * 46;
            SfShdr s;
            char nm[21] {};
            std::memcpy(nm, bytes + o, 20);
            s.name = nm;
            s.start = rdU32(o + 20);
            s.end = rdU32(o + 24);
            s.startLoop = rdU32(o + 28);
            s.endLoop = rdU32(o + 32);
            s.sr = std::max<uint32_t>(8000u, rdU32(o + 36));
            s.origPitch = bytes[o + 40] <= 127 ? bytes[o + 40] : 60;
            s.pitchCorr = static_cast<int8_t>(bytes[o + 41]);
            shdrs.push_back(std::move(s));
        }

        struct SfBag { uint16_t genIdx; };
        auto parseBags = [&](ChunkSpan sp) {
            std::vector<SfBag> v;
            const size_t cnt = sp.len / 4;
            for (size_t i = 0; i < cnt; ++i)
                v.push_back({ rdU16(sp.off + i * 4) });
            return v;
        };
        struct SfGen { uint16_t oper; int16_t amount; uint8_t lo; uint8_t hi; };
        auto parseGens = [&](ChunkSpan sp) {
            std::vector<SfGen> v;
            const size_t cnt = sp.len / 4;
            for (size_t i = 0; i < cnt; ++i)
            {
                const size_t o = sp.off + i * 4;
                v.push_back({ rdU16(o), rdI16(o + 2), bytes[o + 2], bytes[o + 3] });
            }
            return v;
        };

        auto pbags = parseBags(pbag);
        auto pgens = parseGens(pgen);
        auto ibags = parseBags(ibag);
        auto igens = parseGens(igen);

        auto extractZone = [&](const SfShdr& s, int keyLo, int keyHi, int velLo, int velHi,
                               int rootOverride, int coarse, int fine, bool looped) -> SampleZone
        {
            SampleZone z;
            z.keyLow = std::clamp(keyLo, 0, 127);
            z.keyHigh = std::clamp(keyHi, 0, 127);
            z.velLow = std::clamp(velLo, 0, 127);
            z.velHigh = std::clamp(velHi, 0, 127);
            z.rootNote = (rootOverride >= 0 && rootOverride <= 127) ? rootOverride : static_cast<int>(s.origPitch);
            z.coarseTune = coarse;
            z.fineTuneCents = fine + static_cast<int>(s.pitchCorr);
            z.sampleRate = static_cast<double>(s.sr);
            z.looped = looped;

            const uint32_t st = std::min<uint32_t>(s.start, static_cast<uint32_t>(numSamplesTotal));
            const uint32_t en = std::min<uint32_t>(s.end, static_cast<uint32_t>(numSamplesTotal));
            if (en > st + 4)
            {
                const size_t count = en - st;
                z.samples.resize(count);
                for (size_t k = 0; k < count; ++k)
                    z.samples[k] = static_cast<float>(rdI16(smpl.off + (st + k) * 2)) * (1.0f / 32768.0f);
                if (looped && s.endLoop > s.startLoop + 4 && s.startLoop >= st && s.endLoop <= en)
                {
                    z.loopStart = static_cast<int>(s.startLoop - st);
                    z.loopEnd   = static_cast<int>(s.endLoop - st);
                }
                else
                {
                    z.looped = false;
                }
            }
            return z;
        };

        // Parse instruments -> list of SampleZones per instrument
        const size_t instCount = inst.len / 22;
        std::vector<std::vector<SampleZone>> instZones;
        for (size_t ii = 0; ii + 1 < instCount; ++ii)
        {
            const uint16_t bagStart = rdU16(inst.off + ii * 22 + 20);
            const uint16_t bagEnd   = rdU16(inst.off + (ii + 1) * 22 + 20);
            std::vector<SampleZone> zones;

            int gKeyLo = 0, gKeyHi = 127, gVelLo = 0, gVelHi = 127, gRoot = -1, gCoarse = 0, gFine = 0, gLoop = 0;
            for (uint16_t bi = bagStart; bi < bagEnd && static_cast<size_t>(bi + 1) < ibags.size(); ++bi)
            {
                const uint16_t g0 = ibags[bi].genIdx;
                const uint16_t g1 = ibags[bi + 1].genIdx;
                int keyLo = gKeyLo, keyHi = gKeyHi, velLo = gVelLo, velHi = gVelHi;
                int root = gRoot, coarse = gCoarse, fine = gFine, loopMode = gLoop;
                int sampleId = -1;

                for (uint16_t gi = g0; gi < g1 && gi < igens.size(); ++gi)
                {
                    const auto& g = igens[gi];
                    if (g.oper == 43) { keyLo = g.lo; keyHi = g.hi; }
                    else if (g.oper == 44) { velLo = g.lo; velHi = g.hi; }
                    else if (g.oper == 51) coarse = g.amount;
                    else if (g.oper == 52) fine = g.amount;
                    else if (g.oper == 53) sampleId = static_cast<uint16_t>(g.amount);
                    else if (g.oper == 54) loopMode = g.amount;
                    else if (g.oper == 58) root = g.amount;
                }
                if (sampleId < 0 && bi == bagStart) // Global instrument zone
                {
                    gKeyLo = keyLo; gKeyHi = keyHi; gVelLo = velLo; gVelHi = velHi;
                    gRoot = root; gCoarse = coarse; gFine = fine; gLoop = loopMode;
                }
                else if (sampleId >= 0 && static_cast<size_t>(sampleId) < shdrs.size())
                {
                    auto z = extractZone(shdrs[static_cast<size_t>(sampleId)], keyLo, keyHi, velLo, velHi,
                                         root, coarse, fine, (loopMode == 1 || loopMode == 3));
                    if (!z.samples.empty())
                        zones.push_back(std::move(z));
                }
            }
            instZones.push_back(std::move(zones));
        }

        auto bank = std::make_shared<SampleBank>();
        bank->displayName = name;

        // Parse presets (phdr) -> SamplePrograms
        const size_t phdrCount = phdr.len / 38;
        for (size_t pi = 0; pi + 1 < phdrCount; ++pi)
        {
            const size_t o = phdr.off + pi * 38;
            char nm[21] {};
            std::memcpy(nm, bytes + o, 20);
            SampleProgram prog;
            prog.name = nm;
            prog.preset = rdU16(o + 20);
            prog.bank   = rdU16(o + 22);
            const uint16_t bagStart = rdU16(o + 24);
            const uint16_t bagEnd   = rdU16(phdr.off + (pi + 1) * 38 + 24);

            for (uint16_t bi = bagStart; bi < bagEnd && static_cast<size_t>(bi + 1) < pbags.size(); ++bi)
            {
                const uint16_t g0 = pbags[bi].genIdx;
                const uint16_t g1 = pbags[bi + 1].genIdx;
                int instId = -1;
                int pKeyLo = 0, pKeyHi = 127;
                for (uint16_t gi = g0; gi < g1 && gi < pgens.size(); ++gi)
                {
                    if (pgens[gi].oper == 41) instId = static_cast<uint16_t>(pgens[gi].amount);
                    else if (pgens[gi].oper == 43) { pKeyLo = pgens[gi].lo; pKeyHi = pgens[gi].hi; }
                }
                if (instId >= 0 && static_cast<size_t>(instId) < instZones.size())
                {
                    for (auto z : instZones[static_cast<size_t>(instId)])
                    {
                        z.keyLow = std::max(z.keyLow, pKeyLo);
                        z.keyHigh = std::min(z.keyHigh, pKeyHi);
                        if (z.keyLow <= z.keyHigh)
                            prog.zones.push_back(std::move(z));
                    }
                }
            }
            if (!prog.zones.empty())
                bank->programs.push_back(std::move(prog));
        }

        // Fallback if SF2 only had raw samples without presets
        if (bank->programs.empty() && !shdrs.empty())
        {
            for (const auto& s : shdrs)
            {
                SampleProgram prog;
                prog.name = s.name;
                auto z = extractZone(s, 0, 127, 0, 127, -1, 0, 0, s.endLoop > s.startLoop + 4);
                if (!z.samples.empty())
                {
                    prog.zones.push_back(std::move(z));
                    bank->programs.push_back(std::move(prog));
                }
            }
        }

        if (bank->programs.empty())
        {
            errorOut = "No playable programs found in SF2";
            return nullptr;
        }
        return bank;
    }

    static std::shared_ptr<SampleBank> loadSoundFont2(const juce::File& file, std::string& errorOut)
    {
        juce::MemoryBlock mb;
        if (!file.loadFileAsData(mb))
        {
            errorOut = "Failed to read SF2 file";
            return nullptr;
        }
        auto bank = loadSoundFont2FromMemory(mb.getData(), mb.getSize(), file.getFileNameWithoutExtension().toStdString(), errorOut);
        if (bank) bank->sourcePath = file.getFullPathName().toStdString();
        return bank;
    }

    static int detectMidiNoteFromFilename(const juce::String& name, int fallback = 60)
    {
        // Try note name like C4, F#3, Bb2 bounded by start/end or non-alphanumeric separators
        static constexpr const char* kSharp[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        static constexpr const char* kFlat[12]  = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
        auto upper = name.toUpperCase();
        auto isSep = [](juce::juce_wchar ch) {
            return !(juce::CharacterFunctions::isLetterOrDigit(ch));
        };
        auto hasBoundedToken = [&](const juce::String& tok) -> bool {
            int pos = upper.indexOf(0, tok);
            while (pos >= 0)
            {
                const bool leftOk  = (pos == 0) || isSep(upper[pos - 1]);
                const int endPos   = pos + tok.length();
                const bool rightOk = (endPos >= upper.length()) || isSep(upper[endPos]);
                if (leftOk && rightOk)
                    return true;
                pos = upper.indexOf(pos + 1, tok);
            }
            return false;
        };
        for (int oct = 0; oct <= 8; ++oct)
        {
            for (int semi = 11; semi >= 0; --semi) // check sharps before naturals
            {
                const juce::String tokS = juce::String(kSharp[semi]).toUpperCase() + juce::String(oct);
                const juce::String tokF = juce::String(kFlat[semi]).toUpperCase() + juce::String(oct);
                if (hasBoundedToken(tokS) || hasBoundedToken(tokF))
                    return std::clamp((oct + 1) * 12 + semi, 0, 127);
            }
        }
        // Try trailing MIDI number bounded by separator (e.g. Piano_060.wav)
        for (int i = name.length() - 1; i >= 0; --i)
        {
            if (juce::CharacterFunctions::isDigit(name[i]))
            {
                int start = i;
                while (start > 0 && juce::CharacterFunctions::isDigit(name[start - 1])) --start;
                const bool leftOk = (start == 0) || isSep(name[start - 1]);
                if (leftOk)
                {
                    const int val = name.substring(start, i + 1).getIntValue();
                    if (val >= 21 && val <= 108) return val;
                }
                break;
            }
        }
        return fallback;
    }

    static bool readAudioFileToZone(const juce::File& file, SampleZone& z, std::string& err)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
        if (!reader || reader->lengthInSamples < 8)
        {
            err = "Unsupported or empty audio file";
            return false;
        }
        const int maxLen = static_cast<int>(std::min<int64_t>(reader->lengthInSamples, 48000 * 16));
        juce::AudioBuffer<float> tmp(static_cast<int>(reader->numChannels), maxLen);
        reader->read(&tmp, 0, maxLen, 0, true, true);

        z.sampleRate = reader->sampleRate;
        z.rootNote = detectMidiNoteFromFilename(file.getFileNameWithoutExtension(), 60);
        z.samples.resize(static_cast<size_t>(maxLen));
        const int nCh = tmp.getNumChannels();
        const float invCh = 1.0f / static_cast<float>(std::max(1, nCh));
        for (int i = 0; i < maxLen; ++i)
        {
            float sum = 0.0f;
            for (int c = 0; c < nCh; ++c) sum += tmp.getSample(c, i);
            z.samples[static_cast<size_t>(i)] = sum * invCh;
        }
        z.looped = false;
        return true;
    }

    static std::shared_ptr<SampleBank> loadSingleAudioFile(const juce::File& file, std::string& errorOut)
    {
        SampleZone z;
        if (!readAudioFileToZone(file, z, errorOut))
            return nullptr;
        z.keyLow = 0;
        z.keyHigh = 127;
        SampleProgram prog;
        prog.name = file.getFileNameWithoutExtension().toStdString();
        prog.zones.push_back(std::move(z));

        auto bank = std::make_shared<SampleBank>();
        bank->sourcePath = file.getFullPathName().toStdString();
        bank->displayName = prog.name;
        bank->programs.push_back(std::move(prog));
        return bank;
    }

    static std::shared_ptr<SampleBank> loadFolderMultiSample(const juce::File& folder, std::string& errorOut)
    {
        auto files = folder.findChildFiles(juce::File::findFiles, false, "*.wav;*.aif;*.aiff;*.flac");
        if (files.isEmpty())
        {
            errorOut = "No WAV/AIFF/FLAC files in folder";
            return nullptr;
        }
        std::vector<SampleZone> zones;
        for (const auto& f : files)
        {
            SampleZone z;
            std::string dummy;
            if (readAudioFileToZone(f, z, dummy))
                zones.push_back(std::move(z));
        }
        if (zones.empty())
        {
            errorOut = "Could not decode audio files in folder";
            return nullptr;
        }
        std::sort(zones.begin(), zones.end(), [](const SampleZone& a, const SampleZone& b) {
            return a.rootNote < b.rootNote;
        });
        // Auto-split keyboard midpoints between neighboring root notes
        for (size_t i = 0; i < zones.size(); ++i)
        {
            zones[i].keyLow  = (i == 0) ? 0 : ((zones[i - 1].rootNote + zones[i].rootNote) / 2 + 1);
            zones[i].keyHigh = (i + 1 == zones.size()) ? 127 : ((zones[i].rootNote + zones[i + 1].rootNote) / 2);
        }

        SampleProgram prog;
        prog.name = folder.getFileName().toStdString();
        prog.zones = std::move(zones);
        auto bank = std::make_shared<SampleBank>();
        bank->sourcePath = folder.getFullPathName().toStdString();
        bank->displayName = prog.name;
        bank->programs.push_back(std::move(prog));
        return bank;
    }
};

} // namespace n1080
