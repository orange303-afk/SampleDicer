#include "ResamplingVoice.h"

#include <array>
#include <cmath>
#include <mutex>

namespace
{
constexpr int halfTaps = ResamplingVoice::numTaps / 2;
constexpr int weightsPerTap = ResamplingVoice::tableResolution + 1;
constexpr int bandStride = ResamplingVoice::numTaps * weightsPerTap;
constexpr std::array<double, ResamplingVoice::numCutoffBands> bandCutoffs {
    1.0, 0.70710678, 0.5, 0.35355339, 0.25
};

std::array<float, static_cast<size_t>(ResamplingVoice::numCutoffBands * bandStride)> kernel {};
std::once_flag kernelFlag;

double sinc(double x)
{
    if (std::abs(x) < 1.0e-9)
        return 1.0;

    const auto scaled = juce::MathConstants<double>::pi * x;
    return std::sin(scaled) / scaled;
}

double bandLimitedLanczos(double t, double cutoff)
{
    if (std::abs(t) >= static_cast<double>(halfTaps))
        return 0.0;

    return cutoff * sinc(cutoff * t) * sinc(t / static_cast<double>(halfTaps));
}

void buildKernel()
{
    std::array<double, ResamplingVoice::numTaps> weights {};

    for (int band = 0; band < ResamplingVoice::numCutoffBands; ++band)
    {
        const auto cutoff = bandCutoffs[static_cast<size_t>(band)];
        const auto bandOffset = band * bandStride;

        for (int bucket = 0; bucket < weightsPerTap; ++bucket)
        {
            const auto fraction = static_cast<double>(bucket) / static_cast<double>(ResamplingVoice::tableResolution);
            double sum = 0.0;

            for (int tap = 0; tap < ResamplingVoice::numTaps; ++tap)
            {
                const auto offset = tap - (halfTaps - 1);
                weights[static_cast<size_t>(tap)] = bandLimitedLanczos(fraction - static_cast<double>(offset), cutoff);
                sum += weights[static_cast<size_t>(tap)];
            }

            const auto normaliser = std::abs(sum) > 1.0e-9 ? sum : 1.0;
            for (int tap = 0; tap < ResamplingVoice::numTaps; ++tap)
                kernel[static_cast<size_t>(bandOffset + tap * weightsPerTap + bucket)] =
                    static_cast<float>(weights[static_cast<size_t>(tap)] / normaliser);
        }
    }
}
} // namespace

void ResamplingVoice::initialiseTables()
{
    std::call_once(kernelFlag, buildKernel);
}

void ResamplingVoice::prepare(double sourceRate, double outputRate, double pitchSemitones, bool reverse) noexcept
{
    initialiseTables();

    double magnitude = 1.0;
    if (sourceRate > 0.0 && outputRate > 0.0)
    {
        const auto ratio = sourceRate / outputRate;
        const auto pitchRatio = std::pow(2.0, pitchSemitones / 12.0);
        const auto requestedStep = ratio * pitchRatio;

        if (std::isfinite(requestedStep))
            magnitude = juce::jlimit(1.0e-5, 64.0, requestedStep);
    }

    if (magnitude <= 1.05)
        tableIndex = 0;
    else if (magnitude <= 1.45)
        tableIndex = 1;
    else if (magnitude <= 2.05)
        tableIndex = 2;
    else if (magnitude <= 2.9)
        tableIndex = 3;
    else
        tableIndex = 4;

    stepSize = reverse ? -magnitude : magnitude;
}

void ResamplingVoice::reset(double sourcePosition) noexcept
{
    currentPosition = sourcePosition;
}

void ResamplingVoice::setPosition(double sourcePosition) noexcept
{
    currentPosition = sourcePosition;
}

void ResamplingVoice::advance() noexcept
{
    currentPosition += stepSize;
}

float ResamplingVoice::read(const float* source, int length) const noexcept
{
    if (source == nullptr || length <= 0)
        return 0.0f;

    if (currentPosition < 0.0 || currentPosition >= static_cast<double>(length))
        return 0.0f;

    const auto base = static_cast<int>(std::floor(currentPosition));
    const auto fraction = static_cast<float>(currentPosition - static_cast<double>(base));
    const auto scaled = fraction * static_cast<float>(tableResolution);
    const auto bucket = juce::jlimit(0, tableResolution - 1, static_cast<int>(scaled));
    const auto bucketFraction = scaled - static_cast<float>(bucket);
    const auto bandOffset = tableIndex * bandStride;

    float result = 0.0f;
    for (int tap = 0; tap < numTaps; ++tap)
    {
        const auto indexBase = bandOffset + tap * weightsPerTap + bucket;
        const auto weight = kernel[static_cast<size_t>(indexBase)]
            + bucketFraction * (kernel[static_cast<size_t>(indexBase + 1)]
                                - kernel[static_cast<size_t>(indexBase)]);

        const auto sourceIndex = juce::jlimit(0, length - 1, base + tap - (halfTaps - 1));
        result += source[sourceIndex] * weight;
    }

    return result;
}
