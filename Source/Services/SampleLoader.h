#pragma once

#include <array>
#include <functional>
#include <vector>

#include <juce_audio_formats/juce_audio_formats.h>

#include "Engine/SampleExchange.h"

class SampleLoader : private juce::Thread
{
public:
    struct Completion
    {
        int target = -1;
        juce::uint64 request = 0;
        bool success = false;
        juce::String error;
        juce::File file;
    };

    static constexpr juce::int64 perSampleBudgetBytes = 256ll * 1024ll * 1024ll;
    static constexpr juce::int64 totalBudgetBytes = 1024ll * 1024ll * 1024ll;

    explicit SampleLoader(SampleExchange& exchangeToUse);
    ~SampleLoader() override;

    void setFinishedCallback(std::function<void()> callback);

    juce::uint64 requestLoad(int slot, const juce::File& file);
    juce::uint64 requestAudition(const juce::File& file);
    juce::uint64 requestClear(int slot);
    bool popCompletion(Completion& completion);
    void cancelAll();

private:
    struct Job
    {
        int target = -1;
        juce::File file;
        juce::uint64 request = 0;
    };

    void run() override;
    bool takeNextJob(Job& job);
    bool isLatest(const Job& job);
    void decodeAndPublish(const Job& job);
    void postCompletion(Completion completion);
    void wakeWorker();

    SampleExchange& exchange;
    juce::AudioFormatManager formats;
    juce::CriticalSection jobLock;
    std::array<std::unique_ptr<Job>, SampleExchange::targetCount> pending;
    std::array<juce::uint64, SampleExchange::targetCount> latestRequests {};
    std::vector<Completion> completions;
    juce::uint64 requestCounter = 0;
    juce::WaitableEvent wakeEvent;
    std::function<void()> onFinished;

    JUCE_DECLARE_NON_COPYABLE(SampleLoader)
};
