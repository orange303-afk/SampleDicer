#pragma once

#include <JuceHeader.h>

#include "Theme.h"

class DisplaySlider : public juce::Slider
{
public:
    void setDisplayScale(double newScale) { displayScale = newScale; }
    void setPanDisplay(bool enabled) { panDisplay = enabled; }
    void setShiftFineSteps(double coarse, double fine) { coarseStep = coarse; fineStep = fine; }
    void setAdaptiveDecimalDisplay(bool enabled) { adaptiveDecimalDisplay = enabled; }
    juce::String getTextFromValue(double value) override;
    double getValueFromText(const juce::String& text) override;
    double snapValue(double attemptedValue, DragMode dragMode) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
private:
    double displayScale = 1.0;
    double coarseStep = 0.0, fineStep = 0.0;
    bool fineStepActive = false;
    bool adaptiveDecimalDisplay = false;
    bool panDisplay = false;
};

class DiceButton : public juce::Button
{
public:
    DiceButton();
    void roll();
    void setTheme(const DicerTheme& newTheme) { theme = newTheme; repaint(); }
    void paintButton(juce::Graphics&, bool highlighted, bool down) override;
private:
    int face = 1;
    juce::Random random;
    DicerTheme theme;
};

class MiniDiceButton : public juce::Button
{
public:
    MiniDiceButton() : juce::Button("Slot DICE") {}
    void roll();
    void setTheme(const DicerTheme& newTheme) { theme = newTheme; repaint(); }
    void paintButton(juce::Graphics&, bool highlighted, bool down) override;
private:
    int face = 3;
    juce::Random random;
    DicerTheme theme;
};

class ClearSlotButton : public juce::Button
{
public:
    ClearSlotButton() : juce::Button("Clear Slot") {}
    void setTheme(const DicerTheme& newTheme) { theme = newTheme; repaint(); }
    void paintButton(juce::Graphics&, bool highlighted, bool down) override;
private:
    DicerTheme theme;
};

class SlotBrowseButton : public juce::Button
{
public:
    SlotBrowseButton() : juce::Button("Load Sample") {}
    void setTheme(const DicerTheme& newTheme) { theme = newTheme; repaint(); }
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override
    {
        auto background = theme.button;
        if (highlighted) background = background.brighter(0.12f);
        if (down) background = background.darker(0.12f);
        g.setColour(background);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.0f);
        g.setColour(highlighted ? theme.accent : juce::Colour(0xff3a4254));
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 4.0f, 1.0f);

        auto iconBounds = getLocalBounds().toFloat().withSizeKeepingCentre(13.0f, 10.0f);
        const float x = iconBounds.getX();
        const float y = iconBounds.getY();
        const float w = iconBounds.getWidth();
        const float h = iconBounds.getHeight();

        juce::Path folder;
        folder.startNewSubPath(x, y + 2.2f);
        folder.lineTo(x, y + h);
        folder.lineTo(x + w, y + h);
        folder.lineTo(x + w, y + 2.0f);
        folder.lineTo(x + w * 0.55f, y + 2.0f);
        folder.lineTo(x + w * 0.40f, y);
        folder.lineTo(x + 1.0f, y);
        folder.lineTo(x, y + 1.0f);
        folder.closeSubPath();

        g.setColour(highlighted ? theme.accent.brighter(0.2f) : theme.accent);
        g.strokePath(folder, juce::PathStrokeType(1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
private:
    DicerTheme theme;
};

class TriggerButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    TriggerButton();
    void setTheme(const DicerTheme& newTheme) { theme = newTheme; repaint(); }
    void paint(juce::Graphics&) override;
    void mouseEnter(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

    std::function<void()> onNoteOn;
    std::function<void()> onNoteOff;

private:
    bool hovered = false;
    bool pressed = false;
    DicerTheme theme;
};

class DragExportButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    DragExportButton();
    void setTheme(const DicerTheme& newTheme) { theme = newTheme; repaint(); }
    void setLabelText(const juce::String& text) { labelText = text; repaint(); }
    void paint(juce::Graphics&) override;
    void mouseEnter(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

    std::function<juce::File()> onRequestDragFile;

private:
    juce::String labelText { "DRAG WAV" };
    bool hovered = false;
    bool pressed = false;
    bool dragStarted = false;
    DicerTheme theme;
};

class OutputMeterComponent : public juce::Component, public juce::SettableTooltipClient
{
public:
    OutputMeterComponent();
    void setTheme(const DicerTheme& newTheme) { theme = newTheme; repaint(); }
    void updateLevels(float peakL, float peakR);
    void paint(juce::Graphics&) override;

private:
    float displayL = 0.0f;
    float displayR = 0.0f;
    int clipFrames = 0;
    DicerTheme theme;
};
