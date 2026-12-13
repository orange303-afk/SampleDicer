#include "Controls.h"

juce::String DisplaySlider::getTextFromValue(double value)
{
    if (panDisplay)
    {
        if (std::abs(value) < 0.005)
            return "C";
        if (value < 0.0)
            return "L" + juce::String(juce::roundToInt(-value * 100.0));
        return "R" + juce::String(juce::roundToInt(value * 100.0));
    }

    const auto displayed = value * displayScale;
    auto decimals = displayScale == 1.0 ? 1 : 0;
    if (adaptiveDecimalDisplay && std::abs(displayed - std::round(displayed)) < 0.00001)
        decimals = 0;
    return juce::String(displayed, decimals) + getTextValueSuffix();
}

double DisplaySlider::getValueFromText(const juce::String& text)
{
    if (panDisplay)
    {
        const auto trimmed = text.trim().toUpperCase();
        if (trimmed == "C")
            return 0.0;
        if (trimmed.startsWithChar('L'))
            return -juce::jlimit(0.0, 1.0, trimmed.substring(1).retainCharacters("0123456789.").getDoubleValue() / 100.0);
        if (trimmed.startsWithChar('R'))
            return juce::jlimit(0.0, 1.0, trimmed.substring(1).retainCharacters("0123456789.").getDoubleValue() / 100.0);
        return juce::jlimit(-1.0, 1.0, trimmed.retainCharacters("-0123456789.").getDoubleValue());
    }

    return text.retainCharacters("-0123456789.").getDoubleValue() / displayScale;
}

double DisplaySlider::snapValue(double attemptedValue, DragMode dragMode)
{
    if (coarseStep <= 0.0 || dragMode == notDragging)
        return juce::Slider::snapValue(attemptedValue, dragMode);
    const auto step = fineStepActive ? fineStep : coarseStep;
    return juce::jlimit(getMinimum(), getMaximum(), std::round(attemptedValue / step) * step);
}

void DisplaySlider::mouseDown(const juce::MouseEvent& event)
{
    fineStepActive = event.mods.isShiftDown();
    juce::Slider::mouseDown(event);
}

void DisplaySlider::mouseDrag(const juce::MouseEvent& event)
{
    fineStepActive = event.mods.isShiftDown();
    juce::Slider::mouseDrag(event);
}

void DisplaySlider::mouseUp(const juce::MouseEvent& event)
{
    juce::Slider::mouseUp(event);
    fineStepActive = false;
}

void DisplaySlider::mouseWheelMove(const juce::MouseEvent& event,
                                   const juce::MouseWheelDetails& wheel)
{
    if (coarseStep <= 0.0)
    {
        juce::Slider::mouseWheelMove(event, wheel);
        return;
    }
    const auto delta = wheel.deltaY != 0.0f ? wheel.deltaY : wheel.deltaX;
    if (delta == 0.0f) return;
    const auto step = event.mods.isShiftDown() ? fineStep : coarseStep;
    const auto attempted = getValue() + (delta > 0.0f ? step : -step);
    startedDragging();
    setValue(juce::jlimit(getMinimum(), getMaximum(),
                          std::round(attempted / step) * step),
             juce::sendNotificationSync);
    stoppedDragging();
}

DiceButton::DiceButton() : juce::Button("DICE"), theme(availableThemes().front()) {}

void DiceButton::roll()
{
    auto next = face;
    while (next == face) next = 1 + random.nextInt(6);
    face = next;
    repaint();
}

void DiceButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    auto background = theme.accent;
    if (highlighted) background = background.brighter(0.08f);
    if (down) background = background.darker(0.10f);
    g.setColour(background);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 8.0f);

    const auto buttonBounds = getLocalBounds().toFloat();
    const auto dieSize = juce::jmin(38.0f, buttonBounds.getHeight() - 16.0f);
    auto die = juce::Rectangle<float>(dieSize, dieSize).withCentre(buttonBounds.getCentre());
    g.setColour(theme.background);
    g.fillRoundedRectangle(die, 7.0f);
    g.setColour(background);

    const auto left = die.getX() + dieSize * 0.27f;
    const auto centreX = die.getCentreX();
    const auto right = die.getRight() - dieSize * 0.27f;
    const auto top = die.getY() + dieSize * 0.27f;
    const auto centreY = die.getCentreY();
    const auto bottom = die.getBottom() - dieSize * 0.27f;
    const auto pip = [&](float x, float y)
    {
        constexpr float diameter = 5.0f;
        g.fillEllipse(x - diameter * 0.5f, y - diameter * 0.5f, diameter, diameter);
    };
    if (face == 1 || face == 3 || face == 5) pip(centreX, centreY);
    if (face >= 2) { pip(left, top); pip(right, bottom); }
    if (face >= 4) { pip(right, top); pip(left, bottom); }
    if (face == 6) { pip(left, centreY); pip(right, centreY); }

}

