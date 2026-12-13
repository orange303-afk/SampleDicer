#include "SlotView.h"

namespace
{
void drawFadeCurve(juce::Graphics& g, int left, int right, juce::Rectangle<int> area,
                   float curve, bool fadeIn)
{
    if (right <= left) return;
    const auto exponent = std::pow(4.0f, curve);
    const auto top = static_cast<float>(area.getY() + 3);
    const auto bottom = static_cast<float>(area.getBottom() - 3);
    juce::Path path;
    constexpr int steps = 32;
    for (int i = 0; i <= steps; ++i)
    {
        const auto t = static_cast<float>(i) / static_cast<float>(steps);
        const auto gain = std::pow(fadeIn ? t : 1.0f - t, exponent);
        const auto x = juce::jmap(t, static_cast<float>(left), static_cast<float>(right));
        const auto y = juce::jmap(gain, bottom, top);
        if (i == 0) path.startNewSubPath(x, y); else path.lineTo(x, y);
    }
    g.strokePath(path, juce::PathStrokeType(1.7f, juce::PathStrokeType::curved,
                                            juce::PathStrokeType::rounded));
}
}

SlotView::SlotView(SampleDicerAudioProcessor& p, int index)
    : processor(p), slot(index), theme(availableThemes().front())
{
    thumbnailFormats.registerBasicFormats();
    thumbnail.addChangeListener(this);
    title.setText("SLOT " + juce::String(index + 1), juce::dontSendNotification);
    title.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    title.setMinimumHorizontalScale(0.70f);
    addAndMakeVisible(title); addAndMakeVisible(file); addAndMakeVisible(previous); addAndMakeVisible(next);
    slotDice.setTooltip("Choose a random sample from this slot's folder; host parameter: Randomize Slot Sample Trigger");
    addAndMakeVisible(slotDice);
    slotBrowse.setTooltip("Open sample library browser for this slot");
    slotBrowse.onClick = [this]
    {
        if (onBrowseRequested)
            onBrowseRequested(slot);
    };
    addAndMakeVisible(slotBrowse);
    clearSlot.setTooltip("Remove the sample from this slot");
    addAndMakeVisible(clearSlot);
    slotLock.setTooltip("Exclude this slot from DICE and per-trigger randomization");
    addAndMakeVisible(slotLock);
    slotMute.setTooltip("Mute this slot without affecting DICE or parameter randomization");
    addAndMakeVisible(slotMute);
    slotSolo.setTooltip("Solo this slot; when any slot is soloed, only soloed slots are heard");
    addAndMakeVisible(slotSolo);
    slotReverse.setTooltip("Play this slot in reverse between Start and Fade End");
    addAndMakeVisible(slotReverse);
    lockLink = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.state, "slot" + juce::String(index + 1) + ".lock", slotLock);
    muteLink = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.state, "slot" + juce::String(index + 1) + ".mute", slotMute);
    soloLink = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.state, "slot" + juce::String(index + 1) + ".solo", slotSolo);
    reverseLink = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.state, "slot" + juce::String(index + 1) + ".reverse", slotReverse);

    const std::array<juce::String, 6> names { "VOLUME", "PAN", "PITCH", "START", "SHIFT", "FADE" };
    const std::array<juce::String, 6> ids { "gain", "pan", "pitch", "start", "shift", "fade" };
    const std::array<juce::String, 6> suffixes { " dB", "", " st", " %", " ms", " %" };
    for (size_t k = 0; k < knobs.size(); ++k)
    {
        labels[k].setText(names[k], juce::dontSendNotification);
        labels[k].setJustificationType(juce::Justification::centred);
        labels[k].setFont(juce::FontOptions(10.5f, juce::Font::bold));
        knobs[k].setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        knobs[k].setTextBoxStyle(juce::Slider::TextBoxBelow, false, 68, 18);
        knobs[k].setDisplayScale(k == 3 || k == 5 ? 100.0 : 1.0);
        knobs[k].setTextValueSuffix(suffixes[k]);
        addAndMakeVisible(labels[k]); addAndMakeVisible(knobs[k]);
        links[k] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor.state, "slot" + juce::String(index + 1) + "." + ids[k], knobs[k]);
    }
    knobs[1].setPanDisplay(true);
    knobs[1].setDoubleClickReturnValue(true, 0.0);
    knobs[1].setTooltip("Stereo pan (double-click to center)");
    knobs[3].onValueChange = [this]
    {
        const auto start = static_cast<float>(knobs[3].getValue());
        const auto fade = processor.state.getRawParameterValue(
            "slot" + juce::String(slot + 1) + ".fade")->load();
        if (start > fade)
            if (auto* parameter = processor.state.getParameter(
                    "slot" + juce::String(slot + 1) + ".fade"))
                parameter->setValueNotifyingHost(parameter->convertTo0to1(start));
    };
    knobs[5].onValueChange = [this]
    {
        const auto fade = static_cast<float>(knobs[5].getValue());
        const auto start = processor.state.getRawParameterValue(
            "slot" + juce::String(slot + 1) + ".start")->load();
        if (fade < start)
            if (auto* parameter = processor.state.getParameter(
                    "slot" + juce::String(slot + 1) + ".start"))
                parameter->setValueNotifyingHost(parameter->convertTo0to1(fade));
    };
    knobs[2].setShiftFineSteps(1.0, 0.1);
    knobs[2].setAdaptiveDecimalDisplay(true);
    knobs[2].setDoubleClickReturnValue(true, 0.0);
    knobs[2].setTooltip("Whole semitones by default; hold Shift for 0.1 semitone precision");
    previous.onClick = [this] { processor.browse(slot, -1); refresh(); };
    next.onClick = [this] { processor.browse(slot, 1); refresh(); };
    slotDice.onClick = [this]
    {
        slotDice.roll();
        processor.requestRandomizeAction(static_cast<SampleDicerAudioProcessor::RandomizeAction>(
            static_cast<int>(SampleDicerAudioProcessor::RandomizeAction::slot1) + slot));
    };
    clearSlot.onClick = [this]
    {
        processor.clearSample(slot);
        refresh();
    };
    setTheme(theme);
    refresh();
}

