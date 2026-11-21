#include <juce_audio_basics/juce_audio_basics.h>

#include "Engine/DicerEngine.h"
#include "Engine/ResamplingVoice.h"

namespace
{
constexpr double testSampleRate = 48000.0;

std::vector<float> makeRamp(int length)
{
    std::vector<float> ramp(static_cast<size_t>(length));
    for (int i = 0; i < length; ++i)
        ramp[static_cast<size_t>(i)] = static_cast<float>(i);

    return ramp;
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
} // namespace

class ResamplingTests final : public juce::UnitTest
{
public:
    ResamplingTests() : juce::UnitTest("Resampling", "Resampling") {}

    void runTest() override
    {
        ResamplingVoice::initialiseTables();
        testFractionalPosition();
        testPositionDoesNotDependOnCallGrouping();
        testSourceBoundaries();
        testRateAndPitchExtremes();
        testMonoSampleFeedsBothChannels();
        testPitchChangesRenderedDuration();
    }

private:
    void testFractionalPosition()
    {
        beginTest("Fractional source positions are interpolated");

        const auto ramp = makeRamp(64);
        ResamplingVoice voice;
        voice.prepare(static_cast<double>(testSampleRate), testSampleRate, 0.0);

        for (const auto position : { 10.0, 10.25, 10.5, 10.75 })
        {
            voice.reset(position);
            const auto value = voice.read(ramp.data(), static_cast<int>(ramp.size()));
            expect(std::abs(value - static_cast<float>(position)) < 0.05f);
        }
    }

    void testPositionDoesNotDependOnCallGrouping()
    {
        beginTest("Advancing a voice does not depend on how reads are grouped");

        const auto ramp = makeRamp(2048);

        ResamplingVoice continuous;
        continuous.prepare(24000.0, 48000.0, 0.0);
        continuous.reset(0.0);
        for (int i = 0; i < 100; ++i)
        {
            juce::ignoreUnused(continuous.read(ramp.data(), static_cast<int>(ramp.size())));
            continuous.advance();
        }

        ResamplingVoice direct;
        direct.prepare(24000.0, 48000.0, 0.0);
        direct.reset(continuous.position());

        expect(std::abs(continuous.read(ramp.data(), static_cast<int>(ramp.size()))
                        - direct.read(ramp.data(), static_cast<int>(ramp.size()))) < 1.0e-4f);
    }

    void testSourceBoundaries()
    {
        beginTest("Reads outside the source are silent and finite");

        const auto ramp = makeRamp(32);
        ResamplingVoice voice;
        voice.prepare(static_cast<double>(testSampleRate), testSampleRate, 0.0);

        voice.reset(31.75);
        expect(std::isfinite(voice.read(ramp.data(), 32)));

        voice.reset(-1.0);
        expectEquals(voice.read(ramp.data(), 32), 0.0f);

        voice.reset(32.5);
        expectEquals(voice.read(ramp.data(), 32), 0.0f);
    }

    void testRateAndPitchExtremes()
    {
        beginTest("Extreme rates and pitches stay finite");

        const auto ramp = makeRamp(4096);

        for (const auto rates : { std::pair<double, double> { 44100.0, 48000.0 },
                                  std::pair<double, double> { 96000.0, 44100.0 },
                                  std::pair<double, double> { 8000.0, 192000.0 } })
        {
            for (const auto pitch : { -24.0, 0.0, 24.0, 67.0 })
            {
                ResamplingVoice voice;
                voice.prepare(rates.first, rates.second, pitch);
                voice.reset(100.0);
                for (int i = 0; i < 64; ++i)
                {
                    expect(std::isfinite(voice.read(ramp.data(), static_cast<int>(ramp.size()))));
                    voice.advance();
                }
            }
        }
    }

    void testMonoSampleFeedsBothChannels()
    {
        beginTest("A mono sample feeds both output channels");

        DicerEngine engine;
        engine.prepare({ testSampleRate, 128, 2 });

        juce::AudioBuffer<float> sample(1, 48000);
        juce::FloatVectorOperations::fill(sample.getWritePointer(0), 0.5f, 48000);
        engine.setSample(0, sample, testSampleRate);

        juce::AudioBuffer<float> output(2, 128);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 0);
        engine.process(output, midi, makeParameters());

        expect(output.getMagnitude(0, 0, 128) > 0.05f);
        for (int i = 0; i < 128; ++i)
            expectEquals(output.getSample(0, i), output.getSample(1, i));
    }

    void testPitchChangesRenderedDuration()
    {
        beginTest("Pitch +12 renders half as many output samples");

        DicerEngine engine;
        engine.prepare({ testSampleRate, 4096, 2 });

        juce::AudioBuffer<float> sample(1, 2000);
        juce::FloatVectorOperations::fill(sample.getWritePointer(0), 0.5f, 2000);
        engine.setSample(0, sample, testSampleRate);

        auto parameters = makeParameters();
        parameters.slots[0].pitch = 12.0f;
        parameters.slots[0].fadeLengthMs = 1.0f;

        juce::AudioBuffer<float> output(2, 4096);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 0);
        engine.process(output, midi, parameters);

        int soundingSamples = 0;
        for (int i = 0; i < output.getNumSamples(); ++i)
            if (std::abs(output.getSample(0, i)) > 1.0e-6f)
                ++soundingSamples;

        expect(std::abs(soundingSamples - 1000) <= 2);
    }
};

static ResamplingTests resamplingTests;
