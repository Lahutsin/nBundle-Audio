#include "MixBusHub.h"
#include "AnalyticalPhaseEngine.h"
#include "NBundleDsp.h"
#include <map>
#include <numeric>

namespace NMix
{
namespace
{
// Store only the participating tracks. Redo recalls the exact result even if
// playback has added more frames to the scan or a track has since been removed.
struct MixEdit final : juce::UndoableAction
{
    struct Item
    {
        std::weak_ptr<MixTrackSlot> slot;
        TrackControlState before, after;
        int previousRole {}, nextRole {};
    };
    explicit MixEdit(MixBusHub& owner) : hub(owner) {}
    MixBusHub& hub;
    std::vector<Item> items;
    bool first { true };

    bool recall(bool after)
    {
        for (const auto& item : items)
        {
            const auto s = item.slot.lock();
            if (!s || !s->active.load() || s->isMaster.load()) continue;
            s->automaticRole.store(after ? item.nextRole : item.previousRole);
            hub.sendTrackCommand(s->id, after ? item.after : item.before);
        }
        hub.setStatus(after ? "AUTO MIX RESTORED" : "AUTO MIX UNDONE");
        return true;
    }

    bool perform() override
    {
        if (!first) return recall(true);
        first = false;
        return true;
    }
    bool undo() override { return recall(false); }
    int getSizeInUnits() override { return static_cast<int>(items.size()) * 2; }
};

struct Channel
{
    std::shared_ptr<MixTrackSlot> slot;
    TrackControlState state;
    SongScan scan;
    TrackRole role {};
    RoleStageTemplate preset {};
    BandPower power {};
    float prior {}, gain {}, peakLimit {}, peakMargin {};
    double overlap {}, masking {};
    double exposure { 1.0 };
};

TrackRole detectRole(const Channel& ch)
{
    if (ch.state.trackRole != 0) return static_cast<TrackRole>(ch.state.trackRole);
    {
        std::lock_guard<std::mutex> lock(ch.slot->stateMutex);
        const auto role = classifyRoleFromName(ch.slot->trackName);
        if (role != TrackRole::Auto) return role;
    }
    const auto& scan = ch.scan;
    double total = 0, bass = 0, centroid = 0;
    for (int b = 0; b < kSpecBands; ++b)
    {
        total += scan.spectrum[b];
        centroid += scan.spectrum[b] * kBandCentersHz[b];
        if (kBandCentersHz[b] <= 140) bass += scan.spectrum[b];
    }
    if (total < 1.0e-10) return TrackRole::Auto;
    const float crest = scan.peakDb() - scan.rmsDb();
    const float range = scan.levelAt(0.9) - scan.levelAt(0.25);
    if (bass / total > 0.45)
        return crest > 9 && range > 7 ? TrackRole::Kick : TrackRole::Bass;
    if (crest > 12 && range > 8) return centroid / total > 4000 ? TrackRole::Drums : TrackRole::Snare;
    if (scan.sideFraction() > 0.15 && range < 6) return TrackRole::Pads;
    if (centroid / total > 5000) return TrackRole::Drums;
    // Avoid assigning highest priority to every sustained midrange instrument.
    if (centroid / total > 700 && centroid / total < 3100 && range > 6 && scan.sideFraction() < 0.06)
        return TrackRole::Vocal;
    return TrackRole::Keys;
}

void applyTemplate(Channel& ch)
{
    auto& s = ch.state;
    const auto& t = ch.preset;
    s.pan = t.pan;
    s.depth = t.depth;
    s.widthPct = t.widthPct;
    s.eqOn = true;
    s.hpfHz = t.hpfHz;
    s.lpfHz = t.lpfHz;
    s.eqLowGain = t.eqLowGain;
    s.eqLmfGain = t.eqLmfGain;
    s.eqHmfGain = t.eqHmfGain;
    s.eqHighGain = t.eqHighGain;
    s.sculptAmount = t.sculptAmt;
    s.compOn = true;
    s.compStyle = static_cast<int>(t.compStyle);
    s.compThresh = ch.scan.frames ? std::clamp(ch.scan.rmsDb() - 3.5f, -40.0f, -4.0f) : t.compThresh;
    s.compRatio = t.compRatio;
    s.transientPunch = t.transientPunch;
    s.densityAmount = t.densityAmt;
    s.clipperAmount = t.clipperAmt;
    s.satOn = t.satOn;
    s.satModel = static_cast<int>(t.satModel);
    s.satDrive = t.satDrive;
    s.widthOn = true;
    s.monoMakerHz = t.monoMakerHz;
    s.spaceOn = true;
    s.reverbSend = t.reverbSend;
    s.delaySend = t.delaySend;
}

void resolve(Channel& ch)
{
    ch.role = detectRole(ch);
    if (ch.state.trackRole == 0)
    {
        ch.slot->automaticRole.store(static_cast<int>(ch.role));
        ch.slot->resolvedRole.store(static_cast<int>(ch.role));
        ch.slot->priority.store(trackRolePriority(ch.role));
    }
}

// Count only instruments playing together. Separate role budgets keep stacks of
// doubles from overwhelming a lead, while alternating verses retain their level.
struct SectionMix
{
    std::array<int, kNumTrackRoles> layers {};
    std::array<int, 4> highestPriority {};
    int roles {};
    double peakPower {};
};
using Sections = std::map<int64_t, SectionMix>;

void analyseArrangement(std::vector<Channel>& channels, Sections& sections)
{
    int maxRoles = 1;
    for (const auto& ch : channels)
        for (const auto& part : ch.scan.sections)
        {
            if (part.power <= 0) continue;
            auto& section = sections[part.key];
            if (++section.layers[static_cast<int>(ch.role)] == 1)
                maxRoles = std::max(maxRoles, ++section.roles);
            for (int z = 0; z < 4; ++z)
                if (part.zones[z] > 0.05 * part.power)
                    section.highestPriority[z] = std::max(section.highestPriority[z], trackRolePriority(ch.role));
        }

    double maxDuration = 1;
    for (const auto& ch : channels) maxDuration = std::max(maxDuration, double(ch.scan.frames));
    for (auto& ch : channels)
    {
        double weight = 0, dense = 0;
        for (const auto& part : ch.scan.sections)
        {
            if (part.power <= 0) continue;
            const auto& section = sections.at(part.key);
            const double w = std::sqrt(part.power);
            weight += w;
            dense += w * section.roles / maxRoles;
            ch.overlap += w * section.layers[static_cast<int>(ch.role)];
            for (int z = 0; z < 4; ++z)
                if (section.highestPriority[z] > trackRolePriority(ch.role))
                    ch.masking += w * std::min(1.0f, part.zones[z] / part.power);
        }
        ch.overlap = std::max(1.0, ch.overlap / std::max(1.0e-9, weight));
        ch.masking = std::clamp(ch.masking / std::max(1.0e-9, weight), 0.0, 1.0);
        // Short events affect the spectral target less than a continuous part.
        // Preserve their own active level instead of normalising across silence.
        ch.exposure = (0.25 + 0.75 * ch.scan.frames / maxDuration)
                    * (0.5 + 0.5 * dense / std::max(1.0e-9, weight));
    }
}

void adaptRack(Channel& ch, bool soloLayer, bool applyStage)
{
    auto& s = ch.state;
    const auto& scan = ch.scan;
    const float crest = scan.peakDb() - scan.rmsDb();
    const float dynamics = std::clamp((scan.levelAt(0.90) - scan.levelAt(0.25)) / 14.0f, 0.0f, 1.0f);
    const float transient = std::clamp((crest - 6.0f) / 10.0f, 0.0f, 1.0f);
    if (applyStage)
    {
        applyTemplate(ch);
        const float side = scan.sideFraction();
        const float imbalance = static_cast<float>(std::abs(scan.leftEnergy / scan.energy - 1.0));
        // A single guitar, a baked-in stereo image or a hard-panned source
        // should not be dragged to the opposite side by the genre preset.
        s.pan *= soloLayer ? 0.0f : std::clamp(1.0f - 2.0f * side - imbalance, 0.0f, 1.0f);
        const float widthLimit = std::clamp(145.0f - 135.0f * side, 100.0f, 145.0f);
        s.widthPct = std::min(s.widthPct, widthLimit);
        s.depth *= 0.68f;
        s.reverbSend *= 0.55f;
        s.delaySend *= 0.45f;
        s.satDrive *= 0.65f;
        s.sculptAmount *= 0.55f;
        s.densityAmount *= dynamics * 0.75f;
        s.clipperAmount *= transient * 0.75f;
        s.transientPunch *= 0.6f * (1.0f - transient);
        s.compRatio = 1.0f + (s.compRatio - 1.0f) * (0.35f + 0.65f * dynamics);
        s.compAttack = 8.0f + 16.0f * transient;
        s.compRelease = 90.0f + 70.0f * dynamics;
        s.unmaskAmount = 18.0f + 37.0f * static_cast<float>(ch.masking);
        // A high-pass based on a name alone can erase the fundamental.
        const double total = std::accumulate(scan.spectrum.begin(), scan.spectrum.end(), 0.0);
        double cumulative = 0;
        for (int b = 0; b < kSpecBands; ++b)
        {
            cumulative += scan.spectrum[b];
            if (cumulative >= total * 0.12)
            {
                s.hpfHz = std::min(s.hpfHz, std::max(20.0f, 0.72f * kBandCentersHz[b]));
                break;
            }
        }
    }
    const float loud = 0.6f * scan.rmsDb() + 0.4f * scan.levelAt(0.85);
    const float drive = (ch.role == TrackRole::Vocal || ch.role == TrackRole::Bass) ? 3.0f : 1.8f;
    s.compThresh = std::clamp(loud - drive * (0.5f + dynamics * 0.5f), -40.0f, -2.0f);
    s.eqOn = true;
    s.eqLowGain = 0.4f * ch.preset.eqLowGain;
    s.eqLmfGain = 0.4f * ch.preset.eqLmfGain;
    s.eqHmfGain = 0.4f * ch.preset.eqHmfGain;
    s.eqHighGain = 0.4f * ch.preset.eqHighGain;
}

void predictSpectrum(Channel& ch)
{
    const auto& s = ch.state;
    FilterCascadeSpec eq {};
    eq.sampleRate = ch.slot->sampleRate.load();
    eq.eqOn = true;
    eq.hpfHz = s.hpfHz;
    eq.lpfHz = s.lpfHz;
    eq.lowFreq = s.eqLowFreq; eq.lowGainDb = s.eqLowGain;
    eq.lmfFreq = s.eqLmfFreq; eq.lmfGainDb = s.eqLmfGain; eq.lmfQ = s.eqLmfQ;
    eq.hmfFreq = s.eqHmfFreq; eq.hmfGainDb = s.eqHmfGain; eq.hmfQ = s.eqHmfQ;
    eq.highFreq = s.eqHighFreq; eq.highGainDb = s.eqHighGain;
    FilterCascadeSpec air {};
    air.sampleRate = eq.sampleRate;
    air.eqOn = true;
    air.hpfHz = 20;
    air.highFreq = 4200;
    air.highGainDb = -0.088 * s.depth;
    const double width = s.widthOn ? s.widthPct * 0.01 : 1.0;
    const double imagePower = 1.0 + (width * width - 1.0) * ch.scan.sideFraction();
    const double scale = ch.exposure * imagePower * std::pow(10.0, -0.0018 * s.depth)
                       / std::max<uint64_t>(1, ch.scan.spectralFrames);
    for (int b = 0; b < kSpecBands; ++b)
    {
        const double hz = kBandCentersHz[b];
        ch.power[b] = scale * ch.scan.spectrum[b]
                    * std::norm(AnalyticalPhaseEngine::evalCascadeResponse(eq, hz))
                    * std::norm(AnalyticalPhaseEngine::evalCascadeResponse(air, hz));
    }
}

double gainPower(float db) { return std::pow(10.0, db * 0.1); }

BandPower sumMix(const std::vector<Channel>& channels)
{
    BandPower sum {};
    for (const auto& ch : channels)
    {
        const double g = gainPower(ch.gain);
        for (int b = 0; b < kSpecBands; ++b) sum[b] += g * ch.power[b];
    }
    return sum;
}

// Freeze the confidence of each band before searching. Otherwise muting a weak
// instrument can remove its bands from the error function and appear to help.
struct TonalFit
{
    std::array<float, kSpecBands> target {}, spread {};
    BandPower weights {};
    double weightSum {};

