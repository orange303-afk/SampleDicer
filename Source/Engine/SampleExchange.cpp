#include "SampleExchange.h"

#include <algorithm>

SampleExchange::SampleExchange()
{
    published.fill(-1);
    for (auto& reference : references)
        reference.store(0, std::memory_order_relaxed);
}

int SampleExchange::allocate(SampleData&& data, juce::int64 totalBudgetBytes)
{
    const juce::ScopedLock guard(controlLock);

    auto total = allocatedAudioBytes();
    for (const auto& entry : entries)
        juce::ignoreUnused(entry);

    if (totalBudgetBytes > 0 && total + data.sizeInBytes() > totalBudgetBytes)
        return -1;

    for (int i = 0; i < capacity; ++i)
    {
        if (entries[static_cast<size_t>(i)] == nullptr)
        {
            entries[static_cast<size_t>(i)] = std::make_shared<SampleData>(std::move(data));
            references[static_cast<size_t>(i)].store(0, std::memory_order_relaxed);
            return i;
        }
    }

    return -1;
}

void SampleExchange::discard(int index)
{
    if (! juce::isPositiveAndBelow(index, capacity))
        return;

    const juce::ScopedLock guard(controlLock);
    if (entries[static_cast<size_t>(index)] != nullptr
        && references[static_cast<size_t>(index)].load(std::memory_order_acquire) == 0)
        entries[static_cast<size_t>(index)].reset();
}

bool SampleExchange::publish(int target, int index)
{
    if (! juce::isPositiveAndBelow(target, targetCount) || ! juce::isPositiveAndBelow(index, capacity))
        return false;

    const juce::ScopedLock guard(controlLock);
    if (entries[static_cast<size_t>(index)] == nullptr)
        return false;

    references[static_cast<size_t>(index)].fetch_add(1, std::memory_order_acq_rel);

    Command command;
    command.target = target;
    command.index = index;
    command.data = entries[static_cast<size_t>(index)].get();
    command.generation = generationCounter.fetch_add(1, std::memory_order_relaxed) + 1;

    if (! enqueue(command))
    {
        references[static_cast<size_t>(index)].fetch_sub(1, std::memory_order_acq_rel);
        return false;
    }

    published[static_cast<size_t>(target)] = index;
    return true;
}

bool SampleExchange::publishClear(int target)
{
    if (! juce::isPositiveAndBelow(target, targetCount))
        return false;

    const juce::ScopedLock guard(controlLock);

    Command command;
    command.target = target;
    command.generation = generationCounter.fetch_add(1, std::memory_order_relaxed) + 1;

    if (! enqueue(command))
        return false;

    published[static_cast<size_t>(target)] = -1;
    return true;
}

std::shared_ptr<const SampleData> SampleExchange::pinPublished(int target) const
{
    if (! juce::isPositiveAndBelow(target, targetCount))
        return {};

    const juce::ScopedLock guard(controlLock);
    const auto index = published[static_cast<size_t>(target)];
    if (! juce::isPositiveAndBelow(index, capacity))
        return {};

    return entries[static_cast<size_t>(index)];
}

bool SampleExchange::copyPublished(int target, juce::AudioBuffer<float>& destination, double& sourceRate) const
{
    destination.setSize(0, 0);
    const auto data = pinPublished(target);
    if (data == nullptr)
        return false;

    destination.makeCopyOf(data->audio);
    sourceRate = data->sourceRate;
    return true;
}

bool SampleExchange::hasPublished(int target) const
{
    if (! juce::isPositiveAndBelow(target, targetCount))
        return false;

    const juce::ScopedLock guard(controlLock);
    const auto index = published[static_cast<size_t>(target)];
    return juce::isPositiveAndBelow(index, capacity)
        && entries[static_cast<size_t>(index)] != nullptr
        && entries[static_cast<size_t>(index)]->audio.getNumSamples() > 1;
}

int SampleExchange::allocatedCount() const
{
    const juce::ScopedLock guard(controlLock);
    auto count = 0;
    for (const auto& entry : entries)
        if (entry != nullptr)
            ++count;

    return count;
}

juce::int64 SampleExchange::allocatedAudioBytes() const
{
    const juce::ScopedLock guard(controlLock);
    juce::int64 total = 0;
    for (const auto& entry : entries)
        if (entry != nullptr)
            total += entry->sizeInBytes();

    return total;
}

void SampleExchange::reclaim()
{
    const juce::ScopedLock guard(controlLock);

    for (int i = 0; i < capacity; ++i)
    {
        const auto index = static_cast<size_t>(i);
        if (entries[index] == nullptr)
            continue;

        const auto referenced = references[index].load(std::memory_order_acquire) > 0;
        const auto isPublished = std::find(published.begin(), published.end(), i) != published.end();

        if (! referenced && ! isPublished)
            entries[index].reset();
    }
}

void SampleExchange::consume(std::array<AudioState, targetCount>& states) noexcept
{
    auto tail = queueTail.load(std::memory_order_relaxed);

    while (tail != queueHead.load(std::memory_order_acquire))
    {
        const auto command = queue[static_cast<size_t>(tail % queueCapacity)];
        ++tail;

        if (! juce::isPositiveAndBelow(command.target, targetCount))
            continue;

        auto& state = states[static_cast<size_t>(command.target)];

        if (state.index >= 0)
            release(state.index);

        state.data = command.data;
        state.index = command.index;
        state.generation = command.generation;
    }

    queueTail.store(tail, std::memory_order_release);
}

void SampleExchange::retain(int index) noexcept
{
    if (juce::isPositiveAndBelow(index, capacity))
        references[static_cast<size_t>(index)].fetch_add(1, std::memory_order_acq_rel);
}

void SampleExchange::release(int index) noexcept
{
    if (! juce::isPositiveAndBelow(index, capacity))
        return;

    auto& reference = references[static_cast<size_t>(index)];
    auto current = reference.load(std::memory_order_acquire);
    while (current > 0)
        if (reference.compare_exchange_weak(current, current - 1,
                                            std::memory_order_acq_rel,
                                            std::memory_order_acquire))
            break;
}

bool SampleExchange::enqueue(const Command& command) noexcept
{
    const auto head = queueHead.load(std::memory_order_relaxed);
    if (head - queueTail.load(std::memory_order_acquire) >= queueCapacity)
        return false;

    queue[static_cast<size_t>(head % queueCapacity)] = command;
    queueHead.store(head + 1, std::memory_order_release);
    return true;
}
