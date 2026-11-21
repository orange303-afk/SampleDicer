#include "OfflineExporter.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <cstdio>

#if JUCE_WINDOWS
 #include <windows.h>
#endif

#include "Engine/DicerEngine.h"

namespace
{
bool replaceFileAtomically(const juce::File& source, const juce::File& destination)
{
#if JUCE_WINDOWS
    return MoveFileExW(source.getFullPathName().toWideCharPointer(),
                       destination.getFullPathName().toWideCharPointer(),
                       MOVEFILE_REPLACE_EXISTING) != 0;
#else
    return std::rename(source.getFullPathName().toRawUTF8(),
                       destination.getFullPathName().toRawUTF8()) == 0;
#endif
}
} // namespace

class OfflineExporter::ExportJob final : public juce::ThreadPoolJob
{
public:
    ExportJob(OfflineExporter& ownerToUse,
              juce::uint64 jobId,
              Request requestToUse,
              FileCompletion completionToUse)
        : juce::ThreadPoolJob("SampleDicerExport"),
          owner(ownerToUse),
          id(jobId),
          request(std::move(requestToUse)),
          completion(std::move(completionToUse))
    {
    }

    JobStatus runJob() override
    {
        FileResult result;
        result.destination = request.destination;

        const auto temp = request.destination.getSiblingFile(
            "." + request.destination.getFileNameWithoutExtension() + "-"
            + juce::String(juce::Random::getSystemRandom().nextInt(1000000)) + ".part");
        temp.deleteFile();

        std::unique_ptr<juce::OutputStream> stream = temp.createOutputStream();
        if (stream == nullptr)
        {
            result.error = "The export file cannot be created in the selected folder.";
            return finish(result);
        }

        std::unique_ptr<juce::AudioFormat> format = request.useAiff
            ? std::unique_ptr<juce::AudioFormat>(new juce::AiffAudioFormat())
            : std::unique_ptr<juce::AudioFormat>(new juce::WavAudioFormat());

        const auto options = juce::AudioFormatWriterOptions {}
                                 .withSampleRate(request.snapshot.sampleRate)
                                 .withNumChannels(2)
                                 .withBitsPerSample(24);
        auto writer = format->createWriterFor(stream, options);
        if (writer == nullptr)
        {
            temp.deleteFile();
            result.error = "The audio writer could not be created.";
            return finish(result);
        }

        auto writeFailed = false;
        const auto rendered = render(request.snapshot, [&](const juce::AudioBuffer<float>& block)
        {
            if (owner.cancelRequested.load(std::memory_order_acquire) || shouldExit())
                return false;

            if (! writer->writeFromAudioSampleBuffer(block, 0, block.getNumSamples()))
            {
                writeFailed = true;
                return false;
            }

            return true;
        });
        writer.reset();

        if (! rendered.success)
        {
            temp.deleteFile();
            result.cancelled = rendered.cancelled && ! writeFailed;
            result.error = writeFailed ? "Writing the audio file failed." : rendered.error;
            return finish(result);
        }

        if (! replaceFileAtomically(temp, request.destination))
        {
            temp.deleteFile();
            result.error = "The export file cannot be created in the selected folder.";
            return finish(result);
        }

        result.success = true;
        result.clipped = rendered.clipped;
        result.error = rendered.clipped ? rendered.error : juce::String {};
        return finish(result);
    }

private:
    JobStatus finish(const FileResult& result)
    {
        if (auto callback = completion)
        {
            juce::MessageManager::callAsync([callback, result]
            {
                callback(result);
            });
        }

        owner.activeJob.store(0, std::memory_order_release);
        owner.cancelRequested.store(false, std::memory_order_release);
        return jobHasFinished;
    }

    OfflineExporter& owner;
    juce::uint64 id;
    Request request;
    FileCompletion completion;

    JUCE_DECLARE_NON_COPYABLE(ExportJob)
};

OfflineExporter::OfflineExporter() = default;

OfflineExporter::~OfflineExporter()
{
    shutdown();
}

juce::uint64 OfflineExporter::start(Request request, FileCompletion completion)
{
    if (activeJob.load(std::memory_order_acquire) != 0)
        return 0;

    const auto id = nextJob.fetch_add(1, std::memory_order_relaxed) + 1;
    activeJob.store(id, std::memory_order_release);
    cancelRequested.store(false, std::memory_order_release);

    pool.addJob(new ExportJob(*this, id, std::move(request), std::move(completion)), true);
    return id;
}

void OfflineExporter::cancel(juce::uint64 jobId)
{
    const auto current = activeJob.load(std::memory_order_acquire);
    if (current != 0 && (jobId == 0 || jobId == current))
        cancelRequested.store(true, std::memory_order_release);
}

bool OfflineExporter::isRunning() const noexcept
{
    return activeJob.load(std::memory_order_acquire) != 0;
}

juce::uint64 OfflineExporter::activeJobId() const noexcept
{
    return activeJob.load(std::memory_order_acquire);
}

void OfflineExporter::shutdown()
{
    cancelRequested.store(true, std::memory_order_release);
    pool.removeAllJobs(true, 10000);
    activeJob.store(0, std::memory_order_release);
}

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

    auto engine = std::make_unique<DicerEngine>();
    engine->prepare({ snapshot.sampleRate, blockSize, 2 });
    engine->setRandomSeed(snapshot.seed);

    auto parameters = snapshot.parameters;
    parameters.global.burst = false;

    for (int slot = 0; slot < 4; ++slot)
        if (const auto& sample = snapshot.samples[static_cast<size_t>(slot)])
            if (sample->audio.getNumSamples() > 1)
                engine->setPreloadedSample(slot, sample.get());

    const auto maximumSamples = static_cast<juce::int64>(snapshot.sampleRate * maximumSeconds);
    auto noteOffSent = false;
    auto processedAnyBlock = false;

    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, triggerNote, 1.0f), 0);

    while (result.renderedSamples < maximumSamples)
    {
        const auto remaining = static_cast<int>(juce::jmin<juce::int64>(
            blockSize, maximumSamples - result.renderedSamples));

        if (processedAnyBlock && ! noteOffSent && ! engine->hasActiveVoices())
        {
            midi.addEvent(juce::MidiMessage::noteOff(1, triggerNote), 0);
            noteOffSent = true;
        }

        juce::AudioBuffer<float> block(2, remaining);
        engine->process(block, midi, parameters);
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

        if (noteOffSent && ! engine->hasActiveOutput())
            break;
    }

    if (engine->hasActiveOutput())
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
