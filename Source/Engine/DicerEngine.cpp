#include "DicerEngine.h"

#include <cmath>
#include <limits>

namespace
{
void updateAtomicMax(std::atomic<float>& target, float value) noexcept
{
    auto prev = target.load(std::memory_order_relaxed);
    while (value > prev
           && ! target.compare_exchange_weak(prev, value,
                                             std::memory_order_relaxed,
                                             std::memory_order_relaxed))
    {
    }
}
} // namespace

void DicerEngine::prepare(const EngineConfig& config)
{
    hostRate = config.sampleRate > 0.0 ? config.sampleRate : 44100.0;
    maxBlock = juce::jmax(1, config.maxBlockSize);
    ResamplingVoice::initialiseTables();
    masterEnvelope.setSampleRate(hostRate);
    masterGainSmoothed.reset(hostRate, 0.005);
    masterGainInitialised = false;

    glitchDelayBuffer.setSize(2, glitchDelayCapacity, false, true, false);
    glitchStutterBuffer.setSize(2, glitchStutterCapacity, false, true, false);
    glitchBuffersDirty = false;

    reset();
}

void DicerEngine::reset() noexcept
{
    stopAllVoices();
}

void DicerEngine::process(juce::AudioBuffer<float>& output,
                          const juce::MidiBuffer& midi,
                          const ParameterSnapshot& parameters) noexcept
{
    exchange.consume(sampleStates);

    if (stopRequested.exchange(false, std::memory_order_acq_rel))
        stopAllVoices();

    const auto& auditionState = sampleStates[SampleExchange::auditionTarget];
    if (auditionState.generation != auditionSeenGeneration)
    {
        auditionSeenGeneration = auditionState.generation;

        if (auditionState.data == nullptr)
        {
            if (auditionData != nullptr)
            {
                auditionStopping = true;
                auditionFadeTotal = juce::jmax(1, juce::roundToInt(0.005 * hostRate));
                auditionFadeRemaining = auditionFadeTotal;
            }
        }
        else
        {
            if (auditionOwnedIndex >= 0)
                exchange.release(auditionOwnedIndex);

            auditionData = auditionState.data;
            auditionOwnedIndex = auditionState.index;
            exchange.retain(auditionOwnedIndex);
            auditionCurrentGain = 0.0f;
            auditionStopping = false;
            auditionFadeRemaining = 0;
            auditionPosition = 0.0;
            auditionPlaying.store(true, std::memory_order_release);
            auditionVoice.prepare(auditionData->sourceRate, hostRate, 0.0);
            auditionVoice.reset(0.0);
        }
    }

    output.clear();

    const auto numSamples = output.getNumSamples();
    if (numSamples <= 0)
        return;

    updateMasterEnvelope(parameters);

    auto position = 0;
    for (const auto metadata : midi)
    {
        const auto eventPosition = juce::jlimit(0, numSamples, metadata.samplePosition);
        if (eventPosition > position)
        {
            renderRange(output, position, eventPosition - position, parameters);
            position = eventPosition;
        }

        handleMidiMessage(metadata.getMessage(), parameters);
    }

    if (position < numSamples)
        renderRange(output, position, numSamples - position, parameters);

    renderAudition(output);

    if (output.getNumChannels() > 0)
    {
        const auto peakL = output.getMagnitude(0, 0, numSamples);
        const auto peakR = output.getNumChannels() > 1 ? output.getMagnitude(1, 0, numSamples) : peakL;
        updateAtomicMax(outputPeakL, peakL);
        updateAtomicMax(outputPeakR, peakR);
    }
}


bool DicerEngine::hasActiveOutput() const noexcept
{
    if (glitchSamplesRemaining > 0 || auditionPlaying.load(std::memory_order_acquire))
        return true;

    for (const auto& slot : slots)
        for (const auto& voice : slot.voices)
            if (voice.playing)
                return true;

    return masterEnvelope.isActive();
}

void DicerEngine::releaseVoice(Voice& voice) noexcept
{
    if (voice.dataIndex >= 0)
    {
        exchange.release(voice.dataIndex);
        voice.dataIndex = -1;
    }

    voice.data = nullptr;
    voice.playing = false;
    voice.reverse = false;
    voice.position = -1.0;
    voice.delay = 0;
    voice.triggerOrder = 0;
    voice.retiring = false;
    voice.retireRemaining = 0;
    voice.retireTotal = 0;
}

