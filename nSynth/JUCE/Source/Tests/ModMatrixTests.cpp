#include "TestHelpers.h"
#include "Core/Engine/ModMatrix.h"

using namespace nsynth;

class ModMatrixTests : public juce::UnitTest
{
public:
    ModMatrixTests() : juce::UnitTest ("ModMatrix", "nSynth") {}

    void runTest() override
    {
        beginTest ("fixed and direct routes clamp amount and publish immutable snapshots");
        {
            ModMatrix matrix;
            auto empty = matrix.snapshot();
            matrix.setFixedAmount (ModSource::lfo2, ModTarget::crossMod, 1.5f);
            expectWithinAbsoluteError (matrix.getFixedAmount (ModSource::lfo2, ModTarget::crossMod), 1.0f, 1.0e-7f);
            expectEquals (empty->activeSlotCount, 0);   // published snapshots never change
            expect (! empty->sourceUsed[(size_t) ModSource::lfo2]);
            expect (matrix.hasSource (ModSource::lfo2));
            expect (matrix.setDirectAmount (ModSource::velocity, DirectModTarget::delayMix, -1.4f));
            expectWithinAbsoluteError (matrix.getDirectAmount (ModSource::velocity, DirectModTarget::delayMix), -1.0f, 1.0e-7f);
            expect (! matrix.setDirectAmount (ModSource::velocity, DirectModTarget::delayMix, std::numeric_limits<float>::quiet_NaN()));
        }

        beginTest ("source and target clear operations affect exactly their routes");
        {
            ModMatrix matrix;
            matrix.setFixedAmount (ModSource::lfo2, ModTarget::crossMod, 0.5f);
            matrix.setFixedAmount (ModSource::velocity, ModTarget::crossMod, -0.25f);
            expect (matrix.setDirectAmount (ModSource::lfo2, DirectModTarget::delayFeedback, 0.6f));
            matrix.clearTarget (ModTarget::crossMod);
            expectWithinAbsoluteError (matrix.getFixedAmount (ModSource::lfo2, ModTarget::crossMod), 0.0f, 1.0e-7f);
            expectWithinAbsoluteError (matrix.getFixedAmount (ModSource::velocity, ModTarget::crossMod), 0.0f, 1.0e-7f);
            expectWithinAbsoluteError (matrix.getDirectAmount (ModSource::lfo2, DirectModTarget::delayFeedback), 0.6f, 1.0e-7f);
            matrix.clearSource (ModSource::lfo2);
            expect (! matrix.hasSource (ModSource::lfo2));
            expect (matrix.setDirectAmount (ModSource::velocity, DirectModTarget::delayFeedback, 0.2f));
            matrix.clearDirectTarget (DirectModTarget::delayFeedback);
            expectWithinAbsoluteError (matrix.getDirectAmount (ModSource::velocity, DirectModTarget::delayFeedback), 0.0f, 1.0e-7f);
        }

        beginTest ("matrix ValueTree round-trip preserves both route grids");
        {
            ModMatrix source, restored;
            source.setFixedAmount (ModSource::ribbon, ModTarget::lpfResonance, -0.8f);
            expect (source.setDirectAmount (ModSource::noteNumber, DirectModTarget::portamento, 0.35f));
            juce::String error;
            auto tree = source.toValueTree (1);
            expectEquals ((int) tree.getProperty ("layer"), 1);
            expect (restored.restoreFromValueTree (tree, &error), error);
            expectWithinAbsoluteError (restored.getFixedAmount (ModSource::ribbon, ModTarget::lpfResonance), -0.8f, 1.0e-7f);
            expectWithinAbsoluteError (restored.getDirectAmount (ModSource::noteNumber, DirectModTarget::portamento), 0.35f, 1.0e-7f);
        }

        beginTest ("schema 1 modulation snapshots remain readable after adding MPE sources");
        {
            ModMatrix restored;
            juce::ValueTree legacy ("MOD_MATRIX");
            legacy.setProperty ("schemaVersion", 1, nullptr);
            juce::ValueTree route ("ROUTE");
            route.setProperty ("source", (int) ModSource::noteNumber, nullptr);
            route.setProperty ("target", (int) ModTarget::crossMod, nullptr);
            route.setProperty ("amount", 0.5f, nullptr);
            legacy.addChild (route, -1, nullptr);
            juce::String error;
            expect (restored.restoreFromValueTree (legacy, &error), error);
            expectWithinAbsoluteError (restored.getFixedAmount (ModSource::noteNumber, ModTarget::crossMod),
                                       0.5f, 1.0e-7f);
        }

        beginTest ("invalid matrix restores fail without replacing the active snapshot");
        {
            ModMatrix matrix;
            matrix.setFixedAmount (ModSource::env1, ModTarget::env1Decay, 0.4f);
            juce::ValueTree invalid ("MOD_MATRIX");
            invalid.setProperty ("schemaVersion", 2, nullptr);
            juce::ValueTree route ("ROUTE");
            route.setProperty ("source", (int) ModSource::dds2, nullptr);
            route.setProperty ("target", (int) ModTarget::lfo1Rate, nullptr);
            route.setProperty ("amount", 2.0f, nullptr);
            invalid.addChild (route, -1, nullptr);
            juce::String error;
            expect (! matrix.restoreFromValueTree (invalid, &error));
            expect (error.isNotEmpty());
            expectWithinAbsoluteError (matrix.getFixedAmount (ModSource::env1, ModTarget::env1Decay), 0.4f, 1.0e-7f);

            juce::ValueTree badSlot ("MOD_MATRIX");
            badSlot.setProperty ("schemaVersion", ModMatrix::schemaVersion, nullptr);
            juce::ValueTree slot ("SLOT");
            slot.setProperty ("source", 99, nullptr);
            slot.setProperty ("dest", pid::lpf, nullptr);
            slot.setProperty ("amount", 0.5f, nullptr);
            badSlot.addChild (slot, -1, nullptr);
            expect (! matrix.restoreFromValueTree (badSlot, &error));
            juce::ValueTree badShape ("MOD_MATRIX");
            badShape.setProperty ("schemaVersion", ModMatrix::schemaVersion, nullptr);
            juce::ValueTree mseg ("MSEG");
            mseg.setProperty ("index", 0, nullptr);
            mseg.setProperty ("points", "0.5,0.5,0", nullptr);   // must start at 0 and end at 1
            badShape.addChild (mseg, -1, nullptr);
            expect (! matrix.restoreFromValueTree (badShape, &error));
            expectWithinAbsoluteError (matrix.getFixedAmount (ModSource::env1, ModTarget::env1Decay), 0.4f, 1.0e-7f);
        }

        beginTest ("direct routes duplicated by panel paths are rejected");
        {
            ModMatrix matrix;
            expect (! matrix.setDirectAmount (ModSource::dds2, DirectModTarget::vcfDds2Amount, 0.5f));
            expect (! matrix.setDirectAmount (ModSource::lfo2, DirectModTarget::lfo2Rate, 0.5f));
            expect (matrix.setDirectAmount (ModSource::ribbon, DirectModTarget::vcfDds2Amount, 0.5f));
        }

        beginTest ("slots: any continuous parameter, curve and polarity, round trip with macros, MSEGs and FX order");
        {
            ModMatrix source, restored;
            const int f2 = findLayerSpecIndex (pid::filter2Cutoff), comp = findLayerSpecIndex (pid::compThreshold);
            expect (source.addRoute (ModSource::mseg1, f2, 0.7f, true, -0.3f) >= 0);
            expect (source.addRoute (ModSource::macro3, comp, -0.4f) >= 0);
            expectEquals (source.addRoute (ModSource::mseg1, f2, 0.2f), 0);   // same route: amount updated
            expectWithinAbsoluteError (source.getSlot (0).amount, 0.2f, 1.0e-7f);
            expectEquals (source.addRoute (ModSource::env1, findLayerSpecIndex (pid::vcfType), 0.5f), -1);   // a choice
            expectEquals (source.addRoute (ModSource::env1, findLayerSpecIndex (pid::macro1), 0.5f), -1);    // macros
            source.setMacroName (2, "Crunch");
            source.setMseg (1, MsegShape::make (MsegShape::Preset::square));
            source.moveFxModule (7, 0);   // reverb first
            const auto data = source.snapshot();
            expect (data->modulated[(size_t) f2] && data->modulated[(size_t) comp]);
            expect (data->anyVoiceDestination && data->anyLayerDestination);

            juce::String error;
            expect (restored.restoreFromValueTree (source.toValueTree (0), &error), error);
            expect (restored.snapshot()->sameContent (*data));
            expectEquals (restored.getMacroName (2), juce::String ("Crunch"));
            expectEquals (restored.getMacroName (3), juce::String ("Macro 4"));
            expect (restored.getFxOrder()[0] == FxModule::reverb && restored.getFxOrder()[1] == FxModule::distortion);
            expect (restored.getSlot (0).bipolar);
            expectWithinAbsoluteError (restored.getSlot (0).curve, -0.3f, 1.0e-4f);
        }

        beginTest ("schema 2 routes become slots of the same parameters");
        {
            ModMatrix restored;
            juce::ValueTree legacy ("MOD_MATRIX");
            legacy.setProperty ("schemaVersion", 2, nullptr);
            juce::ValueTree route ("ROUTE"), direct ("DIRECT");
            route.setProperty ("source", (int) ModSource::env1, nullptr);
            route.setProperty ("target", (int) ModTarget::delayTime, nullptr);
            route.setProperty ("amount", 0.3f, nullptr);
            direct.setProperty ("source", (int) ModSource::timbre, nullptr);
            direct.setProperty ("target", (int) DirectModTarget::lpfCutoff, nullptr);
            direct.setProperty ("amount", -0.6f, nullptr);
            legacy.addChild (route, -1, nullptr);
            legacy.addChild (direct, -1, nullptr);
            juce::String error;
            expect (restored.restoreFromValueTree (legacy, &error), error);
            expectEquals (restored.getSlot (0).destination, findLayerSpecIndex (pid::delayMs));
            expectEquals (restored.getSlot (1).destination, findLayerSpecIndex (pid::lpf));
            expect (! restored.getSlot (0).bipolar && juce::exactlyEqual (restored.getSlot (1).curve, 0.0f));
            expect (restored.getFxOrder() == ModMatrixData::defaultFxOrder());
        }

        beginTest ("MSEGs: add up to 16, delete any (routes and later MSEGs move down), save and load the count");
        {
            ModMatrix matrix;
            expectEquals (matrix.getMsegCount(), 2);
            for (int m = 2; m < kMaxMsegs; ++m)
                expectEquals (matrix.addMseg(), m);
            expectEquals (matrix.addMseg(), -1);
            expectEquals (msegIndexOf (msegSource (15)), 15);
            expectEquals (msegIndexOf (ModSource::macro8), -1);

            const int cutoff = findLayerSpecIndex (pid::lpf), mix = findLayerSpecIndex (pid::reverbMix);
            matrix.setMseg (4, MsegShape::make (MsegShape::Preset::steps));
            matrix.setMseg (5, MsegShape::make (MsegShape::Preset::square));
            matrix.addRoute (msegSource (3), cutoff, 0.4f);   // deleted with MSEG 4
            matrix.addRoute (msegSource (5), mix, 0.3f);      // becomes MSEG 5
            matrix.addRoute (ModSource::mseg1, mix, 0.2f);    // stays
            expect (matrix.removeMseg (3));
            expectEquals (matrix.getMsegCount(), 15);
            expect (matrix.getMseg (3) == MsegShape::make (MsegShape::Preset::steps));
            expect (matrix.getMseg (4) == MsegShape::make (MsegShape::Preset::square));
            expectEquals (matrix.getSlot (0).source, (int) msegSource (4));
            expectEquals (matrix.getSlot (1).source, (int) ModSource::mseg1);
            expect (matrix.getSlot (2).isEmpty());

            ModMatrix restored;
            expect (restored.restoreFromValueTree (matrix.toValueTree (0)));
            expectEquals (restored.getMsegCount(), 15);
            expect (restored.getMseg (4) == MsegShape::make (MsegShape::Preset::square));
            expectEquals (restored.getSlot (0).source, (int) msegSource (4));

            ModMatrix single;
            while (single.getMsegCount() > 1)
                expect (single.removeMseg (0));
            expect (! single.removeMseg (0));   // the last one stays

            // A schema 3 patch (before this change) has two MSEGs.
            auto old = ModMatrix().toValueTree (0);
            old.setProperty ("schemaVersion", 3, nullptr);
            old.removeProperty ("msegCount", nullptr);
            ModMatrix legacy;
            legacy.addMseg();
            expect (legacy.restoreFromValueTree (old));
            expectEquals (legacy.getMsegCount(), 2);
        }

        beginTest ("slot shaping and MSEG evaluation");
        {
            ModSlot slot { 0, 0, 1.0f, 0.0f, false };
            expectWithinAbsoluteError (slot.shape (0.25f), 0.25f, 1.0e-6f);
            slot.bipolar = true;
            expectWithinAbsoluteError (slot.shape (0.5f), 0.0f, 1.0e-6f);
            expectWithinAbsoluteError (slot.shape (1.0f), 1.0f, 1.0e-6f);
            slot.bipolar = false;
            slot.curve = 0.8f;
            expectGreaterThan (slot.shape (0.5f), 0.5f);   // convex
            slot.curve = -0.8f;
            expectLessThan (slot.shape (0.5f), 0.5f);
            expectWithinAbsoluteError (slot.shape (1.0f), 1.0f, 1.0e-6f);

            const auto triangle = MsegShape::make (MsegShape::Preset::triangle);
            int hint = 0;
            expectWithinAbsoluteError (triangle.evaluate (0.25f, hint), 0.5f, 1.0e-6f);
            expectWithinAbsoluteError (triangle.evaluate (0.5f, hint), 1.0f, 1.0e-6f);
            expectWithinAbsoluteError (triangle.evaluate (0.75f, hint), 0.5f, 1.0e-6f);
            expectWithinAbsoluteError (triangle.evaluate (0.1f, hint), 0.2f, 1.0e-6f);   // hint moving backwards
            const auto square = MsegShape::make (MsegShape::Preset::square);
            expectWithinAbsoluteError (square.evaluate (0.49f, hint), 1.0f, 1.0e-6f);
            expectWithinAbsoluteError (square.evaluate (0.51f, hint), 0.0f, 1.0e-6f);
            for (int p = 0; p <= (int) MsegShape::Preset::steps; ++p)
            {
                const auto shape = MsegShape::make ((MsegShape::Preset) p);
                expect (shape.isValid());
                MsegShape parsed;
                expect (MsegShape::fromString (shape.toString(), parsed) && parsed.count == shape.count);
            }
        }

        beginTest ("FX order moves keep every module exactly once");
        {
            ModMatrix matrix;
            matrix.moveFxModule (0, 5);
            const auto order = matrix.getFxOrder();
            expect (order[5] == FxModule::distortion && order[0] == FxModule::eq);
            std::array<FxModule, ModMatrixData::kFxModules> duplicate = order;
            duplicate[1] = duplicate[0];
            expect (! matrix.setFxOrder (duplicate));
            expect (matrix.getFxOrder() == order);
        }

        beginTest ("VIA auxiliary depth modifier scales evaluation and round-trips cleanly");
        {
            ModMatrix source, restored;
            const int lpf = findLayerSpecIndex (pid::lpf);
            const int idx = source.addRoute (ModSource::lfo1, lpf, 0.8f, false, 0.0f, (int) ModSource::modWheel, 0.5f);
            expect (idx >= 0);
            const auto slot = source.getSlot (idx);
            expectEquals (slot.viaSource, (int) ModSource::modWheel);
            expectWithinAbsoluteError (slot.viaAmount, 0.5f, 1.0e-6f);
            expect (source.hasSource (ModSource::modWheel));

            std::array<float, ModMatrixData::sourceCount> srcs {};
            srcs[(size_t) ModSource::lfo1] = 1.0f;
            srcs[(size_t) ModSource::modWheel] = 0.0f;
            expectWithinAbsoluteError (slot.evaluate (srcs.data()), 0.0f, 1.0e-6f);
            srcs[(size_t) ModSource::modWheel] = 1.0f;
            expectWithinAbsoluteError (slot.evaluate (srcs.data()), 0.4f, 1.0e-6f); // 0.8 * (1.0 * 0.5)

            juce::String error;
            expect (restored.restoreFromValueTree (source.toValueTree (0), &error), error);
            expect (restored.getSlot (idx) == slot);
        }
    }
};

static ModMatrixTests modMatrixTests;
