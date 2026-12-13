#include <juce_audio_basics/juce_audio_basics.h>

#include "Engine/DicerEngine.h"

namespace
{
constexpr double testSampleRate = 48000.0;

juce::AudioBuffer<float> makeConstantSample(int numSamples, float value = 0.5f)
{
    juce::AudioBuffer<float> buffer(1, numSamples);
    juce::FloatVectorOperations::fill(buffer.getWritePointer(0), value, numSamples);
    return buffer;
}

ParameterSnapshot makeParameters()
{
    ParameterSnapshot parameters;
    parameters.global.voices = 16;
    parameters.global.masterAttackMs = 0.0f;
    parameters.global.masterDecayMs = 0.0f;
    parameters.global.masterSustain = 1.0f;
    parameters.global.masterReleaseMs = 0.0f;

    for (auto& slot : parameters.slots)
    {
        slot.startFadeLengthMs = 1.0f;
        slot.fadeLengthMs = 1.0f;
    }

    return parameters;
}

void prepareWithOneSecondSample(DicerEngine& engine, int maxBlockSize)
{
    engine.prepare({testSampleRate, maxBlockSize, 2});
    engine.setSample(0, makeConstantSample(static_cast<int>(testSampleRate)), testSampleRate);
}

float peakBetween(const juce::AudioBuffer<float>& buffer, int startSample, int endSample)
{
    float peak = 0.0f;
    const auto end = juce::jmin(endSample, buffer.getNumSamples());
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        for (int sample = juce::jmax(0, startSample); sample < end; ++sample)
            peak = juce::jmax(peak, std::abs(buffer.getSample(channel, sample)));

    return peak;
}

struct TimedEvent
{
    int position;
    juce::MidiMessage message;
};

void addEventsForBlock(juce::MidiBuffer& midi, const std::vector<TimedEvent>& events, int blockStart, int blockSize)
{
    for (const auto& event : events)
        if (event.position >= blockStart && event.position < blockStart + blockSize)
            midi.addEvent(event.message, event.position - blockStart);
}

std::vector<float> renderInBlocks(DicerEngine& engine,
                                  const ParameterSnapshot& parameters,
                                  const std::vector<TimedEvent>& events,
                                  int blockSize,
                                  int totalSamples,
                                  bool exerciseZeroBlocks = false)
{
    std::vector<float> output;
    output.reserve(static_cast<size_t>(totalSamples));

    for (int blockStart = 0; blockStart < totalSamples; blockStart += blockSize)
    {
        const auto thisBlock = juce::jmin(blockSize, totalSamples - blockStart);

        if (exerciseZeroBlocks && blockStart == blockSize)
        {
            juce::AudioBuffer<float> empty(2, 0);
            juce::MidiBuffer emptyMidi;
            engine.process(empty, emptyMidi, parameters);
        }

        juce::AudioBuffer<float> buffer(2, thisBlock);
        juce::MidiBuffer midi;
        addEventsForBlock(midi, events, blockStart, thisBlock);
        engine.process(buffer, midi, parameters);

        for (int sample = 0; sample < thisBlock; ++sample)
            output.push_back(buffer.getSample(0, sample));
    }

    return output;
}
} // namespace

class EngineTimingTests final : public juce::UnitTest
{
public:
    EngineTimingTests() : juce::UnitTest("EngineTiming", "EngineTiming") {}

    void runTest() override
    {
        testNoteOffsets();
        testSameOffsetOrdering();
        testRepeatedChannelNotes();
        testCrossChannelNoteOff();
        testAllSoundOffImmediate();
        testVariableAndZeroBlocks();
        testBurstBlockInvariant();
        testBurstAttackPositions();
        testDisableMinFadePreservesTransients();
        testReversePlayback();
        testSlotPan();
        testMasterSoftClip();
        testVoiceStealingIsClickFree();
    }

private:
    void testNoteOffsets()
    {
        beginTest("Note offsets render at the requested sample");

        DicerEngine engine;
        prepareWithOneSecondSample(engine, 128);

        juce::AudioBuffer<float> buffer(2, 128);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 37);

        engine.process(buffer, midi, makeParameters());