SlotView::~SlotView() { thumbnail.removeChangeListener(this); }

void SlotView::setTheme(const DicerTheme& newTheme)
{
    theme = newTheme;
    title.setColour(juce::Label::textColourId, theme.primaryText);
    file.setColour(juce::Label::textColourId, theme.secondaryText);
    slotLock.setColour(juce::ToggleButton::tickColourId, theme.accent);
    slotLock.setColour(juce::ToggleButton::textColourId, theme.secondaryText);
    slotMute.setColour(juce::ToggleButton::tickColourId, theme.accent);
    slotMute.setColour(juce::ToggleButton::textColourId, theme.secondaryText);
    slotSolo.setColour(juce::ToggleButton::tickColourId, theme.accent);
    slotSolo.setColour(juce::ToggleButton::textColourId, theme.secondaryText);
    slotReverse.setColour(juce::ToggleButton::tickColourId, theme.accent);
    slotReverse.setColour(juce::ToggleButton::textColourId, theme.secondaryText);
    slotDice.setTheme(theme);
    slotBrowse.setTheme(theme);
    clearSlot.setTheme(theme);
    for (auto& label : labels)
        label.setColour(juce::Label::textColourId, theme.mutedText);
    repaint();
}

void SlotView::setGlitchVisuals(bool enabled, uint32_t seed)
{
    glitchVisuals = enabled;
    glitchSeed = seed + static_cast<uint32_t>(slot) * 0x9e3779b9u;
    displayedPadTitle.clear();
    displayedSampleName.clear();
    const std::array<juce::String, 6> names { "VOLUME", "PAN", "PITCH", "START", "SHIFT", "FADE" };
    for (size_t i = 0; i < labels.size(); ++i)
        labels[i].setText(enabled ? makeZalgoText(names[i], glitchSeed + static_cast<uint32_t>(i * 97))
                                  : names[i],
                          juce::dontSendNotification);
    refresh();
    repaint();
}

