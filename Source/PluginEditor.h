#pragma once

#include <JuceHeader.h>

#include "PluginProcessor.h"
#include "UI/Controls.h"
#include "UI/SampleBrowserModalComponent.h"
#include "UI/SlotView.h"
#include "UI/Theme.h"

class SampleDicerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                        private juce::Timer,
                                        private juce::URL::DownloadTaskListener
{
public:
    explicit SampleDicerAudioProcessorEditor(SampleDicerAudioProcessor&);
    ~SampleDicerAudioProcessorEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void openSampleBrowserForSlot(int slot);
    bool keyPressed(const juce::KeyPress& keyPress) override;

private:
    void timerCallback() override;
    void finished(juce::URL::DownloadTask*, bool success) override;
    void beginUpdateCheck();
    void showUpdateAvailable(const juce::String& version, const juce::URL& releaseUrl);
    void showOptions();
    void quickExport();
    void chooseExportDirectory(std::function<void(bool)> completion);
    void exportToConfiguredDirectory();
    void applyScalePreset(int index, bool save = true);
    void applyTheme(int index, bool save = true);
    void setGlitchVisualsEnabled(bool enabled);
    void triggerGlitchVisuals(uint32_t generation);
    void applyGlitchThemeFrame();
    void setInterfaceTextGlitch(bool enabled, uint32_t seed);
    void updateComponentColours();
    SampleDicerAudioProcessor& processor;
    DicerLookAndFeel lookAndFeel;
    juce::Component content;
    std::array<std::unique_ptr<SlotView>, 4> slots;
    DiceButton dice;
    juce::TextButton back { "<<" }, forward { ">>" }, samples { "SAMPLES" }, params { "PARAMS" };
    TriggerButton triggerButton;
    OutputMeterComponent outputMeter;
    DragExportButton dragExportButton;
    juce::HyperlinkButton options { "Options", juce::URL() };
    juce::HyperlinkButton about { "About", juce::URL() };
    juce::TextButton quickExportButton { "QUICK EXPORT" };
    juce::Label masterLabel;
    DisplaySlider masterVolume;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> masterVolumeLink;
    juce::Label masterAdsrTitle;
    std::array<DisplaySlider, 4> masterAdsr;
    std::array<juce::Label, 4> masterAdsrLabels;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 4> masterAdsrLinks;
    juce::Label randomTitle;
    juce::Label voicesLabel, burstRateLabel;
    juce::ComboBox voices;
    juce::ToggleButton burst { "BURST" };
    juce::ToggleButton pte { "PTE" };
    juce::ToggleButton key { "KEY" };
    juce::ToggleButton roundRobin { "RR" };
    DisplaySlider burstRate;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> voicesLink;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> burstLink;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> pteLink;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> keyLink;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> roundRobinLink;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> burstRateLink;
    std::array<DisplaySlider, 5> random;
    std::array<juce::Label, 5> randomLabels;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 5> randomLinks;
    juce::File updateResponseFile;
    std::unique_ptr<juce::URL::DownloadTask> updateDownload;
    std::unique_ptr<juce::FileChooser> exportDirectoryChooser;
    DicerTheme normalTheme;
    DicerTheme currentTheme;
    int scalePresetIndex = 1;
    int themeIndex = 0;
    juce::Random visualRandom;
    juce::String glitchTitleText { "SAMPLE DICER" };
    uint32_t lastGlitchGeneration = 0;
    uint32_t glitchVisualSeed = 0;
    int glitchFlashFrames = 0;
    int exportStatusFrames = 0;
    bool exportRunning = false;
    juce::uint64 activeExportJob = 0;
    bool glitchVisualActive = false;
    bool glitchModeWasEnabled = false;
    sampledicer::SampleBrowserModalComponent sampleBrowserModal;
    int currentBrowserSlot = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SampleDicerAudioProcessorEditor)
};