        expectEquals(peakBetween(buffer, 0, 37), 0.0f);
        expect(peakBetween(buffer, 38, 100) > 0.05f);
    }

    void testSameOffsetOrdering()
    {
        beginTest("Events at the same offset keep their order");

        {
            DicerEngine engine;
            prepareWithOneSecondSample(engine, 128);

            juce::AudioBuffer<float> buffer(2, 128);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::allSoundOff(1), 37);
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 37);

            engine.process(buffer, midi, makeParameters());
            expect(peakBetween(buffer, 38, 128) > 0.05f);
        }

        {
            DicerEngine engine;
            prepareWithOneSecondSample(engine, 128);

            juce::AudioBuffer<float> buffer(2, 128);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 37);
            midi.addEvent(juce::MidiMessage::allSoundOff(1), 37);

            engine.process(buffer, midi, makeParameters());
            expectEquals(peakBetween(buffer, 0, 128), 0.0f);
        }
    }

    void testRepeatedChannelNotes()
    {
        beginTest("Repeated notes on one channel stay held until every note off");

        DicerEngine engine;
        prepareWithOneSecondSample(engine, 512);

        const auto parameters = makeParameters();

        {
            juce::AudioBuffer<float> buffer(2, 512);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 0);
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 8);
            engine.process(buffer, midi, parameters);
        }

        {
            juce::AudioBuffer<float> buffer(2, 512);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
            engine.process(buffer, midi, parameters);
            expect(peakBetween(buffer, 400, 512) > 0.05f);
        }

        {
            juce::AudioBuffer<float> buffer(2, 512);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
            engine.process(buffer, midi, parameters);
            expectEquals(peakBetween(buffer, 0, 512), 0.0f);
        }
    }

    void testAllSoundOffImmediate()
    {
        beginTest("All sound off stops voices and the master envelope immediately");

        DicerEngine engine;
        prepareWithOneSecondSample(engine, 128);

        const auto parameters = makeParameters();

        juce::AudioBuffer<float> buffer(2, 128);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 0);
        midi.addEvent(juce::MidiMessage::allSoundOff(1), 37);
        engine.process(buffer, midi, parameters);

        expect(peakBetween(buffer, 0, 37) > 0.05f);
        expectEquals(peakBetween(buffer, 37, 128), 0.0f);
        expect(! engine.hasActiveOutput());
    }

    void testVariableAndZeroBlocks()
    {
        beginTest("Output does not depend on block size and zero blocks are safe");

        const auto parameters = makeParameters();
        const std::vector<TimedEvent> events {
            { 50, juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)) },
            { 300, juce::MidiMessage::noteOff(1, 60) },
            { 301, juce::MidiMessage::noteOn(1, 64, static_cast<juce::uint8>(90)) },
            { 900, juce::MidiMessage::noteOff(1, 64) }
        };

        DicerEngine smallBlocks;
        prepareWithOneSecondSample(smallBlocks, 32);
        const auto small = renderInBlocks(smallBlocks, parameters, events, 32, 4096, true);

        DicerEngine largeBlocks;
        prepareWithOneSecondSample(largeBlocks, 128);
        const auto large = renderInBlocks(largeBlocks, parameters, events, 128, 4096);

        expectEquals(static_cast<int>(small.size()), 4096);
        expectEquals(static_cast<int>(large.size()), 4096);

        float maximumDifference = 0.0f;
        for (size_t i = 0; i < juce::jmin(small.size(), large.size()); ++i)
            maximumDifference = juce::jmax(maximumDifference, std::abs(small[i] - large[i]));

        expect(maximumDifference <= 1.0e-6f);
    }


    void testCrossChannelNoteOff()
    {
        beginTest("Note off on one channel does not release another channel's note");

        DicerEngine engine;
        prepareWithOneSecondSample(engine, 512);
        const auto parameters = makeParameters();

        {
            juce::AudioBuffer<float> buffer(2, 512);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 0);
            midi.addEvent(juce::MidiMessage::noteOn(2, 64, static_cast<juce::uint8>(100)), 0);
            midi.addEvent(juce::MidiMessage::noteOff(1, 60), 100);
            engine.process(buffer, midi, parameters);
            expect(peakBetween(buffer, 400, 512) > 0.05f);
        }

        {
            juce::AudioBuffer<float> buffer(2, 512);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOff(2, 64), 0);
            engine.process(buffer, midi, parameters);
            expectEquals(peakBetween(buffer, 0, 512), 0.0f);
        }
    }

    void testBurstAttackPositions()
    {
        beginTest("Burst attacks land at the same samples for small and large blocks");

        auto parameters = makeParameters();
        parameters.global.burst = true;
        parameters.global.burstRate = 30.0f;

        const std::vector<TimedEvent> events {
            { 0, juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)) }
        };

        DicerEngine smallBlocks;
        prepareWithOneSecondSample(smallBlocks, 32);
        const auto small = renderInBlocks(smallBlocks, parameters, events, 32, 96000);

        DicerEngine largeBlocks;
        prepareWithOneSecondSample(largeBlocks, 512);
        const auto large = renderInBlocks(largeBlocks, parameters, events, 512, 96000);

        expectEquals(static_cast<int>(small.size()), static_cast<int>(large.size()));
        expect(largeBlocks.triggeredNoteCount() > 10);

        float maximumDifference = 0.0f;
        for (size_t i = 0; i < juce::jmin(small.size(), large.size()); ++i)
            maximumDifference = juce::jmax(maximumDifference, std::abs(small[i] - large[i]));

        expect(maximumDifference <= 1.0e-6f);
    }

    void testBurstBlockInvariant()
    {
        beginTest("Burst scheduling does not drift with block size");

        const auto parameters = []
        {
            auto p = makeParameters();
            p.global.burst = true;
            p.global.burstRate = 7.3f;
            return p;
        }();

        const std::vector<TimedEvent> events {
            { 0, juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)) }
        };

        const int totalSamples = static_cast<int>(60.0 * testSampleRate);

        DicerEngine smallBlocks;
        prepareWithOneSecondSample(smallBlocks, 17);
        renderInBlocks(smallBlocks, parameters, events, 17, totalSamples);

        DicerEngine largeBlocks;
        prepareWithOneSecondSample(largeBlocks, 512);
        renderInBlocks(largeBlocks, parameters, events, 512, totalSamples);

        const auto smallCount = smallBlocks.triggeredNoteCount();
        const auto largeCount = largeBlocks.triggeredNoteCount();

        expectEquals(smallCount, largeCount);

        const auto repeats = static_cast<double>(largeCount) - 1.0;
        const auto expectedRepeats = std::floor(60.0 * 7.3);
        expect(std::abs(repeats - expectedRepeats) <= 1.0);
    }

    void testDisableMinFadePreservesTransients()
    {
        beginTest("Disable min fade bypasses fade-in and fade-out at sample 0 and end");

        DicerEngine engine;
        prepareWithOneSecondSample(engine, 128);

        auto parameters = makeParameters();
        parameters.slots[0].startFadeLengthMs = 20.0f;
        parameters.slots[0].fadeLengthMs = 20.0f;
        parameters.global.disableMinFade = true;

        juce::AudioBuffer<float> buffer(2, 128);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
        engine.process(buffer, midi, parameters);

        expect(std::abs(buffer.getSample(0, 0) - 0.5f) < 1.0e-4f);
        expect(std::abs(buffer.getSample(0, 64) - 0.5f) < 1.0e-4f);
    }

    void testReversePlayback()
    {
        beginTest("Reverse plays the selected region backwards");

        DicerEngine engine;
        engine.prepare({ testSampleRate, 128, 2 });

        juce::AudioBuffer<float> ramp(1, 200);
        for (int i = 0; i < 200; ++i)
            ramp.setSample(0, i, static_cast<float>(i) / 200.0f);
        engine.setSample(0, ramp, testSampleRate);

        auto parameters = makeParameters();
        parameters.global.disableMinFade = true;
        parameters.slots[0].reverse = true;

        juce::AudioBuffer<float> output(2, 128);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
        engine.process(output, midi, parameters);

        expect(output.getSample(0, 0) > 0.9f);
        expect(output.getSample(0, 10) > output.getSample(0, 50));
        expect(output.getSample(0, 50) > output.getSample(0, 100));
    }

    void testSlotPan()
    {
        beginTest("Slot pan attenuates the opposite channel");

        DicerEngine engine;
        prepareWithOneSecondSample(engine, 128);

        auto parameters = makeParameters();
        parameters.global.disableMinFade = true;
        parameters.slots[0].pan = -1.0f;

        {
            juce::AudioBuffer<float> output(2, 128);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
            engine.process(output, midi, parameters);

            expect(output.getMagnitude(0, 0, 128) > 0.45f);
            expect(output.getMagnitude(1, 0, 128) < 1.0e-4f);
        }

        parameters.slots[0].pan = 1.0f;
        engine.stopAllVoices();
        {
            juce::AudioBuffer<float> output(2, 128);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
            engine.process(output, midi, parameters);

            expect(output.getMagnitude(0, 0, 128) < 1.0e-4f);
            expect(output.getMagnitude(1, 0, 128) > 0.45f);
        }
    }

    void testMasterSoftClip()
    {
        beginTest("Master soft clipper tames peaks over threshold while keeping moderate levels linear");

        DicerEngine engine;
        engine.prepare({ testSampleRate, 128, 2 });

        auto parameters = makeParameters();
        parameters.global.disableMinFade = true;
        parameters.global.masterSoftClip = true;

        engine.setSample(0, makeConstantSample(4800, 0.5f), testSampleRate);
        {
            juce::AudioBuffer<float> output(2, 128);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
            engine.process(output, midi, parameters);
            expect(std::abs(output.getSample(0, 10) - 0.5f) < 1.0e-4f);
        }

        engine.stopAllVoices();
        engine.setSample(0, makeConstantSample(4800, 2.5f), testSampleRate);
        {
            juce::AudioBuffer<float> output(2, 128);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
            engine.process(output, midi, parameters);
            expect(output.getMagnitude(0, 0, 128) < 1.0f);
        }
    }

    void testVoiceStealingIsClickFree()
    {
        beginTest("Stealing a voice retires it smoothly instead of cutting abruptly");

        DicerEngine engine;
        prepareWithOneSecondSample(engine, 512);

        auto parameters = makeParameters();
        parameters.global.voices = 1;
        parameters.global.disableMinFade = true;

        juce::AudioBuffer<float> output(2, 512);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
        midi.addEvent(juce::MidiMessage::noteOn(1, 62, 1.0f), 100);
        engine.process(output, midi, parameters);

        // During the 5 ms retirement overlap right after sample 100, output stays smooth and non-zero.
        expect(output.getSample(0, 105) > 0.5f);
    }
};

static EngineTimingTests engineTimingTests;
