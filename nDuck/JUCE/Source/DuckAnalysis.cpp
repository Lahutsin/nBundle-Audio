#include "DuckAnalysis.h"

namespace NDuck
{
namespace
{
constexpr double kMeterCutoffHz = 1500.0;
constexpr double kSlowSeconds = 3.0;   // running phase estimate
constexpr double kFastSeconds = 0.3;   // correlation meter
constexpr double kScPresentSeconds = 0.5;
constexpr float kScPresentGain = 0.001f; // -60 dB
constexpr double kTiny = 1.0e-12;
constexpr float kKickGateRatio = 0.15f;  // "kick is playing" = low-band envelope above 15 % of its peak
constexpr double kMatchTimeoutFactor = 6.0;

float toDb(double power) noexcept
{
    return static_cast<float>(10.0 * std::log10(juce::jmax(kTiny, power)));
}

float angleOf(double a, double b) noexcept
{
    return static_cast<float>(std::fmod(juce::radiansToDegrees(std::atan2(b, a)) + 360.0, 360.0));
}
} // namespace

void DuckAnalysis::prepare(double newSampleRate)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    slowDecay = std::exp(-1.0 / (kSlowSeconds * sampleRate));
    fastDecay = std::exp(-1.0 / (kFastSeconds * sampleRate));
    // 10 ms: bridges the zero crossings of a 40 Hz kick, but closes quickly after the hit,
    // so bass without kick does not dilute the measurement.
    envelopeRelease = static_cast<float>(std::exp(-1.0 / (0.01 * sampleRate)));
    peakRelease = static_cast<float>(std::exp(-1.0 / (2.0 * sampleRate)));

    constexpr double q = 0.70710678118654752;
    lpMeterTrack.design(dsp::Biquad::Type::lowPass, sampleRate, kMeterCutoffHz, q);
    lpMeterSc = lpMeterTrack;
    hilbert.prepare(sampleRate);
    displayHilbert.prepare(sampleRate);
    designMatchFilters();

    reset();
}

void DuckAnalysis::designMatchFilters() noexcept
{
    // Two Butterworth sections (LR4): identical on both paths, so the filter itself adds
    // no phase difference between kick and bass.
    constexpr double q = 0.70710678118654752;
    for (auto* bank : { &lpMatchTrack, &lpMatchSc })
        for (auto& f : *bank)
            f.design(dsp::Biquad::Type::lowPass, sampleRate, matchHz, q);
}

void DuckAnalysis::reset()
{
    curveScope.reset();
    beatScope.reset();
    fifo.reset();
    stagingCount = 0;

    for (auto* bank : { &lpMatchTrack, &lpMatchSc })
        for (auto& f : *bank)
            f.reset();
    lpMeterTrack.reset();
    lpMeterSc.reset();
    hilbert.reset();
    displayHilbert.reset();
    chainMono.reset();
    chainMonoOn = false; // next setDownstreamChain() redesigns for the current rate
    chainMonoHz = 0.0f;

    kickEnvelope = kickPeak = 0.0f;
    ca = cb = c0 = pTrack = pSc = 0.0;
    sts = stt = sss = 0.0;
    wtt = wss = wg = w = 0.0;
    scPresentHold = 0;
    blockScopeWindow = scopeWindowQn.load();

    sessionTarget = sessionCount = sessionElapsed = 0;
    if (getMatchState() == MatchState::listening)
        matchState.store(static_cast<int>(MatchState::failed));
}

void DuckAnalysis::setDownstreamChain(bool bassMonoOn, float bassMonoHz) noexcept
{
    const bool changed = bassMonoOn != chainMonoOn || (bassMonoOn && std::abs(bassMonoHz - chainMonoHz) > 0.5f);
    if (!changed)
        return;

    chainMonoOn = bassMonoOn;
    chainMonoHz = bassMonoHz;
    chainMono.setFrequency(sampleRate, chainMonoHz);

    // The phase of the track changed: averages from the old chain would point to a wrong angle.
    ca = cb = c0 = pTrack = pSc = 0.0;
}

