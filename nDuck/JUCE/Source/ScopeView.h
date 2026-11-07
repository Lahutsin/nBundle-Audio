#pragma once

#include <array>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>
#include "DuckAnalysis.h"

/** Kick and bass behind the curve. The bass is rebuilt from its averaged 0/90-degree components
    with the current rotation, so ROTATE shows at once; the drawn picture glides towards each new
    average (no jumps when a cycle completes or the music stops). Call update() from a UI timer. */
class CurveBackground
{
public:
    void update(const NDuck::DuckAnalysis::CurveScope& scope, bool rotateOn, float rotateDeg);
    void paint(juce::Graphics& g, juce::Rectangle<float> area) const;

private:
    static constexpr int kBins = NDuck::DuckAnalysis::CurveScope::kBins;
    static constexpr float kGlide = 0.2f; // per UI frame (30 Hz): ~0.2 s to settle

    std::array<float, kBins> kick {}, bass {};
    float scale { 0.0f };
    bool initialised { false };
};

/** Kick (SC), track before (PRE) and after (POST) ducking, and the applied gain (SHAPE),
    drawn on top of each other over a beat-synced window. */
class ScopeView : public juce::Component
{
public:
    enum Trace { sc = 0, pre = 1, post = 2, shape = 3 };

    explicit ScopeView(NDuck::DuckAnalysis& analysis);

    void setShown(Trace trace, bool shown);
    bool isShown(Trace trace) const noexcept { return show[static_cast<size_t>(trace)]; }
    void setFrozen(bool shouldFreeze) { frozen = shouldFreeze; }
    void setWindowLabel(const juce::String& label) { windowLabel = label; }
    void setBeatsInWindow(double beats) { beatsInWindow = beats; }

    /** Copies the latest scope data (unless frozen) and repaints. Call from a UI timer. */
    void refresh();
    void paint(juce::Graphics&) override;


private:
    static constexpr int kBins = NDuck::DuckAnalysis::BeatScope::kBins;

    NDuck::DuckAnalysis& analysis;
    std::array<std::vector<float>, 4> lo, hi;
    std::array<bool, 4> show { true, false, true, true }; // PRE is not shown: the track is always POST
    bool frozen { false };
    double beatsInWindow { 1.0 };
    juce::String windowLabel { "1 BEAT" };
};
