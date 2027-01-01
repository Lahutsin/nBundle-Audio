#pragma once

#include "FactoryPresets.h"
#include "JV1080Engine.h"
#include "JV1080Model.h"
#include "WaveRom.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <iomanip>
#include <sstream>
#include <string>

namespace n1080
{

enum class PanelButton : int
{
    Power = 0,
    Preview,
    Perform,
    Patch,
    GM,
    Rhythm,
    Utility,
    System,
    Effects,
    Compare,
    Info,
    Palette,
    Shift,
    Exit,
    Enter,
    Dec,
    Inc,
    CursorUp,
    CursorDown,
    CursorLeft,
    CursorRight,
    ModeGroup,      // BANK / GROUP matrix context
    ModeToneSwitch, // TONE SWITCH / PART MUTE matrix context
    ModeToneSelect, // TONE SELECT / PART SELECT matrix context
    ModeParameter,  // PARAMETER edit matrix context
    Write,
    EfxToggle,
    ChorusToggle,
    ReverbToggle,
    CardData,
    CardPcm,
    Matrix1, Matrix2, Matrix3, Matrix4, Matrix5, Matrix6, Matrix7, Matrix8,
    Matrix9, Matrix10, Matrix11, Matrix12, Matrix13, Matrix14, Matrix15, Matrix16,
    Count
};

struct PanelSnapshot
{
    std::string lcdLine1; // Exact 40 characters
    std::string lcdLine2; // Exact 40 characters
    int cursorCol { -1 };
    int cursorRow { 0 };
    bool powered { true };
    int lcdContrast { 8 };
    bool midiLed { false };
    PlayMode playMode { PlayMode::Patch };
    MatrixMode matrixMode { MatrixMode::GroupSelect };
    EditPage editPage { EditPage::None };
    BankGroup currentBank { BankGroup::PrA };
    int patchNumber { 0 };
    int perfNumber { 0 };
    int rhythmNumber { 0 };
    int activeTone { 0 };      // 0..3
    int activePart { 0 };      // 0..15
    int selectedRhythmKey { 36 };
    bool paletteOn { false };
    bool compareOn { false };
    bool shiftOn { false };
    bool efxOn { true };
    bool chorusOn { true };
    bool reverbOn { true };
    bool romPlaying { false };
    int activeVoices { 0 };
    std::array<bool, 16> matrixLeds {};
    std::array<bool, 4> toneEnabled { true, true, false, false };
};

// Exact hardware front-panel controller for the JV-1080 2U rack unit.
class PanelController
{
public:
    explicit PanelController(JV1080Engine& eng) : engine_(eng)
    {
        loadPatchFromBank(BankGroup::PrA, 0);
    }

    // ---- Direct Program / Bank Selectors (also callable from DAW / MIDI / Deep Editor) ----
    void loadPatchFromBank(BankGroup bank, int number)
    {
        const int maxN = FactoryBank::instance().getBankSize(bank);
        currentBank_ = bank;
        patchNumber_ = std::clamp(number, 0, maxN - 1);
        compareOn_ = false;
        const PatchData& src = engine_.resolvePatch(currentBank_, patchNumber_);
        engine_.setPatch(src);
        originalPatch_ = src;
        if (editPage_ == EditPage::Write) editPage_ = EditPage::None;
    }

    void loadPerformance(int index)
    {
        perfNumber_ = std::clamp(index, 0, 15);
        compareOn_ = false;
        const auto& src = FactoryBank::instance().getPerformance(perfNumber_);
        engine_.setPerformance(src);
        originalPerf_ = src;
    }

    void loadRhythmSet(int index)
    {
        rhythmNumber_ = std::clamp(index, 0, 7);
        compareOn_ = false;
        const auto& src = FactoryBank::instance().getRhythmSet(rhythmNumber_);
        engine_.setRhythmSet(src);
    }

    void selectTone(int t) noexcept { activeTone_ = std::clamp(t, 0, 3); }
    void selectPart(int p) noexcept { activePart_ = std::clamp(p, 0, 15); }
    void setPlayModeDirect(PlayMode m)
    {
        engine_.setPlayMode(m);
        editPage_ = EditPage::None;
        paletteOn_ = false;
        if (m == PlayMode::GM)
        {
            currentBank_ = BankGroup::GM;
            loadPatchFromBank(BankGroup::GM, patchNumber_ % 128);
        }
    }

    BankGroup getCurrentBank() const noexcept { return currentBank_; }
    int getPatchNumber() const noexcept { return patchNumber_; }
    int getPerfNumber() const noexcept { return perfNumber_; }
    int getRhythmNumber() const noexcept { return rhythmNumber_; }
    int getActiveTone() const noexcept { return activeTone_; }
    int getActivePart() const noexcept { return activePart_; }
    EditPage getEditPage() const noexcept { return editPage_; }
    MatrixMode getMatrixMode() const noexcept { return matrixMode_; }
    bool isCompareOn() const noexcept { return compareOn_; }
    bool isPaletteOn() const noexcept { return paletteOn_; }
    bool isShiftOn() const noexcept { return shiftOn_; }
    void setStatusFlash(const std::string& msg) { statusFlash_ = msg; }

    // ---- Hardware VALUE Dial / DEC / INC ----
    void rotateValue(int delta)
    {
        if (!engine_.isPowered() || delta == 0) return;
        const int step = shiftOn_ ? delta * 10 : delta;

        if (editPage_ == EditPage::None)
        {
            const auto pm = engine_.getPlayMode();
            if (pm == PlayMode::Patch)
            {
                const int sz = FactoryBank::instance().getBankSize(currentBank_);
                const int next = (patchNumber_ + step % sz + sz) % sz;
                loadPatchFromBank(currentBank_, next);
            }
            else if (pm == PlayMode::GM)
            {
                const int next = (patchNumber_ + step % 128 + 128) % 128;
                loadPatchFromBank(BankGroup::GM, next);
                engine_.setProgramChange(activePart_, next);
            }
            else if (pm == PlayMode::Perform)
            {
                const int next = (perfNumber_ + step % 16 + 16) % 16;
                loadPerformance(next);
            }
            else if (pm == PlayMode::Rhythm)
            {
                const int next = (rhythmNumber_ + step % 8 + 8) % 8;
                loadRhythmSet(next);
            }
            return;
        }

        if (editPage_ == EditPage::Write)
        {
            writeTargetSlot_ = (writeTargetSlot_ + step % kNumUserPatches + kNumUserPatches) % kNumUserPatches;
            return;
        }

        if (editPage_ == EditPage::Utility)
        {
            utilityAction_ = (utilityAction_ + (delta > 0 ? 1 : 3)) % 4;
            return;
        }

        if (editPage_ == EditPage::Info)
        {
            infoPage_ = (infoPage_ + (delta > 0 ? 1 : 3)) % 4;
            return;
        }

        adjustCurrentEditParameter(step);
    }