void DicerEngine::renderAudition(juce::AudioBuffer<float>& output) noexcept
{
    if (! auditionPlaying.load(std::memory_order_acquire) || auditionData == nullptr)
        return;

    const auto& audio = auditionData->audio;
    const auto length = audio.getNumSamples();
    if (length < 2 || output.getNumChannels() <= 0)
        return;

    const auto targetGain = auditionGain.load(std::memory_order_relaxed);
    const auto smoothing = 1.0f - static_cast<float>(std::exp(-1.0 / (0.005 * hostRate)));

    for (int i = 0; i < output.getNumSamples(); ++i)
    {
        if (auditionVoice.position() >= static_cast<double>(length))
        {
            auditionPlaying.store(false, std::memory_order_release);
            auditionStopping = false;
            auditionData = nullptr;
            auditionPosition = -1.0;

            if (auditionOwnedIndex >= 0)
            {
                exchange.release(auditionOwnedIndex);
                auditionOwnedIndex = -1;
            }

            break;
        }

        auditionCurrentGain += (targetGain - auditionCurrentGain) * smoothing;

        auto envelopeGain = auditionCurrentGain;
        if (auditionStopping && auditionFadeTotal > 0)
            envelopeGain *= static_cast<float>(auditionFadeRemaining) / static_cast<float>(auditionFadeTotal);

        for (int channel = 0; channel < output.getNumChannels(); ++channel)
        {
            const auto sourceChannel = juce::jmin(channel, audio.getNumChannels() - 1);
            const auto* source = audio.getReadPointer(sourceChannel);
            output.addSample(channel, i,
                             auditionVoice.read(source, length) * envelopeGain);
        }

        auditionVoice.advance();

        if (auditionStopping)
        {
            if (--auditionFadeRemaining <= 0)
            {
                auditionPlaying.store(false, std::memory_order_release);
                auditionStopping = false;
                auditionData = nullptr;
                auditionPosition = -1.0;

                if (auditionOwnedIndex >= 0)
                {
                    exchange.release(auditionOwnedIndex);
                    auditionOwnedIndex = -1;
                }

                break;
            }
        }
    }
}

void DicerEngine::startAuditionSample(SampleData&& data)
{
    const auto index = exchange.allocate(std::move(data), 0);
    if (index >= 0 && ! exchange.publish(SampleExchange::auditionTarget, index))
        exchange.discard(index);
}

void DicerEngine::stopAudition() noexcept
{
    exchange.publishClear(SampleExchange::auditionTarget);
}

void DicerEngine::setAuditionGain(float gain) noexcept
{
    auditionGain.store(juce::jlimit(0.0f, 2.0f, gain), std::memory_order_relaxed);
}

bool DicerEngine::isAuditioning() const noexcept
{
    return auditionPlaying.load(std::memory_order_acquire);
}

float DicerEngine::getAuditionGain() const noexcept
{
    return auditionGain.load(std::memory_order_relaxed);
}

void DicerEngine::setRandomSeed(uint32_t seed) noexcept
{
    audioRngState = seed != 0 ? seed : 0x9e3779b9u;
}

bool DicerEngine::hasActiveVoices() const noexcept
{
    for (const auto& slot : slots)
        for (const auto& voice : slot.voices)
            if (voice.playing)
                return true;

    return false;
}

RenderSnapshot DicerEngine::captureRenderSnapshot(const ParameterSnapshot& parameters,
                                                  double sampleRate,
                                                  uint32_t seed) const
{
    RenderSnapshot snapshot;
    snapshot.parameters = parameters;
    snapshot.sampleRate = sampleRate > 0.0 ? sampleRate : hostRate;
    snapshot.seed = seed;

    for (int slot = 0; slot < 4; ++slot)
    {
        auto data = exchange.pinPublished(slot);
        if (data != nullptr && data->audio.getNumSamples() > 1)
            snapshot.samples[static_cast<size_t>(slot)] = std::move(data);
    }

    return snapshot;
}

void DicerEngine::setPreloadedSample(int slotIndex, const SampleData* data) noexcept
{
    if (! juce::isPositiveAndBelow(slotIndex, SampleExchange::slotCount))
        return;

    auto& state = sampleStates[static_cast<size_t>(slotIndex)];
    state.data = data;
    state.index = -1;
    state.generation += 1;
}

