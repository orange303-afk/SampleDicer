#pragma once

#include <juce_core/juce_core.h>

class ResamplingVoice
{
public:
    static constexpr int numTaps = 16;
    static constexpr int tableResolution = 1024;
    static constexpr int numCutoffBands = 5;

    static void initialiseTables();

    void prepare(double sourceRate, double outputRate, double pitchSemitones, bool reverse = false) noexcept;
    void reset(double sourcePosition) noexcept;
    void setPosition(double sourcePosition) noexcept;
    void advance() noexcept;

    float read(const float* source, int length) const noexcept;

    double position() const noexcept { return currentPosition; }
    double step() const noexcept { return stepSize; }

private:
    double stepSize = 1.0;
    double currentPosition = 0.0;
    int tableIndex = 0;
};
