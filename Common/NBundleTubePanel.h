#pragma once

#include "NBundleLookAndFeel.h"
#include "NBundleTube.h"

namespace nbundle::tube
{
class Panel final : public juce::Component
{
public:
    Panel()
    {
        setLookAndFeel(&look);
        constexpr const char* names[] { "OFF", "COLOR", "LINE", "VARI-MU", "VINTAGE", "STOCK", "MODERN", "NFB" };
        constexpr const char* tips[] {
            "Keep the original compressor and its original tone.",
            "Add 9-tube and dual-iron colour to the current dynamics. In nComp, select MU for remote-cutoff Vari-Mu.",
            "Pure 9-tube and transformer line amplifier without dynamic gain reduction.",
            "Progressive remote-cutoff gain reduction with slow dual-capacitor recovery.",
            "Heavier 1950s core saturation, cathode asymmetry, and even harmonics.",
            "Balanced hardware-calibrated tube and transformer voicing.",
            "Extended bandwidth and tighter, cleaner transformer response.",
            "Drop negative feedback (+5 dB open-loop slam, 9-tube B+ rail sag, and undamped iron contour)."
        };
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            auto& button = buttons[i];
            button.setButtonText(names[i]);
            button.setTooltip(tips[i]);
            button.getProperties().set("solidOn", true);
            button.onClick = [this, i]
            {
                if (i == 7)
                {
                    if (nfb)
                        nfb->setValueAsCompleteGesture(buttons[7].getToggleState() ? 0.0f : 1.0f);
                    return;
                }
                auto& choice = i < 4 ? mode : voice;
                if (choice)
                    choice->setValueAsCompleteGesture(float(i < 4 ? i : i - 4));
            };
            addAndMakeVisible(button);
        }
        constexpr const char* knobTips[] {
            "Drive both transformer cores and the tube stage. Zero is clean.",
            "Higher headroom cools post-gain tube and output iron saturation without changing detector GR.",
            "Turn left for 2nd-order triode warmth, right for 3rd-order push-pull density.",
            "Input transformer core flux saturation before gain control (115 Hz pole).",
            "Output transformer core flux saturation after tube and MEQ stage (73 Hz pole).",
            "Remote-cutoff grid curve and transient response: left = plush 50s cushion, right = punchy transient snap.",
            "Pultec MEQ-A inspired passive LC audio-path tone shaper before the output transformer (0 dB = true bypass).",
            "Center frequency of the passive MEQ-A boost/dip stage (200 Hz low-mid body/mud to 8 kHz presence/air)."
        };
        constexpr bool kBipolar[] { false, true, true, false, false, true, true, false };
        constexpr double kDefaults[] { 30.0, 0.0, 0.0, 35.0, 25.0, 0.0, 0.0, 1800.0 };
        for (size_t i = 0; i < knobs.size(); ++i)
        {
            configureRotary(knobs[i], "eab354", kBipolar[i], kDefaults[i]);
            knobs[i].setName(labels[i]);
            knobs[i].setTooltip(knobTips[i]);
            knobs[i].onValueChange = [this] { repaint(); };
            addAndMakeVisible(knobs[i]);
        }
    }

    ~Panel() override { setLookAndFeel(nullptr); }