void SlotView::paint(juce::Graphics& g)
{
    g.setColour(theme.panel);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 9.0f);
    g.setColour(theme.waveformBackground);
    g.fillRoundedRectangle(waveformArea.toFloat(), 5.0f);
    if (thumbnail.getTotalLength() > 0.0)
    {
        const auto shiftedArea = getShiftedWaveformArea();
        if (shiftedArea.getX() > waveformArea.getX())
        {
            g.setColour(theme.accent.withAlpha(0.10f));
            g.fillRoundedRectangle(juce::Rectangle<int>(waveformArea.getX(), waveformArea.getY(),
                                                        shiftedArea.getX() - waveformArea.getX(),
                                                        waveformArea.getHeight()).toFloat(), 4.0f);
        }
        const auto slotGainDb = processor.state.getRawParameterValue(
            "slot" + juce::String(slot + 1) + ".gain")->load();
        const auto waveformScale = juce::jlimit(0.001f, 2.0f,
            juce::Decibels::decibelsToGain(slotGainDb));
        g.setColour(theme.waveform);
        thumbnail.drawChannels(g, shiftedArea.reduced(5, 3), 0.0,
                               thumbnail.getTotalLength(), waveformScale);
        if (glitchVisuals)
        {
            auto state = glitchSeed == 0 ? 0x6d2b79f5u : glitchSeed;
            const auto random01 = [&state]()
            {
                state ^= state << 13; state ^= state >> 17; state ^= state << 5;
                return static_cast<float>(state & 0x00ffffffu) / 16777215.0f;
            };
            for (int artifact = 0; artifact < 8; ++artifact)
            {
                const auto height = 2 + juce::roundToInt(random01() * 7.0f);
                const auto y = shiftedArea.getY() + juce::roundToInt(
                    random01() * static_cast<float>(juce::jmax(1, shiftedArea.getHeight() - height)));
                auto slice = juce::Rectangle<int>(shiftedArea.getX(), y, shiftedArea.getWidth(), height);
                juce::Graphics::ScopedSaveState saved(g);
                g.reduceClipRegion(slice);
                const auto xOffset = juce::roundToInt((random01() * 2.0f - 1.0f) * 24.0f);
                g.setColour((artifact % 2 == 0 ? theme.accent : theme.fade).withAlpha(0.72f));
                thumbnail.drawChannels(g, shiftedArea.reduced(5, 3).translated(xOffset, 0), 0.0,
                                       thumbnail.getTotalLength(), waveformScale * (1.0f + random01()));
            }
            for (int block = 0; block < 7; ++block)
            {
                const auto width = 3 + juce::roundToInt(random01() * 34.0f);
                const auto height = 1 + juce::roundToInt(random01() * 5.0f);
                const auto x = shiftedArea.getX() + juce::roundToInt(
                    random01() * static_cast<float>(juce::jmax(1, shiftedArea.getWidth() - width)));
                const auto y = shiftedArea.getY() + juce::roundToInt(
                    random01() * static_cast<float>(juce::jmax(1, shiftedArea.getHeight() - height)));
                g.setColour((block % 2 == 0 ? theme.playhead : theme.waveform).withAlpha(0.58f));
                g.fillRect(x, y, width, height);
            }
        }

        const auto fade = processor.state.getRawParameterValue(
            "slot" + juce::String(slot + 1) + ".fade")->load();
        const auto start = juce::jmin(processor.state.getRawParameterValue(
            "slot" + juce::String(slot + 1) + ".start")->load(), fade);
        const auto startX = shiftedArea.getX() + juce::roundToInt(start * shiftedArea.getWidth());
        const auto fadeX = shiftedArea.getX() + juce::roundToInt(fade * shiftedArea.getWidth());
        const auto rangeHovered = hoverTarget == DragTarget::range || dragTarget == DragTarget::range;
        if (rangeHovered && fadeX > startX)
        {
            const auto selection = juce::Rectangle<int>(startX, waveformArea.getY(),
                                                         fadeX - startX, waveformArea.getHeight());
            g.setColour(theme.accent.withAlpha(dragTarget == DragTarget::range ? 0.14f : 0.08f));
            g.fillRect(selection);
            g.setColour(theme.accent.withAlpha(0.30f));
            g.drawRect(selection, 1);
        }
        const bool fadesDisabled = processor.state.getRawParameterValue("global.disableMinFade")->load() > 0.5f;
        const auto startFadeLengthMs = processor.state.getRawParameterValue(
            "slot" + juce::String(slot + 1) + ".startFadeLength")->load();
        const auto startFadeCurve = processor.state.getRawParameterValue(
            "slot" + juce::String(slot + 1) + ".startFadeCurve")->load();
        const auto startFadeFraction = thumbnail.getTotalLength() > 0.0
            ? static_cast<float>((startFadeLengthMs * 0.001) / thumbnail.getTotalLength()) : 0.0f;
        const auto startFadeEndX = shiftedArea.getX() + juce::roundToInt(
            juce::jmin(fade, start + startFadeFraction) * shiftedArea.getWidth());
        if (! fadesDisabled && startFadeEndX > startX)
        {
            juce::ColourGradient startGradient(theme.accent.withAlpha(0.42f),
                                                static_cast<float>(startX), 0.0f,
                                                theme.accent.withAlpha(0.02f),
                                                static_cast<float>(startFadeEndX), 0.0f, false);
            g.setGradientFill(startGradient);
            g.fillRect(juce::Rectangle<int>(startX, waveformArea.getY(),
                                            startFadeEndX - startX, waveformArea.getHeight()));
            g.setColour(theme.accent.withAlpha(0.80f));
            drawFadeCurve(g, startX, startFadeEndX, waveformArea, startFadeCurve, true);
            if (startFadeEndX - startX > 36)
            {
                g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
                g.drawText(juce::String(startFadeLengthMs, 0) + " ms",
                           juce::Rectangle<int>(startX, waveformArea.getY(),
                                                startFadeEndX - startX, 13),
                           juce::Justification::centred);
            }
        }
        const auto startHovered = hoverTarget == DragTarget::start || dragTarget == DragTarget::start;
        if (startHovered)
        {
            g.setColour(theme.primaryText.withAlpha(0.16f));
            g.fillRect(startX - 4, waveformArea.getY(), 9, waveformArea.getHeight());
        }
        g.setColour(theme.primaryText.withAlpha(startHovered ? 1.0f : 0.85f));
        g.drawVerticalLine(startX, static_cast<float>(waveformArea.getY() + 2),
                          static_cast<float>(waveformArea.getBottom() - 2));
        juce::Path marker;
        const auto startMarkerHalfWidth = startHovered ? 6.0f : 4.0f;
        const auto startMarkerHeight = startHovered ? 9.0f : 7.0f;
        marker.addTriangle(static_cast<float>(startX) - startMarkerHalfWidth,
                           static_cast<float>(waveformArea.getY() + 1),
                           static_cast<float>(startX) + startMarkerHalfWidth,
                           static_cast<float>(waveformArea.getY() + 1),
                           static_cast<float>(startX),
                           static_cast<float>(waveformArea.getY() + 1) + startMarkerHeight);
        g.fillPath(marker);

        const auto fadeLengthMs = processor.state.getRawParameterValue(
            "slot" + juce::String(slot + 1) + ".fadeLength")->load();
        const auto fadeCurve = processor.state.getRawParameterValue(
            "slot" + juce::String(slot + 1) + ".fadeCurve")->load();
        const auto fadeFraction = thumbnail.getTotalLength() > 0.0
            ? static_cast<float>((fadeLengthMs * 0.001) / thumbnail.getTotalLength()) : 0.0f;
        const auto fadeStartX = shiftedArea.getX() + juce::roundToInt(
            juce::jmax(start, fade - fadeFraction) * shiftedArea.getWidth());
        if (! fadesDisabled && fadeStartX < fadeX)
        {
            juce::ColourGradient fadeGradient(theme.fade.withAlpha(0.02f),
                                               static_cast<float>(fadeStartX), 0.0f,
                                               theme.fade.withAlpha(0.48f),
                                               static_cast<float>(fadeX), 0.0f, false);
            g.setGradientFill(fadeGradient);
            g.fillRect(juce::Rectangle<int>(fadeStartX, waveformArea.getY(),
                                            fadeX - fadeStartX, waveformArea.getHeight()));
            g.setColour(theme.fade.withAlpha(0.75f));
            drawFadeCurve(g, fadeStartX, fadeX, waveformArea, fadeCurve, false);
            if (fadeX - fadeStartX > 36)
            {
                g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
                g.drawText(juce::String(fadeLengthMs, 0) + " ms",
                           juce::Rectangle<int>(fadeStartX, waveformArea.getY(),
                                                fadeX - fadeStartX, 13),
                           juce::Justification::centred);
            }
        }
        if (fadeX < shiftedArea.getRight())
        {
            g.setColour(theme.fade.withAlpha(0.18f));
            g.fillRect(juce::Rectangle<int>(fadeX, waveformArea.getY(),
                                            shiftedArea.getRight() - fadeX, waveformArea.getHeight()));
        }
        const auto fadeHovered = hoverTarget == DragTarget::fade || dragTarget == DragTarget::fade;
        if (fadeHovered)
        {
            g.setColour(theme.fade.withAlpha(0.22f));
            g.fillRect(fadeX - 4, waveformArea.getY(), 9, waveformArea.getHeight());
        }
        g.setColour(fadeHovered ? theme.fade.brighter(0.25f) : theme.fade);
        g.drawVerticalLine(fadeX, static_cast<float>(waveformArea.getY() + 2),
                           static_cast<float>(waveformArea.getBottom() - 2));
        juce::Path fadeMarker;
        const auto fadeMarkerHalfWidth = fadeHovered ? 6.0f : 4.0f;
        const auto fadeMarkerHeight = fadeHovered ? 9.0f : 7.0f;
        fadeMarker.addTriangle(static_cast<float>(fadeX) - fadeMarkerHalfWidth,
                               static_cast<float>(waveformArea.getBottom() - 1),
                               static_cast<float>(fadeX) + fadeMarkerHalfWidth,
                               static_cast<float>(waveformArea.getBottom() - 1),
                               static_cast<float>(fadeX),
                               static_cast<float>(waveformArea.getBottom() - 1) - fadeMarkerHeight);
        g.fillPath(fadeMarker);

        const auto playhead = processor.playheadPosition(slot);
        if (playhead >= 0.0f)
        {
            const auto playheadX = shiftedArea.getX()
                + juce::roundToInt(juce::jlimit(0.0f, 1.0f, playhead) * shiftedArea.getWidth());
            g.setColour(theme.playhead);
            g.drawVerticalLine(playheadX, static_cast<float>(waveformArea.getY() + 2),
                               static_cast<float>(waveformArea.getBottom() - 2));
        }

        if (fadeBadgeFrames > 0 && fadeBadgeText.isNotEmpty())
        {
            const auto badgeArea = waveformArea.withSizeKeepingCentre(136, 16).withY(waveformArea.getY() + 2);
            g.setColour(theme.background.withAlpha(0.88f));
            g.fillRoundedRectangle(badgeArea.toFloat(), 4.0f);
            g.setColour(theme.accent.withAlpha(0.75f));
            g.drawRoundedRectangle(badgeArea.toFloat(), 4.0f, 1.0f);
            g.setColour(theme.primaryText);
            g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
            g.drawText(fadeBadgeText, badgeArea, juce::Justification::centred, false);
        }
    }
    else
    {
        g.setColour(theme.mutedText);
        g.drawText("DROP AUDIO HERE", waveformArea, juce::Justification::centred);
    }
}