void DicerEngine::reclaimSamples()
{
    exchange.reclaim();
}

void DicerEngine::setSample(int slotIndex, juce::AudioBuffer<float> audio, double sourceRate)
{
    if (! juce::isPositiveAndBelow(slotIndex, SampleExchange::slotCount))
        return;

    SampleData data;
    data.audio = std::move(audio);
    data.sourceRate = sourceRate > 0.0 ? sourceRate : hostRate;

    const auto index = exchange.allocate(std::move(data), 0);
    if (index >= 0 && ! exchange.publish(slotIndex, index))
        exchange.discard(index);
}

void DicerEngine::clearSample(int slotIndex) noexcept
{
    if (juce::isPositiveAndBelow(slotIndex, SampleExchange::slotCount))
        exchange.publishClear(slotIndex);
}


bool DicerEngine::hasPublishedSample(int slotIndex) const
{
    return exchange.hasPublished(slotIndex);
}


float DicerEngine::playheadPosition(int slotIndex) const noexcept
{
    return juce::isPositiveAndBelow(slotIndex, static_cast<int>(slots.size()))
        ? slots[static_cast<size_t>(slotIndex)].displayPosition.load(std::memory_order_relaxed)
        : -1.0f;
}


void DicerEngine::stopAllVoices() noexcept
{
    heldNotes = 0;
    heldNoteCounts.fill(0);
    burstCountdown = 0.0;
    lastRoundRobinSlot = -1;
    masterEnvelope.reset();
    masterGainSmoothed.reset(hostRate, 0.005);
    masterGainInitialised = false;
    outputPeakL.store(0.0f, std::memory_order_relaxed);
    outputPeakR.store(0.0f, std::memory_order_relaxed);
    auditionPlaying.store(false, std::memory_order_release);
    auditionPosition = -1.0;
    auditionStopping = false;
    auditionFadeRemaining = 0;

    if (auditionOwnedIndex >= 0)
    {
        exchange.release(auditionOwnedIndex);
        auditionOwnedIndex = -1;
    }

    auditionData = nullptr;

    for (auto& slot : slots)
    {
        for (auto& voice : slot.voices)
            releaseVoice(voice);

        slot.displayVoice = -1;
        slot.displayPosition.store(-1.0f, std::memory_order_release);
    }

    glitchSamplesRemaining = 0;
    glitchCapturing = false;
    glitchStutterRepeats = 0;
    glitchStutterPosition = 0;
    glitchHoldCounter = 0;
    glitchWritePosition = 0;
    glitchHeldSample.fill(0.0f);

    if (glitchBuffersDirty)
    {
        glitchDelayBuffer.clear();
        glitchStutterBuffer.clear();
        glitchBuffersDirty = false;
    }
}

float DicerEngine::consumePeakLevel(int channel) noexcept
{
    if (channel == 0)
        return outputPeakL.exchange(0.0f, std::memory_order_relaxed);
    if (channel == 1)
        return outputPeakR.exchange(0.0f, std::memory_order_relaxed);
    return 0.0f;
}

uint32_t DicerEngine::glitchVisualGeneration() const noexcept
{
    return glitchTriggerGeneration.load(std::memory_order_acquire);
}

uint64_t DicerEngine::triggeredNoteCount() const noexcept
{
    return triggerCount;
}

bool DicerEngine::isSlotAudible(const ParameterSnapshot& parameters, int slotIndex) const noexcept
{
    if (! juce::isPositiveAndBelow(slotIndex, SampleExchange::slotCount))
        return false;

    const auto& slotParameters = parameters.slots[static_cast<size_t>(slotIndex)];
    if (slotParameters.mute)
        return false;

    if (anySlotSolo(parameters) && ! slotParameters.solo)
        return false;

    return true;
}

bool DicerEngine::anySlotSolo(const ParameterSnapshot& parameters) const noexcept
{
    for (size_t i = 0; i < slots.size(); ++i)
        if (parameters.slots[i].solo && sampleStates[i].data != nullptr)
            return true;

    return false;
}