void MiniDiceButton::roll()
{
    auto nextFace = face;
    while (nextFace == face) nextFace = 1 + random.nextInt(6);
    face = nextFace;
    repaint();
}

void MiniDiceButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    auto background = theme.button;
    if (highlighted) background = background.brighter(0.10f);
    if (down) background = background.darker(0.12f);
    g.setColour(background);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 6.0f);

    auto die = juce::Rectangle<float>(14.0f, 14.0f).withCentre(getLocalBounds().toFloat().getCentre());
    g.setColour(theme.accent);
    g.drawRoundedRectangle(die, 3.0f, 1.5f);
    constexpr float pipSize = 2.6f;
    const auto pip = [&] (float x, float y)
    {
        g.fillEllipse(x - pipSize * 0.5f, y - pipSize * 0.5f, pipSize, pipSize);
    };
    const auto left = die.getX() + 3.8f;
    const auto centreX = die.getCentreX();
    const auto right = die.getRight() - 3.8f;
    const auto top = die.getY() + 3.8f;
    const auto centreY = die.getCentreY();
    const auto bottom = die.getBottom() - 3.8f;
    if (face == 1 || face == 3 || face == 5) pip(centreX, centreY);
    if (face >= 2) { pip(left, top); pip(right, bottom); }
    if (face >= 4) { pip(right, top); pip(left, bottom); }
    if (face == 6) { pip(left, centreY); pip(right, centreY); }
}

void ClearSlotButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    auto background = theme.button;
    if (highlighted) background = background.brighter(0.10f);
    if (down) background = background.darker(0.12f);
    g.setColour(background);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 6.0f);

    const auto bounds = getLocalBounds().toFloat().withSizeKeepingCentre(11.0f, 11.0f);
    g.setColour(highlighted ? theme.fade.brighter(0.20f) : theme.fade);
    g.drawLine(juce::Line<float>(bounds.getTopLeft(), bounds.getBottomRight()), 1.8f);
    g.drawLine(juce::Line<float>(bounds.getTopRight(), bounds.getBottomLeft()), 1.8f);
}

TriggerButton::TriggerButton() : theme(availableThemes().front())
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void TriggerButton::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    auto background = pressed ? theme.accent : theme.button;
    if (! pressed && hovered)
        background = background.brighter(0.12f);

    g.setColour(background);
    g.fillRoundedRectangle(bounds, 6.0f);
    g.setColour(pressed ? theme.accent : theme.controlTrack);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 6.0f, 1.0f);

    const auto icon = bounds.withSizeKeepingCentre(9.0f, 10.0f);
    juce::Path triangle;
    triangle.addTriangle(icon.getX() + 1.0f, icon.getY(),
                         icon.getX() + 1.0f, icon.getBottom(),
                         icon.getRight(), icon.getCentreY());
    g.setColour(pressed ? theme.background : theme.accent);
    g.fillPath(triangle);
}

void TriggerButton::mouseEnter(const juce::MouseEvent&)
{
    hovered = true;
    repaint();
}

void TriggerButton::mouseExit(const juce::MouseEvent&)
{
    hovered = false;
    repaint();
}

void TriggerButton::mouseDown(const juce::MouseEvent&)
{
    pressed = true;
    repaint();
    if (onNoteOn)
        onNoteOn();
}

void TriggerButton::mouseUp(const juce::MouseEvent&)
{
    if (! pressed)
        return;
    pressed = false;
    repaint();
    if (onNoteOff)
        onNoteOff();
}

