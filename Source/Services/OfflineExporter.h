#pragma once

#include <functional>

#include "Engine/RenderTypes.h"

class OfflineExporter
{
public:
    struct Result
    {
        bool success = false;
        bool cancelled = false;
        bool clipped = false;
        juce::String error;
        juce::int64 renderedSamples = 0;
        float peak = 0.0f;
    };

    struct FileResult
    {
        bool success = false;
        bool cancelled = false;
        bool clipped = false;
        juce::String error;
        juce::File destination;
    };

    struct Request
    {
        RenderSnapshot snapshot;
        juce::File destination;
        bool useAiff = false;
    };

    static constexpr double maximumSeconds = 600.0;
    static constexpr int blockSize = 512;
    static constexpr int triggerNote = 60;

    using BlockSink = std::function<bool(const juce::AudioBuffer<float>&)>;
    using FileCompletion = std::function<void(const FileResult&)>;

    OfflineExporter();
    ~OfflineExporter();

    juce::uint64 start(Request request, FileCompletion completion);
    void cancel(juce::uint64 jobId);
    bool isRunning() const noexcept;
    juce::uint64 activeJobId() const noexcept;
    void shutdown();

    static Result render(const RenderSnapshot& snapshot, const BlockSink& sink);

private:
    class ExportJob;

    juce::ThreadPool pool { 1 };
    std::atomic<juce::uint64> activeJob { 0 };
    std::atomic<juce::uint64> nextJob { 1 };
    std::atomic<bool> cancelRequested { false };

    friend class ExportJob;

    JUCE_DECLARE_NON_COPYABLE(OfflineExporter)
};
