#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include "Engine/DicerEngine.h"
#include "Engine/SampleExchange.h"
#include "Services/SampleLoader.h"

namespace
{
juce::File createTestWav(const juce::File& directory,
                         const juce::String& name,
                         float value,
                         int numSamples = 48000,
                         double sampleRate = 48000.0)
{
    auto file = directory.getChildFile(name);
    file.deleteFile();

    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    if (stream == nullptr)
        return {};

    juce::WavAudioFormat format;
    const auto options = juce::AudioFormatWriterOptions {}
                             .withSampleRate(sampleRate)
                             .withNumChannels(1)
                             .withBitsPerSample(16);

    auto writer = format.createWriterFor(stream, options);
    if (writer == nullptr)
        return {};

    juce::AudioBuffer<float> buffer(1, numSamples);
    juce::FloatVectorOperations::fill(buffer.getWritePointer(0), value, numSamples);
    writer->writeFromAudioSampleBuffer(buffer, 0, numSamples);
    writer.reset();
    return file;
}

SampleData makeData(float value, int numSamples = 1000, double sampleRate = 48000.0)
{
    SampleData data;
    data.audio.setSize(1, numSamples);
    juce::FloatVectorOperations::fill(data.audio.getWritePointer(0), value, numSamples);
    data.sourceRate = sampleRate;
    return data;
}

float firstSample(const juce::AudioBuffer<float>& buffer)
{
    return buffer.getNumSamples() > 0 ? buffer.getSample(0, 0) : 0.0f;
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

bool waitForRequest(SampleLoader& loader,
                    juce::uint64 request,
                    SampleLoader::Completion& completion,
                    int timeoutMs = 5000)
{
    const auto start = juce::Time::currentTimeMillis();
    while (juce::Time::currentTimeMillis() - start < timeoutMs)
    {
        while (loader.popCompletion(completion))
            if (completion.request == request)
                return true;

        juce::Thread::sleep(2);
    }

    return false;
}
} // namespace

class SampleExchangeTests final : public juce::UnitTest
{
public:
    SampleExchangeTests() : juce::UnitTest("SampleExchange", "SampleExchange") {}

    void runTest() override
    {
        testAllocationBudget();
        testQueueFullIsBounded();
        testReclaimFreesOnlyUnusedEntries();
        testLatestLoadWins();
        testClearDuringDecodeWins();
        testInvalidFileReportsError();
        testOtherSlotsStayAudibleWhileReplacing();
        testAuditionIsCappedAtSixtySeconds();
    }

private:
    void testAllocationBudget()
    {
        beginTest("Allocation respects the memory budget");

        SampleExchange exchange;
        expect(exchange.allocate(makeData(0.5f), 100) == -1);
        expect(exchange.allocate(makeData(0.5f), 100000) >= 0);
    }

    void testQueueFullIsBounded()
    {
        beginTest("The publish queue is bounded and reports failure");

        SampleExchange exchange;
        const auto index = exchange.allocate(makeData(0.5f), 0);
        expect(index >= 0);

        auto published = 0;
        for (int i = 0; i < SampleExchange::queueCapacity; ++i)
            if (exchange.publish(0, index))
                ++published;

        expectEquals(published, SampleExchange::queueCapacity);
        expect(! exchange.publish(0, index));
    }

    void testReclaimFreesOnlyUnusedEntries()
    {
        beginTest("Reclaim frees entries only after the audio side releases them");

        SampleExchange exchange;
        std::array<SampleExchange::AudioState, SampleExchange::targetCount> states;

        const auto oldIndex = exchange.allocate(makeData(0.2f), 0);
        expect(exchange.publish(0, oldIndex));
        exchange.consume(states);

        const auto newIndex = exchange.allocate(makeData(0.7f), 0);
        expect(exchange.publish(0, newIndex));

        expectEquals(exchange.allocatedCount(), 2);
        exchange.reclaim();
        expectEquals(exchange.allocatedCount(), 2);

        exchange.consume(states);
        exchange.reclaim();
        expectEquals(exchange.allocatedCount(), 1);
        expect(states[0].index == newIndex);
    }

