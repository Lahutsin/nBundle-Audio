// Renders the nDuck editor to a PNG (used for docs/*.png).
// Usage: nDuckSnapshot <output.png> [presetIndex] [unused] [scope 0/1] [match 0/1] [bassHz] [seconds]
// Feeds a synthetic kick into the sidechain and a bass line into the main input,
// so the scope, analyzer and phase panels show real data.

#include <cmath>
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginEditor.h"
#include "PluginProcessor.h"

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;

    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const juce::File output = cwd.getChildFile(argc > 1 ? argv[1] : "Plugin.png");
    const int preset = argc > 2 ? juce::String(argv[2]).getIntValue() : 0;
    const int tab = argc > 3 ? juce::String(argv[3]).getIntValue() : 0;
    const bool scope = argc > 4 && juce::String(argv[4]).getIntValue() != 0;
    const bool pressMatch = argc > 5 && juce::String(argv[5]).getIntValue() != 0;
    const double bassHz = argc > 6 ? juce::String(argv[6]).getDoubleValue() : 56.0;
    const double seconds = argc > 7 ? juce::String(argv[7]).getDoubleValue() : 9.0;

    NDuckAudioProcessor processor;
    processor.setCurrentProgram(preset);

    auto layout = processor.getBusesLayout();
    if (layout.inputBuses.size() > 1)
        layout.inputBuses.getReference(1) = juce::AudioChannelSet::stereo();
    processor.setBusesLayout(layout);

    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 512;
    processor.setRateAndBufferSizeDetails(sampleRate, blockSize);
    processor.prepareToPlay(sampleRate, blockSize);

    auto& state = processor.getState().state;
    state.setProperty("uiTab", tab, nullptr);
    state.setProperty("uiScope", scope, nullptr);

    std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
    auto* duckEditor = dynamic_cast<NDuckAudioProcessorEditor*>(editor.get());
    editor->setVisible(true);

    // 120 BPM: a kick every 24000 samples whose tail is tuned to the bass note (pitch sweep 160 -> 56 Hz),
    // and a 56 Hz bass with a little drive, starting out of phase with the kick tail.
    const int totalSamples = static_cast<int>(sampleRate * seconds);
    const int channels = processor.getTotalNumInputChannels();
    juce::AudioBuffer<float> buffer(juce::jmax(channels, 4), blockSize);
    juce::MidiBuffer midi;
    double kickPhase = 0.0;

    for (int start = 0; start < totalSamples; start += blockSize)
    {
        buffer.clear();
        for (int i = 0; i < blockSize; ++i)
        {
            const int n = start + i;
            const double t = static_cast<double>(n % 24000) / sampleRate;
            const double kickHz = 56.0 + 104.0 * std::exp(-t * 80.0);
            kickPhase += juce::MathConstants<double>::twoPi * kickHz / sampleRate;
            if (n % 24000 == 0)
                kickPhase = 0.0;
            const float kick = static_cast<float>(0.9 * std::sin(kickPhase) * std::exp(-t * 7.0));

            const double bt = static_cast<double>(n) / sampleRate;
            const float bass = static_cast<float>(0.45 * std::tanh(1.6 * std::sin(juce::MathConstants<double>::twoPi * bassHz * bt + 2.4)));

            buffer.setSample(0, i, bass);
            buffer.setSample(1, i, bass);
            buffer.setSample(2, i, kick);
            buffer.setSample(3, i, kick);
        }

        processor.processBlock(buffer, midi);

        // Press MATCH after two seconds, like a user would; the result arrives ~2 s of kick later.
        if (pressMatch && start < totalSamples / 3 && start + blockSize >= totalSamples / 3)
            processor.startPhaseMatch();
        if (const auto message = processor.updatePhaseMatch(); message.isNotEmpty())
            std::printf("%s\n", message.toRawUTF8());

        if ((start / blockSize) % 3 == 0 && duckEditor != nullptr)
            duckEditor->tick();
    }

    if (duckEditor != nullptr)
        duckEditor->tick();

    const auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 2.0f);
    output.deleteFile();
    juce::FileOutputStream stream(output);
    juce::PNGImageFormat png;
    const bool ok = stream.openedOk() && png.writeImageToStream(image, stream);
    std::printf("%s %s\n", ok ? "Wrote" : "Failed to write", output.getFullPathName().toRawUTF8());

    editor = nullptr;
    return ok ? 0 : 1;
}
