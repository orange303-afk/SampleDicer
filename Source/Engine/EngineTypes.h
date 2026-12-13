#pragma once

#include <array>

struct EngineConfig
{
    double sampleRate = 44100.0;
    int maxBlockSize = 512;
    int outputChannels = 2;
};

struct SlotParameters
{
    float gainDb = 0.0f;
    float pan = 0.0f;
    float pitch = 0.0f;
    float start = 0.0f;
    float shift = 0.0f;
    float fade = 1.0f;
    float startFadeLengthMs = 10.0f;
    float fadeLengthMs = 10.0f;
    float startFadeCurve = 0.0f;
    float fadeCurve = 0.0f;
    bool locked = false;
    bool mute = false;
    bool solo = false;
    bool reverse = false;
};

struct GlobalParameters
{
    int voices = 8;
    bool burst = false;
    float burstRate = 8.0f;
    bool pte = false;
    bool keytrack = false;
    bool roundRobin = false;
    bool glitchMode = false;
    bool disableMinFade = false;
    bool masterSoftClip = false;
    float masterGainDb = 0.0f;
    float masterAttackMs = 0.0f;
    float masterDecayMs = 0.0f;
    float masterSustain = 1.0f;
    float masterReleaseMs = 10000.0f;
    float randomVolume = 0.15f;
    float randomPitch = 0.15f;
    float randomStart = 0.15f;
    float randomShift = 0.15f;
    float randomFade = 0.15f;
};

struct ParameterSnapshot
{
    std::array<SlotParameters, 4> slots {};
    GlobalParameters global {};
};