    // ---- Hardware Front-Panel Button Press ----
    void pressButton(PanelButton btn)
    {
        if (btn == PanelButton::Power)
        {
            engine_.setPower(!engine_.isPowered());
            statusFlash_ = engine_.isPowered() ? "POWER ON" : "POWER OFF";
            return;
        }
        if (!engine_.isPowered()) return;

        // Clear one-shot status message on any button press
        statusFlash_.clear();

        switch (btn)
        {
            case PanelButton::Preview:
                if (engine_.isPreviewing())
                    engine_.stopPreview();
                else
                    engine_.triggerPreview();
                return;

            case PanelButton::Perform:
                if (shiftOn_)
                {
                    shiftOn_ = false;
                    setPlayModeDirect(PlayMode::GM);
                }
                else
                {
                    setPlayModeDirect(PlayMode::Perform);
                }
                return;

            case PanelButton::Patch:
                setPlayModeDirect(PlayMode::Patch);
                return;

            case PanelButton::GM:
                setPlayModeDirect(PlayMode::GM);
                return;

            case PanelButton::Rhythm:
                setPlayModeDirect(PlayMode::Rhythm);
                return;

            case PanelButton::Utility:
                editPage_ = (editPage_ == EditPage::Utility) ? EditPage::None : EditPage::Utility;
                paramCursor_ = 0;
                return;

            case PanelButton::System:
                editPage_ = (editPage_ == EditPage::System) ? EditPage::None : EditPage::System;
                paramCursor_ = 0;
                return;

            case PanelButton::Effects:
                if (shiftOn_)
                {
                    shiftOn_ = false;
                    auto& s = engine_.getSystem();
                    const bool anyOn = s.efxSwitch || s.chorusSwitch || s.reverbSwitch;
                    s.efxSwitch = !anyOn;
                    s.chorusSwitch = !anyOn;
                    s.reverbSwitch = !anyOn;
                }
                else
                {
                    editPage_ = (editPage_ == EditPage::Effects) ? EditPage::None : EditPage::Effects;
                    if (editPage_ == EditPage::Effects) matrixMode_ = MatrixMode::Parameter;
                    paramCursor_ = 0;
                }
                return;

            case PanelButton::EfxToggle:
                engine_.getSystem().efxSwitch = !engine_.getSystem().efxSwitch;
                return;

            case PanelButton::ChorusToggle:
                engine_.getSystem().chorusSwitch = !engine_.getSystem().chorusSwitch;
                return;

            case PanelButton::ReverbToggle:
                engine_.getSystem().reverbSwitch = !engine_.getSystem().reverbSwitch;
                return;

            case PanelButton::Compare:
                toggleCompare();
                return;

            case PanelButton::Info:
                if (editPage_ == EditPage::Info)
                    infoPage_ = (infoPage_ + 1) % 4;
                else
                {
                    editPage_ = EditPage::Info;
                    infoPage_ = 0;
                }
                return;

            case PanelButton::Palette:
                paletteOn_ = !paletteOn_;
                if (paletteOn_ && editPage_ == EditPage::None)
                {
                    editPage_ = EditPage::Tvf;
                    matrixMode_ = MatrixMode::Parameter;
                    paramCursor_ = 0;
                }
                return;

            case PanelButton::Shift:
                shiftOn_ = !shiftOn_;
                return;

            case PanelButton::Exit:
                if (engine_.isRomPlaying())
                {
                    engine_.stopRomPlay();
                    return;
                }
                if (engine_.isPreviewing())
                {
                    engine_.stopPreview();
                    return;
                }
                editPage_ = EditPage::None;
                paletteOn_ = false;
                if (matrixMode_ == MatrixMode::Parameter)
                    matrixMode_ = MatrixMode::GroupSelect;
                shiftOn_ = false;
                return;

            case PanelButton::Enter:
                if (shiftOn_)
                {
                    shiftOn_ = false;
                    engine_.toggleRomPlay();
                    return;
                }
                handleEnter();
                return;

            case PanelButton::Write:
                if (editPage_ == EditPage::Write)
                {
                    executeWrite();
                }
                else
                {
                    writeTargetSlot_ = (currentBank_ == BankGroup::User) ? patchNumber_ : (patchNumber_ % kNumUserPatches);
                    editPage_ = EditPage::Write;
                }
                return;

            case PanelButton::Dec:
                rotateValue(-1);
                return;

            case PanelButton::Inc:
                rotateValue(+1);
                return;

            case PanelButton::CursorLeft:
                if (paletteOn_)
                    activeTone_ = (activeTone_ + 3) % 4;
                else
                    moveParamCursor(-1);
                return;

            case PanelButton::CursorRight:
                if (paletteOn_)
                    activeTone_ = (activeTone_ + 1) % 4;
                else
                    moveParamCursor(+1);
                return;

            case PanelButton::CursorUp:
                moveParamCursor(-1);
                return;

            case PanelButton::CursorDown:
                moveParamCursor(+1);
                return;

            case PanelButton::ModeGroup:
                matrixMode_ = MatrixMode::GroupSelect;
                return;

            case PanelButton::ModeToneSwitch:
                matrixMode_ = MatrixMode::ToneSwitch;
                return;

            case PanelButton::ModeToneSelect:
                matrixMode_ = MatrixMode::ToneSelect;
                return;

            case PanelButton::ModeParameter:
                if (matrixMode_ == MatrixMode::Parameter && editPage_ != EditPage::None)
                {
                    matrixMode_ = MatrixMode::GroupSelect;
                    editPage_ = EditPage::None;
                }
                else
                {
                    matrixMode_ = MatrixMode::Parameter;
                    if (editPage_ == EditPage::None)
                    {
                        editPage_ = (engine_.getPlayMode() == PlayMode::Perform) ? EditPage::Part : EditPage::Common;
                        paramCursor_ = 0;
                    }
                }
                return;

            case PanelButton::CardData:
                loadPatchFromBank(BankGroup::User, patchNumber_ % kNumUserPatches);
                statusFlash_ = "DATA: USER BANK";
                return;

            case PanelButton::CardPcm:
            {
                // Cycle Expansion Wave Boards EXP-A -> EXP-B -> EXP-C -> EXP-D
                BankGroup nextExp = BankGroup::ExpA;
                if (currentBank_ == BankGroup::ExpA) nextExp = BankGroup::ExpB;
                else if (currentBank_ == BankGroup::ExpB) nextExp = BankGroup::ExpC;
                else if (currentBank_ == BankGroup::ExpC) nextExp = BankGroup::ExpD;
                setPlayModeDirect(PlayMode::Patch);
                loadPatchFromBank(nextExp, 0);
                return;
            }

            default:
                break;
        }

        const int mIdx = static_cast<int>(btn) - static_cast<int>(PanelButton::Matrix1);
        if (mIdx >= 0 && mIdx < 16)
            handleMatrixButton(mIdx);
    }

    // ---- Generate Authentic 40x2 Dot-Matrix LCD Text & LED States ----
    PanelSnapshot getSnapshot() const
    {
        PanelSnapshot snap;
        snap.powered = engine_.isPowered();
        snap.lcdContrast = engine_.getSystem().lcdContrast;
        snap.playMode = engine_.getPlayMode();
        snap.matrixMode = matrixMode_;
        snap.editPage = editPage_;
        snap.currentBank = currentBank_;
        snap.patchNumber = patchNumber_;
        snap.perfNumber = perfNumber_;
        snap.rhythmNumber = rhythmNumber_;
        snap.activeTone = activeTone_;
        snap.activePart = activePart_;
        snap.selectedRhythmKey = std::clamp(engine_.getLastMidiNote(), kRhythmBaseNote, kRhythmBaseNote + kNumRhythmKeys - 1);
        snap.paletteOn = paletteOn_;
        snap.compareOn = compareOn_;
        snap.shiftOn = shiftOn_;
        snap.efxOn = engine_.getSystem().efxSwitch;
        snap.chorusOn = engine_.getSystem().chorusSwitch;
        snap.reverbOn = engine_.getSystem().reverbSwitch;
        snap.romPlaying = engine_.isRomPlaying();
        snap.activeVoices = engine_.getActiveVoiceCount();
        for (int t = 0; t < 4; ++t)
            snap.toneEnabled[static_cast<size_t>(t)] = engine_.getCurrentPatch().tones[static_cast<size_t>(t)].enabled;

        if (!snap.powered)
        {
            snap.lcdLine1 = pad40("");
            snap.lcdLine2 = pad40("");
            return snap;
        }

        computeMatrixLeds(snap);
        renderLcd(snap);
        return snap;
    }

private:
    JV1080Engine& engine_;
    BankGroup currentBank_ { BankGroup::PrA };
    int patchNumber_ { 0 };
    int perfNumber_ { 0 };
    int rhythmNumber_ { 0 };
    int activeTone_ { 0 };
    int activePart_ { 0 };
    MatrixMode matrixMode_ { MatrixMode::GroupSelect };
    EditPage editPage_ { EditPage::None };
    int paramCursor_ { 0 };
    bool paletteOn_ { false };
    bool compareOn_ { false };
    bool shiftOn_ { false };
    int writeTargetSlot_ { 0 };
    int utilityAction_ { 0 };
    int infoPage_ { 0 };
    std::string statusFlash_;

    PatchData originalPatch_;
    PatchData editedBackupPatch_;
    PerformanceData originalPerf_;
    PerformanceData editedBackupPerf_;

    static std::string pad40(const std::string& s)
    {
        std::string out = s.substr(0, 40);
        while (out.size() < 40) out.push_back(' ');
        return out;
    }

    static std::string fmt3(int v)
    {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%03d", v);
        return buf;
    }

    static std::string fmt2(int v)
    {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%02d", v);
        return buf;
    }

    static std::string fmtSigned(int v)
    {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%+03d", v);
        return buf;
    }

    static std::string noteName(int n)
    {
        static constexpr const char* kNotes[12] = { "C ", "C#", "D ", "D#", "E ", "F ", "F#", "G ", "G#", "A ", "A#", "B " };
        n = std::clamp(n, 0, 127);
        return std::string(kNotes[n % 12]) + std::to_string((n / 12) - 1);
    }