void DicerEngine::triggerAll(const ParameterSnapshot& parameters, float velocity, int midiNote) noexcept
{
    ++triggerCount;

    const auto maximum = juce::jlimit(1, 16, parameters.global.voices);
    auto selectedSlot = -1;

    if (parameters.global.roundRobin)
    {
        std::array<int, 4> ready {};
        auto readyCount = 0;

        for (size_t i = 0; i < slots.size(); ++i)
            if (sampleStates[i].data != nullptr && isSlotAudible(parameters, static_cast<int>(i)))
                ready[static_cast<size_t>(readyCount++)] = static_cast<int>(i);

        if (readyCount > 1)
        {
            auto filteredCount = 0;
            for (int i = 0; i < readyCount; ++i)
                if (ready[static_cast<size_t>(i)] != lastRoundRobinSlot)
                    ready[static_cast<size_t>(filteredCount++)] = ready[static_cast<size_t>(i)];

            if (filteredCount > 0)
                readyCount = filteredCount;
        }

        if (readyCount > 0)
        {
            const auto choice = juce::jmin(readyCount - 1, static_cast<int>(audioRandom01() * static_cast<float>(readyCount)));
            selectedSlot = ready[static_cast<size_t>(choice)];
            lastRoundRobinSlot = selectedSlot;
        }
    }
    else
    {
        lastRoundRobinSlot = -1;
    }

    for (size_t slotIndex = 0; slotIndex < slots.size(); ++slotIndex)
    {
        if (! isSlotAudible(parameters, static_cast<int>(slotIndex)))
            continue;

        if (parameters.global.roundRobin && static_cast<int>(slotIndex) != selectedSlot)
            continue;

        auto& state = sampleStates[slotIndex];
        if (state.data == nullptr || state.data->audio.getNumSamples() < 2)
            continue;

        auto& slot = slots[slotIndex];
        int activeCount = 0;
        int oldestActive = -1;
        uint64_t oldestOrder = std::numeric_limits<uint64_t>::max();
        for (int i = 0; i < maxVoicePool; ++i)
        {
            const auto& v = slot.voices[static_cast<size_t>(i)];
            if (v.playing && ! v.retiring)
            {
                ++activeCount;
                if (v.triggerOrder < oldestOrder)
                {
                    oldestOrder = v.triggerOrder;
                    oldestActive = i;
                }
            }
        }

        if (activeCount >= maximum && oldestActive >= 0)
        {
            auto& victim = slot.voices[static_cast<size_t>(oldestActive)];
            victim.retiring = true;
            victim.retireTotal = juce::jmax(1, juce::roundToInt(0.005 * hostRate));
            victim.retireRemaining = victim.retireTotal;
        }

        int chosen = -1;
        for (int i = 0; i < maxVoicePool; ++i)
        {
            if (! slot.voices[static_cast<size_t>(i)].playing)
            {
                chosen = i;
                break;
            }
        }

        if (chosen < 0)
        {
            int lowestRemaining = std::numeric_limits<int>::max();
            for (int i = 0; i < maxVoicePool; ++i)
            {
                const auto& v = slot.voices[static_cast<size_t>(i)];
                if (v.retiring && v.retireRemaining < lowestRemaining)
                {
                    lowestRemaining = v.retireRemaining;
                    chosen = i;
                }
            }
            if (chosen < 0)
                chosen = oldestActive >= 0 ? oldestActive : 0;
        }

        auto& voice = slot.voices[static_cast<size_t>(chosen)];
        if (voice.playing)
            releaseVoice(voice);

        const auto& slotParameters = parameters.slots[slotIndex];
        voice.gainDb = slotParameters.gainDb;
        voice.pan = slotParameters.pan;
        voice.pitch = slotParameters.pitch;
        voice.start = slotParameters.start;
        voice.shift = slotParameters.shift;
        voice.fade = slotParameters.fade;
        voice.startFadeLengthMs = slotParameters.startFadeLengthMs;
        voice.fadeLengthMs = slotParameters.fadeLengthMs;
        voice.startFadeCurve = slotParameters.startFadeCurve;
        voice.fadeCurve = slotParameters.fadeCurve;
        voice.reverse = slotParameters.reverse;
        voice.triggerOrder = ++voiceOrderCounter;

        if (parameters.global.pte && ! slotParameters.locked)
        {
            const auto vary = [this](float value, float minimum, float upper, float amount)
            {
                auto normalized = (value - minimum) / (upper - minimum);
                normalized = juce::jlimit(0.0f, 1.0f,
                                          normalized + (audioRandom01() * 2.0f - 1.0f) * amount);
                return minimum + normalized * (upper - minimum);
            };

            voice.gainDb = vary(voice.gainDb, -60.0f, 6.0f, parameters.global.randomVolume);
            voice.pitch = vary(voice.pitch, -24.0f, 24.0f, parameters.global.randomPitch);
            voice.start = vary(voice.start, 0.0f, 0.99f, parameters.global.randomStart);
            voice.shift = vary(voice.shift, 0.0f, 250.0f, parameters.global.randomShift);

            const auto fadeReduction = audioRandom01() * parameters.global.randomFade * (voice.fade - 0.01f);
            voice.fade = juce::jlimit(0.01f, voice.fade, voice.fade - fadeReduction);
        }

        voice.start = juce::jmin(voice.start, voice.fade);

        if (parameters.global.keytrack)
            voice.pitch += static_cast<float>(midiNote - 60);

        voice.data = state.data;
        voice.dataIndex = state.index;
        exchange.retain(state.index);
        voice.resampler.prepare(state.data->sourceRate, hostRate, static_cast<double>(voice.pitch), voice.reverse);
        voice.position = -1.0;
        voice.delay = 0;
        voice.velocity = velocity;
        voice.generation = state.generation;
        voice.playing = true;
        slot.displayVoice = chosen;
        slot.displayPosition.store(voice.reverse ? voice.fade : voice.start, std::memory_order_relaxed);
    }
}

