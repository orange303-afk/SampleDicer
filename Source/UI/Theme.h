#pragma once

#include <JuceHeader.h>

struct DicerTheme
{
    DicerTheme() = default;
    DicerTheme(juce::String themeName, juce::uint32 backgroundColour, juce::uint32 panelColour,
               juce::uint32 waveformBackgroundColour, juce::uint32 accentColour,
               juce::uint32 waveformColour, juce::uint32 primaryTextColour,
               juce::uint32 secondaryTextColour, juce::uint32 mutedTextColour,
               juce::uint32 controlTrackColour, juce::uint32 buttonColour,
               juce::uint32 fadeColour, juce::uint32 playheadColour)
        : name(std::move(themeName)), background(backgroundColour), panel(panelColour),
          waveformBackground(waveformBackgroundColour), accent(accentColour), waveform(waveformColour),
          primaryText(primaryTextColour), secondaryText(secondaryTextColour), mutedText(mutedTextColour),
          controlTrack(controlTrackColour), button(buttonColour), fade(fadeColour), playhead(playheadColour) {}
    juce::String name;
    juce::Colour background, panel, waveformBackground, accent, waveform;
    juce::Colour primaryText, secondaryText, mutedText, controlTrack, button;
    juce::Colour fade, playhead;
};

class DicerLookAndFeel : public juce::LookAndFeel_V4
{
public:
    DicerLookAndFeel();
    void setTheme(const DicerTheme&);
    void drawRotarySlider(juce::Graphics&, int x, int y, int width, int height,
                          float sliderPos, float startAngle, float endAngle,
                          juce::Slider&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&,
                              bool highlighted, bool down) override;
private:
    DicerTheme theme;
};

const std::array<DicerTheme, 20>& availableThemes();
juce::String makeZalgoText(const juce::String& source, uint32_t seed);
