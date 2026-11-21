#include <juce_audio_basics/juce_audio_basics.h>

#include "Engine/DicerEngine.h"

namespace
{
constexpr double testSampleRate = 48000.0;

ParameterSnapshot makeParameters()
{
    ParameterSnapshot parameters;
    parameters.global.voices = 16;
    parameters.global.masterAttackMs = 0.0f;
    parameters.global.masterDecayMs = 0.0f;
    parameters.global.masterSustain = 1.0f;
    parameters.global.masterReleaseMs = 0.0f;
    return parameters;
}

SampleData makeAuditionData(int numSamples, float value)
{
    SampleData data;
    data.audio.setSize(1, numSamples);
    juce::FloatVectorOperations::fill(data.audio.getWritePointer(0), value, numSamples);
    data.sourceRate = testSampleRate;
    return data;
}
} // namespace

class AuditionTests final : public juce::UnitTest
{
public:
    AuditionTests() : juce::UnitTest("Audition", "Audition") {}

    void runTest() override
    {
        testAuditionStopsAtEnd();
        testStopAllVoicesStopsAudition();
    }

private:
    void testAuditionStopsAtEnd()
    {
        beginTest("Audition stops at the end and does not restart");

        DicerEngine engine;
        engine.prepare({ testSampleRate, 512, 2 });
        engine.startAuditionSample(makeAuditionData(4800, 0.5f));

        const auto parameters = makeParameters();
        float afterEndPeak = 0.0f;

        for (int block = 0; block < 20; ++block)
        {
            juce::AudioBuffer<float> output(2, 512);
            juce::MidiBuffer midi;
            engine.process(output, midi, parameters);

            if (block >= 10)
                afterEndPeak = juce::jmax(afterEndPeak, output.getMagnitude(0, 0, 512));
        }

        expect(! engine.isAuditioning());
        expectEquals(afterEndPeak, 0.0f);
    }

    void testStopAllVoicesStopsAudition()
    {
        beginTest("Stopping all voices stops audition and it stays stopped");

        DicerEngine engine;
        engine.prepare({ testSampleRate, 512, 2 });
        engine.startAuditionSample(makeAuditionData(48000, 0.5f));

        const auto parameters = makeParameters();
        juce::AudioBuffer<float> first(2, 512);
        juce::MidiBuffer midi;
        engine.process(first, midi, parameters);
        expect(first.getMagnitude(0, 0, 512) > 0.05f);

        engine.stopAllVoices();

        juce::AudioBuffer<float> second(2, 512);
        engine.process(second, midi, parameters);
        expect(! engine.isAuditioning());
        expectEquals(second.getMagnitude(0, 0, 512), 0.0f);
    }
};

static AuditionTests auditionTests;
