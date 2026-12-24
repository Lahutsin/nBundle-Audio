#include "AlignGroupHub.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace NAlignMix
{
namespace
{
inline double wrapPi(double rad) noexcept
{
    while (rad > nbundle::dsp::kPi)  rad -= nbundle::dsp::kTwoPi;
    while (rad < -nbundle::dsp::kPi) rad += nbundle::dsp::kTwoPi;
    return rad;
}

inline double smoothstep(double edge0, double edge1, double x) noexcept
{
    if (edge1 <= edge0)
        return (x >= edge1) ? 1.0 : 0.0;
    const double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

double bufferRms(const std::vector<float>& v) noexcept
{
    if (v.empty())
        return 0.0;
    double sum = 0.0;
    for (float x : v)
        sum += static_cast<double>(x) * static_cast<double>(x);
    return std::sqrt(sum / static_cast<double>(v.size()));
}

void makeIdentitySpectralIr(std::array<float, kSpectralIrSize>& ir) noexcept
{
    ir.fill(0.0f);
    ir[static_cast<size_t>(kSpectralIrHalf)] = 1.0f;
}
} // namespace

//==============================================================================
// SolverThread
//==============================================================================
void AlignGroupHub::SolverThread::run()
{
    while (!threadShouldExit())
    {
        owner.wakeEvent.wait(60);
        if (threadShouldExit())
            break;

        for (int g = 0; g < params::kGroupCount && !threadShouldExit(); ++g)
        {
            auto& ctrl = owner.groups[static_cast<size_t>(g)];
            const bool pending = ctrl.solvePending.exchange(false, std::memory_order_acq_rel);
            const auto st = static_cast<GroupAlignState>(ctrl.state.load(std::memory_order_relaxed));

            if (pending || st == GroupAlignState::ArmedWaitingForAudio)
            {
                SolveConfig cfg;
                {
                    const juce::SpinLock::ScopedLockType sl(ctrl.msgLock);
                    cfg = ctrl.pendingCfg;
                }
                owner.runGroupSolveInternal(g, cfg, true);
            }
        }
    }
}

//==============================================================================
// AlignGroupHub Lifecycle & Registry
//==============================================================================
AlignGroupHub::AlignGroupHub()
    : solverThread(*this)
{
    fftInR.assign(kFftSize, { 0.0f, 0.0f });
    fftInT.assign(kFftSize, { 0.0f, 0.0f });
    fftOutR.assign(kFftSize, { 0.0f, 0.0f });
    fftOutT.assign(kFftSize, { 0.0f, 0.0f });
    fftProd.assign(kFftSize, { 0.0f, 0.0f });
    fftCorr.assign(kFftSize, { 0.0f, 0.0f });

    solverThread.startThread(juce::Thread::Priority::normal);
}

AlignGroupHub::~AlignGroupHub()
{
    solverThread.signalThreadShouldExit();
    wakeEvent.signal();
    solverThread.stopThread(2500);
}

std::shared_ptr<TrackChannel> AlignGroupHub::registerTrack(int groupIndex, const juce::String& initialName)
{
    std::lock_guard<std::mutex> lock(registryMutex);
    auto ch = std::make_shared<TrackChannel>();
    ch->id = nextTrackId.fetch_add(1, std::memory_order_relaxed);
    const int grp = std::clamp(groupIndex, 0, params::kGroupCount - 1);
    ch->groupIndex.store(grp, std::memory_order_relaxed);
    makeIdentitySpectralIr(ch->solution.spectralIr);

    if (initialName.isNotEmpty())
        ch->setName(initialName);
    else
        ch->setName("Track " + juce::String(static_cast<int>(ch->id)));

    tracks.push_back(ch);
    ensureGroupHasReferenceLocked(grp);
    return ch;
}

void AlignGroupHub::unregisterTrack(uint64_t trackId)
{
    std::lock_guard<std::mutex> lock(registryMutex);
    int affectedGroup = -1;
    tracks.erase(
        std::remove_if(tracks.begin(), tracks.end(),
                       [&](const std::shared_ptr<TrackChannel>& t)
                       {
                           if (t->id == trackId)
                           {
                               affectedGroup = t->groupIndex.load(std::memory_order_relaxed);
                               return true;
                           }
                           return false;
                       }),
        tracks.end());

    if (affectedGroup >= 0)
        ensureGroupHasReferenceLocked(affectedGroup);
}

void AlignGroupHub::setTrackGroup(uint64_t trackId, int newGroupIndex)
{
    std::lock_guard<std::mutex> lock(registryMutex);
    const int dstGrp = std::clamp(newGroupIndex, 0, params::kGroupCount - 1);
    int oldGrp = -1;
    for (auto& t : tracks)
    {
        if (t->id == trackId)
        {
            oldGrp = t->groupIndex.load(std::memory_order_relaxed);
            if (oldGrp == dstGrp)
                return;
            t->groupIndex.store(dstGrp, std::memory_order_relaxed);
            t->isReference.store(false, std::memory_order_relaxed);
            break;
        }
    }
    if (oldGrp >= 0)
        ensureGroupHasReferenceLocked(oldGrp);
    ensureGroupHasReferenceLocked(dstGrp);
}

void AlignGroupHub::setReferenceTrack(int groupIndex, uint64_t trackId)
{
    std::lock_guard<std::mutex> lock(registryMutex);
    const int grp = std::clamp(groupIndex, 0, params::kGroupCount - 1);
    bool found = false;
    for (auto& t : tracks)
    {
        if (t->groupIndex.load(std::memory_order_relaxed) == grp)
        {
            const bool isRef = (t->id == trackId);
            t->isReference.store(isRef, std::memory_order_relaxed);
            if (isRef)
                found = true;
        }
    }
    if (!found)
        ensureGroupHasReferenceLocked(grp);
}

void AlignGroupHub::ensureGroupHasReferenceLocked(int groupIndex)
{
    std::shared_ptr<TrackChannel> firstInGroup;
    bool hasRef = false;
    for (auto& t : tracks)
    {
        if (t->groupIndex.load(std::memory_order_relaxed) == groupIndex)
        {
            if (!firstInGroup)
                firstInGroup = t;
            if (t->isReference.load(std::memory_order_relaxed))
            {
                if (!hasRef)
                    hasRef = true;
                else
                    t->isReference.store(false, std::memory_order_relaxed);
            }
        }
    }
    if (!hasRef && firstInGroup)
        firstInGroup->isReference.store(true, std::memory_order_relaxed);
}

void AlignGroupHub::requestGroupAlign(int groupIndex, const SolveConfig& cfg)
{
    const int grp = std::clamp(groupIndex, 0, params::kGroupCount - 1);
    auto& ctrl = groups[static_cast<size_t>(grp)];
    {
        const juce::SpinLock::ScopedLockType sl(ctrl.msgLock);
        ctrl.pendingCfg = cfg;
        ctrl.statusMsg = "ANALYZING GROUP...";
    }
    ctrl.state.store(static_cast<int>(GroupAlignState::Analyzing), std::memory_order_relaxed);
    ctrl.solvePending.store(true, std::memory_order_release);
    wakeEvent.signal();
}

void AlignGroupHub::cancelGroupAlign(int groupIndex)
{
    const int grp = std::clamp(groupIndex, 0, params::kGroupCount - 1);
    auto& ctrl = groups[static_cast<size_t>(grp)];
    ctrl.solvePending.store(false, std::memory_order_release);
    ctrl.state.store(static_cast<int>(GroupAlignState::Idle), std::memory_order_relaxed);
    const juce::SpinLock::ScopedLockType sl(ctrl.msgLock);
    ctrl.statusMsg = juce::String::fromUTF8("READY \xe2\x80\x94 CLICK ALIGN GROUP");
}

void AlignGroupHub::resetGroup(int groupIndex)
{
    const int grp = std::clamp(groupIndex, 0, params::kGroupCount - 1);
    std::vector<std::shared_ptr<TrackChannel>> members;
    {
        std::lock_guard<std::mutex> lock(registryMutex);
        for (auto& t : tracks)
            if (t->groupIndex.load(std::memory_order_relaxed) == grp)
                members.push_back(t);
    }

    const uint64_t ser = nextSolutionSerial.fetch_add(1, std::memory_order_acq_rel);
    for (auto& m : members)
    {
        const juce::SpinLock::ScopedLockType sl(m->solutionLock);
        m->solution = TrackSolution {};
        makeIdentitySpectralIr(m->solution.spectralIr);
        m->solution.serial = ser;
        m->resetRequested.store(true, std::memory_order_relaxed);
        m->publishedSolutionSerial.store(ser, std::memory_order_release);
    }

    auto& ctrl = groups[static_cast<size_t>(grp)];
    ctrl.state.store(static_cast<int>(GroupAlignState::Idle), std::memory_order_relaxed);
    const juce::SpinLock::ScopedLockType sl(ctrl.msgLock);
    ctrl.statusMsg = "GROUP RESET TO 0.00 ms";
}

bool AlignGroupHub::solveGroupSync(int groupIndex, const SolveConfig& cfg)
{
    return runGroupSolveInternal(std::clamp(groupIndex, 0, params::kGroupCount - 1), cfg, false);
}

GroupStatusSnapshot AlignGroupHub::getGroupStatus(int groupIndex, uint64_t selfTrackId) const
{
    const int grp = std::clamp(groupIndex, 0, params::kGroupCount - 1);
    GroupStatusSnapshot snap;
    snap.groupIndex = grp;
    const auto& ctrl = groups[static_cast<size_t>(grp)];
    snap.state = static_cast<GroupAlignState>(ctrl.state.load(std::memory_order_relaxed));
    {
        const juce::SpinLock::ScopedLockType sl(ctrl.msgLock);
        snap.statusMessage = ctrl.statusMsg;
    }

    std::vector<std::shared_ptr<TrackChannel>> members;
    {
        std::lock_guard<std::mutex> lock(registryMutex);
        for (const auto& t : tracks)
            if (t->groupIndex.load(std::memory_order_relaxed) == grp)
                members.push_back(t);
    }

    snap.memberCount = static_cast<int>(members.size());
    snap.members.reserve(members.size());

    for (const auto& m : members)
    {
        GroupMemberSummary s;
        s.trackId         = m->id;
        s.name            = m->getName();
        s.isReference     = m->isReference.load(std::memory_order_relaxed);
        s.isSelf          = (m->id == selfTrackId);
        s.bypassed        = m->bypassed.load(std::memory_order_relaxed);
        s.levelDb         = m->levelDb.load(std::memory_order_relaxed);
        s.appliedDelayMs  = m->appliedDelayMs.load(std::memory_order_relaxed);
        s.appliedInvert   = m->appliedInvert.load(std::memory_order_relaxed);
        s.appliedPhaseDeg = m->appliedPhaseDeg.load(std::memory_order_relaxed);

        {
            const juce::SpinLock::ScopedLockType sl(m->solutionLock);
            s.corrBefore = m->solution.corrBefore;
            s.corrAfter  = m->solution.corrAfter;
            s.confidence = m->solution.confidence;
            s.aligned    = (m->solution.serial > 0);
        }
        snap.members.push_back(std::move(s));
    }

    // Sort so REF is always at the top, followed by registration order
    std::stable_sort(snap.members.begin(), snap.members.end(),
                     [](const GroupMemberSummary& a, const GroupMemberSummary& b)
                     {
                         if (a.isReference != b.isReference)
                             return a.isReference;
                         return a.trackId < b.trackId;
                     });
    return snap;
}

//==============================================================================
// Signal Processing Helpers for Multi-Track Alignment Solver
//==============================================================================
void AlignGroupHub::applyBandpassFilter(std::vector<float>& data, double sr, float hpfHz, float lpfHz)
{
    nbundle::dsp::Biquad64 hp, lp;
    const bool useHp = hpfHz > 21.0f;
    const bool useLp = lpfHz < 17800.0f;
    if (useHp) hp.setHighpass(sr, static_cast<double>(hpfHz), 0.70710678);
    if (useLp) lp.setLowpass(sr, static_cast<double>(lpfHz), 0.70710678);

    for (float& s : data)
    {
        double x = static_cast<double>(s);
        if (useHp) x = hp.process(x);
        if (useLp) x = lp.process(x);
        s = static_cast<float>(x);
    }
}

void AlignGroupHub::fractionalShiftBuffer(const std::vector<float>& src, std::vector<float>& dst, double delaySamples)
{
    // dst[n] = src[n - delaySamples] (positive delaySamples shifts signal later in time)
    const int n = static_cast<int>(src.size());
    dst.assign(static_cast<size_t>(n), 0.0f);

    for (int i = 0; i < n; ++i)
    {
        const double rp = static_cast<double>(i) - delaySamples;
        const int i0 = static_cast<int>(std::floor(rp));
        if (i0 < 1 || i0 >= n - 2)
            continue;
        const double t = rp - static_cast<double>(i0);
        const double t2 = t * t;
        const double t3 = t2 * t;

        const double xm1 = static_cast<double>(src[static_cast<size_t>(i0 - 1)]);
        const double x0  = static_cast<double>(src[static_cast<size_t>(i0)]);
        const double xp1 = static_cast<double>(src[static_cast<size_t>(i0 + 1)]);
        const double xp2 = static_cast<double>(src[static_cast<size_t>(i0 + 2)]);

        const double y = 0.5 * ((2.0 * x0)
                              + (-xm1 + xp1) * t
                              + (2.0 * xm1 - 5.0 * x0 + 4.0 * xp1 - xp2) * t2
                              + (-xm1 + 3.0 * x0 - 3.0 * xp1 + xp2) * t3);
        dst[static_cast<size_t>(i)] = static_cast<float>(y);
    }
}

void AlignGroupHub::applySecondOrderAllPass(const std::vector<float>& src, std::vector<float>& dst,
                                            double phaseDeg, double phaseFreqHz, double sr)
{
    dst = src;
    const double wrapped = std::fmod(std::max(0.0, phaseDeg), 360.0);
    if (wrapped < 0.5 || wrapped > 359.5)
        return;

    const double phiHalfRad = (wrapped * 0.5) * (nbundle::dsp::kPi / 180.0);
    const double tanHalf = std::tan(std::clamp(phiHalfRad * 0.5, 1.0e-4, nbundle::dsp::kPi * 0.499));
    const double gRef = std::tan(nbundle::dsp::kPi * std::clamp(phaseFreqHz, 30.0, sr * 0.42) / sr);
    const double omegaC = std::clamp(gRef / tanHalf, 1.0e-5, 1.0e3);

    const double g = omegaC;
    const double g2 = g * g;
    const double gOverQ = g / 0.70710678;
    const double denom = 1.0 + gOverQ + g2;
    const double b0 = (1.0 - gOverQ + g2) / denom;
    const double b1 = 2.0 * (g2 - 1.0) / denom;
    const double a1 = b1;
    const double a2 = b0;

    // Two cascaded 2nd-order all-pass stages match NAlignMixProcessor's exact DSP!
    for (int stage = 0; stage < 2; ++stage)
    {
        double z1 = 0.0, z2 = 0.0;
        for (float& s : dst)
        {
            const double x = static_cast<double>(s);
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = x - a2 * y;
            s = static_cast<float>(y);
        }
    }
}

float AlignGroupHub::computePearsonCorr(const std::vector<float>& a, const std::vector<float>& b, int startIdx, int count)
{
    const int n = std::min(static_cast<int>(a.size()), static_cast<int>(b.size()));
    const int s0 = std::clamp(startIdx, 0, n);
    const int s1 = std::clamp(s0 + count, s0, n);
    double sumAB = 0.0, sumA2 = 0.0, sumB2 = 0.0;
    for (int i = s0; i < s1; ++i)
    {
        const double xa = static_cast<double>(a[static_cast<size_t>(i)]);
        const double xb = static_cast<double>(b[static_cast<size_t>(i)]);
        sumAB += xa * xb;
        sumA2 += xa * xa;
        sumB2 += xb * xb;
    }
    const double denom = std::sqrt(sumA2 * sumB2);
    return (denom > 1.0e-12) ? static_cast<float>(std::clamp(sumAB / denom, -1.0, 1.0)) : 0.0f;
}

// Synthesize a 512-tap Unity-Magnitude Spectral Phase-Matching FIR (aligned at center = 256)
void AlignGroupHub::buildSpectralPhaseFir(const std::vector<float>& refWin,
                                          const std::vector<float>& tgtAligned,
                                          double sr,
                                          float focusHpf,
                                          float focusLpf,
                                          float spectralAmtPct,
                                          std::array<float, kSpectralIrSize>& outIr)
{
    makeIdentitySpectralIr(outIr);
    const double amt = std::clamp(static_cast<double>(spectralAmtPct) * 0.01, 0.0, 1.0);
    if (amt < 0.01)
        return;

    constexpr int M = 4096;
    constexpr int bins = M / 2 + 1;
    std::vector<float> hann(M);
    for (int i = 0; i < M; ++i)
        hann[static_cast<size_t>(i)] = 0.5f * (1.0f - std::cos(static_cast<float>(nbundle::dsp::kTwoPi * i / (M - 1))));

    std::vector<double> srr(bins, 0.0), stt(bins, 0.0);
    std::vector<std::complex<double>> str(bins, { 0.0, 0.0 });
    std::vector<std::complex<float>> inR(M), inT(M), spR(M), spT(M);

    const int nTotal = std::min(static_cast<int>(refWin.size()), static_cast<int>(tgtAligned.size()));
    const int hop = M / 2;
    const int startMargin = 2048;
    const int endMargin = nTotal - 2048 - M;
    int frames = 0;

    for (int pos = startMargin; pos <= endMargin; pos += hop)
    {
        for (int i = 0; i < M; ++i)
        {
            const float w = hann[static_cast<size_t>(i)];
            inR[static_cast<size_t>(i)] = { refWin[static_cast<size_t>(pos + i)] * w, 0.0f };
            inT[static_cast<size_t>(i)] = { tgtAligned[static_cast<size_t>(pos + i)] * w, 0.0f };
        }
        specFft.perform(inR.data(), spR.data(), false);
        specFft.perform(inT.data(), spT.data(), false);

        for (int k = 0; k < bins; ++k)
        {
            const auto ks = static_cast<size_t>(k);
            const std::complex<double> R(spR[ks].real(), spR[ks].imag());
            const std::complex<double> T(spT[ks].real(), spT[ks].imag());
            srr[ks] += std::norm(R);
            stt[ks] += std::norm(T);
            str[ks] += T * std::conj(R); // phase(T) - phase(R)
        }
        ++frames;
    }

    if (frames <= 0)
        return;

    // Synthesize 512-tap FIR on 1024-pt oversampled grid
    constexpr int synthN = kSpectralIrSize * 2; // 1024
    constexpr int synthHalf = synthN / 2;       // 512
    std::vector<double> phiMeas(synthHalf + 1, 0.0);
    std::vector<double> cohGrid(synthHalf + 1, 0.0);

    for (int k = 1; k < synthHalf; ++k)
    {
        const double freq = static_cast<double>(k) * sr / static_cast<double>(synthN);
        const int mBin = std::clamp(static_cast<int>(std::round(freq * static_cast<double>(M) / sr)), 1, bins - 2);

        // 1/4-octave complex smoothing around mBin for clean, low-ringing live mic phase
        const int bLo = std::max(1, static_cast<int>(std::floor(mBin * 0.91)));
        const int bHi = std::min(bins - 2, static_cast<int>(std::ceil(mBin * 1.10)));
        double re = 0.0, im = 0.0, cSum = 0.0;
        int cnt = 0;
        for (int j = bLo; j <= bHi; ++j)
        {
            const auto js = static_cast<size_t>(j);
            const double den = srr[js] * stt[js];
            const double coh = (den > 1.0e-18) ? std::clamp(std::norm(str[js]) / den, 0.0, 1.0) : 0.0;
            const double mag = std::abs(str[js]);
            if (mag > 1.0e-12)
            {
                re += (str[js].real() / mag) * coh;
                im += (str[js].imag() / mag) * coh;
            }
            cSum += coh;
            ++cnt;
        }
        phiMeas[static_cast<size_t>(k)] = std::atan2(im, re);
        cohGrid[static_cast<size_t>(k)] = (cnt > 0) ? (cSum / static_cast<double>(cnt)) : 0.0;
    }

    // Top-down unwrap & group-delay limited integration (up to 7.5 ms -> fits cleanly inside 1024 taps!)
    const int anchor = std::clamp(static_cast<int>(std::round(4000.0 * synthN / sr)), 4, synthHalf - 2);
    std::vector<double> unwrapped(synthHalf + 1, 0.0);
    unwrapped[static_cast<size_t>(anchor)] = phiMeas[static_cast<size_t>(anchor)];
    for (int k = anchor - 1; k >= 1; --k)
        unwrapped[static_cast<size_t>(k)] = unwrapped[static_cast<size_t>(k + 1)] + wrapPi(phiMeas[static_cast<size_t>(k)] - phiMeas[static_cast<size_t>(k + 1)]);
    for (int k = anchor + 1; k < synthHalf; ++k)
        unwrapped[static_cast<size_t>(k)] = unwrapped[static_cast<size_t>(k - 1)] + wrapPi(phiMeas[static_cast<size_t>(k)] - phiMeas[static_cast<size_t>(k - 1)]);

    const double dOmega = nbundle::dsp::kTwoPi * sr / static_cast<double>(synthN);
    // Clamp group delay relative to FIR half-length so 96/192 kHz never truncates phase impulse
    const double maxGdSec = std::min(0.0075, 0.40 * static_cast<double>(kSpectralIrHalf) / sr);
    auto weightAt = [&](int k) -> double
    {
        const double freq = static_cast<double>(k) * sr / static_cast<double>(synthN);
        const double wCoh = smoothstep(0.25, 0.65, cohGrid[static_cast<size_t>(k)]);
        const double wLo  = smoothstep(static_cast<double>(focusHpf) * 0.7, static_cast<double>(focusHpf) * 1.4, freq);
        const double wHi  = 1.0 - smoothstep(static_cast<double>(focusLpf) * 0.75, static_cast<double>(focusLpf) * 1.25, freq);
        return amt * wCoh * wLo * wHi;
    };

    std::vector<double> corrPhi(synthHalf + 1, 0.0);
    // Keep anchor polarity integral (full +/-pi or 0) while scaling dispersion by spectralAmt,
    // so partial spectralAmt (e.g. 75%) never leaves a 135-degree half-inversion!
    const double anchorBasePol = std::round(unwrapped[static_cast<size_t>(anchor)] / nbundle::dsp::kPi) * nbundle::dsp::kPi;
    const double anchorResidual = unwrapped[static_cast<size_t>(anchor)] - anchorBasePol;
    corrPhi[static_cast<size_t>(anchor)] = -anchorBasePol - weightAt(anchor) * anchorResidual;
    for (int k = anchor - 1; k >= 1; --k)
    {
        const double dPhi = unwrapped[static_cast<size_t>(k + 1)] - unwrapped[static_cast<size_t>(k)];
        const double gd = (0.5 * (weightAt(k) + weightAt(k + 1)) * dPhi) / dOmega;
        const double gdLim = maxGdSec * std::tanh(gd / maxGdSec);
        corrPhi[static_cast<size_t>(k)] = corrPhi[static_cast<size_t>(k + 1)] + gdLim * dOmega;
    }
    for (int k = anchor + 1; k < synthHalf; ++k)
    {
        const double dPhi = unwrapped[static_cast<size_t>(k)] - unwrapped[static_cast<size_t>(k - 1)];
        const double gd = (0.5 * (weightAt(k) + weightAt(k - 1)) * dPhi) / dOmega;
        const double gdLim = maxGdSec * std::tanh(gd / maxGdSec);
        corrPhi[static_cast<size_t>(k)] = corrPhi[static_cast<size_t>(k - 1)] - gdLim * dOmega;
    }

    const double dcTarget  = std::round(corrPhi[1] / nbundle::dsp::kPi) * nbundle::dsp::kPi;
    const double nyqTarget = std::round(corrPhi[synthHalf - 1] / nbundle::dsp::kPi) * nbundle::dsp::kPi;

    std::vector<std::complex<float>> spec(synthN, { 1.0f, 0.0f });
    std::vector<std::complex<float>> timeOut(synthN);
    spec[0] = { static_cast<float>(std::cos(dcTarget)), 0.0f };
    spec[synthHalf] = { static_cast<float>(std::cos(nyqTarget)), 0.0f };
    for (int k = 1; k < synthHalf; ++k)
    {
        const double ph = corrPhi[static_cast<size_t>(k)];
        const std::complex<float> val(static_cast<float>(std::cos(ph)), static_cast<float>(std::sin(ph)));
        spec[static_cast<size_t>(k)] = val;
        spec[static_cast<size_t>(synthN - k)] = std::conj(val);
    }

    firFft.perform(spec.data(), timeOut.data(), true);

    double sumSq = 0.0;
    constexpr int taper = 48;
    for (int n = 0; n < kSpectralIrSize; ++n)
    {
        const int rel = n - kSpectralIrHalf;
        const int srcIdx = (rel >= 0) ? rel : (synthN + rel);
        double w = 1.0;
        if (n < taper)
            w = 0.5 * (1.0 - std::cos(nbundle::dsp::kPi * static_cast<double>(n) / static_cast<double>(taper)));
        else if (n >= kSpectralIrSize - taper)
            w = 0.5 * (1.0 - std::cos(nbundle::dsp::kPi * static_cast<double>(kSpectralIrSize - 1 - n) / static_cast<double>(taper)));
        const float v = static_cast<float>(static_cast<double>(timeOut[static_cast<size_t>(srcIdx)].real()) * w);
        outIr[static_cast<size_t>(n)] = v;
        sumSq += static_cast<double>(v) * static_cast<double>(v);
    }

    const float norm = (sumSq > 1.0e-9) ? static_cast<float>(1.0 / std::sqrt(sumSq)) : 1.0f;
    for (float& v : outIr)
        v *= norm;
}

//==============================================================================
// Core Multi-Track Group Alignment Solver
//==============================================================================
bool AlignGroupHub::runGroupSolveInternal(int groupIndex, const SolveConfig& cfg, bool allowArming)
{
    std::lock_guard<std::mutex> solveLock(solverMutex);
    auto& ctrl = groups[static_cast<size_t>(groupIndex)];

    std::vector<std::shared_ptr<TrackChannel>> members;
    std::shared_ptr<TrackChannel> refTrack;
    {
        std::lock_guard<std::mutex> lock(registryMutex);
        ensureGroupHasReferenceLocked(groupIndex);
        for (auto& t : tracks)
        {
            if (t->groupIndex.load(std::memory_order_relaxed) == groupIndex)
            {
                members.push_back(t);
                if (t->isReference.load(std::memory_order_relaxed))
                    refTrack = t;
            }
        }
    }

    if (!refTrack || members.size() < 2)
    {
        ctrl.state.store(static_cast<int>(GroupAlignState::Idle), std::memory_order_relaxed);
        const juce::SpinLock::ScopedLockType sl(ctrl.msgLock);
        ctrl.statusMsg = members.empty()
            ? "NO TRACKS IN GROUP"
            : "ADD nAlignMix TO AT LEAST 2 TRACKS IN THIS GROUP";
        return false;
    }

    const double sr = std::max(8000.0, refTrack->sampleRate.load(std::memory_order_relaxed));

    // Read REF window first to check signal presence & time anchor
    std::vector<float> refRaw;
    uint64_t refWp = 0;
    int64_t refEndTime = 0;
    bool refHasTime = false;
    const bool refReadOk = refTrack->readWindow(refRaw, kWinSamples, refWp, refEndTime, refHasTime, 0);
    const double refRms = refReadOk ? bufferRms(refRaw) : 0.0;

    if (!refReadOk || refRms < 1.5e-3) // < -56 dBFS -> wait for playback!
    {
        if (allowArming)
        {
            ctrl.state.store(static_cast<int>(GroupAlignState::ArmedWaitingForAudio), std::memory_order_relaxed);
            const juce::SpinLock::ScopedLockType sl(ctrl.msgLock);
            ctrl.statusMsg = juce::String::fromUTF8("ARMED \xe2\x80\x94 PRESS PLAY IN DAW TO AUTO-ALIGN GROUP");
        }
        return false;
    }

    // Prepare filtered REF & FFT(REF)
    std::vector<float> refFilt = refRaw;
    applyBandpassFilter(refFilt, sr, cfg.focusHpf, cfg.focusLpf);

    std::fill(fftInR.begin(), fftInR.end(), std::complex<float>(0.0f, 0.0f));
    for (int i = 0; i < kWinSamples; ++i)
    {
        const float w = 0.5f * (1.0f - std::cos(static_cast<float>(nbundle::dsp::kTwoPi * i / (kWinSamples - 1))));
        fftInR[static_cast<size_t>(i)] = { refFilt[static_cast<size_t>(i)] * w, 0.0f };
    }
    corrFft.perform(fftInR.data(), fftOutR.data(), false);

    // Find loudest transient center in REF for clean waveform snapshot & fast phase search
    int peakRefIdx = kWinSamples / 2;
    float peakRefAbs = 0.0f;
    for (int i = 4096; i < kWinSamples - 4096; ++i)
    {
        const float a = std::abs(refRaw[static_cast<size_t>(i)]);
        if (a > peakRefAbs)
        {
            peakRefAbs = a;
            peakRefIdx = i;
        }
    }

    const int maxLag = std::min(kFftSize / 2 - 64, static_cast<int>(std::round(0.025 * sr))); // +/- 25 ms

    struct RawSolveItem
    {
        std::shared_ptr<TrackChannel> track;
        bool isRef { false };
        double delaySamples { 0.0 };
        bool invert { false };
        float phaseDeg { 0.0f };
        float phaseFreq { 220.0f };
        float corrBefore { 0.0f };
        float corrAfter { 0.0f };
        float confidence { 0.0f };
        bool hasSpectralIr { false };
        std::array<float, kSpectralIrSize> spectralIr {};
        std::array<float, kCorrCurvePoints> corrCurve {};
        std::array<float, kWaveSnapshotSize> refWave {};
        std::array<float, kWaveSnapshotSize> tgtWave {};
    };

    std::vector<RawSolveItem> solved;
    solved.reserve(members.size());

    double minGroupDelaySamples = 0.0;

    for (auto& m : members)
    {
        if (allowArming && solverThread.threadShouldExit())
            return false;

        RawSolveItem item;
        item.track = m;
        item.isRef = (m->id == refTrack->id);
        makeIdentitySpectralIr(item.spectralIr);

        if (item.isRef)
        {
            item.corrBefore = 1.0f;
            item.corrAfter  = 1.0f;
            item.confidence = 1.0f;
            item.corrCurve[kCorrCurvePoints / 2] = 1.0f;
            for (int i = 0; i < kWaveSnapshotSize; ++i)
            {
                const int idx = std::clamp(peakRefIdx - kWaveSnapshotSize / 2 + i, 0, kWinSamples - 1);
                item.refWave[static_cast<size_t>(i)] = refRaw[static_cast<size_t>(idx)];
                item.tgtWave[static_cast<size_t>(i)] = refRaw[static_cast<size_t>(idx)];
            }
            solved.push_back(std::move(item));
            continue;
        }

        // Read TARGET aligned to REF's DAW timeline (if both have valid PlayHead timestamps!)
        std::vector<float> tgtRaw;
        uint64_t tgtWp = 0;
        int64_t tgtEndTime = 0;
        bool tgtHasTime = false;
        if (!m->readWindow(tgtRaw, kWinSamples, tgtWp, tgtEndTime, tgtHasTime, 0))
        {
            solved.push_back(std::move(item));
            continue;
        }

        int64_t timelineDiff = 0;
        if (refHasTime && tgtHasTime)
        {
            // If tgt buffer is ahead of ref buffer in DAW timeline, shift read back to match refEndTime
            const int64_t diff = tgtEndTime - refEndTime;
            if (diff > 0 && diff < static_cast<int64_t>(TrackChannel::kRingSize - kWinSamples - 1024))
            {
                m->readWindow(tgtRaw, kWinSamples, tgtWp, tgtEndTime, tgtHasTime, diff);
            }
            else if (diff < 0 && (-diff) < maxLag)
            {
                // Target trails ref by a few blocks in parallel DAW execution: account for exact offset!
                timelineDiff = diff;
            }
        }

        const double tgtRms = bufferRms(tgtRaw);
        if (tgtRms < 1.0e-3)
        {
            solved.push_back(std::move(item));
            continue;
        }

        // Filter TARGET and compute Weighted GCC-PHAT
        std::vector<float> tgtFilt = tgtRaw;
        applyBandpassFilter(tgtFilt, sr, cfg.focusHpf, cfg.focusLpf);

        std::fill(fftInT.begin(), fftInT.end(), std::complex<float>(0.0f, 0.0f));
        for (int i = 0; i < kWinSamples; ++i)
        {
            const float w = 0.5f * (1.0f - std::cos(static_cast<float>(nbundle::dsp::kTwoPi * i / (kWinSamples - 1))));
            fftInT[static_cast<size_t>(i)] = { tgtFilt[static_cast<size_t>(i)] * w, 0.0f };
        }
        corrFft.perform(fftInT.data(), fftOutT.data(), false);

        double meanMag = 0.0;
        for (int k = 0; k < kFftSize / 2; ++k)
        {
            const auto ks = static_cast<size_t>(k);
            fftProd[ks] = fftOutT[ks] * std::conj(fftOutR[ks]);
            meanMag += static_cast<double>(std::abs(fftProd[ks]));
        }
        const float reg = static_cast<float>(0.025 * (meanMag / static_cast<double>(kFftSize / 2)) + 1.0e-12);

        for (int k = 0; k < kFftSize; ++k)
        {
            const auto ks = static_cast<size_t>(k);
            const auto p = fftOutT[ks] * std::conj(fftOutR[ks]);
            fftProd[ks] = p / (std::abs(p) + reg);
        }
        corrFft.perform(fftProd.data(), fftCorr.data(), true);

        // Search best lag in [-maxLag .. +maxLag]
        int bestLag = 0;
        float bestVal = 0.0f;
        float bestAbs = 0.0f;
        double sidelobeSumSq = 0.0;
        int sidelobeCount = 0;

        auto corrAtLag = [&](int lag) -> float
        {
            const int idx = (lag >= 0) ? lag : (kFftSize + lag);
            return fftCorr[static_cast<size_t>(idx)].real();
        };

        for (int lag = -maxLag; lag <= maxLag; ++lag)
        {
            const float v = corrAtLag(lag);
            const float a = std::abs(v);
            if (a > bestAbs)
            {
                bestAbs = a;
                bestVal = v;
                bestLag = lag;
            }
        }

        // Compute Peak-to-Sidelobe confidence (excluding +/- 16 samples around main peak)
        for (int lag = -maxLag; lag <= maxLag; ++lag)
        {
            if (std::abs(lag - bestLag) > 16)
            {
                const double v = static_cast<double>(corrAtLag(lag));
                sidelobeSumSq += v * v;
                ++sidelobeCount;
            }
        }
        const double sidelobeRms = (sidelobeCount > 0) ? std::sqrt(sidelobeSumSq / static_cast<double>(sidelobeCount)) : 1.0e-9;
        const double psr = static_cast<double>(bestAbs) / std::max(1.0e-9, sidelobeRms);
        item.confidence = static_cast<float>(smoothstep(3.5, 14.0, psr));

        // Sample correlation curve (-25 ms .. +25 ms) for OLED display
        const float normScale = (bestAbs > 1.0e-9f) ? (1.0f / bestAbs) : 1.0f;
        for (int i = 0; i < kCorrCurvePoints; ++i)
        {
            const double norm = static_cast<double>(i) / static_cast<double>(kCorrCurvePoints - 1);
            const double lagMs = -25.0 + norm * 50.0;
            // Display lag in terms of APPLIED delay (-lag):
            const int lagSmpl = std::clamp(static_cast<int>(std::round(-lagMs * 0.001 * sr)), -maxLag, maxLag);
            item.corrCurve[static_cast<size_t>(i)] = std::clamp(corrAtLag(lagSmpl) * normScale, -1.0f, 1.0f);
        }

        // Parabolic sub-sample peak interpolation
        double fracOffset = 0.0;
        if (bestLag > -maxLag && bestLag < maxLag)
        {
            const double ym = static_cast<double>(corrAtLag(bestLag - 1));
            const double y0 = static_cast<double>(corrAtLag(bestLag));
            const double yp = static_cast<double>(corrAtLag(bestLag + 1));
            const double denom = (ym - 2.0 * y0 + yp);
            if (std::abs(denom) > 1.0e-12)
                fracOffset = std::clamp(0.5 * (ym - yp) / denom, -0.5, 0.5);
        }

        const double detectedLagSamples = static_cast<double>(bestLag) + fracOffset - static_cast<double>(timelineDiff);
        item.corrBefore = computePearsonCorr(refFilt, tgtFilt, 2048, kWinSamples - 4096);

        if (item.confidence >= 0.15f)
        {
            item.delaySamples = std::clamp(-detectedLagSamples, -static_cast<double>(maxLag), static_cast<double>(maxLag));
            item.invert = (bestVal < 0.0f);

            // Produce time + polarity aligned target for phase optimization & post-correlation check
            std::vector<float> tgtAlignedRaw;
            fractionalShiftBuffer(tgtRaw, tgtAlignedRaw, item.delaySamples);
            if (item.invert)
                for (float& s : tgtAlignedRaw) s = -s;

            std::vector<float> tgtAlignedFilt = tgtAlignedRaw;
            applyBandpassFilter(tgtAlignedFilt, sr, cfg.focusHpf, cfg.focusLpf);

            float bestCorr = computePearsonCorr(refFilt, tgtAlignedFilt, 2048, kWinSamples - 4096);
            item.corrAfter = bestCorr;

            // Optional 2nd-order All-Pass + Polarity joint phase optimization (TIME + PHASE mode)
            if (cfg.alignMode == 1)
            {
                const int subStart = std::clamp(peakRefIdx - 2048, 2048, kWinSamples - 6144);
                constexpr int subLen = 4096;
                std::vector<float> subRef(refFilt.begin() + subStart, refFilt.begin() + subStart + subLen);
                std::vector<float> subTgt(tgtAlignedFilt.begin() + subStart, tgtAlignedFilt.begin() + subStart + subLen);
                std::vector<float> testBuf;

                const float baseSubCorr = computePearsonCorr(subRef, subTgt, 128, subLen - 256);
                float bestSubCorr = baseSubCorr;
                float bestDeg = 0.0f;
                float bestFreq = 220.0f;
                bool bestFlip = false;

                constexpr std::array<float, 6> freqs { 80.0f, 140.0f, 220.0f, 380.0f, 700.0f, 1300.0f };
                for (float f : freqs)
                {
                    for (int deg = 0; deg < 360; deg += 30)
                    {
                        applySecondOrderAllPass(subTgt, testBuf, static_cast<double>(deg), static_cast<double>(f), sr);
                        const float c = computePearsonCorr(subRef, testBuf, 128, subLen - 256);
                        if (c > bestSubCorr)
                        {
                            bestSubCorr = c;
                            bestDeg = static_cast<float>(deg);
                            bestFreq = f;
                            bestFlip = false;
                        }
                        if (-c > bestSubCorr)
                        {
                            bestSubCorr = -c;
                            bestDeg = static_cast<float>(deg);
                            bestFreq = f;
                            bestFlip = true;
                        }
                    }
                }

                // Local fine refinement (+/- 25 deg in 5 deg steps)
                if (bestSubCorr > baseSubCorr + 0.015f)
                {
                    const float coarseDeg = bestDeg;
                    for (int delta = -25; delta <= 25; delta += 5)
                    {
                        const double d = std::fmod(static_cast<double>(coarseDeg + delta) + 360.0, 360.0);
                        applySecondOrderAllPass(subTgt, testBuf, d, static_cast<double>(bestFreq), sr);
                        const float c = computePearsonCorr(subRef, testBuf, 128, subLen - 256);
                        const float signedC = bestFlip ? -c : c;
                        if (signedC > bestSubCorr)
                        {
                            bestSubCorr = signedC;
                            bestDeg = static_cast<float>(d);
                        }
                    }
                    item.phaseDeg = bestDeg;
                    item.phaseFreq = bestFreq;
                    if (bestFlip)
                    {
                        item.invert = !item.invert;
                        for (float& s : tgtAlignedRaw)  s = -s;
                        for (float& s : tgtAlignedFilt) s = -s;
                    }

                    applySecondOrderAllPass(tgtAlignedFilt, testBuf, static_cast<double>(bestDeg), static_cast<double>(bestFreq), sr);
                    item.corrAfter = computePearsonCorr(refFilt, testBuf, 2048, kWinSamples - 4096);
                }
            }
            else if (cfg.alignMode == 2) // SPECTRAL mode: 1024-tap Unity-Magnitude All-Pass FIR
            {
                buildSpectralPhaseFir(refRaw, tgtAlignedRaw, sr, cfg.focusHpf, cfg.focusLpf, cfg.spectralAmt, item.spectralIr);
                item.hasSpectralIr = true;

                // Fast O(N log N) FFT linear convolution to evaluate post-spectral correlation
                std::fill(fftInT.begin(), fftInT.end(), std::complex<float>(0.0f, 0.0f));
                std::fill(fftProd.begin(), fftProd.end(), std::complex<float>(0.0f, 0.0f));
                for (int i = 0; i < kWinSamples; ++i)
                    fftInT[static_cast<size_t>(i)] = { tgtAlignedFilt[static_cast<size_t>(i)], 0.0f };
                for (int k = 0; k < kSpectralIrSize; ++k)
                    fftProd[static_cast<size_t>(k)] = { item.spectralIr[static_cast<size_t>(k)], 0.0f };

                corrFft.perform(fftInT.data(), fftOutT.data(), false);
                corrFft.perform(fftProd.data(), fftCorr.data(), false);
                for (int k = 0; k < kFftSize; ++k)
                    fftProd[static_cast<size_t>(k)] = fftOutT[static_cast<size_t>(k)] * fftCorr[static_cast<size_t>(k)];
                corrFft.perform(fftProd.data(), fftCorr.data(), true);

                std::vector<float> specOut(kWinSamples, 0.0f);
                for (int i = kSpectralIrHalf; i < kWinSamples - kSpectralIrHalf; ++i)
                    specOut[static_cast<size_t>(i)] = fftCorr[static_cast<size_t>(i + kSpectralIrHalf)].real();
                item.corrAfter = computePearsonCorr(refFilt, specOut, 2048, kWinSamples - 4096);
            }

            // Capture aligned waveform snapshot around loudest transient
            for (int i = 0; i < kWaveSnapshotSize; ++i)
            {
                const int idx = std::clamp(peakRefIdx - kWaveSnapshotSize / 2 + i, 0, kWinSamples - 1);
                item.refWave[static_cast<size_t>(i)] = refRaw[static_cast<size_t>(idx)];
                item.tgtWave[static_cast<size_t>(i)] = tgtAlignedRaw[static_cast<size_t>(idx)];
            }

            minGroupDelaySamples = std::min(minGroupDelaySamples, item.delaySamples);
        }
        else
        {
            item.corrAfter = item.corrBefore;
        }

        solved.push_back(std::move(item));
    }

    // In ZERO LAT mode, shift entire group by -minGroupDelaySamples so ALL delays are >= 0 (zero PDC!)
    const double zeroLatShift = (!cfg.pdcMode && minGroupDelaySamples < 0.0) ? (-minGroupDelaySamples) : 0.0;

    // Publish solutions to every member in the group atomically
    const uint64_t ser = nextSolutionSerial.fetch_add(1, std::memory_order_acq_rel);
    int alignedCount = 0;
    for (auto& item : solved)
    {
        const double finalSamples = std::clamp(item.delaySamples + zeroLatShift,
                                               cfg.pdcMode ? -static_cast<double>(maxLag) : 0.0,
                                               static_cast<double>(maxLag));
        const double totalMs = (finalSamples / sr) * 1000.0;
        const double coarseMs = std::clamp(std::round(totalMs * 100.0) * 0.01, -25.0, 25.0);
        const double residualSamples = std::clamp(finalSamples - coarseMs * (sr * 0.001), -50.0, 50.0);

        {
            const juce::SpinLock::ScopedLockType sl(item.track->solutionLock);
            auto& dst = item.track->solution;
            dst.delayMs       = static_cast<float>(coarseMs);
            dst.fineSamples   = static_cast<float>(residualSamples);
            dst.invert        = item.invert;
            dst.phaseDeg      = item.phaseDeg;
            dst.phaseFreq     = item.phaseFreq;
            dst.corrBefore    = item.corrBefore;
            dst.corrAfter     = item.corrAfter;
            dst.confidence    = item.confidence;
            dst.hasSpectralIr = item.hasSpectralIr;
            dst.spectralIr    = item.spectralIr;
            dst.corrCurve     = item.corrCurve;
            dst.refWave       = item.refWave;
            dst.tgtWave       = item.tgtWave;
            dst.serial        = ser;
        }
        item.track->resetRequested.store(false, std::memory_order_relaxed);
        item.track->publishedSolutionSerial.store(ser, std::memory_order_release);
        if (item.confidence >= 0.15f)
            ++alignedCount;
    }

    ctrl.state.store(static_cast<int>(GroupAlignState::Aligned), std::memory_order_relaxed);
    {
        const juce::SpinLock::ScopedLockType sl(ctrl.msgLock);
        ctrl.statusMsg = "GROUP ALIGNED (" + juce::String(alignedCount) + "/" + juce::String(static_cast<int>(solved.size()))
                       + " TRACKS LOCKED TO " + refTrack->getName().toUpperCase() + ")";
    }
    return true;
}

} // namespace NAlignMix
