#pragma once

#include <array>
#include <atomic>
#include <memory>

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

struct SampleData
{
    juce::AudioBuffer<float> audio;
    double sourceRate = 44100.0;

    juce::int64 sizeInBytes() const noexcept
    {
        return static_cast<juce::int64>(audio.getNumSamples())
            * static_cast<juce::int64>(audio.getNumChannels())
            * static_cast<juce::int64>(sizeof(float));
    }
};

class SampleExchange
{
public:
    static constexpr int slotCount = 4;
    static constexpr int auditionTarget = 4;
    static constexpr int targetCount = 5;
    static constexpr int capacity = 32;
    static constexpr int queueCapacity = 64;

    struct AudioState
    {
        const SampleData* data = nullptr;
        int index = -1;
        uint32_t generation = 0;
    };

    SampleExchange();

    int allocate(SampleData&& data, juce::int64 totalBudgetBytes);
    void discard(int index);
    bool publish(int target, int index);
    bool publishClear(int target);

    bool copyPublished(int target, juce::AudioBuffer<float>& destination, double& sourceRate) const;
    std::shared_ptr<const SampleData> pinPublished(int target) const;
    bool hasPublished(int target) const;
    int allocatedCount() const;
    juce::int64 allocatedAudioBytes() const;
    void reclaim();

    void consume(std::array<AudioState, targetCount>& states) noexcept;
    void retain(int index) noexcept;
    void release(int index) noexcept;

private:
    struct Command
    {
        int target = -1;
        int index = -1;
        const SampleData* data = nullptr;
        uint32_t generation = 0;
    };

    bool enqueue(const Command& command) noexcept;

    mutable juce::CriticalSection controlLock;
    std::array<std::shared_ptr<SampleData>, capacity> entries;
    std::array<int, targetCount> published {};
    std::array<std::atomic<int>, capacity> references {};
    std::array<Command, queueCapacity> queue {};
    std::atomic<int> queueHead { 0 };
    std::atomic<int> queueTail { 0 };
    std::atomic<uint32_t> generationCounter { 0 };

    JUCE_DECLARE_NON_COPYABLE(SampleExchange)
};