void DicerEngine::renderVoices(juce::AudioBuffer<float>& output,
                               const ParameterSnapshot& parameters) noexcept
{
    const bool bypassFades = parameters.global.disableMinFade;

    for (int slotIndex = 0; slotIndex < static_cast<int>(slots.size()); ++slotIndex)
    {
        if (! isSlotAudible(parameters, slotIndex))
            continue;

        auto& slot = slots[static_cast<size_t>(slotIndex)];
        const auto generation = sampleStates[static_cast<size_t>(slotIndex)].generation;

        for (size_t voiceIndex = 0; voiceIndex < slot.voices.size(); ++voiceIndex)
        {
            auto& voice = slot.voices[voiceIndex];
            if (! voice.playing)
                continue;

            if (voice.data == nullptr)
            {
                releaseVoice(voice);
                continue;
            }

            if (! voice.retiring && voice.generation != generation)
            {
                voice.retiring = true;
                voice.retireTotal = juce::jmax(1, juce::roundToInt(0.005 * hostRate));
                voice.retireRemaining = voice.retireTotal;
            }

            if (voice.retiring && voice.retireRemaining <= 0)
            {
                releaseVoice(voice);
                continue;
            }

            const auto& audio = voice.data->audio;
            const auto sampleCount = audio.getNumSamples();
            if (sampleCount < 2)
            {
                releaseVoice(voice);
                continue;
            }

            const auto hardEnd = juce::jmin(voice.fade, parameters.slots[static_cast<size_t>(slotIndex)].fade);
            const auto gain = juce::Decibels::decibelsToGain(voice.gainDb);
            const auto panGainL = voice.pan > 0.0f ? std::cos(voice.pan * juce::MathConstants<float>::halfPi) : 1.0f;
            const auto panGainR = voice.pan < 0.0f ? std::cos(-voice.pan * juce::MathConstants<float>::halfPi) : 1.0f;
            const auto startPosition = static_cast<double>(voice.start) * static_cast<double>(sampleCount);
            const auto fadeEnd = static_cast<double>(hardEnd) * static_cast<double>(sampleCount);
            const auto availableFade = juce::jmax(1.0, static_cast<double>(hardEnd - voice.start) * sampleCount);
            const auto startFadeSamples = juce::jmin(availableFade, juce::jmax(1.0, voice.data->sourceRate * voice.startFadeLengthMs * 0.001));
            const auto fadeSamples = juce::jmin(availableFade, juce::jmax(1.0, voice.data->sourceRate * voice.fadeLengthMs * 0.001));
            const bool startCurveLinear = std::abs(voice.startFadeCurve) < 1.0e-5f;
            const bool fadeCurveLinear = std::abs(voice.fadeCurve) < 1.0e-5f;
            const auto startCurveExponent = (! bypassFades && ! startCurveLinear)
                ? std::pow(4.0, static_cast<double>(voice.startFadeCurve))
                : 1.0;
            const auto fadeCurveExponent = (! bypassFades && ! fadeCurveLinear)
                ? std::pow(4.0, static_cast<double>(voice.fadeCurve))
                : 1.0;
            const auto isDisplayVoice = static_cast<int>(voiceIndex) == slot.displayVoice;

            if (voice.position < 0.0)
            {
                const auto initialPosition = voice.reverse
                    ? juce::jmax(startPosition, juce::jmin(fadeEnd, static_cast<double>(sampleCount - 1)) - 1.0e-6)
                    : startPosition;
                voice.resampler.reset(initialPosition);
                voice.position = initialPosition;
                voice.delay = juce::roundToInt(voice.shift * 0.001 * hostRate);
            }

            for (int i = 0; i < output.getNumSamples(); ++i)
            {
                if (voice.delay > 0)
                {
                    --voice.delay;
                    continue;
                }

                const auto sourcePosition = voice.resampler.position();
                const bool ended = voice.reverse
                    ? (fadeEnd <= startPosition || sourcePosition < startPosition || sourcePosition < 0.0)
                    : (sourcePosition >= static_cast<double>(sampleCount - 1) || sourcePosition >= fadeEnd);
                if (ended)
                {
                    releaseVoice(voice);
                    if (isDisplayVoice)
                        slot.displayPosition.store(-1.0f, std::memory_order_relaxed);
                    break;
                }

                float envelopeGain = 1.0f;
                if (! bypassFades)
                {
                    const auto distFromStart = voice.reverse ? (fadeEnd - sourcePosition) : (sourcePosition - startPosition);
                    const auto distToEnd = voice.reverse ? (sourcePosition - startPosition) : (fadeEnd - sourcePosition);

                    double fadeInGain = 1.0;
                    if (distFromStart < startFadeSamples)
                    {
                        const auto t = juce::jlimit(0.0, 1.0, distFromStart / startFadeSamples);
                        fadeInGain = startCurveLinear ? t : std::pow(t, startCurveExponent);
                    }

                    double fadeOutGain = 1.0;
                    if (distToEnd < fadeSamples)
                    {
                        const auto t = juce::jlimit(0.0, 1.0, distToEnd / fadeSamples);
                        fadeOutGain = fadeCurveLinear ? t : std::pow(t, fadeCurveExponent);
                    }

                    envelopeGain = static_cast<float>(fadeInGain * fadeOutGain);
                }

                if (voice.retiring)
                    envelopeGain *= static_cast<float>(voice.retireRemaining)
                        / static_cast<float>(voice.retireTotal);

                const auto numOutChannels = output.getNumChannels();
                for (int channel = 0; channel < numOutChannels; ++channel)
                {
                    const auto* data = audio.getReadPointer(
                        juce::jmin(channel, audio.getNumChannels() - 1));
                    const auto panGain = (numOutChannels >= 2)
                        ? (channel == 0 ? panGainL : (channel == 1 ? panGainR : 1.0f))
                        : 1.0f;
                    output.addSample(channel, i,
                                     voice.resampler.read(data, sampleCount)
                                         * gain * panGain * voice.velocity * envelopeGain);
                }

                voice.resampler.advance();
                voice.position = voice.resampler.position();

                if (voice.retiring && --voice.retireRemaining <= 0)
                {
                    releaseVoice(voice);
                    if (isDisplayVoice)
                        slot.displayPosition.store(-1.0f, std::memory_order_relaxed);
                    break;
                }
            }

            if (isDisplayVoice && voice.playing)
                slot.displayPosition.store(static_cast<float>(voice.position / sampleCount),
                                           std::memory_order_relaxed);
        }
    }
}

