#pragma once

#include <array>
#include <atomic>
#include <cstdint>

#include <juce_audio_basics/juce_audio_basics.h>

#include "EngineTypes.h"
#include "RenderTypes.h"
#include "ResamplingVoice.h"
#include "SampleExchange.h"

class DicerEngine
{
public:
    DicerEngine() = default;

    void prepare(const EngineConfig& config);
    void reset() noexcept;
    void process(juce::AudioBuffer<float>& output,
                 const juce::MidiBuffer& midi,
                 const ParameterSnapshot& parameters) noexcept;
    void applyMidiEvents(const juce::MidiBuffer& midi,
                         const ParameterSnapshot& parameters) noexcept;
    bool hasActiveOutput() const noexcept;

    void setSample(int slot, juce::AudioBuffer<float> audio, double sourceRate);
    void clearSample(int slot) noexcept;
    bool hasSample(int slot) const noexcept;
    bool hasPublishedSample(int slot) const;
    uint32_t sampleGeneration(int slot) const noexcept;
    float playheadPosition(int slot) const noexcept;
    void copySample(int slot, juce::AudioBuffer<float>& destination, double& sourceRate) const;
    void stopAllVoices() noexcept;
    void requestStopAllVoices() noexcept { stopRequested.store(true, std::memory_order_release); }

    void startAuditionSample(SampleData&& data);
    void stopAudition() noexcept;
    void setAuditionGain(float gain) noexcept;
    bool isAuditioning() const noexcept;
    float getAuditionGain() const noexcept;

    void setRandomSeed(uint32_t seed) noexcept;
    bool hasActiveVoices() const noexcept;
    RenderSnapshot captureRenderSnapshot(const ParameterSnapshot& parameters,
                                         double sampleRate,
                                         uint32_t seed) const;

    SampleExchange& sampleExchange() noexcept { return exchange; }
    void reclaimSamples();

    uint32_t glitchVisualGeneration() const noexcept;
    uint64_t triggeredNoteCount() const noexcept;

private:
    struct Voice
    {
        double position = -1.0;
        int delay = 0;
        float velocity = 1.0f;
        float gainDb = 0.0f;
        float pitch = 0.0f;
        float start = 0.0f;
        float shift = 0.0f;
        float fade = 1.0f;
        float startFadeLengthMs = 10.0f;
        float fadeLengthMs = 10.0f;
        float startFadeCurve = 0.0f;
        float fadeCurve = 0.0f;
        uint32_t generation = 0;
        bool playing = false;
        const SampleData* data = nullptr;
        int dataIndex = -1;
        bool retiring = false;
        int retireRemaining = 0;
        int retireTotal = 0;
        ResamplingVoice resampler;
    };

    struct Slot
    {
        std::array<Voice, 16> voices;
        int nextVoice = 0;
        int displayVoice = -1;
        std::atomic<float> displayPosition { -1.0f };
    };

    bool isSlotAudible(const ParameterSnapshot& parameters, int slot) const noexcept;
    bool anySlotSolo(const ParameterSnapshot& parameters) const noexcept;
    void triggerAll(const ParameterSnapshot& parameters, float velocity, int midiNote) noexcept;
    void releaseVoice(Voice& voice) noexcept;
    void renderAudition(juce::AudioBuffer<float>& output) noexcept;
    void renderVoices(juce::AudioBuffer<float>& output,
                      const ParameterSnapshot& parameters) noexcept;
    void renderSegment(juce::AudioBuffer<float>& output,
                       int startSample,
                       int numSamples,
                       const ParameterSnapshot& parameters) noexcept;
    void renderRange(juce::AudioBuffer<float>& output,
                     int startSample,
                     int numSamples,
                     const ParameterSnapshot& parameters) noexcept;
    void handleMidiMessage(const juce::MidiMessage& message,
                           const ParameterSnapshot& parameters) noexcept;
    void updateMasterEnvelope(const ParameterSnapshot& parameters) noexcept;
    void startGlitchEvent() noexcept;
    void processGlitch(juce::AudioBuffer<float>& buffer) noexcept;
    float audioRandom01() noexcept;

    std::array<Slot, 4> slots;
    std::array<SampleExchange::AudioState, SampleExchange::targetCount> sampleStates;
    SampleExchange exchange;
    juce::ADSR masterEnvelope;
    double hostRate = 44100.0;
    int maxBlock = 512;

    double burstCountdown = 0.0;
    int lastTriggeredNote = 60;
    int lastRoundRobinSlot = -1;
    std::array<uint16_t, 16 * 128> heldNoteCounts {};
    int heldNotes = 0;
    uint64_t triggerCount = 0;
    std::atomic<bool> stopRequested { false };

    uint32_t audioRngState = 0x9e3779b9u;

    static constexpr int glitchDelayCapacity = 65536;
    static constexpr int glitchStutterCapacity = 8192;
    std::array<std::array<float, glitchDelayCapacity>, 2> glitchDelayBuffer {};
    std::array<std::array<float, glitchStutterCapacity>, 2> glitchStutterBuffer {};
    std::array<float, 2> glitchHeldSample {};
    int glitchWritePosition = 0;
    int glitchDelaySamples = 1;
    int glitchSamplesRemaining = 0;
    int glitchStutterLength = 1;
    int glitchStutterPosition = 0;
    int glitchStutterRepeats = 0;
    int glitchHoldLength = 1;
    int glitchHoldCounter = 0;
    bool glitchCapturing = false;
    float glitchWet = 0.35f;
    float glitchFeedback = 0.25f;
    float glitchCrackleChance = 0.001f;
    std::atomic<uint32_t> glitchTriggerGeneration { 0 };

    std::atomic<float> auditionGain { 0.8f };
    std::atomic<bool> auditionPlaying { false };
    float auditionCurrentGain = 0.0f;
    double auditionPosition = -1.0;
    const SampleData* auditionData = nullptr;
    int auditionOwnedIndex = -1;
    bool auditionStopping = false;
    int auditionFadeRemaining = 0;
    int auditionFadeTotal = 0;
    ResamplingVoice auditionVoice;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DicerEngine)
};
