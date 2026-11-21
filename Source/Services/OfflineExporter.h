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

    static constexpr double maximumSeconds = 600.0;
    static constexpr int blockSize = 512;
    static constexpr int triggerNote = 60;

    using BlockSink = std::function<bool(const juce::AudioBuffer<float>&)>;

    static Result render(const RenderSnapshot& snapshot, const BlockSink& sink);
};