juce::Rectangle<int> SlotView::getShiftedWaveformArea() const
{
    if (thumbnail.getTotalLength() <= 0.0) return waveformArea;
    const auto shiftSeconds = processor.state.getRawParameterValue(
        "slot" + juce::String(slot + 1) + ".shift")->load() * 0.001;
    const auto totalSeconds = thumbnail.getTotalLength() + shiftSeconds;
    const auto offset = totalSeconds > 0.0
        ? juce::roundToInt(waveformArea.getWidth() * shiftSeconds / totalSeconds) : 0;
    return waveformArea.withTrimmedLeft(juce::jlimit(0, waveformArea.getWidth() - 12, offset));
}

SlotView::DragTarget SlotView::markerAt(juce::Point<int> position) const
{
    if (!waveformArea.contains(position) || thumbnail.getTotalLength() <= 0.0)
        return DragTarget::none;

    const auto area = getShiftedWaveformArea();
    const auto fade = processor.state.getRawParameterValue(
        "slot" + juce::String(slot + 1) + ".fade")->load();
    const auto start = juce::jmin(processor.state.getRawParameterValue(
        "slot" + juce::String(slot + 1) + ".start")->load(), fade);
    const auto startX = area.getX() + juce::roundToInt(start * area.getWidth());
    const auto fadeX = area.getX() + juce::roundToInt(fade * area.getWidth());
    const auto startDistance = std::abs(position.x - startX);
    const auto fadeDistance = std::abs(position.x - fadeX);
    constexpr int hoverRadius = 10;

    if (startDistance > hoverRadius && fadeDistance > hoverRadius)
        return position.x > startX && position.x < fadeX ? DragTarget::range : DragTarget::none;
    if (startDistance <= hoverRadius && fadeDistance <= hoverRadius)
        return position.y < waveformArea.getCentreY() ? DragTarget::start : DragTarget::fade;
    return fadeDistance <= startDistance ? DragTarget::fade : DragTarget::start;
}