DragExportButton::DragExportButton() : theme(availableThemes().front())
{
    setMouseCursor(juce::MouseCursor::DraggingHandCursor);
}

void DragExportButton::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    auto background = theme.button;
    if (hovered)
        background = background.brighter(0.10f);
    if (pressed)
        background = background.darker(0.10f);

    g.setColour(background);
    g.fillRoundedRectangle(bounds, 6.0f);
    g.setColour(hovered ? theme.accent.withAlpha(0.75f) : theme.controlTrack);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 6.0f, 1.0f);

    g.setColour(theme.primaryText);
    g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
    g.drawText(labelText, bounds.reduced(4.0f, 0.0f), juce::Justification::centred, false);
}

void DragExportButton::mouseEnter(const juce::MouseEvent&)
{
    hovered = true;
    repaint();
}

void DragExportButton::mouseExit(const juce::MouseEvent&)
{
    hovered = false;
    repaint();
}

void DragExportButton::mouseDown(const juce::MouseEvent&)
{
    dragStarted = false;
    pressed = true;
    repaint();
}

void DragExportButton::mouseDrag(const juce::MouseEvent& event)
{
    if (dragStarted || event.getDistanceFromDragStart() < 4)
        return;

    dragStarted = true;
    pressed = false;
    repaint();

    if (onRequestDragFile)
    {
        const auto file = onRequestDragFile();
        if (file.existsAsFile())
            juce::DragAndDropContainer::performExternalDragDropOfFiles({ file.getFullPathName() }, false);
    }
}

void DragExportButton::mouseUp(const juce::MouseEvent&)
{
    pressed = false;
    dragStarted = false;
    repaint();
}

OutputMeterComponent::OutputMeterComponent() : theme(availableThemes().front()) {}

void OutputMeterComponent::updateLevels(float peakL, float peakR)
{
    const auto nextL = peakL > displayL ? juce::jmin(2.0f, peakL) : (displayL * 0.85f < 0.002f ? 0.0f : displayL * 0.85f);
    const auto nextR = peakR > displayR ? juce::jmin(2.0f, peakR) : (displayR * 0.85f < 0.002f ? 0.0f : displayR * 0.85f);
    const int nextClip = (peakL > 1.0f || peakR > 1.0f) ? 60 : juce::jmax(0, clipFrames - 1);

    const bool changed = std::abs(nextL - displayL) > 0.003f
        || std::abs(nextR - displayR) > 0.003f
        || (nextL == 0.0f && displayL != 0.0f)
        || (nextR == 0.0f && displayR != 0.0f)
        || (nextClip > 0) != (clipFrames > 0);

    displayL = nextL;
    displayR = nextR;
    clipFrames = nextClip;

    if (changed)
        repaint();
}

void OutputMeterComponent::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(theme.waveformBackground);
    g.fillRoundedRectangle(bounds, 5.0f);
    g.setColour(theme.controlTrack.withAlpha(0.75f));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 5.0f, 1.0f);

    auto inner = bounds.reduced(4.0f, 5.0f);
    const auto clipWidth = 6.0f;
    auto clipBox = inner.removeFromRight(clipWidth);
    inner.removeFromRight(3.0f);

    g.setColour(clipFrames > 0 ? theme.fade : theme.controlTrack.withAlpha(0.5f));
    g.fillRoundedRectangle(clipBox, 2.0f);

    const auto drawChannel = [&](juce::Rectangle<float> bar, float level)
    {
        g.setColour(theme.controlTrack.withAlpha(0.45f));
        g.fillRoundedRectangle(bar, 2.0f);

        const float norm = juce::jlimit(0.0f, 1.0f, level);
        if (norm > 0.002f)
        {
            const auto filled = bar.withWidth(bar.getWidth() * norm);
            g.setColour(level > 1.0f ? theme.fade : (level > 0.85f ? theme.accent.brighter(0.2f) : theme.accent));
            g.fillRoundedRectangle(filled, 2.0f);
        }
    };

    const float gap = 3.0f;
    const float barHeight = (inner.getHeight() - gap) * 0.5f;
    drawChannel(inner.removeFromTop(barHeight), displayL);
    inner.removeFromTop(gap);
    drawChannel(inner, displayR);
}