    void toggleCompare()
    {
        if (engine_.getPlayMode() == PlayMode::Patch)
        {
            if (!compareOn_)
            {
                editedBackupPatch_ = engine_.getCurrentPatch();
                engine_.setPatch(originalPatch_);
                compareOn_ = true;
            }
            else
            {
                engine_.setPatch(editedBackupPatch_);
                compareOn_ = false;
            }
        }
        else if (engine_.getPlayMode() == PlayMode::Perform)
        {
            if (!compareOn_)
            {
                editedBackupPerf_ = engine_.getCurrentPerformance();
                engine_.setPerformance(originalPerf_);
                compareOn_ = true;
            }
            else
            {
                engine_.setPerformance(editedBackupPerf_);
                compareOn_ = false;
            }
        }
    }

    void executeWrite()
    {
        if (compareOn_) toggleCompare();
        engine_.getUserPatch(writeTargetSlot_) = engine_.getCurrentPatch();
        currentBank_ = BankGroup::User;
        patchNumber_ = writeTargetSlot_;
        originalPatch_ = engine_.getCurrentPatch();
        editPage_ = EditPage::None;
        statusFlash_ = "WRITTEN -> USER:" + fmt3(writeTargetSlot_ + 1);
    }

    void handleEnter()
    {
        if (editPage_ == EditPage::Write)
        {
            executeWrite();
            return;
        }
        if (editPage_ == EditPage::Utility)
        {
            switch (utilityAction_)
            {
                case 0: // Patch Initialize
                    engine_.setPatch(FactoryBank::makeInitPatch());
                    statusFlash_ = "PATCH INITIALIZED";
                    editPage_ = EditPage::None;
                    break;
                case 1: // Tone Copy (T1 -> Active Tone)
                {
                    auto& p = engine_.getCurrentPatch();
                    const int src = (activeTone_ == 0) ? 1 : 0;
                    p.tones[static_cast<size_t>(activeTone_)] = p.tones[static_cast<size_t>(src)];
                    p.tones[static_cast<size_t>(activeTone_)].enabled = true;
                    statusFlash_ = "TONE COPIED";
                    editPage_ = EditPage::None;
                    break;
                }
                case 2: // Reload Factory Patch
                    loadPatchFromBank(currentBank_, patchNumber_);
                    statusFlash_ = "PATCH RELOADED";
                    editPage_ = EditPage::None;
                    break;
                case 3: // All Notes Off / Panic
                    engine_.allNotesOff();
                    statusFlash_ = "MIDI PANIC / RESET";
                    editPage_ = EditPage::None;
                    break;
            }
            return;
        }
        if (editPage_ == EditPage::None)
        {
            editPage_ = (engine_.getPlayMode() == PlayMode::Perform) ? EditPage::Part : EditPage::Common;
            matrixMode_ = MatrixMode::Parameter;
            paramCursor_ = 0;
        }
    }

    void handleMatrixButton(int idx)
    {
        const auto pm = engine_.getPlayMode();

        if (matrixMode_ == MatrixMode::Parameter)
        {
            // Exact JV-1080 Parameter Group Matrix (Row 1: 1-8, Row 2: 9-16)
            static constexpr EditPage kParamPages[16] = {
                EditPage::Common,  // 1: COMMON
                EditPage::Effects, // 2: EFFECTS (EFX)
                EditPage::Control, // 3: CONTROL (Matrix)
                EditPage::Wave,    // 4: WAVE (WG)
                EditPage::Lfo,     // 5: LFO (1 & 2)
                EditPage::Pitch,   // 6: PITCH
                EditPage::Tvf,     // 7: TVF
                EditPage::Tva,     // 8: TVA
                EditPage::Chorus,  // 9: CHORUS
                EditPage::Reverb,  // 10: REVERB
                EditPage::Key,     // 11: KEY / VEL RANGE
                EditPage::Part,    // 12: PART (Perform)
                EditPage::Midi,    // 13: MIDI
                EditPage::System,  // 14: SYSTEM
                EditPage::Utility, // 15: UTILITY
                EditPage::Write    // 16: WRITE
            };
            editPage_ = kParamPages[idx];
            paramCursor_ = 0;
            return;
        }

        if (matrixMode_ == MatrixMode::ToneSwitch)
        {
            if (pm == PlayMode::Perform)
            {
                auto& part = engine_.getCurrentPerformance().parts[static_cast<size_t>(idx)];
                if (shiftOn_)
                    part.soloed = !part.soloed;
                else
                    part.muted = !part.muted;
                activePart_ = idx;
            }
            else
            {
                if (idx < 4)
                {
                    auto& tn = engine_.getCurrentPatch().tones[static_cast<size_t>(idx)];
                    tn.enabled = !tn.enabled;
                }
                else if (idx < 8)
                {
                    activeTone_ = idx - 4;
                }
                else
                {
                    // Bottom row 9-16 in ToneSwitch quick-selects Structure 1..8!
                    engine_.getCurrentPatch().structure12 = (idx - 8) + 1;
                }
            }
            return;
        }

        if (matrixMode_ == MatrixMode::ToneSelect)
        {
            if (pm == PlayMode::Perform || pm == PlayMode::GM)
            {
                activePart_ = idx;
            }
            else
            {
                if (idx < 4)
                    activeTone_ = idx;
                else if (idx < 8)
                    engine_.getCurrentPatch().tones[static_cast<size_t>(idx - 4)].enabled =
                        !engine_.getCurrentPatch().tones[static_cast<size_t>(idx - 4)].enabled;
                else
                {
                    // Quick switch Bank page 0..7 * 16
                    const int sz = FactoryBank::instance().getBankSize(currentBank_);
                    loadPatchFromBank(currentBank_, ((idx - 8) * 16 + (patchNumber_ % 16)) % sz);
                }
            }
            return;
        }

        // MatrixMode::GroupSelect (Default Play Mode)
        if (pm == PlayMode::Perform)
        {
            if (shiftOn_)
            {
                activePart_ = idx;
            }
            else
            {
                loadPerformance(idx);
            }
            return;
        }
        if (pm == PlayMode::Rhythm)
        {
            if (idx < 8)
                loadRhythmSet(idx);
            else
                engine_.noteOn(0, 36 + (idx - 8), 112); // Audition drum hits 1-8!
            return;
        }

        // Patch / GM Play Mode:
        // Row 1 (1..8) = Sound Groups (USER, PR-A, PR-B, PR-C, GM, XP-A, XP-B, XP-C/D)
        // Row 2 (9..16) = Direct Patch Number Group Jump (1..8 -> 001, 017, 033, ... or step within block!)
        if (idx < 8)
        {
            static constexpr BankGroup kBanks[8] = {
                BankGroup::User, BankGroup::PrA, BankGroup::PrB, BankGroup::PrC,
                BankGroup::GM,   BankGroup::ExpA, BankGroup::ExpB, BankGroup::ExpC
            };
            BankGroup target = kBanks[idx];
            if (idx == 7 && currentBank_ == BankGroup::ExpC)
                target = BankGroup::ExpD;
            loadPatchFromBank(target, patchNumber_ % FactoryBank::instance().getBankSize(target));
        }
        else
        {
            const int num = idx - 8; // 0..7
            const int sz = FactoryBank::instance().getBankSize(currentBank_);
            const int bankBlock = (patchNumber_ / 8);
            const int next = shiftOn_ ? ((num * 16) % sz) : ((bankBlock * 8 + num) % sz);
            loadPatchFromBank(currentBank_, next);
        }
    }

    int getParamCountForPage(EditPage page) const noexcept
    {
        if (engine_.getPlayMode() == PlayMode::Rhythm && page != EditPage::System && page != EditPage::Utility && page != EditPage::Info)
            return 10; // Rhythm key params
        switch (page)
        {
            case EditPage::Common:  return 10;
            case EditPage::Effects: return 8;
            case EditPage::Control: return 12; // 4 per-tone slots x 3
            case EditPage::Wave:    return 8;  // + User Sample Slot & Program
            case EditPage::Lfo:     return 10;
            case EditPage::Pitch:   return 8;
            case EditPage::Tvf:     return 11; // + VelCurve & EnvTimeKF
            case EditPage::Tva:     return 13; // + VelCurve, BiasPt, BiasLvl, EnvTimeKF
            case EditPage::Chorus:  return 6;
            case EditPage::Reverb:  return 5;
            case EditPage::Key:     return 4;
            case EditPage::Part:    return 8;
            case EditPage::Midi:    return 4;
            case EditPage::System:  return 6;
            default: return 1;
        }
    }

