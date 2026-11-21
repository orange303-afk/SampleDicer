#pragma once

#include <array>
#include <optional>

#include <juce_data_structures/juce_data_structures.h>

class StateCodec
{
public:
    static constexpr int currentSchemaVersion = 1;

    struct Decoded
    {
        juce::ValueTree state;
        std::array<juce::String, 4> files;
        int schemaVersion = 0;
    };

    static std::optional<Decoded> decode(const void* data, int sizeInBytes);
    static juce::MemoryBlock encode(juce::ValueTree state);
};
