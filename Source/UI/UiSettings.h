#pragma once

#include <JuceHeader.h>

inline constexpr std::array<float, 5> scalePresets { 0.60f, 1.00f, 1.20f, 1.50f, 2.00f };

juce::PropertiesFile::Options updateSettingsOptions();