void SlotView::updateMarkerHover(juce::Point<int> position)
{
    const auto nextTarget = dragTarget != DragTarget::none ? dragTarget : markerAt(position);
    if (nextTarget == hoverTarget)
        return;

    hoverTarget = nextTarget;
    setMouseCursor(hoverTarget == DragTarget::none
        ? juce::MouseCursor::NormalCursor
        : (hoverTarget == DragTarget::range ? juce::MouseCursor::DraggingHandCursor
                                             : juce::MouseCursor::PointingHandCursor));
    repaint(waveformArea.expanded(7, 2));
}

void SlotView::updateStartFromMouse(const juce::MouseEvent& event)
{
    const auto area = getShiftedWaveformArea();
    const auto rawFraction = static_cast<float>(event.position.x - area.getX())
        / static_cast<float>(juce::jmax(1, area.getWidth()));
    const auto other = processor.state.getRawParameterValue(
        "slot" + juce::String(slot + 1)
            + (dragTarget == DragTarget::fade ? ".start" : ".fade"))->load();
    const auto fraction = dragTarget == DragTarget::fade
        ? juce::jlimit(juce::jmax(0.01f, other), 1.0f, rawFraction)
        : juce::jlimit(0.0f, juce::jmin(0.99f, other), rawFraction);
    if (auto* parameter = processor.state.getParameter(
            "slot" + juce::String(slot + 1)
                + (dragTarget == DragTarget::fade ? ".fade" : ".start")))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(fraction));
    repaint();
}

void SlotView::updateRangeFromMouse(const juce::MouseEvent& event)
{
    const auto area = getShiftedWaveformArea();
    const auto mouseFraction = static_cast<float>(event.position.x - area.getX())
        / static_cast<float>(juce::jmax(1, area.getWidth()));
    const auto delta = mouseFraction - rangeDragMouseFraction;
    auto nextStart = rangeDragStart + delta;
    auto nextFade = rangeDragFade + delta;

    if (nextStart < 0.0f)
    {
        nextStart = 0.0f;
        nextFade = juce::jlimit(0.01f, 1.0f, nextFade);
    }
    else if (nextFade > 1.0f)
    {
        nextFade = 1.0f;
        nextStart = juce::jlimit(0.0f, 0.99f, nextStart);
    }

    const auto prefix = "slot" + juce::String(slot + 1);
    auto* startParameter = processor.state.getParameter(prefix + ".start");
    auto* fadeParameter = processor.state.getParameter(prefix + ".fade");
    if (startParameter == nullptr || fadeParameter == nullptr) return;

    const auto currentStart = processor.state.getRawParameterValue(prefix + ".start")->load();
    const auto setStart = [&]
    {
        startParameter->setValueNotifyingHost(startParameter->convertTo0to1(nextStart));
    };
    const auto setFade = [&]
    {
        fadeParameter->setValueNotifyingHost(fadeParameter->convertTo0to1(nextFade));
    };
    if (nextStart > currentStart) { setFade(); setStart(); }
    else { setStart(); setFade(); }
    repaint();
}