    void moveParamCursor(int delta)
    {
        const int cnt = std::max(1, getParamCountForPage(editPage_));
        paramCursor_ = (paramCursor_ + delta % cnt + cnt) % cnt;
    }

    void adjustCurrentEditParameter(int step)
    {
        auto& p = engine_.getCurrentPatch();
        auto& t = p.tones[static_cast<size_t>(activeTone_)];
        auto& sys = engine_.getSystem();
        auto& perf = engine_.getCurrentPerformance();
        auto& part = perf.parts[static_cast<size_t>(activePart_)];

        auto clampAdd = [&](int& v, int lo, int hi) { v = std::clamp(v + step, lo, hi); };

        // Direct Rhythm Key editing when in RHYTHM mode!
        if (engine_.getPlayMode() == PlayMode::Rhythm
            && editPage_ != EditPage::System && editPage_ != EditPage::Utility && editPage_ != EditPage::Info)
        {
            const int rk = std::clamp(engine_.getLastMidiNote() - kRhythmBaseNote, 0, kNumRhythmKeys - 1);
            auto& kp = engine_.getCurrentRhythmSet().keys[static_cast<size_t>(rk)];
            switch (paramCursor_)
            {
                case 0: clampAdd(kp.waveIndex, 0, kNumRomWaves - 1); break;
                case 1: clampAdd(kp.coarseTune, -24, 24); break;
                case 2: clampAdd(kp.level, 0, 127); break;
                case 3: clampAdd(kp.pan, -64, 63); break;
                case 4: clampAdd(kp.cutoff, 0, 127); break;
                case 5: clampAdd(kp.resonance, 0, 127); break;
                case 6: clampAdd(kp.decay, 0, 127); break;
                case 7: clampAdd(kp.chorusSend, 0, 127); break;
                case 8: clampAdd(kp.reverbSend, 0, 127); break;
                case 9: clampAdd(kp.muteGroup, 0, 7); break;
            }
            return;
        }

        switch (editPage_)
        {
            case EditPage::Common:
                switch (paramCursor_)
                {
                    case 0: clampAdd(p.structure12, 1, 10); break;
                    case 1: clampAdd(p.booster12, 0, 3); break;
                    case 2: clampAdd(p.structure34, 1, 10); break;
                    case 3: clampAdd(p.booster34, 0, 3); break;
                    case 4: clampAdd(p.patchLevel, 0, 127); break;
                    case 5: clampAdd(p.patchPan, -64, 63); break;
                    case 6: clampAdd(p.octaveShift, -3, 3); break;
                    case 7: clampAdd(p.analogFeel, 0, 127); break;
                    case 8: p.monoMode = !p.monoMode; break;
                    case 9: p.portaOn = !p.portaOn; break;
                }
                break;

            case EditPage::Effects:
                switch (paramCursor_)
                {
                    case 0: clampAdd(p.efx.type, 0, kNumEfxTypes - 1); break;
                    case 1: clampAdd(p.efx.param1, 0, 127); break;
                    case 2: clampAdd(p.efx.param2, 0, 127); break;
                    case 3: clampAdd(p.efx.param3, 0, 127); break;
                    case 4: clampAdd(p.efx.param4, 0, 127); break;
                    case 5: clampAdd(p.efx.mix, 0, 127); break;
                    case 6: clampAdd(p.efx.chorusSend, 0, 127); break;
                    case 7: clampAdd(p.efx.reverbSend, 0, 127); break;
                }
                break;

            case EditPage::Control:
            {
                const int slot = paramCursor_ / 3;
                const int field = paramCursor_ % 3;
                auto& c = t.ctrl[static_cast<size_t>(std::clamp(slot, 0, 3))];
                if (field == 0) c.src = static_cast<ModSource>(std::clamp(static_cast<int>(c.src) + (step > 0 ? 1 : -1), 0, 8));
                else if (field == 1) c.dest = static_cast<ModDest>(std::clamp(static_cast<int>(c.dest) + (step > 0 ? 1 : -1), 0, 8));
                else clampAdd(c.depth, -63, 63);
                break;
            }

            case EditPage::Wave:
                switch (paramCursor_)
                {
                    case 0: clampAdd(t.waveIndex, 0, kNumRomWaves - 1); break;
                    case 1:
                    {
                        static constexpr int kGains[4] = { -6, 0, 6, 12 };
                        int gi = 1;
                        for (int k = 0; k < 4; ++k) if (kGains[k] == t.waveGainDb) gi = k;
                        gi = std::clamp(gi + (step > 0 ? 1 : -1), 0, 3);
                        t.waveGainDb = kGains[gi];
                        break;
                    }
                    case 2: t.fxmOn = !t.fxmOn; break;
                    case 3: clampAdd(t.fxmColor, 1, 4); break;
                    case 4: clampAdd(t.fxmDepth, 0, 16); break;
                    case 5: t.outputMode = (t.outputMode == 0 ? 1 : 0); break;
                    case 6: clampAdd(t.userSampleSlot, -1, kNumSampleSlots - 1); break;
                    case 7:
                    {
                        int maxP = 127;
                        if (t.userSampleSlot >= 0)
                            if (auto b = engine_.getSampleBank(t.userSampleSlot))
                                maxP = std::max(0, static_cast<int>(b->programs.size()) - 1);
                        clampAdd(t.userSampleProgram, 0, maxP);
                        break;
                    }
                }
                break;

            case EditPage::Lfo:
                switch (paramCursor_)
                {
                    case 0: t.lfo1.wave = static_cast<LfoWave>(std::clamp(static_cast<int>(t.lfo1.wave) + (step > 0 ? 1 : -1), 0, 7)); break;
                    case 1: clampAdd(t.lfo1.rate, 0, 127); break;
                    case 2: clampAdd(t.lfo1.pitchDepth, -63, 63); break;
                    case 3: clampAdd(t.lfo1.tvfDepth, -63, 63); break;
                    case 4: clampAdd(t.lfo1.tvaDepth, -63, 63); break;
                    case 5: clampAdd(t.lfo1.panDepth, -63, 63); break;
                    case 6: t.lfo2.wave = static_cast<LfoWave>(std::clamp(static_cast<int>(t.lfo2.wave) + (step > 0 ? 1 : -1), 0, 7)); break;
                    case 7: clampAdd(t.lfo2.rate, 0, 127); break;
                    case 8: clampAdd(t.lfo2.pitchDepth, -63, 63); break;
                    case 9: clampAdd(t.lfo2.tvfDepth, -63, 63); break;
                }
                break;

            case EditPage::Pitch:
                switch (paramCursor_)
                {
                    case 0: clampAdd(t.coarseTune, -48, 48); break;
                    case 1: clampAdd(t.fineTune, -50, 50); break;
                    case 2: clampAdd(t.randomPitch, 0, 32); break;
                    case 3: clampAdd(t.pitchKeyFollow, 0, 200); break;
                    case 4: clampAdd(t.pitchEnvDepth, -12, 12); break;
                    case 5: clampAdd(t.pitchEnv.t1, 0, 127); break;
                    case 6: clampAdd(t.pitchEnv.l1, -63, 63); break;
                    case 7: clampAdd(t.pitchEnv.t4, 0, 127); break;
                }
                break;

            case EditPage::Tvf:
                switch (paramCursor_)
                {
                    case 0: t.filterType = static_cast<FilterType>(std::clamp(static_cast<int>(t.filterType) + (step > 0 ? 1 : -1), 0, 4)); break;
                    case 1: clampAdd(t.cutoff, 0, 127); break;
                    case 2: clampAdd(t.resonance, 0, 127); break;
                    case 3: clampAdd(t.tvfEnvDepth, -63, 63); break;
                    case 4: clampAdd(t.tvfVelSens, -63, 63); break;
                    case 5: clampAdd(t.tvfEnv.t1, 0, 127); break;
                    case 6: clampAdd(t.tvfEnv.t2, 0, 127); break;
                    case 7: clampAdd(t.tvfEnv.l3, 0, 127); break;
                    case 8: clampAdd(t.tvfEnv.t4, 0, 127); break;
                    case 9: clampAdd(t.tvfVelCurve, 1, 7); break;
                    case 10: clampAdd(t.tvfEnvTimeKf, -100, 100); break;
                }
                break;

            case EditPage::Tva:
                switch (paramCursor_)
                {
                    case 0: clampAdd(t.level, 0, 127); break;
                    case 1: clampAdd(t.pan, -64, 63); break;
                    case 2: clampAdd(t.tvaVelSens, -63, 63); break;
                    case 3: clampAdd(t.tvaEnv.t1, 0, 127); break;
                    case 4: clampAdd(t.tvaEnv.t2, 0, 127); break;
                    case 5: clampAdd(t.tvaEnv.l3, 0, 127); break;
                    case 6: clampAdd(t.tvaEnv.t4, 0, 127); break;
                    case 7: clampAdd(t.chorusSend, 0, 127); break;
                    case 8: clampAdd(t.reverbSend, 0, 127); break;
                    case 9: clampAdd(t.tvaVelCurve, 1, 7); break;
                    case 10: clampAdd(t.tvaBiasPoint, 0, 127); break;
                    case 11: clampAdd(t.tvaBiasLevel, -100, 100); break;
                    case 12: clampAdd(t.tvaEnvTimeKf, -100, 100); break;
                }
                break;

            case EditPage::Chorus:
                switch (paramCursor_)
                {
                    case 0: clampAdd(p.chorus.level, 0, 127); break;
                    case 1: clampAdd(p.chorus.rate, 0, 127); break;
                    case 2: clampAdd(p.chorus.depth, 0, 127); break;
                    case 3: clampAdd(p.chorus.preDelay, 0, 127); break;
                    case 4: clampAdd(p.chorus.feedback, 0, 127); break;
                    case 5: clampAdd(p.chorus.output, 0, 2); break;
                }
                break;

            case EditPage::Reverb:
                switch (paramCursor_)
                {
                    case 0: p.reverb.type = static_cast<ReverbType>(std::clamp(static_cast<int>(p.reverb.type) + (step > 0 ? 1 : -1), 0, 7)); break;
                    case 1: clampAdd(p.reverb.level, 0, 127); break;
                    case 2: clampAdd(p.reverb.time, 0, 127); break;
                    case 3: clampAdd(p.reverb.hfDamp, 0, 127); break;
                    case 4: clampAdd(p.reverb.feedback, 0, 127); break;
                }
                break;

            case EditPage::Key:
                switch (paramCursor_)
                {
                    case 0: clampAdd(t.keyLow, 0, 127); break;
                    case 1: clampAdd(t.keyHigh, 0, 127); break;
                    case 2: clampAdd(t.velLow, 1, 127); break;
                    case 3: clampAdd(t.velHigh, 1, 127); break;
                }
                break;

            case EditPage::Part:
                switch (paramCursor_)
                {
                    case 0: clampAdd(activePart_, 0, 15); break;
                    case 1: clampAdd(part.midiChannel, 0, 15); break;
                    case 2: part.bank = static_cast<BankGroup>(std::clamp(static_cast<int>(part.bank) + (step > 0 ? 1 : -1), 0, 8)); break;
                    case 3: clampAdd(part.patchNumber, 0, 127); break;
                    case 4: clampAdd(part.level, 0, 127); break;
                    case 5: clampAdd(part.pan, -64, 63); break;
                    case 6: clampAdd(part.keyLow, 0, 127); break;
                    case 7: clampAdd(part.keyHigh, 0, 127); break;
                }
                break;

            case EditPage::Midi:
                switch (paramCursor_)
                {
                    case 0: clampAdd(sys.patchMidiCh, 0, 16); break;
                    case 1: clampAdd(p.bendUp, 0, 12); break;
                    case 2: clampAdd(p.bendDown, 0, 12); break;
                    case 3: clampAdd(p.portaTime, 0, 127); break;
                }
                break;

            case EditPage::System:
                switch (paramCursor_)
                {
                    case 0: sys.masterTuneHz = std::clamp(sys.masterTuneHz + step * 0.1f, 415.3f, 466.2f); break;
                    case 1: clampAdd(sys.keyShift, -24, 24); break;
                    case 2: clampAdd(sys.lcdContrast, 1, 16); break;
                    case 3: sys.vintageDac = !sys.vintageDac; break;
                    case 4: clampAdd(sys.previewMode, 0, 2); break;
                    case 5: clampAdd(sys.previewKey, 36, 84); break;
                }
                break;

            default:
                break;
        }
    }

