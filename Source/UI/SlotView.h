#pragma once

#include <JuceHeader.h>

#include "Controls.h"
#include "Database/SampleDatabase.h"
#include "PluginProcessor.h"
#include "Theme.h"

class SlotView : public juce::Component,
                 public juce::FileDragAndDropTarget,
                 private juce::ChangeListener
{
public:
    SlotView(SampleDicerAudioProcessor&, int);
    ~SlotView() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag(const juce::StringArray&) override { return true; }
    void filesDropped(const juce::StringArray&, int, int) override;
    void refresh();
    void forceRepaint() { visualStateValid = false; repaint(); }
    void setTheme(const DicerTheme&);
    void setGlitchVisuals(bool enabled, uint32_t seed);
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    std::function<void(int)> onBrowseRequested;

private:
    enum class DragTarget { none, start, fade, range };
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }
    juce::Rectangle<int> getShiftedWaveformArea() const;
    DragTarget markerAt(juce::Point<int>) const;
    void updateMarkerHover(juce::Point<int>);
    void locateMissingSample();
    void updateStartFromMouse(const juce::MouseEvent&);
    void updateRangeFromMouse(const juce::MouseEvent&);
    SampleDicerAudioProcessor& processor;
    int slot;
    juce::Label title, file;
    juce::TextButton previous { "<" }, next { ">" };
    MiniDiceButton slotDice;
    SlotBrowseButton slotBrowse;
    ClearSlotButton clearSlot;
    juce::ToggleButton slotLock { "LOCK" };
    juce::ToggleButton slotMute { "MUTE" };
    juce::ToggleButton slotSolo { "SOLO" };
    juce::ToggleButton slotReverse { "REV" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> lockLink;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> muteLink;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> soloLink;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> reverseLink;
    std::array<DisplaySlider, 6> knobs;
    std::array<juce::Label, 6> labels;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 6> links;
    juce::AudioFormatManager thumbnailFormats;
    juce::AudioThumbnailCache thumbnailCache { 8 };
    juce::AudioThumbnail thumbnail { 512, thumbnailFormats, thumbnailCache };
    juce::File displayedFile;
    std::unique_ptr<juce::FileChooser> locateChooser;
    juce::String displayedSampleName;
    juce::String displayedPadTitle;
    uint32_t displayedGlitchSeed = 0;
    bool displayedWithGlitch = false;
    juce::Rectangle<int> waveformArea;
    DragTarget dragTarget = DragTarget::none;
    DragTarget hoverTarget = DragTarget::none;
    float rangeDragMouseFraction = 0.0f;
    float rangeDragStart = 0.0f;
    float rangeDragFade = 1.0f;
    bool glitchVisuals = false;
    uint32_t glitchSeed = 0;
    juce::String fadeBadgeText;
    int fadeBadgeFrames = 0;
    bool visualStateValid = false;
    float lastPlayhead = -1.0f;
    float lastGain = 0.0f;
    float lastStart = 0.0f;
    float lastShift = 0.0f;
    float lastFade = 1.0f;
    float lastStartFadeLength = 10.0f;
    float lastFadeLength = 10.0f;
    float lastStartFadeCurve = 0.0f;
    float lastFadeCurve = 0.0f;
    bool lastDisableFades = false;
    DicerTheme theme;
};