    void bind(State& state, const Ids& ids, juce::String band = {}, juce::Colour colour = theme::kGold)
    {
        for (auto& a : attachments) a.reset();
        mode.reset();
        voice.reset();
        nfb.reset();
        controls.bind(state, ids);
        perBand = band.isNotEmpty();
        hasNfb  = ids.nfb  != nullptr && state.getParameter(ids.nfb)  != nullptr;
        hasTran = ids.tran != nullptr && state.getParameter(ids.tran) != nullptr;
        hasTone = ids.tone != nullptr && state.getParameter(ids.tone) != nullptr;
        hasFreq = ids.freq != nullptr && state.getParameter(ids.freq) != nullptr;

        title = perBand ? "TUBE STAGE   /   " + band : "TUBE STAGE";
        accent = colour;
        const auto hex = colour.toString().substring(2);
        buttons[3].setVisible(perBand);
        buttons[7].setVisible(hasNfb);
        knobs[0].setVisible(perBand);
        knobs[5].setVisible(hasTran);
        knobs[6].setVisible(hasTone);
        knobs[7].setVisible(hasFreq);

        for (auto& b : buttons) b.getProperties().set("accent", hex);
        const char* keys[] { ids.drive, ids.headroom, ids.balance, ids.inputIron, ids.outputIron, ids.tran, ids.tone, ids.freq };
        const char* suffixes[] { " %", " dB", " %", " %", " %", " %", " dB", " Hz" };
        for (size_t i = 0; i < knobs.size(); ++i)
        {
            auto& slider = knobs[i];
            slider.getProperties().set("accent", hex);
            if (keys[i] == nullptr)
                continue;
            if (auto* p = state.getParameter(keys[i]))
            {
                attachments[i] = std::make_unique<State::SliderAttachment>(state, keys[i], slider);
                slider.setDoubleClickReturnValue(true, p->convertFrom0to1(p->getDefaultValue()));
                slider.setTextValueSuffix(suffixes[i]);
            }
        }
        auto attach = [&](const char* id, int start, int count)
        {
            auto attachment = std::make_unique<juce::ParameterAttachment>(*state.getParameter(id),
                [this, start, count](float value)
                {
                    for (int i = 0; i < count; ++i)
                        buttons[size_t(start + i)].setToggleState(i == juce::roundToInt(value), juce::dontSendNotification);
                    repaint();
                }, state.undoManager);
            attachment->sendInitialUpdate();
            return attachment;
        };
        mode = attach(ids.mode, 0, 4);
        voice = attach(ids.voice, 4, 3);
        if (hasNfb)
        {
            nfb = std::make_unique<juce::ParameterAttachment>(*state.getParameter(ids.nfb),
                [this](float value)
                {
                    buttons[7].setToggleState(juce::roundToInt(value) != 0, juce::dontSendNotification);
                    repaint();
                }, state.undoManager);
            nfb->sendInitialUpdate();
        }
        resized();
        repaint();
    }

    void resized() override
    {
        auto row = [&](int offset, int count, int y)
        {
            for (int i = 0; i < count; ++i)
                buttons[size_t(offset + i)].setBounds(12 + i * 300 / count, y, 300 / count - 4, 25);
        };
        row(0, perBand ? 4 : 3, 29);
        row(4, hasNfb ? 4 : 3, 61);

        std::array<size_t, 8> vis {};
        size_t count = 0;
        for (size_t i = 0; i < knobs.size(); ++i)
            if (knobs[i].isVisible())
                vis[count++] = i;

        const int startX = 320;
        const int span = std::max(1, getWidth() - startX - 222);
        for (size_t k = 0; k < count; ++k)
            knobs[vis[k]].setBounds(startX + int((2 * k + 1) * span / (2 * count)) - 24, 24, 48, 48);
    }