    void computeMatrixLeds(PanelSnapshot& s) const
    {
        s.matrixLeds.fill(false);
        const auto pm = engine_.getPlayMode();

        if (matrixMode_ == MatrixMode::Parameter)
        {
            static constexpr EditPage kMap[16] = {
                EditPage::Common, EditPage::Effects, EditPage::Control, EditPage::Wave,
                EditPage::Lfo, EditPage::Pitch, EditPage::Tvf, EditPage::Tva,
                EditPage::Chorus, EditPage::Reverb, EditPage::Key, EditPage::Part,
                EditPage::Midi, EditPage::System, EditPage::Utility, EditPage::Write
            };
            for (int i = 0; i < 16; ++i)
                s.matrixLeds[static_cast<size_t>(i)] = (editPage_ == kMap[i]);
            return;
        }

        if (matrixMode_ == MatrixMode::ToneSwitch)
        {
            if (pm == PlayMode::Perform)
            {
                const auto& perf = engine_.getCurrentPerformance();
                for (int i = 0; i < 16; ++i)
                    s.matrixLeds[static_cast<size_t>(i)] = !perf.parts[static_cast<size_t>(i)].muted;
            }
            else
            {
                const auto& p = engine_.getCurrentPatch();
                for (int i = 0; i < 4; ++i)
                    s.matrixLeds[static_cast<size_t>(i)] = p.tones[static_cast<size_t>(i)].enabled;
                s.matrixLeds[static_cast<size_t>(4 + activeTone_)] = true;
                if (p.structure12 >= 1 && p.structure12 <= 8)
                    s.matrixLeds[static_cast<size_t>(8 + p.structure12 - 1)] = true;
            }
            return;
        }

        if (matrixMode_ == MatrixMode::ToneSelect)
        {
            if (pm == PlayMode::Perform || pm == PlayMode::GM)
            {
                s.matrixLeds[static_cast<size_t>(activePart_)] = true;
            }
            else
            {
                s.matrixLeds[static_cast<size_t>(activeTone_)] = true;
                const auto& p = engine_.getCurrentPatch();
                for (int i = 0; i < 4; ++i)
                    s.matrixLeds[static_cast<size_t>(4 + i)] = p.tones[static_cast<size_t>(i)].enabled;
            }
            return;
        }

        // MatrixMode::GroupSelect
        if (pm == PlayMode::Perform)
        {
            s.matrixLeds[static_cast<size_t>(std::clamp(perfNumber_, 0, 15))] = true;
            return;
        }
        if (pm == PlayMode::Rhythm)
        {
            s.matrixLeds[static_cast<size_t>(std::clamp(rhythmNumber_, 0, 7))] = true;
            return;
        }
        const int bankLed = (currentBank_ == BankGroup::ExpD) ? 7 : std::clamp(static_cast<int>(currentBank_), 0, 7);
        s.matrixLeds[static_cast<size_t>(bankLed)] = true;
        s.matrixLeds[static_cast<size_t>(8 + (patchNumber_ % 8))] = true;
    }