void DicerEngine::renderSegment(juce::AudioBuffer<float>& output,
                                int startSample,
                                int numSamples,
                                const ParameterSnapshot& parameters) noexcept
{
    if (numSamples <= 0)
        return;

    juce::AudioBuffer<float> segment(output.getArrayOfWritePointers(),
                                     output.getNumChannels(),
                                     startSample,
                                     numSamples);

    renderVoices(segment, parameters);

    if (parameters.global.glitchMode)
    {
        processGlitch(segment);
    }
    else
    {
        glitchSamplesRemaining = 0;
        glitchCapturing = false;
        glitchStutterRepeats = 0;
    }

    masterEnvelope.applyEnvelopeToBuffer(segment, 0, numSamples);

    const auto targetGain = juce::Decibels::decibelsToGain(parameters.global.masterGainDb);
    if (! masterGainInitialised)
    {
        masterGainSmoothed.setCurrentAndTargetValue(targetGain);
        masterGainInitialised = true;
    }
    else
    {
        masterGainSmoothed.setTargetValue(targetGain);
    }

    if (masterGainSmoothed.isSmoothing())
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const auto g = masterGainSmoothed.getNextValue();
            for (int ch = 0; ch < segment.getNumChannels(); ++ch)
                segment.setSample(ch, i, segment.getSample(ch, i) * g);
        }
    }
    else
    {
        segment.applyGain(targetGain);
    }

    if (parameters.global.masterSoftClip)
    {
        constexpr float threshold = 0.7f;
        constexpr float headroom = 0.28f;
        for (int ch = 0; ch < segment.getNumChannels(); ++ch)
        {
            auto* samples = segment.getWritePointer(ch);
            for (int i = 0; i < numSamples; ++i)
            {
                const auto x = samples[i];
                const auto absX = std::abs(x);
                if (absX > threshold)
                    samples[i] = std::copysign(threshold + headroom * std::tanh((absX - threshold) / headroom), x);
            }
        }
    }
}

