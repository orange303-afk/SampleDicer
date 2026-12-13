#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include "Engine/DicerEngine.h"
#include "Engine/RenderTypes.h"
#include "Services/OfflineExporter.h"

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

    for (auto& slot : parameters.slots)
    {
        slot.startFadeLengthMs = 1.0f;
        slot.fadeLengthMs = 1.0f;
    }

    return parameters;
}

RenderSnapshot makeSnapshot(float value = 0.5f,
                            int numSamples = 24000,
                            ParameterSnapshot parameters = makeParameters(),
                            uint32_t seed = 12345,
                            double rate = testSampleRate)
{
    RenderSnapshot snapshot;
    snapshot.parameters = parameters;
    snapshot.sampleRate = rate;
    snapshot.seed = seed;

    auto data = std::make_shared<SampleData>();
    data->audio.setSize(1, numSamples);
    juce::FloatVectorOperations::fill(data->audio.getWritePointer(0), value, numSamples);
    data->sourceRate = rate;
    snapshot.samples[0] = std::move(data);
    return snapshot;
}

std::vector<float> collect(const OfflineExporter::Result& result,
                           const std::vector<juce::AudioBuffer<float>>& blocks)
{
    juce::ignoreUnused(result);
    std::vector<float> samples;
    for (const auto& block : blocks)
        for (int channel = 0; channel < block.getNumChannels(); ++channel)
            for (int i = 0; i < block.getNumSamples(); ++i)
                samples.push_back(block.getSample(channel, i));

    return samples;
}

OfflineExporter::Result renderSnapshot(const RenderSnapshot& snapshot, std::vector<float>& samples)
{
    std::vector<juce::AudioBuffer<float>> blocks;
    auto result = OfflineExporter::render(snapshot, [&blocks](const juce::AudioBuffer<float>& block)
    {
        blocks.push_back(block);
        return true;
    });

    samples = collect(result, blocks);
    return result;
}
} // namespace

namespace
{
bool runExportJob(OfflineExporter& exporter,
                  OfflineExporter::Request request,
                  OfflineExporter::FileResult& result,
                  int timeoutMs = 10000)
{
    auto done = false;
    exporter.start(std::move(request), [&](const OfflineExporter::FileResult& finished)
    {
        result = finished;
        done = true;
    });

    const auto start = juce::Time::currentTimeMillis();
    while (juce::Time::currentTimeMillis() - start < timeoutMs)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
        if (done)
            return true;
    }

    return done;
}

juce::String readFileText(const juce::File& file)
{
    return file.loadFileAsString();
}
} // namespace

class ExportTests final : public juce::UnitTest
{
public:
    ExportTests() : juce::UnitTest("Export", "Export") {}

    void runTest() override
    {
        testRealtimeOfflineParity();
        testRandomModesParity();
        testMasterEnvelopeIsIncluded();
        testSingleTriggerIgnoresBurst();
        testSnapshotIsStableDuringLoad();
        testDurationLimitIsReported();
        testCancelLeavesDestinationUntouched();
        testDiskWriteFailureIsReported();
        testExistingFileIsPreservedOnFailure();
        testClippingIsReported();
        testPcmFormatIs24BitStereo();
        testDisableMinFadeOfflineExport();
    }

private:
    void testRealtimeOfflineParity()
    {
        beginTest("Offline render matches the realtime engine path");

        const auto snapshot = makeSnapshot();

        std::vector<float> offlineSamples;
        const auto offline = renderSnapshot(snapshot, offlineSamples);
        expect(offline.success);

        DicerEngine engine;
        engine.prepare({ testSampleRate, OfflineExporter::blockSize, 2 });
        engine.setRandomSeed(snapshot.seed);
        engine.setSample(0, snapshot.samples[0]->audio, snapshot.samples[0]->sourceRate);

        std::vector<float> realtimeSamples;
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
        auto noteOffSent = false;
        auto first = true;

        while (true)
        {
            if (! first && ! noteOffSent && ! engine.hasActiveVoices())
            {
                midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
                noteOffSent = true;
            }

            const auto remaining = static_cast<int>(juce::jmin<juce::int64>(
                OfflineExporter::blockSize,
                static_cast<juce::int64>(testSampleRate * OfflineExporter::maximumSeconds) - static_cast<juce::int64>(realtimeSamples.size() / 2)));
            if (remaining <= 0)
                break;

            juce::AudioBuffer<float> block(2, remaining);
            engine.process(block, midi, snapshot.parameters);
            midi.clear();
            first = false;

            for (int channel = 0; channel < 2; ++channel)
                for (int i = 0; i < remaining; ++i)
                    realtimeSamples.push_back(block.getSample(channel, i));

            if (noteOffSent && ! engine.hasActiveOutput())
                break;
        }

        expectEquals(static_cast<int>(offlineSamples.size()), static_cast<int>(realtimeSamples.size()));

        float maximumDifference = 0.0f;
        for (size_t i = 0; i < juce::jmin(offlineSamples.size(), realtimeSamples.size()); ++i)
            maximumDifference = juce::jmax(maximumDifference, std::abs(offlineSamples[i] - realtimeSamples[i]));

        expect(maximumDifference <= 1.0e-6f);
    }

