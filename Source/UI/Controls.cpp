#include "Controls.h"

juce::String DisplaySlider::getTextFromValue(double value)
{
    const auto displayed = value * displayScale;
    auto decimals = displayScale == 1.0 ? 1 : 0;
    if (adaptiveDecimalDisplay && std::abs(displayed - std::round(displayed)) < 0.00001)
        decimals = 0;
    return juce::String(displayed, decimals) + getTextValueSuffix();
}

double DisplaySlider::getValueFromText(const juce::String& text)
{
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
