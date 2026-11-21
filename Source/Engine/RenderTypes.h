#pragma once

#include <array>
#include <memory>

#include "EngineTypes.h"
#include "SampleExchange.h"

struct RenderSnapshot
{
    ParameterSnapshot parameters;
    std::array<std::shared_ptr<const SampleData>, 4> samples;
    double sampleRate = 44100.0;
    uint32_t seed = 1;

    bool hasAnySample() const noexcept
    {
        for (const auto& sample : samples)
            if (sample != nullptr && sample->audio.getNumSamples() > 1)
                return true;

        return false;
    }
};