    void paint(juce::Graphics& g) override
    {
        using namespace theme;
        drawCard(g, getLocalBounds(), title, accent);
        const auto s = controls.load();
        const auto bal = knobs[2].getValue();
        const auto balanceText = std::abs(bal) < 0.5 ? juce::String("CENTER")
            : (bal < 0 ? "H2  " : "H3  ") + fmtPct(std::abs(bal));
        const auto tr = knobs[5].getValue();
        const auto tranText = std::abs(tr) < 0.5 ? juce::String("STOCK")
            : (tr < 0 ? "SOFT " : "SNAP ") + fmtPct(std::abs(tr));

        for (size_t i = 0; i < knobs.size(); ++i)
        {
            if (!knobs[i].isVisible())
                continue;
            const auto readout = (i == 1 || i == 6) ? fmtDb(knobs[i].getValue())
                               : (i == 2)           ? balanceText
                               : (i == 5)           ? tranText
                               : (i == 7)           ? fmtFreq(knobs[i].getValue())
                                                    : fmtPct(knobs[i].getValue());
            drawKnobReadout(g, knobs[i], labels[i], readout);
        }
        if (!perBand)
        {
            g.setColour(kTextMuted);
            g.setFont(makeMonoFont(10.0f));
            g.drawText("DRIVE  " + fmtPct(s.drive), 155, 7, 152, 15, juce::Justification::centredRight);
        }
        const auto box = juce::Rectangle<int>(getWidth() - 216, 9, 205, getHeight() - 18);
        drawOledFrame(g, box.toFloat(), accent);
        g.setFont(makeUiFont(9.5f, true));
        g.setColour(s.mode != off && s.nfb != 0 ? accent : kTextMuted);
        g.drawText(s.mode != off && s.nfb != 0 ? "NFB +5dB   1 kHz   -9 dBFS"
                                               : "HARMONICS   1 kHz   -9 dBFS",
                   box.withTrimmedTop(4).withHeight(13), juce::Justification::centred);
        if (s.mode == off)
        {
            g.setColour(kTextDim);
            g.drawText("TUBE STAGE OFF", box.translated(0, 6), juce::Justification::centred);
            return;
        }
        // A deterministic, isolated test signal. Never read audio-thread
        // history or inject the probe into the session.
        const auto levels = preview(s);
        for (int i = 0; i < 6; ++i)
        {
            const int x = box.getX() + 12 + 31 * i;
            const int height = juce::roundToInt(39 * std::clamp(1 + levels[size_t(i)] / 96.0, 0.0, 1.0));
            g.setColour(kCardBorder);
            g.fillRoundedRectangle(float(x), 29.0f, 25.0f, 39.0f, 2.0f);
            g.setColour(i % 2 == 0 ? accent : kTextMain.withAlpha(0.82f));
            if (height > 0)
                g.fillRoundedRectangle(float(x), float(68 - height), 25.0f, float(height), 1.5f);
            g.setFont(makeMonoFont(10.0f));
            g.drawText("H" + juce::String(i + 2), x, 70, 25, 12, juce::Justification::centred);
        }

        // Overlay passive MEQ-A tone contour when active
        if (hasTone && std::abs(s.tone) >= 0.1f)
        {
            dsp::Biquad64 eqProbe;
            const double q = s.tone >= 0.0f ? (0.55 + 0.05 * s.tone) : (0.95 + 0.10 * (-s.tone));
            eqProbe.setPeak(48000.0, std::clamp(double(s.freq), 200.0, 8000.0), q, s.tone);
            juce::Path eqPath;
            const float x0 = float(box.getX() + 10);
            const float w = float(box.getWidth() - 20);
            constexpr float cy = 48.5f;
            for (int pt = 0; pt <= 32; ++pt)
            {
                const double norm = double(pt) / 32.0;
                const double fHz = 200.0 * std::pow(40.0, norm); // 200 Hz .. 8 kHz log sweep
                const double db = juce::jlimit(-6.5, 6.5, dsp::linToDb(eqProbe.magnitudeAt(fHz, 48000.0)));
                const float px = x0 + float(norm) * w;
                const float py = cy - float(db / 6.5) * 16.5f;
                if (pt == 0) eqPath.startNewSubPath(px, py);
                else         eqPath.lineTo(px, py);
            }
            drawGlowingPath(g, eqPath, kGoldBright, 1.5f, 0.24f);
        }
    }

private:
    static std::array<double, 6> preview(Settings settings)
    {
        Stage probe;
        probe.prepare(48000);
        probe.set(settings);
        std::array<double, 48> samples {};
        for (int cycle = 0; cycle < 16; ++cycle)
            for (size_t i = 0; i < samples.size(); ++i)
            {
                probe.advance();
                samples[i] = probe.process(0.354813389 * std::sin(dsp::kTwoPi * i / 48.0), 1, 0);
            }
        auto magnitude = [&](int h)
        {
            double re = 0, im = 0;
            for (size_t i = 0; i < samples.size(); ++i)
            {
                const double angle = h * dsp::kTwoPi * i / 48.0;
                re += samples[i] * std::cos(angle);
                im += samples[i] * std::sin(angle);
            }
            return std::hypot(re, im);
        };
        const double fundamental = std::max(1.0e-9, magnitude(1));
        std::array<double, 6> levels {};
        for (int h = 2; h <= 7; ++h)
            levels[size_t(h - 2)] = dsp::linToDb(magnitude(h) / fundamental);
        return levels;
    }

    inline static constexpr const char* labels[] {
        "DRIVE", "HEADROOM", "H2 / H3", "IN IRON", "OUT IRON", "TRAN", "MEQ TONE", "MEQ FREQ"
    };
    nbundle::LookAndFeel look;
    Controls controls;
    bool perBand = false, hasNfb = false, hasTran = false, hasTone = false, hasFreq = false;
    juce::String title;
    juce::Colour accent;
    std::array<juce::TextButton, 8> buttons;
    std::array<juce::Slider, 8> knobs;
    std::array<std::unique_ptr<State::SliderAttachment>, 8> attachments;
    std::unique_ptr<juce::ParameterAttachment> mode, voice, nfb;
};
} // namespace nbundle::tube