    void testRandomModesParity()
    {
        beginTest("Seeded PTE and glitch renders are deterministic");

        auto parameters = makeParameters();
        parameters.global.pte = true;
        parameters.global.glitchMode = true;

        const auto snapshot = makeSnapshot(0.4f, 48000, parameters, 777);

        std::vector<float> first;
        std::vector<float> second;
        expect(renderSnapshot(snapshot, first).success);
        expect(renderSnapshot(snapshot, second).success);

        expectEquals(static_cast<int>(first.size()), static_cast<int>(second.size()));

        float maximumDifference = 0.0f;
        for (size_t i = 0; i < juce::jmin(first.size(), second.size()); ++i)
            maximumDifference = juce::jmax(maximumDifference, std::abs(first[i] - second[i]));

        expect(maximumDifference <= 1.0e-6f);
    }

    void testMasterEnvelopeIsIncluded()
    {
        beginTest("Master envelope and gain are applied to the export");

        auto loudParameters = makeParameters();
        auto quietParameters = makeParameters();
        quietParameters.global.masterSustain = 0.25f;

        std::vector<float> loud;
        std::vector<float> quiet;
        expect(renderSnapshot(makeSnapshot(0.5f, 24000, loudParameters), loud).success);
        expect(renderSnapshot(makeSnapshot(0.5f, 24000, quietParameters), quiet).success);

        float loudPeak = 0.0f;
        float quietPeak = 0.0f;
        for (const auto sample : loud)
            loudPeak = juce::jmax(loudPeak, std::abs(sample));
        for (const auto sample : quiet)
            quietPeak = juce::jmax(quietPeak, std::abs(sample));

        expect(loudPeak > 0.4f);
        expect(std::abs(quietPeak / loudPeak - 0.25f) < 0.03f);
    }

    void testSingleTriggerIgnoresBurst()
    {
        beginTest("Quick export renders one trigger even when Burst is enabled");

        auto parameters = makeParameters();
        parameters.global.burst = true;
        parameters.global.burstRate = 30.0f;

        std::vector<float> samples;
        const auto result = renderSnapshot(makeSnapshot(0.5f, 4800, parameters), samples);
        expect(result.success);
        expect(result.renderedSamples < static_cast<juce::int64>(testSampleRate * 1.0));
    }

    void testSnapshotIsStableDuringLoad()
    {
        beginTest("A captured snapshot keeps its audio while the live engine loads another sample");

        DicerEngine engine;
        engine.prepare({ testSampleRate, 512, 2 });

        juce::AudioBuffer<float> first(1, 4800);
        juce::FloatVectorOperations::fill(first.getWritePointer(0), 0.2f, 4800);
        engine.setSample(0, first, testSampleRate);

        auto snapshot = engine.captureRenderSnapshot(makeParameters(), testSampleRate, 5);
        expect(snapshot.hasAnySample());

        juce::AudioBuffer<float> second(1, 4800);
        juce::FloatVectorOperations::fill(second.getWritePointer(0), 0.9f, 4800);
        engine.setSample(0, second, testSampleRate);

        std::vector<float> samples;
        const auto result = renderSnapshot(snapshot, samples);
        expect(result.success);

        const auto peak = result.peak;
        expect(std::abs(peak - 0.2f) < 0.02f);
    }