    void testLatestLoadWins()
    {
        beginTest("The latest load request wins");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();

        const auto fileA = createTestWav(folder, "a.wav", 0.2f);
        const auto fileB = createTestWav(folder, "b.wav", 0.7f);
        expect(fileA.existsAsFile());
        expect(fileB.existsAsFile());

        SampleExchange exchange;
        SampleLoader loader(exchange);

        loader.requestLoad(0, fileA);
        const auto requestB = loader.requestLoad(0, fileB);

        SampleLoader::Completion completion;
        expect(waitForRequest(loader, requestB, completion));
        expect(completion.success);

        juce::AudioBuffer<float> published;
        double sourceRate = 0.0;
        expect(exchange.copyPublished(0, published, sourceRate));
        expect(std::abs(firstSample(published) - 0.7f) < 0.01f);
    }

    void testClearDuringDecodeWins()
    {
        beginTest("Clearing a slot while it decodes leaves the slot empty");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto file = createTestWav(folder, "long.wav", 0.4f, 240000);

        SampleExchange exchange;
        SampleLoader loader(exchange);

        loader.requestLoad(0, file);
        loader.requestClear(0);

        juce::Thread::sleep(300);

        std::array<SampleExchange::AudioState, SampleExchange::targetCount> states;
        exchange.consume(states);
        expect(states[0].data == nullptr);
        expect(! exchange.hasPublished(0));
    }

    void testInvalidFileReportsError()
    {
        beginTest("An unreadable file reports an error and publishes nothing");

        SampleExchange exchange;
        SampleLoader loader(exchange);

        const auto request = loader.requestLoad(1, juce::File("/nonexistent/sample.wav"));

        SampleLoader::Completion completion;
        expect(waitForRequest(loader, request, completion));
        expect(! completion.success);
        expect(completion.error.isNotEmpty());
        expect(! exchange.hasPublished(1));
    }


    void testAuditionIsCappedAtSixtySeconds()
    {
        beginTest("Audition decodes at most sixty seconds");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto file = createTestWav(folder, "long.wav", 0.3f, 65 * 48000);

        SampleExchange exchange;
        SampleLoader loader(exchange);
        const auto request = loader.requestAudition(file);

        SampleLoader::Completion completion;
        expect(waitForRequest(loader, request, completion));
        expect(completion.success);

        juce::AudioBuffer<float> published;
        double sourceRate = 0.0;
        expect(exchange.copyPublished(SampleExchange::auditionTarget, published, sourceRate));
        expect(published.getNumSamples() <= 60 * 48000 + 1);
        expect(published.getNumSamples() > 59 * 48000);
    }

    void testOtherSlotsStayAudibleWhileReplacing()
    {
        beginTest("Replacing one slot does not silence the others");

        DicerEngine engine;
        engine.prepare({ 48000.0, 512, 2 });
        engine.setSample(0, makeData(0.5f, 48000).audio, 48000.0);

        const auto parameters = makeParameters();
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 0);

        for (int block = 0; block < 8; ++block)
        {
            if (block > 0)
            {
                auto replacement = makeData(0.1f * static_cast<float>(block), 48000);
                const auto index = engine.sampleExchange().allocate(std::move(replacement), 0);
                expect(index >= 0);
                expect(engine.sampleExchange().publish(1, index));
            }

            juce::AudioBuffer<float> output(2, 512);
            juce::MidiBuffer blockMidi;
            if (block == 0)
                blockMidi = midi;

            engine.process(output, blockMidi, parameters);
            expect(output.getMagnitude(0, 0, 512) > 0.05f);
        }
    }
};

static SampleExchangeTests sampleExchangeTests;