void SlotView::mouseDown(const juce::MouseEvent& event)
{
    if (processor.isSampleMissing(slot) && file.getBounds().contains(event.getPosition()))
    {
        locateMissingSample();
        return;
    }

    if (waveformArea.contains(event.getPosition()) && thumbnail.getTotalLength() > 0.0)
    {
        dragTarget = markerAt(event.getPosition());
        if (dragTarget == DragTarget::none)
            dragTarget = DragTarget::start;
        updateMarkerHover(event.getPosition());
        const auto prefix = "slot" + juce::String(slot + 1);
        if (dragTarget == DragTarget::range)
        {
            const auto area = getShiftedWaveformArea();
            rangeDragMouseFraction = static_cast<float>(event.position.x - area.getX())
                / static_cast<float>(juce::jmax(1, area.getWidth()));
            rangeDragStart = processor.state.getRawParameterValue(prefix + ".start")->load();
            rangeDragFade = processor.state.getRawParameterValue(prefix + ".fade")->load();
            if (auto* parameter = processor.state.getParameter(prefix + ".start")) parameter->beginChangeGesture();
            if (auto* parameter = processor.state.getParameter(prefix + ".fade")) parameter->beginChangeGesture();
            updateRangeFromMouse(event);
        }
        else
        {
            if (auto* parameter = processor.state.getParameter(
                    prefix + (dragTarget == DragTarget::fade ? ".fade" : ".start")))
                parameter->beginChangeGesture();
            updateStartFromMouse(event);
        }
    }
}

void SlotView::mouseDrag(const juce::MouseEvent& event)
{
    if (dragTarget != DragTarget::none)
    {
        if (dragTarget == DragTarget::range) updateRangeFromMouse(event);
        else updateStartFromMouse(event);
        updateMarkerHover(event.getPosition());
    }
}

void SlotView::mouseUp(const juce::MouseEvent& event)
{
    if (dragTarget == DragTarget::none) return;
    const auto prefix = "slot" + juce::String(slot + 1);
    if (dragTarget == DragTarget::range)
    {
        if (auto* parameter = processor.state.getParameter(prefix + ".start")) parameter->endChangeGesture();
        if (auto* parameter = processor.state.getParameter(prefix + ".fade")) parameter->endChangeGesture();
    }
    else if (auto* parameter = processor.state.getParameter(
                 prefix + (dragTarget == DragTarget::fade ? ".fade" : ".start")))
        parameter->endChangeGesture();
    dragTarget = DragTarget::none;
    updateMarkerHover(event.getPosition());
}

void SlotView::mouseMove(const juce::MouseEvent& event) { updateMarkerHover(event.getPosition()); }

void SlotView::mouseExit(const juce::MouseEvent&)
{
    if (dragTarget == DragTarget::none)
    {
        hoverTarget = DragTarget::none;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint(waveformArea.expanded(7, 2));
    }
}