    void testCancelLeavesDestinationUntouched()
    {
        beginTest("Cancelling an export leaves the existing destination untouched");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto destination = folder.getChildFile("cancelled.wav");
        destination.replaceWithText("PRESERVE");

        auto parameters = makeParameters();
        parameters.global.masterReleaseMs = 1000000.0f;

        OfflineExporter exporter;
        OfflineExporter::Request request;
        request.snapshot = makeSnapshot(0.5f, 48000, parameters);
        request.destination = destination;

        OfflineExporter::FileResult result;
        auto done = false;
        exporter.start(std::move(request), [&](const OfflineExporter::FileResult& finished)
        {
            result = finished;
            done = true;
        });

        juce::Thread::sleep(20);
        exporter.cancel(exporter.activeJobId());

        const auto start = juce::Time::currentTimeMillis();
        while (! done && juce::Time::currentTimeMillis() - start < 10000)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(5);

        expect(done);
        expect(result.cancelled);
        expectEquals(readFileText(destination), juce::String("PRESERVE"));
    }

    void testDiskWriteFailureIsReported()
    {
        beginTest("An unwritable destination reports an error");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto destination = folder.getChildFile("missing-folder").getChildFile("out.wav");

        OfflineExporter exporter;
        OfflineExporter::Request request;
        request.snapshot = makeSnapshot();
        request.destination = destination;

        OfflineExporter::FileResult result;
        expect(runExportJob(exporter, std::move(request), result));
        expect(! result.success);
        expect(result.error.isNotEmpty());
    }

    void testExistingFileIsPreservedOnFailure()
    {
        beginTest("A failing export does not delete an existing file");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto destination = folder.getChildFile("existing.wav");
        destination.replaceWithText("KEEP");

        OfflineExporter exporter;
        OfflineExporter::Request request;
        request.snapshot = RenderSnapshot {};
        request.snapshot.sampleRate = testSampleRate;
        request.destination = destination;

        OfflineExporter::FileResult result;
        expect(runExportJob(exporter, std::move(request), result));
        expect(! result.success);
        expectEquals(readFileText(destination), juce::String("KEEP"));
    }

    void testClippingIsReported()
    {
        beginTest("A clipped export succeeds but reports clipping");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto destination = folder.getChildFile("clipped.wav");

        OfflineExporter exporter;
        OfflineExporter::Request request;
        request.snapshot = makeSnapshot(2.0f, 4800);
        request.destination = destination;

        OfflineExporter::FileResult result;
        expect(runExportJob(exporter, std::move(request), result));
        expect(result.success);
        expect(result.clipped);
        expect(result.error.contains("0 dBFS"));
        expect(destination.existsAsFile());
    }

    void testPcmFormatIs24BitStereo()
    {
        beginTest("Exported PCM is stereo 24-bit at the render sample rate");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto destination = folder.getChildFile("format.wav");

        OfflineExporter exporter;
        OfflineExporter::Request request;
        request.snapshot = makeSnapshot(0.3f, 4800);
        request.destination = destination;

        OfflineExporter::FileResult result;
        expect(runExportJob(exporter, std::move(request), result));
        expect(result.success);

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(destination));
        expect(reader != nullptr);
        if (reader == nullptr)
            return;

        expectEquals(static_cast<int>(reader->numChannels), 2);
        expectEquals(static_cast<int>(reader->bitsPerSample), 24);
        expect(std::abs(reader->sampleRate - testSampleRate) < 0.5);
    }

    void testDurationLimitIsReported()
    {
        beginTest("A render longer than the limit reports an error");

        auto parameters = makeParameters();
        parameters.global.masterReleaseMs = 1000000.0f;

        auto snapshot = makeSnapshot(0.5f, 1000, parameters, 12345, 1000.0);

        std::vector<float> samples;
        const auto result = renderSnapshot(snapshot, samples);
        expect(! result.success);
        expect(result.error.contains("600"));
    }

    void testDisableMinFadeOfflineExport()
    {
        beginTest("Offline export honours disableMinFade at sample 0");

        auto parameters = makeParameters();
        parameters.slots[0].startFadeLengthMs = 20.0f;
        parameters.slots[0].fadeLengthMs = 20.0f;
        parameters.global.disableMinFade = true;

        std::vector<float> samples;
        const auto result = renderSnapshot(makeSnapshot(0.5f, 4800, parameters), samples);
        expect(result.success);
        expect(! samples.empty());
        expect(std::abs(samples[0] - 0.5f) < 1.0e-4f);
    }
};

static ExportTests exportTests;
