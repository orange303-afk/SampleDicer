#include "DicerEngine.h"

#include <cmath>

void DicerEngine::prepare(const EngineConfig& config)
{
    hostRate = config.sampleRate > 0.0 ? config.sampleRate : 44100.0;
    maxBlock = juce::jmax(1, config.maxBlockSize);
    ResamplingVoice::initialiseTables();
    masterEnvelope.setSampleRate(hostRate);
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
}

void DicerEngine::applyMidiEvents(const juce::MidiBuffer& midi,
                                  const ParameterSnapshot& parameters) noexcept
{
    for (const auto metadata : midi)
        handleMidiMessage(metadata.getMessage(), parameters);
}

bool DicerEngine::hasActiveOutput() const noexcept
{
    if (glitchSamplesRemaining > 0)
        return true;

    for (const auto& slot : slots)
        for (const auto& voice : slot.voices)
            if (voice.playing)
                return true;

    return masterEnvelope.isActive();
}

void DicerEngine::setSample(int slotIndex, juce::AudioBuffer<float> audio, double sourceRate)
{
    if (! juce::isPositiveAndBelow(slotIndex, static_cast<int>(slots.size())))
        return;

    auto& slot = slots[static_cast<size_t>(slotIndex)];
    slot.sampleReady.store(false, std::memory_order_release);
    slot.audio = std::move(audio);
    slot.sourceRate = sourceRate > 0.0 ? sourceRate : hostRate;
    slot.displayVoice = -1;
    slot.displayPosition.store(-1.0f, std::memory_order_release);
    slot.sampleGeneration.fetch_add(1, std::memory_order_release);
    slot.sampleReady.store(true, std::memory_order_release);
}

void DicerEngine::clearSample(int slotIndex) noexcept
{
    if (! juce::isPositiveAndBelow(slotIndex, static_cast<int>(slots.size())))
        return;

    auto& slot = slots[static_cast<size_t>(slotIndex)];
    slot.sampleReady.store(false, std::memory_order_release);
    slot.audio.setSize(0, 0);
    slot.displayVoice = -1;
    slot.displayPosition.store(-1.0f, std::memory_order_release);
    slot.sampleGeneration.fetch_add(1, std::memory_order_release);
}

bool DicerEngine::hasSample(int slotIndex) const noexcept
{
    return juce::isPositiveAndBelow(slotIndex, static_cast<int>(slots.size()))
        && slots[static_cast<size_t>(slotIndex)].sampleReady.load(std::memory_order_acquire)
        && slots[static_cast<size_t>(slotIndex)].audio.getNumSamples() > 1;
}

uint32_t DicerEngine::sampleGeneration(int slotIndex) const noexcept
{
    return juce::isPositiveAndBelow(slotIndex, static_cast<int>(slots.size()))
        ? slots[static_cast<size_t>(slotIndex)].sampleGeneration.load(std::memory_order_acquire)
        : 0u;
}

float DicerEngine::playheadPosition(int slotIndex) const noexcept
{
    return juce::isPositiveAndBelow(slotIndex, static_cast<int>(slots.size()))
        ? slots[static_cast<size_t>(slotIndex)].displayPosition.load(std::memory_order_relaxed)
        : -1.0f;
}

void DicerEngine::copySample(int slotIndex, juce::AudioBuffer<float>& destination, double& sourceRate) const
{
    destination.setSize(0, 0);
    if (! juce::isPositiveAndBelow(slotIndex, static_cast<int>(slots.size())))
        return;

    const auto& slot = slots[static_cast<size_t>(slotIndex)];
    destination.makeCopyOf(slot.audio);
    sourceRate = slot.sourceRate;
}

void DicerEngine::stopAllVoices() noexcept
{
    heldNotes = 0;
    heldNoteCounts.fill(0);
    burstCountdown = 0.0;
    lastRoundRobinSlot = -1;
    masterEnvelope.reset();

    for (auto& slot : slots)
    {
        for (auto& voice : slot.voices)
        {
            voice.playing = false;
            voice.position = -1.0;
            voice.delay = 0;
        }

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

    for (auto& channel : glitchDelayBuffer)
        channel.fill(0.0f);

    for (auto& channel : glitchStutterBuffer)
        channel.fill(0.0f);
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
    if (! juce::isPositiveAndBelow(slotIndex, static_cast<int>(slots.size())))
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
        if (parameters.slots[i].solo && slots[i].sampleReady.load(std::memory_order_acquire))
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
            if (slots[i].sampleReady.load(std::memory_order_acquire) && isSlotAudible(parameters, static_cast<int>(i)))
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

        auto& slot = slots[slotIndex];
        if (! slot.sampleReady.load(std::memory_order_acquire))
            continue;

        auto chosen = -1;
        for (int i = 0; i < maximum; ++i)
            if (! slot.voices[static_cast<size_t>(i)].playing)
            {
                chosen = i;
                break;
            }

        if (chosen < 0)
        {
            chosen = slot.nextVoice % maximum;
            slot.nextVoice = (slot.nextVoice + 1) % maximum;
        }

        auto& voice = slot.voices[static_cast<size_t>(chosen)];
        const auto& slotParameters = parameters.slots[slotIndex];
        voice.gainDb = slotParameters.gainDb;
        voice.pitch = slotParameters.pitch;
        voice.start = slotParameters.start;
        voice.shift = slotParameters.shift;
        voice.fade = slotParameters.fade;
        voice.startFadeLengthMs = slotParameters.startFadeLengthMs;
        voice.fadeLengthMs = slotParameters.fadeLengthMs;
        voice.startFadeCurve = slotParameters.startFadeCurve;
        voice.fadeCurve = slotParameters.fadeCurve;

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

        voice.resampler.prepare(slot.sourceRate, hostRate, static_cast<double>(voice.pitch));
        voice.position = -1.0;
        voice.delay = 0;
        voice.velocity = velocity;
        voice.generation = slot.sampleGeneration.load(std::memory_order_acquire);
        voice.playing = true;
        slot.displayVoice = chosen;
        slot.displayPosition.store(voice.start, std::memory_order_relaxed);
    }
}