void SlotView::mouseWheelMove(const juce::MouseEvent& event,
                              const juce::MouseWheelDetails& wheel)
{
    if (!waveformArea.contains(event.getPosition()) || thumbnail.getTotalLength() <= 0.0)
        return;
    const auto area = getShiftedWaveformArea();
    const auto fade = processor.state.getRawParameterValue(
        "slot" + juce::String(slot + 1) + ".fade")->load();
    const auto fadeLength = processor.state.getRawParameterValue(
        "slot" + juce::String(slot + 1) + ".fadeLength")->load();
    const auto startFadeLength = processor.state.getRawParameterValue(
        "slot" + juce::String(slot + 1) + ".startFadeLength")->load();
    const auto startFadeCurve = processor.state.getRawParameterValue(
        "slot" + juce::String(slot + 1) + ".startFadeCurve")->load();
    const auto fadeCurve = processor.state.getRawParameterValue(
        "slot" + juce::String(slot + 1) + ".fadeCurve")->load();
    const auto fadeFraction = static_cast<float>((fadeLength * 0.001) / thumbnail.getTotalLength());
    const auto startFadeFraction = static_cast<float>((startFadeLength * 0.001) / thumbnail.getTotalLength());
    const auto start = processor.state.getRawParameterValue(
        "slot" + juce::String(slot + 1) + ".start")->load();
    const auto startX = area.getX() + juce::roundToInt(start * area.getWidth());
    const auto startFadeEndX = area.getX() + juce::roundToInt(
        juce::jmin(fade, start + startFadeFraction) * area.getWidth());
    const auto fadeX = area.getX() + juce::roundToInt(fade * area.getWidth());
    const auto fadeStartX = area.getX() + juce::roundToInt(
        juce::jmax(start, fade - fadeFraction) * area.getWidth());
    const auto x = event.getPosition().x;
    const auto y = event.getPosition().y;
    const auto curveDistance = [&] (int left, int right, float curve, bool fadeIn)
    {
        if (right <= left || x < left - 5 || x > right + 5) return 10000;
        const auto t = juce::jlimit(0.0f, 1.0f,
            static_cast<float>(x - left) / static_cast<float>(juce::jmax(1, right - left)));
        const auto gain = std::pow(fadeIn ? t : 1.0f - t, std::pow(4.0f, curve));
        const auto curveY = juce::jmap(gain,
            static_cast<float>(waveformArea.getBottom() - 3),
            static_cast<float>(waveformArea.getY() + 3));
        return std::abs(y - juce::roundToInt(curveY));
    };
    const bool fadesDisabled = processor.state.getRawParameterValue("global.disableMinFade")->load() > 0.5f;
    const auto startCurveDistance = curveDistance(startX, startFadeEndX, startFadeCurve, true);
    const auto fadeCurveDistance = curveDistance(fadeStartX, fadeX, fadeCurve, false);
    const auto overStartFade = ! fadesDisabled && (std::abs(x - startX) <= 8 || startCurveDistance <= 7);
    const auto overEndFade = ! fadesDisabled && (std::abs(x - fadeX) <= 8 || fadeCurveDistance <= 7);
    const auto delta = wheel.deltaY != 0.0f ? wheel.deltaY : wheel.deltaX;

    if (!overStartFade && !overEndFade)
    {
        if (x <= startX || x >= fadeX) return;
        const auto prefix = "slot" + juce::String(slot + 1);
        if (auto* parameter = processor.state.getParameter(prefix + ".gain"))
        {
            const auto gain = processor.state.getRawParameterValue(prefix + ".gain")->load();
            const auto nextGain = juce::jlimit(-60.0f, 6.0f, gain + delta * 12.0f);
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost(parameter->convertTo0to1(nextGain));
            parameter->endChangeGesture();
            repaint();
        }
        return;
    }

    const auto startScore = juce::jmin(std::abs(x - startX), startCurveDistance);
    const auto fadeScore = juce::jmin(std::abs(x - fadeX), fadeCurveDistance);
    const auto adjustStartFade = overStartFade && (!overEndFade || startScore <= fadeScore);
    const auto adjustCurve = event.mods.isAltDown();
    const auto parameterName = adjustCurve
        ? (adjustStartFade ? ".startFadeCurve" : ".fadeCurve")
        : (adjustStartFade ? ".startFadeLength" : ".fadeLength");
    if (auto* parameter = processor.state.getParameter(
            "slot" + juce::String(slot + 1) + parameterName))
    {
        const auto currentValue = adjustCurve
            ? processor.state.getRawParameterValue(
                "slot" + juce::String(slot + 1) + parameterName)->load()
            : (adjustStartFade ? startFadeLength : fadeLength);
        const auto nextValue = adjustCurve
            ? juce::jlimit(-1.0f, 1.0f, currentValue + delta * 0.75f)
            : juce::jlimit(1.0f, 250.0f, currentValue + delta * 80.0f);
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(parameter->convertTo0to1(nextValue));
        parameter->endChangeGesture();

        const auto nextLength = adjustCurve
            ? (adjustStartFade ? startFadeLength : fadeLength)
            : nextValue;
        const auto nextCurve = adjustCurve
            ? nextValue
            : (adjustStartFade ? startFadeCurve : fadeCurve);
        fadeBadgeText = (adjustStartFade ? "FADE IN " : "FADE OUT ")
            + juce::String(nextLength, 0) + " ms  c:" + juce::String(nextCurve, 2);
        fadeBadgeFrames = 72;
        repaint();
    }
}

void SlotView::resized()
{
    auto area = getLocalBounds().reduced(10);
    auto header = area.removeFromTop(25);
    title.setBounds(header.removeFromLeft(120));
    previous.setBounds(header.removeFromLeft(27));
    clearSlot.setBounds(header.removeFromRight(27));
    header.removeFromRight(3);
    slotBrowse.setBounds(header.removeFromRight(27));
    header.removeFromRight(3);
    slotDice.setBounds(header.removeFromRight(27));
    header.removeFromRight(3);
    next.setBounds(header.removeFromRight(27));
    slotLock.setBounds(header.removeFromRight(54));
    header.removeFromRight(3);
    slotSolo.setBounds(header.removeFromRight(50));
    header.removeFromRight(3);
    slotMute.setBounds(header.removeFromRight(52));
    header.removeFromRight(3);
    slotReverse.setBounds(header.removeFromRight(48));
    file.setBounds(header.reduced(6, 0));
    waveformArea = area.removeFromTop(36);
    area.removeFromTop(3);
    const auto width = area.getWidth() / static_cast<int>(knobs.size());
    for (size_t k = 0; k < knobs.size(); ++k)
    {
        auto column = area.removeFromLeft(width);
        labels[k].setBounds(column.removeFromTop(15));
        knobs[k].setBounds(column);
    }
}

