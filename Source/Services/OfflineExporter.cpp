#include "OfflineExporter.h"

#include "Engine/DicerEngine.h"

OfflineExporter::Result OfflineExporter::render(const RenderSnapshot& snapshot, const BlockSink& sink)
{
    Result result;

    if (! snapshot.hasAnySample())
    {
        result.error = "Load at least one sample before exporting.";
        return result;
    }

    if (snapshot.sampleRate <= 0.0)
    {
        result.error = "The export sample rate is invalid.";
        return result;
    }

    DicerEngine engine;
    engine.prepare({ snapshot.sampleRate, blockSize, 2 });
    engine.setRandomSeed(snapshot.seed);

    auto parameters = snapshot.parameters;
    parameters.global.burst = false;

    for (int slot = 0; slot < 4; ++slot)
        if (const auto& sample = snapshot.samples[static_cast<size_t>(slot)])
            if (sample->audio.getNumSamples() > 1)
                engine.setSample(slot, sample->audio, sample->sourceRate);

    const auto maximumSamples = static_cast<juce::int64>(snapshot.sampleRate * maximumSeconds);
    auto noteOffSent = false;
    auto processedAnyBlock = false;

    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, triggerNote, 1.0f), 0);

    while (result.renderedSamples < maximumSamples)
    {
        const auto remaining = static_cast<int>(juce::jmin<juce::int64>(
            blockSize, maximumSamples - result.renderedSamples));

        if (processedAnyBlock && ! noteOffSent && ! engine.hasActiveVoices())
        {
            midi.addEvent(juce::MidiMessage::noteOff(1, triggerNote), 0);
            noteOffSent = true;
        }

        juce::AudioBuffer<float> block(2, remaining);
        engine.process(block, midi, parameters);
        midi.clear();

        result.peak = juce::jmax(result.peak, block.getMagnitude(0, remaining));
        result.renderedSamples += remaining;
        processedAnyBlock = true;

        if (! sink(block))
        {
            result.cancelled = true;
            result.error = "Export cancelled.";
            return result;
        }

        if (noteOffSent && ! engine.hasActiveOutput())
            break;
    }

    if (engine.hasActiveOutput())
    {
        result.error = "The rendered sound is longer than the 600 second export limit.";
        return result;
    }

    result.success = true;
    result.clipped = result.peak > 1.0f;
    if (result.clipped)
        result.error = "The exported audio exceeds 0 dBFS and is clipped.";
    return result;
}