void DicerEngine::renderVoices(juce::AudioBuffer<float>& output,
                               const ParameterSnapshot& parameters) noexcept
{
    for (int slotIndex = 0; slotIndex < static_cast<int>(slots.size()); ++slotIndex)
    {
        if (! isSlotAudible(parameters, slotIndex))
            continue;

        auto& slot = slots[static_cast<size_t>(slotIndex)];
        const auto generation = slot.sampleGeneration.load(std::memory_order_acquire);

        for (size_t voiceIndex = 0; voiceIndex < slot.voices.size(); ++voiceIndex)
        {
            auto& voice = slot.voices[voiceIndex];
            if (! voice.playing)
                continue;

            if (voice.generation != generation)
            {
                voice.playing = false;
                continue;
            }

            const auto sampleCount = slot.audio.getNumSamples();
            if (sampleCount < 2)
            {
                voice.playing = false;
                continue;
            }

            const auto hardEnd = juce::jmin(voice.fade, parameters.slots[static_cast<size_t>(slotIndex)].fade);
            const auto gain = juce::Decibels::decibelsToGain(voice.gainDb);
            const auto startPosition = static_cast<double>(voice.start) * static_cast<double>(sampleCount);
            const auto fadeEnd = static_cast<double>(hardEnd) * static_cast<double>(sampleCount);
            const auto availableFade = juce::jmax(1.0, static_cast<double>(hardEnd - voice.start) * sampleCount);
            const auto startFadeSamples = juce::jmin(availableFade, juce::jmax(1.0, slot.sourceRate * voice.startFadeLengthMs * 0.001));
            const auto fadeSamples = juce::jmin(availableFade, juce::jmax(1.0, slot.sourceRate * voice.fadeLengthMs * 0.001));
            const auto startCurveExponent = std::pow(4.0, static_cast<double>(voice.startFadeCurve));
            const auto fadeCurveExponent = std::pow(4.0, static_cast<double>(voice.fadeCurve));

            if (voice.position < 0.0)
            {
                voice.resampler.reset(startPosition);
                voice.position = startPosition;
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
                if (sourcePosition >= static_cast<double>(sampleCount - 1) || sourcePosition >= fadeEnd)
                {
                    voice.playing = false;
                    if (static_cast<int>(voiceIndex) == slot.displayVoice)
                        slot.displayPosition.store(-1.0f, std::memory_order_relaxed);
                    break;
                }

                const auto fadeInGain = std::pow(juce::jlimit(0.0, 1.0, (sourcePosition - startPosition) / startFadeSamples),
                                                 startCurveExponent);
                const auto fadeOutGain = std::pow(juce::jlimit(0.0, 1.0, (fadeEnd - sourcePosition) / fadeSamples),
                                                  fadeCurveExponent);
                const auto envelopeGain = static_cast<float>(fadeInGain * fadeOutGain);

                for (int channel = 0; channel < output.getNumChannels(); ++channel)
                {
                    const auto* data = slot.audio.getReadPointer(
                        juce::jmin(channel, slot.audio.getNumChannels() - 1));
                    output.addSample(channel, i,
                                     voice.resampler.read(data, sampleCount)
                                         * gain * voice.velocity * envelopeGain);
                }

                voice.resampler.advance();
                voice.position = voice.resampler.position();
            }

            if (static_cast<int>(voiceIndex) == slot.displayVoice && voice.playing)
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
    segment.applyGain(juce::Decibels::decibelsToGain(parameters.global.masterGainDb));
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
    if (glitchSamplesRemaining <= 0)
        return;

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
            const auto delayed = glitchDelayBuffer[static_cast<size_t>(channel)][static_cast<size_t>(readPosition)];
            glitchDelayBuffer[static_cast<size_t>(channel)][static_cast<size_t>(glitchWritePosition)] =
                dry + delayed * glitchFeedback;
            effected[static_cast<size_t>(channel)] = dry + (delayed - dry) * glitchWet;
        }

        if (glitchCapturing)
        {
            for (int channel = 0; channel < channels; ++channel)
                glitchStutterBuffer[static_cast<size_t>(channel)][static_cast<size_t>(glitchStutterPosition)] =
                    effected[static_cast<size_t>(channel)];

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
                    + 0.82f * glitchStutterBuffer[static_cast<size_t>(channel)][static_cast<size_t>(glitchStutterPosition)];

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