void DuckAnalysis::setMatchFrequency(float hz) noexcept
{
    hz = juce::jlimit(20.0f, 1000.0f, hz);
    if (std::abs(hz - matchHz) < 0.5f)
        return;

    matchHz = hz;
    designMatchFilters();
    ca = cb = c0 = pTrack = pSc = 0.0;
}

void DuckAnalysis::requestPhaseMatch(double seconds) noexcept
{
    matchProgress.store(0.0f);
    matchState.store(static_cast<int>(MatchState::listening));
    requestedMatchSamples.store(juce::jmax(1, static_cast<int>(seconds * sampleRate)));
}

DuckAnalysis::MatchResult DuckAnalysis::takeMatchResult() noexcept
{
    MatchResult r;
    r.angleDeg = resultAngle.load();
    r.bestCorrelation = resultBest.load();
    r.originalCorrelation = resultOrig.load();
    matchState.store(static_cast<int>(MatchState::idle));
    return r;
}

void DuckAnalysis::push(const Sample& s, bool scActive) noexcept
{
    // Same phase shift as the audio path after the rotator (Bass Mono allpass on the mid).
    const double chained = chainMonoOn ? chainMono.allpass(static_cast<double>(s.raw)) : static_cast<double>(s.raw);

    // Scopes ----------------------------------------------------------------------------
    {
        double re = 0.0, im = 0.0;
        displayHilbert.process(chained, re, im);
        curveScope.push(s.curvePhase, { s.sc,
                                        s.trackGain * static_cast<float>(chained),
                                        s.trackGain * static_cast<float>(re),
                                        s.trackGain * static_cast<float>(im) });
    }

    const double window = blockScopeWindow;
    const double beatPhase = s.scopeQn / window - std::floor(s.scopeQn / window);
    beatScope.push(static_cast<float>(beatPhase), { s.sc, s.pre, s.post, s.gain });

    // Spectrum feed ---------------------------------------------------------------------
    staging.setSample(specSc, stagingCount, s.sc);
    staging.setSample(specPre, stagingCount, s.pre);
    staging.setSample(specPost, stagingCount, s.post);
    if (++stagingCount == kStagingSize)
        flushStaging();

    // Phase statistics --------------------------------------------------------------------
    if (scActive && std::abs(s.sc) > kScPresentGain)
        scPresentHold = static_cast<int>(kScPresentSeconds * sampleRate);
    else if (scPresentHold > 0)
        --scPresentHold;

    double trackLow = chained, scLow = static_cast<double>(s.sc);
    for (auto& f : lpMatchTrack) trackLow = f.process(trackLow);
    for (auto& f : lpMatchSc) scLow = f.process(scLow);

    double re = 0.0, im = 0.0;
    hilbert.process(trackLow, re, im);

    // Only the moments when the kick plays matter for the kick/bass phase relation.
    const float level = static_cast<float>(std::abs(scLow));
    kickEnvelope = level > kickEnvelope ? level : kickEnvelope * envelopeRelease;
    kickPeak = juce::jmax(kickEnvelope, kickPeak * peakRelease);
    const bool kickPlaying = scPresentHold > 0 && kickPeak > 1.0e-4f && kickEnvelope > kKickGateRatio * kickPeak;

    ca *= slowDecay; cb *= slowDecay; c0 *= slowDecay; pTrack *= slowDecay; pSc *= slowDecay;
    if (kickPlaying)
    {
        ca += re * scLow;
        cb += im * scLow;
        c0 += trackLow * scLow;
        pTrack += trackLow * trackLow;
        pSc += scLow * scLow;
    }

    if (sessionTarget > 0)
    {
        ++sessionElapsed;
        if (kickPlaying)
        {
            sa += re * scLow;
            sb += im * scLow;
            s0 += trackLow * scLow;
            sTrack += trackLow * trackLow;
            sSc += scLow * scLow;
            ++sessionCount;
        }
    }

    // Meter and clash (< 1.5 kHz) ----------------------------------------------------------
    const double t = lpMeterTrack.process(s.post);
    const double k = lpMeterSc.process(s.sc);
    sts = sts * fastDecay + t * k;
    stt = stt * fastDecay + t * t;
    sss = sss * fastDecay + k * k;

    const double weight = k * k;
    wtt = wtt * slowDecay + weight * t * t;
    wss = wss * slowDecay + weight * k * k;
    wg = wg * slowDecay + weight * static_cast<double>(s.gain) * s.gain;
    w = w * slowDecay + weight;
}