void SlotView::filesDropped(const juce::StringArray& files, int, int)
{
    if (!files.isEmpty() && processor.loadSample(slot, juce::File(files[0]))) refresh();
}

void SlotView::locateMissingSample()
{
    const juce::File missing(processor.missingSamplePath(slot));
    locateChooser = std::make_unique<juce::FileChooser>("Locate missing sample",
                                                       missing.getParentDirectory(),
                                                       sampledicer::SampleDatabase::supportedAudioWildcard());
    locateChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<SlotView>(this)](const juce::FileChooser& chooser)
        {
            if (safe == nullptr) return;
            const auto result = chooser.getResult();
            if (result.existsAsFile() && safe->processor.locateMissingSample(safe->slot, result))
                safe->refresh();
            safe->locateChooser.reset();
        });
}

void SlotView::refresh()
{
    const auto current = processor.sampleFile(slot);
    const auto name = processor.sampleName(slot);
    const auto padTitle = current.existsAsFile()
        ? current.getFileNameWithoutExtension()
        : ("SLOT " + juce::String(slot + 1));

    const bool glitchChanged = glitchVisuals != displayedWithGlitch
        || (glitchVisuals && glitchSeed != displayedGlitchSeed);
    bool needsRepaint = glitchChanged;

    if (padTitle != displayedPadTitle || glitchChanged)
    {
        displayedPadTitle = padTitle;
        title.setText(glitchVisuals ? makeZalgoText(padTitle, glitchSeed) : padTitle,
                      juce::dontSendNotification);
        title.setTooltip(current.existsAsFile() ? current.getFullPathName() : ("Slot " + juce::String(slot + 1)));
    }

    if (name != displayedSampleName || glitchChanged)
    {
        displayedSampleName = name;
        file.setText(glitchVisuals ? makeZalgoText(name, glitchSeed + 0x51ed270bu) : name,
                     juce::dontSendNotification);
        file.setTooltip(processor.isSampleMissing(slot)
                        ? "Missing file - click to locate: " + processor.missingSamplePath(slot)
                        : current.existsAsFile() ? current.getFullPathName() : juce::String());
    }

    displayedWithGlitch = glitchVisuals;
    displayedGlitchSeed = glitchSeed;

    if (current != displayedFile)
    {
        displayedFile = current;
        thumbnail.clear();
        if (current.existsAsFile())
            thumbnail.setSource(new juce::FileInputSource(current));
        needsRepaint = true;
    }

    if (fadeBadgeFrames > 0)
    {
        --fadeBadgeFrames;
        needsRepaint = true;
    }

    const auto prefix = "slot" + juce::String(slot + 1);
    const auto playhead = processor.playheadPosition(slot);
    const auto gain = processor.state.getRawParameterValue(prefix + ".gain")->load();
    const auto start = processor.state.getRawParameterValue(prefix + ".start")->load();
    const auto shift = processor.state.getRawParameterValue(prefix + ".shift")->load();
    const auto fade = processor.state.getRawParameterValue(prefix + ".fade")->load();
    const auto startFadeLength = processor.state.getRawParameterValue(prefix + ".startFadeLength")->load();
    const auto fadeLength = processor.state.getRawParameterValue(prefix + ".fadeLength")->load();
    const auto startFadeCurve = processor.state.getRawParameterValue(prefix + ".startFadeCurve")->load();
    const auto fadeCurve = processor.state.getRawParameterValue(prefix + ".fadeCurve")->load();
    const bool disableFades = processor.state.getRawParameterValue("global.disableMinFade")->load() > 0.5f;

    const auto differs = [](float a, float b) { return std::abs(a - b) > 1.0e-5f; };
    if (! visualStateValid
        || differs(playhead, lastPlayhead)
        || differs(gain, lastGain)
        || differs(start, lastStart)
        || differs(shift, lastShift)
        || differs(fade, lastFade)
        || differs(startFadeLength, lastStartFadeLength)
        || differs(fadeLength, lastFadeLength)
        || differs(startFadeCurve, lastStartFadeCurve)
        || differs(fadeCurve, lastFadeCurve)
        || disableFades != lastDisableFades)
    {
        lastPlayhead = playhead;
        lastGain = gain;
        lastStart = start;
        lastShift = shift;
        lastFade = fade;
        lastStartFadeLength = startFadeLength;
        lastFadeLength = fadeLength;
        lastStartFadeCurve = startFadeCurve;
        lastFadeCurve = fadeCurve;
        lastDisableFades = disableFades;
        visualStateValid = true;
        needsRepaint = true;
    }

    if (needsRepaint)
        repaint(waveformArea);
}