void DicerEngine::renderRange(juce::AudioBuffer<float>& output,
                              int startSample,
                              int numSamples,
                              const ParameterSnapshot& parameters) noexcept
{
    const auto interval = parameters.global.burstRate > 0.0f
        ? hostRate / static_cast<double>(parameters.global.burstRate)
        : 0.0;

    auto rendered = 0;
    while (rendered < numSamples)
    {
        const auto remaining = numSamples - rendered;

        if (! parameters.global.burst || heldNotes == 0 || interval <= 0.0)
        {
            renderSegment(output, startSample + rendered, remaining, parameters);
            return;
        }

        if (burstCountdown <= 0.0)
        {
            triggerAll(parameters, 1.0f, lastTriggeredNote);
            burstCountdown += interval;
            if (burstCountdown <= 0.0)
                burstCountdown = interval;
            continue;
        }

        auto chunk = static_cast<int>(std::ceil(burstCountdown));
        chunk = juce::jmin(chunk, remaining);

        renderSegment(output, startSample + rendered, chunk, parameters);
        rendered += chunk;
        burstCountdown -= chunk;
    }
}

void DicerEngine::handleMidiMessage(const juce::MidiMessage& message,
                                    const ParameterSnapshot& parameters) noexcept
{
    if (message.isNoteOn())
    {
        const auto channel = juce::jlimit(0, 15, message.getChannel() - 1);
        const auto note = juce::jlimit(0, 127, message.getNoteNumber());
        auto& count = heldNoteCounts[static_cast<size_t>(channel * 128 + note)];

        if (count < 65535)
            ++count;

        ++heldNotes;
        masterEnvelope.noteOn();
        lastTriggeredNote = note;

        if (parameters.global.glitchMode)
            startGlitchEvent();

        triggerAll(parameters, message.getFloatVelocity(), note);

        burstCountdown = (parameters.global.burst && parameters.global.burstRate > 0.0f)
            ? hostRate / static_cast<double>(parameters.global.burstRate)
            : 0.0;
    }
    else if (message.isNoteOff())
    {
        const auto channel = juce::jlimit(0, 15, message.getChannel() - 1);
        const auto note = juce::jlimit(0, 127, message.getNoteNumber());
        auto& count = heldNoteCounts[static_cast<size_t>(channel * 128 + note)];

        if (count > 0)
        {
            --count;
            --heldNotes;
        }

        if (heldNotes <= 0)
        {
            heldNotes = 0;
            masterEnvelope.noteOff();
        }
    }
    else if (message.isAllSoundOff())
    {
        stopAllVoices();
    }
    else if (message.isAllNotesOff())
    {
        heldNoteCounts.fill(0);
        heldNotes = 0;
        burstCountdown = 0.0;
        masterEnvelope.noteOff();
    }
}

void DicerEngine::updateMasterEnvelope(const ParameterSnapshot& parameters) noexcept
{
    juce::ADSR::Parameters envelopeParameters;
    envelopeParameters.attack = parameters.global.masterAttackMs * 0.001f;
    envelopeParameters.decay = parameters.global.masterDecayMs * 0.001f;
    envelopeParameters.sustain = parameters.global.masterSustain;
    envelopeParameters.release = parameters.global.masterReleaseMs * 0.001f;
    masterEnvelope.setParameters(envelopeParameters);
}