void DuckAnalysis::endBlock() noexcept
{
    blockScopeWindow = juce::jmax(0.0625, scopeWindowQn.load());

    // Phase Match session ---------------------------------------------------------------------
    if (const int requested = requestedMatchSamples.exchange(0); requested > 0)
    {
        sessionTarget = requested;
        sessionCount = sessionElapsed = 0;
        sa = sb = s0 = sTrack = sSc = 0.0;
    }

    if (sessionTarget > 0)
    {
        matchProgress.store(juce::jlimit(0.0f, 1.0f, static_cast<float>(sessionCount) / static_cast<float>(sessionTarget)));

        if (sessionCount >= sessionTarget)
        {
            const double norm = std::sqrt(juce::jmax(kTiny, sTrack * sSc));
            resultAngle.store(angleOf(sa, sb));
            resultBest.store(static_cast<float>(std::sqrt(sa * sa + sb * sb) / norm));
            resultOrig.store(static_cast<float>(s0 / norm));
            sessionTarget = 0;
            matchState.store(static_cast<int>(MatchState::done));
        }
        else if (sessionElapsed > static_cast<int>(sessionTarget * kMatchTimeoutFactor + 2.0 * sampleRate))
        {
            sessionTarget = 0;
            matchState.store(static_cast<int>(MatchState::failed));
        }
    }

    // Running statistics ------------------------------------------------------------------
    aScPresent.store(scPresentHold > 0);
    const double norm = std::sqrt(juce::jmax(kTiny, pTrack * pSc));
    aBestAngle.store(angleOf(ca, cb));
    aBestCorr.store(static_cast<float>(std::sqrt(ca * ca + cb * cb) / norm));
    aOrigCorr.store(static_cast<float>(c0 / norm));

    aCorr.store(static_cast<float>(juce::jlimit(-1.0, 1.0, sts / std::sqrt(juce::jmax(kTiny, stt * sss)))));
    aTrackVsSc.store(toDb(stt) - toDb(sss));
    aOverlap.store(toDb(wtt) - toDb(wss));
    aDucked.store(w > kTiny ? toDb(wg / w) : 0.0f);
}

DuckAnalysis::PhaseStats DuckAnalysis::getPhaseStats() const noexcept
{
    PhaseStats stats;
    stats.sidechainPresent = aScPresent.load();
    stats.bestAngleDeg = aBestAngle.load();
    stats.bestCorrelation = aBestCorr.load();
    stats.originalCorrelation = aOrigCorr.load();
    stats.correlation = aCorr.load();
    stats.trackVsScDb = aTrackVsSc.load();
    stats.overlapDb = aOverlap.load();
    stats.duckedDb = aDucked.load();
    return stats;
}

void DuckAnalysis::flushStaging() noexcept
{
    const auto scope = fifo.write(stagingCount);

    for (int signal = 0; signal < numSpectrumSignals; ++signal)
    {
        if (scope.blockSize1 > 0)
            fifoBuffer.copyFrom(signal, scope.startIndex1, staging, signal, 0, scope.blockSize1);
        if (scope.blockSize2 > 0)
            fifoBuffer.copyFrom(signal, scope.startIndex2, staging, signal, scope.blockSize1, scope.blockSize2);
    }

    stagingCount = 0;
}

int DuckAnalysis::readSpectrumSamples(float* sc, float* pre, float* post, int maxSamples) noexcept
{
    const int count = juce::jmin(maxSamples, fifo.getNumReady());
    const auto scope = fifo.read(count);
    float* targets[] { sc, pre, post };

    for (int signal = 0; signal < numSpectrumSignals; ++signal)
    {
        if (scope.blockSize1 > 0)
            juce::FloatVectorOperations::copy(targets[signal], fifoBuffer.getReadPointer(signal, scope.startIndex1), scope.blockSize1);
        if (scope.blockSize2 > 0)
            juce::FloatVectorOperations::copy(targets[signal] + scope.blockSize1, fifoBuffer.getReadPointer(signal, scope.startIndex2), scope.blockSize2);
    }

    return count;
}
} // namespace NDuck
