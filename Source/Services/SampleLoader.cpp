#include "SampleLoader.h"

#include <limits>

SampleLoader::SampleLoader(SampleExchange& exchangeToUse)
    : juce::Thread("SampleDicerSampleLoader"), exchange(exchangeToUse)
{
    formats.registerBasicFormats();
    startThread(juce::Thread::Priority::normal);
}

SampleLoader::~SampleLoader()
{
    cancelAll();
}

void SampleLoader::setFinishedCallback(std::function<void()> callback)
{
    const juce::ScopedLock guard(jobLock);
    onFinished = std::move(callback);
}

juce::uint64 SampleLoader::requestLoad(int slot, const juce::File& file)
{
    if (! juce::isPositiveAndBelow(slot, SampleExchange::slotCount))
        return 0;

    auto request = juce::uint64 {};
    {
        const juce::ScopedLock guard(jobLock);
        request = ++requestCounter;
        latestRequests[static_cast<size_t>(slot)] = request;

        auto job = std::make_unique<Job>();
        job->target = slot;
        job->file = file;
        job->request = request;
        pending[static_cast<size_t>(slot)] = std::move(job);
    }

    wakeWorker();
    return request;
}

juce::uint64 SampleLoader::requestAudition(const juce::File& file)
{
    auto request = juce::uint64 {};
    {
        const juce::ScopedLock guard(jobLock);
        request = ++requestCounter;
        latestRequests[SampleExchange::auditionTarget] = request;

        auto job = std::make_unique<Job>();
        job->target = SampleExchange::auditionTarget;
        job->file = file;
        job->request = request;
        pending[SampleExchange::auditionTarget] = std::move(job);
    }

    wakeWorker();
    return request;
}

juce::uint64 SampleLoader::requestClear(int slot)
{
    if (! juce::isPositiveAndBelow(slot, SampleExchange::slotCount))
        return 0;

    juce::uint64 request = 0;
    {
        const juce::ScopedLock guard(jobLock);
        request = ++requestCounter;
        latestRequests[static_cast<size_t>(slot)] = request;
        pending[static_cast<size_t>(slot)].reset();
    }

    exchange.publishClear(slot);
    wakeWorker();
    return request;
}

bool SampleLoader::popCompletion(Completion& completion)
{
    const juce::ScopedLock guard(jobLock);
    if (completions.empty())
        return false;

    completion = completions.front();
    completions.erase(completions.begin());
    return true;
}

void SampleLoader::cancelAll()
{
    signalThreadShouldExit();
    wakeEvent.signal();

    {
        const juce::ScopedLock guard(jobLock);
        for (auto& job : pending)
            job.reset();
    }

    stopThread(5000);
}

void SampleLoader::run()
{
    while (! threadShouldExit())
    {
        Job job;

        if (! takeNextJob(job))
        {
            wakeEvent.wait(250);
            exchange.reclaim();
            continue;
        }

        if (! isLatest(job))
            continue;

        decodeAndPublish(job);
        exchange.reclaim();
    }
}

bool SampleLoader::takeNextJob(Job& job)
{
    const juce::ScopedLock guard(jobLock);

    for (auto& entry : pending)
    {
        if (entry != nullptr)
        {
            job = *entry;
            entry.reset();
            return true;
        }
    }

    return false;
}

bool SampleLoader::isLatest(const Job& job)
{
    const juce::ScopedLock guard(jobLock);
    return juce::isPositiveAndBelow(job.target, SampleExchange::targetCount)
        && latestRequests[static_cast<size_t>(job.target)] == job.request;
}

void SampleLoader::decodeAndPublish(const Job& job)
{
    std::unique_ptr<juce::AudioFormatReader> reader;

    if (job.file.existsAsFile())
        reader.reset(formats.createReaderFor(job.file));

    if (reader == nullptr)
    {
        postCompletion({ job.target, job.request, false, "The sample file could not be read.", job.file });
        return;
    }

    const auto sourceLength = reader->lengthInSamples;
    const auto sourceChannels = static_cast<int>(reader->numChannels);

    if (sourceLength <= 0 || sourceChannels <= 0 || reader->sampleRate <= 0.0)
    {
        postCompletion({ job.target, job.request, false, "The sample file is empty or invalid.", job.file });
        return;
    }

    const auto channels = juce::jmin(2, sourceChannels);
    auto samplesToRead = sourceLength;
    if (job.target == SampleExchange::auditionTarget)
        samplesToRead = juce::jmin(samplesToRead, static_cast<juce::int64>(reader->sampleRate * 60.0));

    const auto approximateBytes = samplesToRead
        * static_cast<juce::int64>(channels)
        * static_cast<juce::int64>(sizeof(float));

    if (approximateBytes > perSampleBudgetBytes || samplesToRead > std::numeric_limits<int>::max())
    {
        postCompletion({ job.target, job.request, false,
                         "The sample is too long to load into memory.", job.file });
        return;
    }

    if (exchange.allocatedAudioBytes() + approximateBytes > totalBudgetBytes)
    {
        postCompletion({ job.target, job.request, false,
                         "Not enough memory is available for another sample.", job.file });
        return;
    }

    SampleData data;
    data.audio.setSize(channels, static_cast<int>(samplesToRead));
    if (! reader->read(&data.audio, 0, static_cast<int>(samplesToRead), 0, true, true))
    {
        postCompletion({ job.target, job.request, false, "The sample file could not be decoded.", job.file });
        return;
    }

    data.sourceRate = reader->sampleRate;

    {
        const juce::ScopedLock guard(jobLock);

        if (latestRequests[static_cast<size_t>(job.target)] != job.request)
            return;

        const auto index = exchange.allocate(std::move(data), totalBudgetBytes);
        if (index < 0)
        {
            postCompletion({ job.target, job.request, false,
                             "Not enough memory is available for another sample.", job.file });
            return;
        }

        if (! exchange.publish(job.target, index))
        {
            exchange.discard(index);
            postCompletion({ job.target, job.request, false,
                             "The sample could not be published to the audio engine.", job.file });
            return;
        }
    }

    postCompletion({ job.target, job.request, true, {}, job.file });
}

void SampleLoader::postCompletion(Completion completion)
{
    std::function<void()> callback;

    {
        const juce::ScopedLock guard(jobLock);
        completions.push_back(std::move(completion));
        callback = onFinished;
    }

    if (callback)
        callback();
}

void SampleLoader::wakeWorker()
{
    wakeEvent.signal();
}