    TonalFit(GenreId genre, const ReferenceProfile& ref, const BandPower& start)
    {
        const auto curve = getGenreTonalCurve(genre);
        target = ref.loaded ? ref.centerDb : curve.centerDb;
        spread.fill(curve.corridorHalfDb);
        if (ref.loaded) spread = ref.bandSpreadDb;
        const float top = powerDb(*std::max_element(start.begin(), start.end()));
        for (int b = 1; b <= 28; ++b)
        {
            if (ref.loaded && target[b] <= -23.9f) continue;
            weights[b] = std::clamp((powerDb(start[b]) - top + 32.0) / 16.0, 0.0, 1.0);
            weightSum += weights[b];
        }
    }

    double error(const BandPower& sum, BandPower* residual = nullptr) const
    {
        if (weightSum < 1.0) return 0;
        BandPower delta {};
        double offset = 0, cost = 0;
        for (int b = 1; b <= 28; ++b)
        {
            if (weights[b] == 0) continue;
            delta[b] = target[b] - powerDb(sum[b]);
            offset += weights[b] * delta[b];
        }
        offset /= weightSum;
        for (int b = 1; b <= 28; ++b)
        {
            if (weights[b] == 0) continue;
            const double d = delta[b] - offset;
            const double e = std::max(0.0, std::abs(d) - spread[b]);
            cost += weights[b] * (e < 6.0 ? e * e : 12.0 * e - 36.0);
            if (residual) (*residual)[b] = std::copysign(std::min(e, 6.0), d);
        }
        return cost / weightSum;
    }
};

void solve(std::vector<Channel>& channels, const TonalFit& fit)
{
    auto sum = sumMix(channels);
    for (float step : { 2.0f, 1.0f, 0.5f, 0.2f, 0.1f })
    {
        for (int pass = 0; pass < 4; ++pass)
        {
            bool changed = false;
            for (auto& ch : channels)
            {
                const double penalty = ch.role == TrackRole::Vocal || ch.role == TrackRole::Kick ? 0.14 : 0.07;
                const double initial = gainPower(ch.gain);
                auto cost = [&](float candidate)
                {
                    BandPower next = sum;
                    const double diff = gainPower(candidate) - initial;
                    for (int b = 0; b < kSpecBands; ++b) next[b] += ch.power[b] * diff;
                    const double dev = candidate - ch.prior;
                    return fit.error(next) + penalty * dev * dev;
                };
                auto best = ch.gain;
                double least = cost(best);
                for (float candidate : { ch.gain - step, ch.gain + step })
                {
                    if (candidate < -24 || candidate > ch.peakLimit || std::abs(candidate - ch.prior) > 4.0f) continue;
                    const double value = cost(candidate);
                    if (value + 1.0e-7 < least) { best = candidate; least = value; }
                }
                if (best == ch.gain) continue;
                changed = true;
                ch.gain = best;
                const double diff = gainPower(best) - initial;
                for (int b = 0; b < kSpecBands; ++b) sum[b] += ch.power[b] * diff;
            }
            if (!changed) break;
        }
    }
}

void adjustEq(std::vector<Channel>& channels, const TonalFit& fit)
{
    const auto sum = sumMix(channels);
    BandPower residual {};
    fit.error(sum, &residual);
    for (auto& ch : channels)
    {
        auto& s = ch.state;
        float* gains[] { &s.eqLowGain, &s.eqLmfGain, &s.eqHmfGain, &s.eqHighGain };
        const double g = gainPower(ch.gain);
        for (int z = 0; z < 4; ++z)
        {
            double correction = 0, total = 0;
            for (int b = zoneBounds[z]; b < zoneBounds[z + 1]; ++b)
            {
                const double weight = fit.weights[b] * sum[b];
                correction += fit.weights[b] * residual[b] * ch.power[b] * g;
                total += weight;
            }
            const auto delta = static_cast<float>(0.42 * correction / std::max(1.0e-12, total));
            *gains[z] = std::clamp(*gains[z] + delta, -3.0f, 2.5f);
        }
        predictSpectrum(ch);
    }
}

float reserveHeadroom(std::vector<Channel>& channels, Sections& sections)
{
    double maxPower = 0;
    for (auto& ch : channels)
    {
        const auto& s = ch.state;
        const float boost = std::max({ 0.0f, s.eqLowGain, s.eqLmfGain, s.eqHmfGain, s.eqHighGain });
        const auto margin = ch.peakMargin + boost;
        ch.gain = std::min(ch.gain, -3.0f - ch.scan.peakDb() - margin);
        const double g = gainPower(ch.gain + margin);
        for (const auto& part : ch.scan.sections)
        {
            if (part.power <= 0) continue;
            auto& p = sections.at(part.key).peakPower;
            p += part.peak * part.peak * g;
            maxPower = std::max(maxPower, p);
        }
    }
    // Power addition underestimates stacks of correlated doubles. Also sum
    // the time-matched input burst with proposed faders, polarities and pans.
    const int size = MixTrackSlot::kCaptureSize;
    std::vector<double> left(size), right(size);
    int64_t end = 0;
    int captured = 0;
    for (const auto& ch : channels)
    {
        const auto& slot = *ch.slot;
        const auto& s = ch.state;
        std::lock_guard<std::mutex> lock(slot.burstMutex);
        if (!slot.hasBestBurst.load() || (captured && end != slot.burstEndSample)) continue;
        end = slot.burstEndSample;
        ++captured;
        const double angle = (s.pan * 0.01 + 1.0) * juce::MathConstants<double>::pi * 0.25;
        const double g = std::sqrt(2.0 * gainPower(ch.gain)) * (s.alignOn && s.alignInvert ? -1.0 : 1.0);
        const double l = g * std::cos(angle), r = g * std::sin(angle);
        const int lag = s.alignOn ? static_cast<int>(std::round(s.alignDelayMs * 0.001 * slot.sampleRate.load())) : 0;
        for (int i = std::max(0, lag); i < std::min(size, size + lag); ++i)
        {
            left[i] += l * slot.bestBurst[i - lag];
            right[i] += r * slot.bestBurst[i - lag];
        }
    }
    double coherent = 0;
    if (captured > 1)
        for (int i = 0; i < size; ++i)
            coherent = std::max({ coherent, std::abs(left[i]), std::abs(right[i]) });
    return std::min({ 0.0f, -5.0f - powerDb(maxPower), -2.5f - powerDb(coherent * coherent) });
}
} // namespace

void MixBusHub::applyGenreStageToAllTracks(GenreId genre)
{
    setGlobalGenre(genre);
    std::array<int, kNumTrackRoles> ordinals {};
    const auto tracks = getTrackSlotsSnapshot();
    for (const auto& slot : tracks)
    {
        Channel ch;
        ch.slot = slot;
        if (!getTrackControlState(slot->id, ch.state)) continue;
        {
            std::lock_guard<std::mutex> lock(slot->scanMutex);
            ch.scan = slot->scan;
        }
        resolve(ch);
        ch.preset = getRoleStageTemplate(genre, ch.role, ordinals[static_cast<int>(ch.role)]++);
        applyTemplate(ch);
        sendTrackCommand(slot->id, ch.state);
    }
    setStatus("APPLIED GENRE STAGE (" + juce::String(tracks.size()) + " TRACKS)");
}

void MixBusHub::runAutoMix(GenreId genre, bool alignFirst, bool applyStage, juce::UndoManager* undo)
{
    const auto tracks = getTrackSlotsSnapshot();
    if (tracks.empty()) { setStatus("AUTO MIX: NO TRACKS CONNECTED"); return; }
    std::vector<Channel> channels;
    channels.reserve(tracks.size());
    std::array<int, kNumTrackRoles> counts {}, ordinals {};
    const bool solo = hasAnyTrackSolo();
    auto edit = undo ? std::make_unique<MixEdit>(*this) : nullptr;
    for (const auto& slot : tracks)
    {
        TrackControlState state;
        if (!getTrackControlState(slot->id, state) || !state.power || state.mute || (solo && !state.solo)) continue;
        if (slot->getScannedSeconds() < 0.12f) continue;
        auto& ch = channels.emplace_back();
        ch.slot = slot;
        ch.state = state;
        {
            std::lock_guard<std::mutex> lock(slot->scanMutex);
            ch.scan = slot->scan;
        }
        if (!ch.scan.spectralFrames || ch.scan.rmsDb() < -52.0f)
        {
            channels.pop_back();
            continue;
        }
        if (edit) edit->items.push_back({ slot, state, {}, slot->automaticRole.load(), 0 });
        resolve(ch);
        ++counts[static_cast<int>(ch.role)];
    }
    if (channels.empty()) { setStatus("AUTO MIX: PLAY SONG FIRST / CHECK MUTES"); return; }
    setGlobalGenre(genre);
    Sections sections;
    analyseArrangement(channels, sections);
    int busiest = 1;
    for (const auto& item : sections) busiest = std::max(busiest, item.second.roles);
    const auto ref = getReferenceProfile();
    const float nominal = -15.0f - 10.0f * std::log10(static_cast<float>(busiest));
    for (auto& ch : channels)
    {
        const auto role = static_cast<int>(ch.role);
        const int index = ordinals[role]++;
        ch.preset = getRoleStageTemplate(genre, ch.role, index);
        adaptRack(ch, ch.overlap < 1.1 || ((counts[role] & 1) && index + 1 == counts[role]), applyStage);
        const auto& s = ch.state;
        const float pan = std::abs(std::sin(s.pan * 0.005f * juce::MathConstants<float>::pi));
        ch.peakMargin = powerDb(1.0 + pan) + powerDb(1.0 + ch.scan.sideFraction() *
                        std::max(0.0f, s.widthPct * s.widthPct * 0.0001f - 1.0f));
        ch.peakLimit = std::clamp(-3.0f - ch.scan.peakDb() - ch.peakMargin, -24.0f, 9.0f);
        const float level = 0.75f * ch.scan.rmsDb() + 0.25f * ch.scan.levelAt(0.85);
        const float goal = nominal + ch.preset.gainOffsetDb - powerDb(ch.overlap);
        ch.prior = ch.gain = std::clamp(goal - level, -24.0f, ch.peakLimit);
        predictSpectrum(ch);
    }

    const TonalFit fit(genre, ref, sumMix(channels));
    if (channels.size() > 1)
    {
        solve(channels, fit);
        adjustEq(channels, fit);
        solve(channels, fit);
    }
    std::vector<std::shared_ptr<MixTrackSlot>> eligible;
    for (const auto& ch : channels) eligible.push_back(ch.slot);
    const int aligned = alignFirst ? alignTracks(eligible, true) : 0;
    if (aligned)
        for (auto& ch : channels)
        {
            TrackControlState live;
            if (!getTrackControlState(ch.slot->id, live)) continue;
            ch.state.alignOn = live.alignOn;
            ch.state.alignInvert = live.alignInvert;
            ch.state.alignDelayMs = live.alignDelayMs;
        }
    const float trim = reserveHeadroom(channels, sections);
    for (auto& ch : channels)
    {
        // The scan is pre-rack. Set absolute gains, including on a second click.
        ch.state.gainDb = std::clamp(std::round((ch.gain + trim) * 10) * 0.1f, -24.0f, 9.0f);
        sendTrackCommand(ch.slot->id, ch.state);
    }
    if (edit)
    {
        for (auto& item : edit->items)
            if (const auto slot = item.slot.lock())
            {
                getTrackControlState(slot->id, item.after);
                item.nextRole = slot->automaticRole.load();
            }
        undo->beginNewTransaction("Auto Mix");
        undo->perform(edit.release());
        undo->beginNewTransaction();
    }
    setStatus("MIXED " + juce::String(channels.size()) + "/" + juce::String(tracks.size())
            + "  |  ALIGNED " + juce::String(aligned) + "  |  BUS TRIM " + juce::String(trim, 1) + " dB");
}
} // namespace NMix