void DicerEngine::startGlitchEvent() noexcept
{
    glitchDelaySamples = juce::jlimit(1, glitchDelayCapacity - 1,
                                      juce::roundToInt(hostRate * (0.012 + audioRandom01() * 0.17)));
    glitchWet = 0.18f + audioRandom01() * 0.55f;
    glitchFeedback = 0.15f + audioRandom01() * 0.63f;
    glitchCrackleChance = 0.00025f + audioRandom01() * 0.0025f;
    glitchStutterLength = juce::jlimit(32, glitchStutterCapacity,
                                       juce::roundToInt(hostRate * (0.008 + audioRandom01() * 0.055)));
    glitchStutterPosition = 0;
    glitchStutterRepeats = 1 + juce::roundToInt(audioRandom01() * 5.0f);
    glitchCapturing = true;
    glitchHoldLength = 1 + juce::roundToInt(audioRandom01() * 11.0f);
    glitchHoldCounter = 0;
    glitchSamplesRemaining = juce::roundToInt(hostRate * (0.45 + audioRandom01() * 1.35));
    glitchTriggerGeneration.fetch_add(1, std::memory_order_release);
}

void DicerEngine::processGlitch(juce::AudioBuffer<float>& buffer) noexcept
{
    if (glitchSamplesRemaining <= 0
        || glitchDelayBuffer.getNumSamples() < glitchDelayCapacity
        || glitchStutterBuffer.getNumSamples() < glitchStutterCapacity)
        return;

    glitchBuffersDirty = true;
    const auto channels = juce::jmin(2, buffer.getNumChannels());
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        if (glitchSamplesRemaining-- <= 0)
            break;

        const auto readPosition = (glitchWritePosition - glitchDelaySamples + glitchDelayCapacity)
            % glitchDelayCapacity;
        std::array<float, 2> effected {};

        for (int channel = 0; channel < channels; ++channel)
        {
            const auto dry = buffer.getSample(channel, i);
            const auto delayed = glitchDelayBuffer.getSample(channel, readPosition);
            glitchDelayBuffer.setSample(channel, glitchWritePosition, dry + delayed * glitchFeedback);
            effected[static_cast<size_t>(channel)] = dry + (delayed - dry) * glitchWet;
        }

        if (glitchCapturing)
        {
            for (int channel = 0; channel < channels; ++channel)
                glitchStutterBuffer.setSample(channel, glitchStutterPosition, effected[static_cast<size_t>(channel)]);

            if (++glitchStutterPosition >= glitchStutterLength)
            {
                glitchStutterPosition = 0;
                glitchCapturing = false;
            }
        }
        else if (glitchStutterRepeats > 0)
        {
            for (int channel = 0; channel < channels; ++channel)
                effected[static_cast<size_t>(channel)] =
                    0.18f * effected[static_cast<size_t>(channel)]
                    + 0.82f * glitchStutterBuffer.getSample(channel, glitchStutterPosition);

            if (++glitchStutterPosition >= glitchStutterLength)
            {
                glitchStutterPosition = 0;
                --glitchStutterRepeats;
            }
        }

        if (glitchHoldCounter <= 0)
        {
            glitchHeldSample = effected;
            glitchHoldCounter = glitchHoldLength;
        }
        else
        {
            effected = glitchHeldSample;
            --glitchHoldCounter;
        }

        if (audioRandom01() < glitchCrackleChance)
        {
            const auto crackle = (audioRandom01() * 2.0f - 1.0f) * (0.12f + audioRandom01() * 0.38f);
            for (int channel = 0; channel < channels; ++channel)
                effected[static_cast<size_t>(channel)] += crackle;
        }

        for (int channel = 0; channel < channels; ++channel)
            buffer.setSample(channel, i, std::tanh(effected[static_cast<size_t>(channel)] * 1.15f));

        glitchWritePosition = (glitchWritePosition + 1) % glitchDelayCapacity;
    }
}

float DicerEngine::audioRandom01() noexcept
{
    audioRngState ^= audioRngState << 13;
    audioRngState ^= audioRngState >> 17;
    audioRngState ^= audioRngState << 5;
    return static_cast<float>(audioRngState & 0x00ffffffu) / 16777215.0f;
}