    void renderLcd(PanelSnapshot& s) const
    {
        const auto& p = engine_.getCurrentPatch();
        const auto& t = p.tones[static_cast<size_t>(activeTone_)];
        const auto& sys = engine_.getSystem();
        const auto pm = engine_.getPlayMode();

        if (!statusFlash_.empty())
        {
            s.lcdLine1 = pad40("n1080 SUPER SYNTH MODULE   " + std::string(compareOn_ ? "[CMP]" : "     "));
            s.lcdLine2 = pad40(">> " + statusFlash_);
            return;
        }

        if (engine_.isRomPlaying())
        {
            s.lcdLine1 = pad40("ROM PLAY DEMO  [EXIT TO STOP]  V:" + fmt2(s.activeVoices));
            s.lcdLine2 = pad40(std::string(getBankGroupName(currentBank_)) + ":" + fmt3(patchNumber_ + 1) + " [" + p.name + "]");
            return;
        }

        // ---- PLAY SCREENS ----
        if (editPage_ == EditPage::None)
        {
            std::string fxTag = std::string(sys.efxSwitch ? "E" : "-")
                              + (sys.chorusSwitch ? "C" : "-")
                              + (sys.reverbSwitch ? "R" : "-");
            if (pm == PlayMode::Patch || pm == PlayMode::GM)
            {
                std::string tMask;
                for (int i = 0; i < 4; ++i)
                    tMask.push_back(p.tones[static_cast<size_t>(i)].enabled ? char('1' + i) : '-');
                s.lcdLine1 = pad40(std::string(pm == PlayMode::GM ? "GM  " : getBankGroupName(currentBank_))
                    + " " + fmt3(patchNumber_ + 1) + " [" + p.name + "] " + (compareOn_ ? "CMP" : p.category) + " " + fxTag);
                s.lcdLine2 = pad40("TONE:" + tMask + " S12:" + fmt2(p.structure12)
                    + " OCT:" + fmtSigned(p.octaveShift) + " LEV:" + fmt3(p.patchLevel) + " V:" + fmt2(s.activeVoices));
            }
            else if (pm == PlayMode::Perform)
            {
                const auto& perf = engine_.getCurrentPerformance();
                const auto& pt = perf.parts[static_cast<size_t>(activePart_)];
                const std::string pName = pt.isRhythm
                    ? FactoryBank::instance().getRhythmSet(pt.rhythmSet).name
                    : engine_.resolvePatch(pt.bank, pt.patchNumber).name;
                s.lcdLine1 = pad40("PERF " + fmt2(perfNumber_ + 1) + " [" + perf.name + "] P:" + fmt2(activePart_ + 1)
                    + " CH:" + fmt2(pt.midiChannel + 1) + " " + fxTag);
                s.lcdLine2 = pad40(std::string(pt.isRhythm ? "RHY " : getBankGroupName(pt.bank)) + fmt3(pt.patchNumber + 1)
                    + " " + pName + " LV:" + fmt3(pt.level) + (pt.muted ? " MUT" : "    "));
            }
            else // Rhythm
            {
                const auto& rset = engine_.getCurrentRhythmSet();
                const int ki = std::clamp(s.selectedRhythmKey - kRhythmBaseNote, 0, kNumRhythmKeys - 1);
                const auto& kp = rset.keys[static_cast<size_t>(ki)];
                s.lcdLine1 = pad40("RHYTHM " + fmt2(rhythmNumber_ + 1) + " [" + rset.name + "] KEY:" + noteName(s.selectedRhythmKey));
                s.lcdLine2 = pad40("[" + kp.label + "] W:" + fmt3(kp.waveIndex + 1) + " LV:" + fmt3(kp.level)
                    + " CT:" + fmt3(kp.cutoff) + " RV:" + fmt3(kp.reverbSend));
            }
            return;
        }

        // ---- PALETTE 4-TONE SIMULTANEOUS VIEW ----
        if (paletteOn_ && (editPage_ == EditPage::Wave || editPage_ == EditPage::Pitch
                           || editPage_ == EditPage::Tvf || editPage_ == EditPage::Tva))
        {
            std::string title;
            std::string vals;
            for (int i = 0; i < 4; ++i)
            {
                const auto& tn = p.tones[static_cast<size_t>(i)];
                const std::string mark = (i == activeTone_) ? ">" : " ";
                if (editPage_ == EditPage::Wave)
                {
                    title = "PALETTE [WAVE NUM]  T1..T4";
                    vals += mark + "T" + std::to_string(i + 1) + ":" + fmt3(tn.waveIndex + 1) + "  ";
                }
                else if (editPage_ == EditPage::Pitch)
                {
                    title = "PALETTE [COARSE TUNE] T1..T4";
                    vals += mark + "T" + std::to_string(i + 1) + ":" + fmtSigned(tn.coarseTune) + "  ";
                }
                else if (editPage_ == EditPage::Tvf)
                {
                    title = "PALETTE [TVF CUTOFF] T1..T4";
                    vals += mark + "T" + std::to_string(i + 1) + ":" + fmt3(tn.cutoff) + "  ";
                }
                else
                {
                    title = "PALETTE [TVA LEVEL]  T1..T4";
                    vals += mark + "T" + std::to_string(i + 1) + ":" + fmt3(tn.level) + "  ";
                }
            }
            s.lcdLine1 = pad40(title);
            s.lcdLine2 = pad40(vals);
            return;
        }

        // ---- RHYTHM KEY EDIT SCREEN ----
        if (pm == PlayMode::Rhythm && editPage_ != EditPage::System && editPage_ != EditPage::Utility && editPage_ != EditPage::Info)
        {
            const int rk = std::clamp(s.selectedRhythmKey - kRhythmBaseNote, 0, kNumRhythmKeys - 1);
            const auto& kp = engine_.getCurrentRhythmSet().keys[static_cast<size_t>(rk)];
            static constexpr const char* kRL[10] = {
                "DrumWave", "Coarse  ", "Key Lev ", "Key Pan ", "Cutoff  ",
                "Resonanc", "Decay   ", "Cho Send", "Rev Send", "Mute Grp"
            };
            std::string v;
            switch (std::clamp(paramCursor_, 0, 9))
            {
                case 0: v = fmt3(kp.waveIndex + 1) + " " + WaveRom::instance().getWave(kp.waveIndex).name; break;
                case 1: v = fmtSigned(kp.coarseTune) + " st"; break;
                case 2: v = fmt3(kp.level); break;
                case 3: v = fmtSigned(kp.pan); break;
                case 4: v = fmt3(kp.cutoff); break;
                case 5: v = fmt3(kp.resonance); break;
                case 6: v = fmt3(kp.decay); break;
                case 7: v = fmt3(kp.chorusSend); break;
                case 8: v = fmt3(kp.reverbSend); break;
                case 9: v = (kp.muteGroup == 0) ? "OFF" : ("GRP " + std::to_string(kp.muteGroup)); break;
            }
            s.lcdLine1 = pad40("RHYTHM EDIT [" + kp.label + "] KEY:" + noteName(s.selectedRhythmKey) + " " + fmt2(paramCursor_ + 1) + "/10");
            s.lcdLine2 = pad40(std::string(kRL[std::clamp(paramCursor_, 0, 9)]) + ": " + v);
            return;
        }

        // ---- PARAMETER EDIT SCREENS ----
        const std::string toneHdr = "T" + std::to_string(activeTone_ + 1) + (t.enabled ? "(ON)" : "(OF)");
        switch (editPage_)
        {
            case EditPage::Common:
            {
                static constexpr const char* kLabels[10] = {
                    "Struct 1&2", "Boost 1&2 ", "Struct 3&4", "Boost 3&4 ", "Patch Lev ",
                    "Patch Pan ", "Octave Shf", "AnalogFeel", "Mono Mode ", "Portamento"
                };
                std::string val;
                switch (paramCursor_)
                {
                    case 0: val = getStructureShortDesc(p.structure12); break;
                    case 1: val = "+" + std::to_string(p.booster12 * 6) + " dB"; break;
                    case 2: val = getStructureShortDesc(p.structure34); break;
                    case 3: val = "+" + std::to_string(p.booster34 * 6) + " dB"; break;
                    case 4: val = fmt3(p.patchLevel); break;
                    case 5: val = fmtSigned(p.patchPan); break;
                    case 6: val = fmtSigned(p.octaveShift); break;
                    case 7: val = fmt3(p.analogFeel); break;
                    case 8: val = p.monoMode ? "MONO" : "POLY"; break;
                    case 9: val = p.portaOn ? "ON" : "OFF"; break;
                }
                s.lcdLine1 = pad40("PATCH COMMON   [" + p.name + "] " + fmt2(paramCursor_ + 1) + "/10");
                s.lcdLine2 = pad40(std::string(kLabels[paramCursor_]) + ": " + val);
                break;
            }

            case EditPage::Effects:
            {
                std::string lbl;
                std::string val;
                switch (paramCursor_)
                {
                    case 0: lbl = "EFX Type  "; val = getEfxTypeName(p.efx.type); break;
                    case 1: lbl = std::string(getEfxParamName(p.efx.type, 0)) + "  "; val = fmt3(p.efx.param1); break;
                    case 2: lbl = std::string(getEfxParamName(p.efx.type, 1)) + "  "; val = fmt3(p.efx.param2); break;
                    case 3: lbl = std::string(getEfxParamName(p.efx.type, 2)) + "  "; val = fmt3(p.efx.param3); break;
                    case 4: lbl = std::string(getEfxParamName(p.efx.type, 3)) + "  "; val = fmt3(p.efx.param4); break;
                    case 5: lbl = "EFX Mix   "; val = fmt3(p.efx.mix); break;
                    case 6: lbl = "EFX->Cho  "; val = fmt3(p.efx.chorusSend); break;
                    case 7: lbl = "EFX->Rev  "; val = fmt3(p.efx.reverbSend); break;
                }
                s.lcdLine1 = pad40("PATCH EFX (" + std::string(sys.efxSwitch ? "ON " : "OFF") + ") " + getEfxTypeName(p.efx.type));
                s.lcdLine2 = pad40(lbl + ": " + val);
                break;
            }

            case EditPage::Control:
            {
                const int slot = std::clamp(paramCursor_ / 3, 0, 3);
                const int field = paramCursor_ % 3;
                const auto& c = t.ctrl[static_cast<size_t>(slot)];
                s.lcdLine1 = pad40("MATRIX CTRL " + toneHdr + " SLOT " + std::to_string(slot + 1) + "/4");
                s.lcdLine2 = pad40(std::string(field == 0 ? ">" : " ") + "SRC:" + getModSourceName(c.src)
                    + (field == 1 ? " >" : "  ") + "DST:" + getModDestName(c.dest)
                    + (field == 2 ? " >" : "  ") + "DEP:" + fmtSigned(c.depth));
                break;
            }

            case EditPage::Wave:
            {
                static constexpr const char* kSlotNames[6] = { "INT ROM", "PCM CRD", "EXP-A  ", "EXP-B  ", "EXP-C  ", "EXP-D  " };
                const auto& w = WaveRom::instance().getWave(t.waveIndex);
                std::string hdrSrc = w.group + " " + fmt3(t.waveIndex + 1) + ":" + w.name;
                if (t.userSampleSlot >= 0)
                {
                    auto b = engine_.getSampleBank(t.userSampleSlot);
                    hdrSrc = std::string(kSlotNames[t.userSampleSlot + 1]) + " " + (b ? b->displayName.substr(0, 12) : "<EMPTY>");
                }
                s.lcdLine1 = pad40("WG WAVE " + toneHdr + " " + hdrSrc);
                static constexpr const char* kL[8] = {
                    "Wave Num", "WaveGain", "FXM Sw  ", "FXM Colr", "FXM Dpth", "Out Bus ", "Src Slot", "SF2 Prog"
                };
                std::string v;
                switch (std::clamp(paramCursor_, 0, 7))
                {
                    case 0: v = fmt3(t.waveIndex + 1) + " " + w.name; break;
                    case 1: v = fmtSigned(t.waveGainDb) + " dB"; break;
                    case 2: v = t.fxmOn ? "ON" : "OFF"; break;
                    case 3: v = "COLOR " + std::to_string(t.fxmColor); break;
                    case 4: v = fmt2(t.fxmDepth); break;
                    case 5: v = (t.outputMode == 0 ? "EFX" : "DRY"); break;
                    case 6: v = kSlotNames[std::clamp(t.userSampleSlot + 1, 0, 5)]; break;
                    case 7:
                    {
                        if (t.userSampleSlot >= 0)
                        {
                            if (auto b = engine_.getSampleBank(t.userSampleSlot); b && !b->programs.empty())
                            {
                                const int pi = std::clamp(t.userSampleProgram, 0, static_cast<int>(b->programs.size()) - 1);
                                v = fmt3(pi + 1) + " " + b->programs[static_cast<size_t>(pi)].name.substr(0, 16);
                                break;
                            }
                        }
                        v = "(NO SF2 LOADED)";
                        break;
                    }
                }
                s.lcdLine2 = pad40(std::string(kL[std::clamp(paramCursor_, 0, 7)]) + ": " + v);
                break;
            }

            case EditPage::Lfo:
            {
                const bool is2 = paramCursor_ >= 6;
                const auto& lf = is2 ? t.lfo2 : t.lfo1;
                s.lcdLine1 = pad40(std::string(is2 ? "LFO 2 " : "LFO 1 ") + toneHdr
                    + " W:" + getLfoWaveName(lf.wave) + " RT:" + fmt3(lf.rate));
                static constexpr const char* kL[10] = {
                    "L1 Wave ", "L1 Rate ", "L1 Pitch", "L1 TVF  ", "L1 TVA  ",
                    "L1 Pan  ", "L2 Wave ", "L2 Rate ", "L2 Pitch", "L2 TVF  "
                };
                std::string v;
                switch (paramCursor_)
                {
                    case 0: v = getLfoWaveName(t.lfo1.wave); break;
                    case 1: v = fmt3(t.lfo1.rate); break;
                    case 2: v = fmtSigned(t.lfo1.pitchDepth); break;
                    case 3: v = fmtSigned(t.lfo1.tvfDepth); break;
                    case 4: v = fmtSigned(t.lfo1.tvaDepth); break;
                    case 5: v = fmtSigned(t.lfo1.panDepth); break;
                    case 6: v = getLfoWaveName(t.lfo2.wave); break;
                    case 7: v = fmt3(t.lfo2.rate); break;
                    case 8: v = fmtSigned(t.lfo2.pitchDepth); break;
                    case 9: v = fmtSigned(t.lfo2.tvfDepth); break;
                }
                s.lcdLine2 = pad40(std::string(kL[paramCursor_]) + ": " + v);
                break;
            }

            case EditPage::Pitch:
            {
                s.lcdLine1 = pad40("WG PITCH " + toneHdr + " CRS:" + fmtSigned(t.coarseTune)
                    + " FIN:" + fmtSigned(t.fineTune));
                static constexpr const char* kL[8] = {
                    "Coarse  ", "Fine    ", "RndPitch", "KeyFolw%", "EnvDepth", "P-Env T1", "P-Env L1", "P-Env T4"
                };
                std::string v;
                switch (paramCursor_)
                {
                    case 0: v = fmtSigned(t.coarseTune) + " st"; break;
                    case 1: v = fmtSigned(t.fineTune) + " ct"; break;
                    case 2: v = fmt2(t.randomPitch); break;
                    case 3: v = std::to_string(t.pitchKeyFollow) + "%"; break;
                    case 4: v = fmtSigned(t.pitchEnvDepth); break;
                    case 5: v = fmt3(t.pitchEnv.t1); break;
                    case 6: v = fmtSigned(t.pitchEnv.l1); break;
                    case 7: v = fmt3(t.pitchEnv.t4); break;
                }
                s.lcdLine2 = pad40(std::string(kL[paramCursor_]) + ": " + v);
                break;
            }

            case EditPage::Tvf:
            {
                s.lcdLine1 = pad40("TVF " + toneHdr + " " + getFilterTypeName(t.filterType)
                    + " CUT:" + fmt3(t.cutoff) + " RES:" + fmt3(t.resonance) + " ENV:" + fmtSigned(t.tvfEnvDepth));
                static constexpr const char* kL[11] = {
                    "FltType ", "Cutoff  ", "Resonanc", "EnvDepth", "VelSens ", "F-Env T1", "F-Env T2", "F-Env L3", "F-Env T4",
                    "VelCurv ", "EnvTmKF "
                };
                std::string v;
                switch (std::clamp(paramCursor_, 0, 10))
                {
                    case 0: v = getFilterTypeName(t.filterType); break;
                    case 1: v = fmt3(t.cutoff); break;
                    case 2: v = fmt3(t.resonance); break;
                    case 3: v = fmtSigned(t.tvfEnvDepth); break;
                    case 4: v = fmtSigned(t.tvfVelSens); break;
                    case 5: v = fmt3(t.tvfEnv.t1); break;
                    case 6: v = fmt3(t.tvfEnv.t2); break;
                    case 7: v = fmt3(t.tvfEnv.l3); break;
                    case 8: v = fmt3(t.tvfEnv.t4); break;
                    case 9: v = "TYPE " + std::to_string(t.tvfVelCurve); break;
                    case 10: v = fmtSigned(t.tvfEnvTimeKf) + "%"; break;
                }
                s.lcdLine2 = pad40(std::string(kL[std::clamp(paramCursor_, 0, 10)]) + ": " + v);
                break;
            }

            case EditPage::Tva:
            {
                s.lcdLine1 = pad40("TVA " + toneHdr + " LEV:" + fmt3(t.level)
                    + " PAN:" + fmtSigned(t.pan) + " C:" + fmt3(t.chorusSend) + " R:" + fmt3(t.reverbSend));
                static constexpr const char* kL[13] = {
                    "Tone Lev", "Tone Pan", "VelSens ", "A-Env T1", "A-Env T2", "A-Env L3", "A-Env T4", "Cho Send", "Rev Send",
                    "VelCurv ", "Bias Pt ", "Bias Lvl", "EnvTmKF "
                };
                std::string v;
                switch (std::clamp(paramCursor_, 0, 12))
                {
                    case 0: v = fmt3(t.level); break;
                    case 1: v = fmtSigned(t.pan); break;
                    case 2: v = fmtSigned(t.tvaVelSens); break;
                    case 3: v = fmt3(t.tvaEnv.t1); break;
                    case 4: v = fmt3(t.tvaEnv.t2); break;
                    case 5: v = fmt3(t.tvaEnv.l3); break;
                    case 6: v = fmt3(t.tvaEnv.t4); break;
                    case 7: v = fmt3(t.chorusSend); break;
                    case 8: v = fmt3(t.reverbSend); break;
                    case 9: v = "TYPE " + std::to_string(t.tvaVelCurve); break;
                    case 10: v = noteName(t.tvaBiasPoint); break;
                    case 11: v = fmtSigned(t.tvaBiasLevel) + "%"; break;
                    case 12: v = fmtSigned(t.tvaEnvTimeKf) + "%"; break;
                }
                s.lcdLine2 = pad40(std::string(kL[std::clamp(paramCursor_, 0, 12)]) + ": " + v);
                break;
            }

            case EditPage::Chorus:
            {
                static constexpr const char* kOut[3] = { "MIX", "REV", "MIX+REV" };
                static constexpr const char* kL[6] = { "ChoLevel", "Cho Rate", "ChoDepth", "PreDelay", "Feedback", "Output  " };
                std::string v;
                switch (paramCursor_)
                {
                    case 0: v = fmt3(p.chorus.level); break;
                    case 1: v = fmt3(p.chorus.rate); break;
                    case 2: v = fmt3(p.chorus.depth); break;
                    case 3: v = fmt3(p.chorus.preDelay); break;
                    case 4: v = fmt3(p.chorus.feedback); break;
                    case 5: v = kOut[std::clamp(p.chorus.output, 0, 2)]; break;
                }
                s.lcdLine1 = pad40("CHORUS (" + std::string(sys.chorusSwitch ? "ON " : "OFF") + ") LV:"
                    + fmt3(p.chorus.level) + " RT:" + fmt3(p.chorus.rate) + " DP:" + fmt3(p.chorus.depth));
                s.lcdLine2 = pad40(std::string(kL[paramCursor_]) + ": " + v);
                break;
            }

            case EditPage::Reverb:
            {
                static constexpr const char* kL[5] = { "Rev Type", "RevLevel", "Rev Time", "HF Damp ", "Feedback" };
                std::string v;
                switch (paramCursor_)
                {
                    case 0: v = getReverbTypeName(p.reverb.type); break;
                    case 1: v = fmt3(p.reverb.level); break;
                    case 2: v = fmt3(p.reverb.time); break;
                    case 3: v = fmt3(p.reverb.hfDamp); break;
                    case 4: v = fmt3(p.reverb.feedback); break;
                }
                s.lcdLine1 = pad40("REVERB (" + std::string(sys.reverbSwitch ? "ON " : "OFF") + ") "
                    + getReverbTypeName(p.reverb.type) + " LV:" + fmt3(p.reverb.level));
                s.lcdLine2 = pad40(std::string(kL[paramCursor_]) + ": " + v);
                break;
            }

            case EditPage::Key:
            {
                static constexpr const char* kL[4] = { "Key Low ", "Key High", "Vel Low ", "Vel High" };
                std::string v;
                switch (paramCursor_)
                {
                    case 0: v = noteName(t.keyLow); break;
                    case 1: v = noteName(t.keyHigh); break;
                    case 2: v = fmt3(t.velLow); break;
                    case 3: v = fmt3(t.velHigh); break;
                }
                s.lcdLine1 = pad40("KEY/VEL RANGE " + toneHdr + " " + noteName(t.keyLow) + "-" + noteName(t.keyHigh));
                s.lcdLine2 = pad40(std::string(kL[paramCursor_]) + ": " + v);
                break;
            }

            case EditPage::Part:
            {
                const auto& pt = engine_.getCurrentPerformance().parts[static_cast<size_t>(activePart_)];
                static constexpr const char* kL[8] = {
                    "Part Num", "MIDI Ch ", "Bank Grp", "PatchNum", "Part Lev", "Part Pan", "Key Low ", "Key High"
                };
                std::string v;
                switch (paramCursor_)
                {
                    case 0: v = fmt2(activePart_ + 1); break;
                    case 1: v = "CH " + fmt2(pt.midiChannel + 1); break;
                    case 2: v = getBankGroupName(pt.bank); break;
                    case 3: v = fmt3(pt.patchNumber + 1); break;
                    case 4: v = fmt3(pt.level); break;
                    case 5: v = fmtSigned(pt.pan); break;
                    case 6: v = noteName(pt.keyLow); break;
                    case 7: v = noteName(pt.keyHigh); break;
                }
                s.lcdLine1 = pad40("PERF PART " + fmt2(activePart_ + 1) + "/16  CH:" + fmt2(pt.midiChannel + 1)
                    + " " + getBankGroupName(pt.bank) + fmt3(pt.patchNumber + 1));
                s.lcdLine2 = pad40(std::string(kL[paramCursor_]) + ": " + v);
                break;
            }

            case EditPage::Midi:
            {
                static constexpr const char* kL[4] = { "Patch Ch", "Bend Up ", "Bend Dn ", "PortaTm " };
                std::string v;
                switch (paramCursor_)
                {
                    case 0: v = (sys.patchMidiCh == 0) ? "OMNI" : ("CH " + fmt2(sys.patchMidiCh)); break;
                    case 1: v = "+" + std::to_string(p.bendUp) + " st"; break;
                    case 2: v = "-" + std::to_string(p.bendDown) + " st"; break;
                    case 3: v = fmt3(p.portaTime); break;
                }
                s.lcdLine1 = pad40("MIDI & PERFORMANCE CONTROLLERS");
                s.lcdLine2 = pad40(std::string(kL[paramCursor_]) + ": " + v);
                break;
            }

            case EditPage::System:
            {
                static constexpr const char* kPrev[3] = { "SINGLE", "CHORD", "PHRASE" };
                static constexpr const char* kL[6] = {
                    "Mst Tune", "KeyShift", "LCD Cntr", "ChipMode", "PrvwMode", "Prvw Key"
                };
                char tuneBuf[16];
                std::snprintf(tuneBuf, sizeof(tuneBuf), "%.1f Hz", sys.masterTuneHz);
                std::string v;
                switch (paramCursor_)
                {
                    case 0: v = tuneBuf; break;
                    case 1: v = fmtSigned(sys.keyShift) + " st"; break;
                    case 2: v = fmt2(sys.lcdContrast) + "/16"; break;
                    case 3: v = sys.vintageDac ? "XP-32k SILICON" : "HI-RES 64-BIT"; break;
                    case 4: v = kPrev[std::clamp(sys.previewMode, 0, 2)]; break;
                    case 5: v = noteName(sys.previewKey); break;
                }
                s.lcdLine1 = pad40("SYSTEM SETUP   [CURSOR/VALUE TO EDIT]");
                s.lcdLine2 = pad40(std::string(kL[paramCursor_]) + ": " + v);
                break;
            }

            case EditPage::Utility:
            {
                static constexpr const char* kUtil[4] = {
                    "1: Patch Initialize",
                    "2: Tone Copy -> Active",
                    "3: Reload Factory Patch",
                    "4: MIDI Panic / All Notes Off"
                };
                s.lcdLine1 = pad40("UTILITY MENU   [VALUE & ENTER]");
                s.lcdLine2 = pad40("> " + std::string(kUtil[utilityAction_]));
                break;
            }

            case EditPage::Write:
                s.lcdLine1 = pad40("WRITE PATCH [" + p.name + "]");
                s.lcdLine2 = pad40("DEST: USER " + fmt3(writeTargetSlot_ + 1) + "  [PRESS ENTER/WRITE]");
                break;

            case EditPage::Info:
                switch (infoPage_)
                {
                    case 0:
                        s.lcdLine1 = pad40("INFO 1/4: VOICES " + fmt2(s.activeVoices) + "/64  MODE:" + getPlayModeName(pm));
                        s.lcdLine2 = pad40(getStructureShortDesc(p.structure12));
                        break;
                    case 1:
                        s.lcdLine1 = pad40("INFO 2/4: EXP SLOTS A:ORC B:VNT");
                        s.lcdLine2 = pad40("          EXP SLOTS C:SES D:TEC");
                        break;
                    case 2:
                        s.lcdLine1 = pad40("INFO 3/4: EFX " + std::string(getEfxTypeName(p.efx.type)));
                        s.lcdLine2 = pad40("CHO:" + fmt3(p.chorus.level) + "  REV:" + getReverbTypeName(p.reverb.type));
                        break;
                    default:
                        s.lcdLine1 = pad40("INFO 4/4: SHIFT+ENTER = ROM PLAY DEMO");
                        s.lcdLine2 = pad40("          PUSH VOLUME = PREVIEW PHRASE");
                        break;
                }
                break;

            default:
                break;
        }
    }
};

} // namespace n1080
