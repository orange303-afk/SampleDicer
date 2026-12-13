#include "PluginEditor.h"

#include "UI/Dialogs.h"
#include "UI/UiSettings.h"

namespace
{
constexpr int designWidth = 820;
constexpr int designHeight = 904;
constexpr float minimumScale = 0.60f;
constexpr float maximumScale = 2.0f;
constexpr auto releasesUrl = "https://github.com/orange303-afk/SampleDicer/releases";
constexpr auto latestReleaseApi = "https://api.github.com/repos/orange303-afk/SampleDicer/releases/latest";
constexpr int64 updateCheckIntervalMs = 24 * 60 * 60 * 1000;




DicerTheme makeGlitchTheme(juce::Random& random)
{
    const auto& source = availableThemes()[static_cast<size_t>(random.nextInt(static_cast<int>(availableThemes().size())))];
    const auto invert = [] (juce::Colour colour)
    {
        return juce::Colour::fromRGB(static_cast<juce::uint8>(255 - colour.getRed()),
                                     static_cast<juce::uint8>(255 - colour.getGreen()),
                                     static_cast<juce::uint8>(255 - colour.getBlue()));
    };
    const auto wild = [&random]
    {
        return juce::Colour::fromHSV(random.nextFloat(), 0.88f + random.nextFloat() * 0.12f,
                                     0.82f + random.nextFloat() * 0.18f, 1.0f);
    };
    auto result = source;
    result.name = "GLITCH//" + source.name;
    result.background = invert(source.background);
    result.panel = invert(source.panel);
    result.waveformBackground = invert(source.waveformBackground);
    result.primaryText = invert(source.primaryText);
    result.secondaryText = invert(source.secondaryText);
    result.mutedText = wild();
    result.controlTrack = invert(source.controlTrack);
    result.button = invert(source.button);
    result.accent = wild();
    result.waveform = wild();
    result.fade = wild();
    result.playhead = wild();
    return result;
}





bool isNewerVersion(juce::String candidate, juce::String current)
{
    const auto parse = [] (juce::String version)
    {
        version = version.trim().trimCharactersAtStart("vV");
        auto parts = juce::StringArray::fromTokens(version, ".", {});
        std::array<int, 4> numbers {};
        for (size_t i = 0; i < numbers.size() && i < static_cast<size_t>(parts.size()); ++i)
            numbers[i] = parts[static_cast<int>(i)].retainCharacters("0123456789").getIntValue();
        return numbers;
    };

    return parse(candidate) > parse(current);
}


}


SampleDicerAudioProcessorEditor::SampleDicerAudioProcessorEditor(SampleDicerAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    juce::PropertiesFile uiSettings(updateSettingsOptions());
    scalePresetIndex = juce::jlimit(0, static_cast<int>(scalePresets.size()) - 1,
                                    uiSettings.getIntValue("uiScalePreset", 1));
    themeIndex = juce::jlimit(0, static_cast<int>(availableThemes().size()) - 1,
                              uiSettings.getIntValue("uiTheme", 0));
    normalTheme = availableThemes()[static_cast<size_t>(themeIndex)];
    currentTheme = normalTheme;
    glitchModeWasEnabled = processor.state.getRawParameterValue("global.glitchMode")->load() > 0.5f;
    lastGlitchGeneration = processor.glitchVisualGeneration();
    lookAndFeel.setTheme(currentTheme);
    setLookAndFeel(&lookAndFeel);
    content.setBounds(0, 0, designWidth, designHeight);
    content.setInterceptsMouseClicks(false, true);
    addAndMakeVisible(content);
    for (size_t i = 0; i < slots.size(); ++i)
    {
        slots[i] = std::make_unique<SlotView>(processor, static_cast<int>(i));
        slots[i]->onBrowseRequested = [this](int slot) { openSampleBrowserForSlot(slot); };
        content.addAndMakeVisible(*slots[i]);
    }
    const std::array<juce::String, 5> names { "VOLUME", "PITCH", "START", "SHIFT", "FADE" };
    const std::array<juce::String, 5> ids { "volume", "pitch", "start", "shift", "fade" };
    for (size_t i = 0; i < random.size(); ++i)
    {
        randomLabels[i].setText(names[i], juce::dontSendNotification);
        randomLabels[i].setColour(juce::Label::textColourId, juce::Colour(0xffaab0bb));
        random[i].setSliderStyle(juce::Slider::LinearHorizontal);
        random[i].setTextBoxStyle(juce::Slider::TextBoxRight, false, 62, 18);
        random[i].setDisplayScale(100.0);
        random[i].setTextValueSuffix(" %");
        content.addAndMakeVisible(randomLabels[i]); content.addAndMakeVisible(random[i]);
        randomLinks[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor.state, "random." + ids[i], random[i]);
    }
    randomTitle.setText("RANDOM AMOUNT", juce::dontSendNotification);
    randomTitle.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    randomTitle.setColour(juce::Label::textColourId, juce::Colour(0xff858c98));
    randomTitle.setJustificationType(juce::Justification::centredLeft);
    content.addAndMakeVisible(randomTitle);
    content.addAndMakeVisible(dice);
    content.addAndMakeVisible(back);
    content.addAndMakeVisible(forward);
    content.addAndMakeVisible(samples);
    content.addAndMakeVisible(params);
    back.setTooltip("Step back through randomization history");
    forward.setTooltip("Step forward through randomization history");
    back.setEnabled(processor.canGoBack());
    forward.setEnabled(processor.canGoForward());

    triggerButton.setTooltip("Audition trigger (note C4 / Spacebar)");
    triggerButton.onNoteOn = [this] { processor.triggerUiNote(true); };
    triggerButton.onNoteOff = [this] { processor.triggerUiNote(false); };
    content.addAndMakeVisible(triggerButton);

    outputMeter.setTooltip("Master stereo peak meter with clip indicator");
    content.addAndMakeVisible(outputMeter);

    dragExportButton.setTooltip("Drag and drop rendered WAV directly into your DAW");
    dragExportButton.onRequestDragFile = [this] { return processor.renderDragWavFile(); };
    content.addAndMakeVisible(dragExportButton);

    options.onClick = [this] { showOptions(); };
    content.addAndMakeVisible(options);
    about.onClick = [this]
    {
        juce::CallOutBox::launchAsynchronously(std::make_unique<AboutPanel>(currentTheme),
                                               about.getScreenBounds(), nullptr);
    };
    content.addAndMakeVisible(about);
    quickExportButton.onClick = [this] { quickExport(); };
    quickExportButton.setTooltip("Render one C4 trigger of the current four-slot sound (Burst is ignored) to the configured export folder");
    content.addAndMakeVisible(quickExportButton);
    masterLabel.setText("MASTER", juce::dontSendNotification);
    masterLabel.setFont(juce::FontOptions(8.5f, juce::Font::bold));
    masterLabel.setJustificationType(juce::Justification::centredRight);
    content.addAndMakeVisible(masterLabel);
    masterVolume.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    masterVolume.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    masterVolume.setTooltip("Master volume");
    masterVolume.setDoubleClickReturnValue(true, 0.0);
    content.addAndMakeVisible(masterVolume);
    masterVolumeLink = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.state, "global.masterGain", masterVolume);
    masterAdsrTitle.setText("MASTER ADSR", juce::dontSendNotification);
    masterAdsrTitle.setFont(juce::FontOptions(11.0f, juce::Font::bold));
    masterAdsrTitle.setJustificationType(juce::Justification::centred);
    content.addAndMakeVisible(masterAdsrTitle);
    const std::array<juce::String, 4> adsrNames { "ATTACK", "DECAY", "SUSTAIN", "RELEASE" };
    const std::array<juce::String, 4> adsrIds {
        "global.masterAttack", "global.masterDecay", "global.masterSustain", "global.masterRelease"
    };
    const std::array<double, 4> adsrDefaults { 0.0, 0.0, 1.0, 10000.0 };
    for (size_t i = 0; i < masterAdsr.size(); ++i)
    {
        masterAdsrLabels[i].setText(adsrNames[i], juce::dontSendNotification);
        masterAdsrLabels[i].setFont(juce::FontOptions(8.5f, juce::Font::bold));
        masterAdsrLabels[i].setJustificationType(juce::Justification::centred);
        masterAdsr[i].setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        masterAdsr[i].setTextBoxStyle(juce::Slider::TextBoxBelow, false, 61, 16);
        masterAdsr[i].setDoubleClickReturnValue(true, adsrDefaults[i]);
        if (i == 2)
        {
            masterAdsr[i].setDisplayScale(100.0);
            masterAdsr[i].setTextValueSuffix(" %");
        }
        else
        {
            masterAdsr[i].setTextValueSuffix(" ms");
        }
        masterAdsr[i].setTooltip(adsrNames[i] + " for the master output amplitude envelope");
        content.addAndMakeVisible(masterAdsrLabels[i]);
        content.addAndMakeVisible(masterAdsr[i]);
        masterAdsrLinks[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor.state, adsrIds[i], masterAdsr[i]);
    }
    voicesLabel.setText("VOICES", juce::dontSendNotification);
    voicesLabel.setFont(juce::FontOptions(10.5f, juce::Font::bold));
    voicesLabel.setColour(juce::Label::textColourId, juce::Colour(0xff9299a5));
    voicesLabel.setJustificationType(juce::Justification::centredRight);
    content.addAndMakeVisible(voicesLabel);
    for (int i = 1; i <= 16; ++i) voices.addItem(juce::String(i), i);
    content.addAndMakeVisible(voices);
    voicesLink = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.state, "global.voices", voices);
    burst.setColour(juce::ToggleButton::textColourId, juce::Colour(0xffdfe3ea));
    burst.setColour(juce::ToggleButton::tickColourId, currentTheme.accent);
    burst.setColour(juce::ToggleButton::tickDisabledColourId, juce::Colour(0xff4a505c));
    content.addAndMakeVisible(burst);
    burstLink = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.state, "global.burst", burst);
    pte.setColour(juce::ToggleButton::textColourId, juce::Colour(0xffdfe3ea));
    pte.setColour(juce::ToggleButton::tickColourId, currentTheme.accent);
    pte.setTooltip("Randomize parameters on every MIDI note-on; samples stay unchanged");
    content.addAndMakeVisible(pte);
    pteLink = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.state, "global.pte", pte);
    key.setColour(juce::ToggleButton::textColourId, juce::Colour(0xffdfe3ea));
    key.setColour(juce::ToggleButton::tickColourId, currentTheme.accent);
    key.setTooltip("Chromatic keytracking relative to MIDI note 60 (middle C)");
    content.addAndMakeVisible(key);
    keyLink = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.state, "global.key", key);
    roundRobin.setTooltip("Play one random loaded slot per trigger without immediate repeats");
    content.addAndMakeVisible(roundRobin);
    roundRobinLink = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.state, "global.roundRobin", roundRobin);
    burstRateLabel.setText("RATE", juce::dontSendNotification);
    burstRateLabel.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    burstRateLabel.setColour(juce::Label::textColourId, juce::Colour(0xff9299a5));
    burstRateLabel.setJustificationType(juce::Justification::centred);
    content.addAndMakeVisible(burstRateLabel);
    burstRate.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    burstRate.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 58, 16);
    burstRate.setTextValueSuffix(" Hz");
    content.addAndMakeVisible(burstRate);
    burstRateLink = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.state, "global.burstRate", burstRate);
    dice.setTooltip("Randomize samples and parameters; MIDI-map the DICE Trigger host parameter");
    samples.setTooltip("Randomize samples; MIDI-map the Randomize Samples Trigger host parameter");
    params.setTooltip("Randomize parameters; MIDI-map the Randomize Parameters Trigger host parameter");
    dice.onClick = [this] { dice.roll(); processor.requestRandomizeAction(SampleDicerAudioProcessor::RandomizeAction::dice); };
    back.onClick = [this] { processor.back(); };
    forward.onClick = [this] { processor.forward(); };
    samples.onClick = [this] { processor.requestRandomizeAction(SampleDicerAudioProcessor::RandomizeAction::samples); };
    params.onClick = [this] { processor.requestRandomizeAction(SampleDicerAudioProcessor::RandomizeAction::params); };
    sampleBrowserModal.onSampleLoaded = [this](const juce::File& file)
    {
        if (file.existsAsFile() && sampledicer::SampleDatabase::isSupportedAudioFile(file))
        {
            processor.loadSample(currentBrowserSlot, file);
            if (slots[(size_t)currentBrowserSlot] != nullptr)
                slots[(size_t)currentBrowserSlot]->refresh();
        }
    };
    sampleBrowserModal.onFolderAssigned = [this](const juce::File& folder)
    {
        if (folder.isDirectory())
        {
            processor.setSlotFolder(currentBrowserSlot, folder);
        }
    };
    sampleBrowserModal.onPlayAudition = [this](const juce::File& file, float gain)
    {
        processor.playAuditionSample(file, gain);
    };
    sampleBrowserModal.onStopAudition = [this]
    {
        processor.stopAudition();
    };
    sampleBrowserModal.isAuditionPlaying = [this]
    {
        return processor.isAuditioning();
    };
    sampleBrowserModal.onSetAuditionGain = [this](float gain)
    {
        processor.setAuditionGain(gain);
    };
    sampleBrowserModal.getRecentFoldersCallback = [this]() -> juce::Array<juce::File>
    {
        juce::Array<juce::File> list;
        for (int s = 0; s < 4; ++s)
        {
            auto folder = processor.sampleFolderForSlot(s);
            if (folder.isDirectory() && !list.contains(folder))
                list.add(folder);
        }
        auto lastF = processor.lastFolder();
        if (lastF.isDirectory() && !list.contains(lastF))
            list.add(lastF);
        return list;
    };
    addChildComponent(sampleBrowserModal);
    setWantsKeyboardFocus(true);
    setResizable(true, true);
    setResizeLimits(juce::roundToInt(designWidth * minimumScale),
                    juce::roundToInt(designHeight * minimumScale),
                    juce::roundToInt(designWidth * maximumScale),
                    juce::roundToInt(designHeight * maximumScale));
    if (auto* constrainer = getConstrainer())
        constrainer->setFixedAspectRatio(static_cast<double>(designWidth) / designHeight);
    updateComponentColours();
    applyScalePreset(scalePresetIndex, false);
    beginUpdateCheck();
    startTimerHz(60);
}

SampleDicerAudioProcessorEditor::~SampleDicerAudioProcessorEditor()
{
    exportDirectoryChooser.reset();
    updateDownload.reset();
    updateResponseFile.deleteFile();
    setLookAndFeel(nullptr);
}

void SampleDicerAudioProcessorEditor::quickExport()
{
    if (processor.isExporting())
    {
        processor.cancelQuickExport(activeExportJob);
        quickExportButton.setButtonText("CANCELLING...");
        return;
    }
    bool hasSample = false;
    for (int slot = 0; slot < 4; ++slot) hasSample = hasSample || processor.sampleFile(slot).existsAsFile();
    if (!hasSample)
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Quick Export",
                                               "Load at least one sample before exporting.");
        return;
    }
    juce::PropertiesFile settings(updateSettingsOptions());
    if (juce::File(settings.getValue("exportDirectory")).isDirectory())
        exportToConfiguredDirectory();
    else
        chooseExportDirectory([safeEditor = juce::Component::SafePointer<SampleDicerAudioProcessorEditor>(this)] (bool chosen)
        {
            if (safeEditor != nullptr && chosen) safeEditor->exportToConfiguredDirectory();
        });
}

void SampleDicerAudioProcessorEditor::chooseExportDirectory(std::function<void(bool)> completion)
{
    juce::PropertiesFile settings(updateSettingsOptions());
    auto initial = juce::File(settings.getValue("exportDirectory"));
    if (!initial.isDirectory()) initial = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    exportDirectoryChooser = std::make_unique<juce::FileChooser>("Choose a folder for quick exports", initial, "*", true);
    exportDirectoryChooser->launchAsync(juce::FileBrowserComponent::openMode |
                                        juce::FileBrowserComponent::canSelectDirectories,
        [safeEditor = juce::Component::SafePointer<SampleDicerAudioProcessorEditor>(this),
         savedCompletion = std::move(completion)] (const juce::FileChooser& chooser) mutable
        {
            if (safeEditor == nullptr) return;
            const auto folder = chooser.getResult();
            const auto chosen = folder.isDirectory();
            if (chosen)
            {
                juce::PropertiesFile exportSettings(updateSettingsOptions());
                exportSettings.setValue("exportDirectory", folder.getFullPathName());
                exportSettings.saveIfNeeded();
            }
            safeEditor->exportDirectoryChooser.reset();
            savedCompletion(chosen);
        });
}

void SampleDicerAudioProcessorEditor::exportToConfiguredDirectory()
{
    juce::PropertiesFile settings(updateSettingsOptions());
    const auto folder = juce::File(settings.getValue("exportDirectory"));
    if (!folder.isDirectory()) return;
    auto sourceName = juce::String("SampleDicer");
    for (int slot = 0; slot < 4; ++slot)
        if (const auto source = processor.sampleFile(slot); source.existsAsFile())
        { sourceName = source.getFileNameWithoutExtension(); break; }
    auto pattern = settings.getValue("exportNameTemplate", "<name>_<number>").trim();
    if (pattern.isEmpty()) pattern = "<name>_<number>";
    const auto format = settings.getValue("exportFormat", "wav").toLowerCase();
    const auto extension = format == "aif" ? ".aif" : ".wav";
    const auto includesNumber = pattern.containsIgnoreCase("<number>");
    auto number = juce::jmax(1, settings.getIntValue("exportNextNumber", 1));
    juce::File destination;
    for (;; ++number)
    {
        auto stem = pattern.replace("<number>", juce::String(number).paddedLeft('0', 3), true)
                           .replace("<name>", sourceName, true);
        stem = juce::File::createLegalFileName(stem.trim());
        if (stem.isEmpty()) stem = "SampleDicer_" + juce::String(number).paddedLeft('0', 3);
        if (!includesNumber && folder.getChildFile(stem + extension).exists())
            stem += "_" + juce::String(number).paddedLeft('0', 3);
        destination = folder.getChildFile(stem + extension);
        if (!destination.exists()) break;
    }
    exportRunning = true;
    quickExportButton.setButtonText("CANCEL EXPORT");
    quickExportButton.setTooltip("Click again to cancel the export");
    activeExportJob = processor.startQuickExport(destination, format == "aif",
        [safeEditor = juce::Component::SafePointer<SampleDicerAudioProcessorEditor>(this), number]
        (const OfflineExporter::FileResult& result)
        {
            if (safeEditor == nullptr) return;
            auto& editor = *safeEditor;
            editor.exportRunning = false;
            editor.activeExportJob = 0;
            editor.quickExportButton.setButtonText("QUICK EXPORT");
            editor.quickExportButton.setTooltip("Render one C4 trigger of the current four-slot sound (Burst is ignored) to the configured export folder");
            if (! result.success)
            {
                if (! result.cancelled && result.error.isNotEmpty())
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Quick Export", result.error);
                return;
            }
            juce::PropertiesFile completedSettings(updateSettingsOptions());
            completedSettings.setValue("exportNextNumber", number + 1);
            completedSettings.saveIfNeeded();
            editor.quickExportButton.setButtonText("EXPORTED \xe2\x9c\x93");
            editor.quickExportButton.setTooltip(result.destination.getFullPathName());
            editor.exportStatusFrames = 90;
            if (result.clipped)
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Quick Export", result.error);
        });
    if (activeExportJob == 0)
    {
        exportRunning = false;
        quickExportButton.setButtonText("QUICK EXPORT");
    }
}

void SampleDicerAudioProcessorEditor::showOptions()
{
    auto panel = std::make_unique<OptionsPanel>(
        processor.state, scalePresetIndex, themeIndex,
        processor.getDiceSubfolders(),
        [safeEditor = juce::Component::SafePointer<SampleDicerAudioProcessorEditor>(this)] (int index)
        {
            if (safeEditor != nullptr) safeEditor->applyScalePreset(index);
        },
        [safeEditor = juce::Component::SafePointer<SampleDicerAudioProcessorEditor>(this)] (int index)
        {
            if (safeEditor != nullptr) safeEditor->applyTheme(index);
        },
        [safeEditor = juce::Component::SafePointer<SampleDicerAudioProcessorEditor>(this)] (bool enabled)
        {
            if (safeEditor != nullptr) safeEditor->setGlitchVisualsEnabled(enabled);
        },
        [safeEditor = juce::Component::SafePointer<SampleDicerAudioProcessorEditor>(this)] (bool enabled)
        {
            if (safeEditor == nullptr) return;
            safeEditor->processor.setDefaultDisableMinFade(enabled);
            for (auto& view : safeEditor->slots)
                if (view != nullptr) view->forceRepaint();
        },
        [safeEditor = juce::Component::SafePointer<SampleDicerAudioProcessorEditor>(this)] (bool enabled)
        {
            if (safeEditor != nullptr) safeEditor->processor.setDiceSubfolders(enabled);
        });
    juce::CallOutBox::launchAsynchronously(std::move(panel), options.getScreenBounds(), nullptr);
}

void SampleDicerAudioProcessorEditor::applyScalePreset(int index, bool save)
{
    scalePresetIndex = juce::jlimit(0, static_cast<int>(scalePresets.size()) - 1, index);
    const auto scale = scalePresets[static_cast<size_t>(scalePresetIndex)];
    setSize(juce::roundToInt(designWidth * scale), juce::roundToInt(designHeight * scale));
    if (save)
    {
        juce::PropertiesFile settings(updateSettingsOptions());
        settings.setValue("uiScalePreset", scalePresetIndex);
        settings.saveIfNeeded();
    }
}

void SampleDicerAudioProcessorEditor::applyTheme(int index, bool save)
{
    themeIndex = juce::jlimit(0, static_cast<int>(availableThemes().size()) - 1, index);
    normalTheme = availableThemes()[static_cast<size_t>(themeIndex)];
    currentTheme = glitchVisualActive && glitchModeWasEnabled ? makeGlitchTheme(visualRandom) : normalTheme;
    updateComponentColours();
    if (save)
    {
        juce::PropertiesFile settings(updateSettingsOptions());
        settings.setValue("uiTheme", themeIndex);
        settings.saveIfNeeded();
    }
}

void SampleDicerAudioProcessorEditor::setInterfaceTextGlitch(bool enabled, uint32_t seed)
{
    const auto text = [enabled, seed] (const juce::String& source, uint32_t offset)
    {
        return enabled ? makeZalgoText(source, seed + offset) : source;
    };
    glitchTitleText = text("SAMPLE DICER", 1);
    randomTitle.setText(text("RANDOM AMOUNT", 2), juce::dontSendNotification);
    voicesLabel.setText(text("VOICES", 3), juce::dontSendNotification);
    burstRateLabel.setText(text("RATE", 4), juce::dontSendNotification);
    masterLabel.setText(text("MASTER", 5), juce::dontSendNotification);
    masterAdsrTitle.setText(text("MASTER ADSR", 6), juce::dontSendNotification);
    const std::array<juce::String, 5> randomNames { "VOLUME", "PITCH", "START", "SHIFT", "FADE" };
    for (size_t i = 0; i < randomLabels.size(); ++i)
        randomLabels[i].setText(text(randomNames[i], 10 + static_cast<uint32_t>(i)), juce::dontSendNotification);
    const std::array<juce::String, 4> adsrNames { "ATTACK", "DECAY", "SUSTAIN", "RELEASE" };
    for (size_t i = 0; i < masterAdsrLabels.size(); ++i)
        masterAdsrLabels[i].setText(text(adsrNames[i], 30 + static_cast<uint32_t>(i)), juce::dontSendNotification);
    burst.setButtonText(text("BURST", 20));
    key.setButtonText(text("KEY", 21));
    pte.setButtonText(text("PTE", 22));
    roundRobin.setButtonText(text("RR", 26));
    back.setButtonText(text("<<", 23));
    forward.setButtonText(text(">>", 27));
    samples.setButtonText(text("SAMPLES", 24));
    params.setButtonText(text("PARAMS", 25));
    for (size_t i = 0; i < slots.size(); ++i)
        if (slots[i] != nullptr) slots[i]->setGlitchVisuals(enabled, seed + static_cast<uint32_t>(i * 131));
}

void SampleDicerAudioProcessorEditor::setGlitchVisualsEnabled(bool enabled)
{
    glitchModeWasEnabled = enabled;
    if (enabled)
    {
        lastGlitchGeneration = processor.glitchVisualGeneration();
        return;
    }
    glitchFlashFrames = 0;
    glitchVisualActive = false;
    currentTheme = normalTheme;
    setInterfaceTextGlitch(false, 0);
    updateComponentColours();
}

void SampleDicerAudioProcessorEditor::triggerGlitchVisuals(uint32_t generation)
{
    glitchVisualActive = true;
    glitchFlashFrames = 10;
    glitchVisualSeed = generation ^ static_cast<uint32_t>(visualRandom.nextInt());
    setInterfaceTextGlitch(true, glitchVisualSeed);
    applyGlitchThemeFrame();
}

void SampleDicerAudioProcessorEditor::applyGlitchThemeFrame()
{
    currentTheme = makeGlitchTheme(visualRandom);
    updateComponentColours();
}

void SampleDicerAudioProcessorEditor::updateComponentColours()
{
    lookAndFeel.setTheme(currentTheme);
    dice.setTheme(currentTheme);
    triggerButton.setTheme(currentTheme);
    outputMeter.setTheme(currentTheme);
    dragExportButton.setTheme(currentTheme);
    for (auto& view : slots)
        if (view != nullptr) view->setTheme(currentTheme);
    for (auto& label : randomLabels)
        label.setColour(juce::Label::textColourId, currentTheme.secondaryText);
    randomTitle.setColour(juce::Label::textColourId, currentTheme.mutedText);
    voicesLabel.setColour(juce::Label::textColourId, currentTheme.mutedText);
    burstRateLabel.setColour(juce::Label::textColourId, currentTheme.mutedText);
    masterLabel.setColour(juce::Label::textColourId, currentTheme.mutedText);
    masterAdsrTitle.setColour(juce::Label::textColourId, currentTheme.mutedText);
    for (auto& label : masterAdsrLabels)
        label.setColour(juce::Label::textColourId, currentTheme.secondaryText);
    for (auto* toggle : { &burst, &pte, &key, &roundRobin })
    {
        toggle->setColour(juce::ToggleButton::textColourId, currentTheme.primaryText);
        toggle->setColour(juce::ToggleButton::tickColourId, currentTheme.accent);
        toggle->setColour(juce::ToggleButton::tickDisabledColourId, currentTheme.controlTrack);
    }
    options.setColour(juce::HyperlinkButton::textColourId, currentTheme.mutedText);
    about.setColour(juce::HyperlinkButton::textColourId, currentTheme.mutedText);
    quickExportButton.setColour(juce::TextButton::buttonColourId, currentTheme.button);
    quickExportButton.setColour(juce::TextButton::textColourOffId, currentTheme.primaryText);
    sampleBrowserModal.setColors(currentTheme.accent, currentTheme.background, currentTheme.panel, currentTheme.button);
    content.sendLookAndFeelChange();
    repaint();
}

void SampleDicerAudioProcessorEditor::beginUpdateCheck()
{
    const auto settingsOptions = updateSettingsOptions();
    juce::PropertiesFile settings(settingsOptions);
    const auto now = juce::Time::currentTimeMillis();
    const auto lastCheck = settings.getValue("lastUpdateCheck").getLargeIntValue();
    if (lastCheck > 0 && now - lastCheck < updateCheckIntervalMs)
        return;
    settings.setValue("lastUpdateCheck", juce::String(now));
    settings.saveIfNeeded();

    updateResponseFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("sample-dicer-latest-release", ".json", false);
    const auto headers = "Accept: application/vnd.github+json\r\n"
                         "User-Agent: Sample-Dicer/" + juce::String(JucePlugin_VersionString) + "\r\n";
    updateDownload = juce::URL(latestReleaseApi).downloadToFile(
        updateResponseFile,
        juce::URL::DownloadTaskOptions().withExtraHeaders(headers).withListener(this));
}

void SampleDicerAudioProcessorEditor::finished(juce::URL::DownloadTask* task, bool success)
{
    if (!success || task == nullptr || task->statusCode() != 200)
    {
        updateResponseFile.deleteFile();
        return;
    }

    const auto response = juce::JSON::parse(updateResponseFile.loadFileAsString());
    updateResponseFile.deleteFile();
    const auto* object = response.getDynamicObject();
    if (object == nullptr)
        return;

    const auto version = object->getProperty("tag_name").toString();
    if (!isNewerVersion(version, JucePlugin_VersionString))
        return;

    auto releaseUrl = juce::URL(object->getProperty("html_url").toString());
    if (releaseUrl.isEmpty())
        releaseUrl = juce::URL(releasesUrl);
    juce::MessageManager::callAsync(
        [safeEditor = juce::Component::SafePointer<SampleDicerAudioProcessorEditor>(this),
         version, releaseUrl]
        {
            if (safeEditor != nullptr)
                safeEditor->showUpdateAvailable(version, releaseUrl);
        });
}

void SampleDicerAudioProcessorEditor::showUpdateAvailable(const juce::String& version,
                                                           const juce::URL& releaseUrl)
{
    juce::PropertiesFile settings(updateSettingsOptions());
    if (settings.getValue("lastNotifiedRelease") == version)
        return;
    settings.setValue("lastNotifiedRelease", version);
    settings.saveIfNeeded();

    const auto message = "Sample Dicer " + version +
        " is available. You are using version " + juce::String(JucePlugin_VersionString) + ".";
    const auto box = juce::MessageBoxOptions()
        .withIconType(juce::MessageBoxIconType::InfoIcon)
        .withTitle("Sample Dicer update available")
        .withMessage(message)
        .withButton("Open Releases")
        .withButton("Later")
        .withParentComponent(this);
    juce::AlertWindow::showAsync(box, [releaseUrl] (int result)
    {
        if (result == 1)
            releaseUrl.launchInDefaultBrowser();
    });
}

void SampleDicerAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(currentTheme.background);
    juce::Graphics::ScopedSaveState state(g);
    g.addTransform(content.getTransform());
    g.setColour(currentTheme.accent);
    g.setFont(juce::FontOptions(25.0f, juce::Font::bold));
    g.drawText(glitchTitleText, 20, 10, 206, 36, juce::Justification::centredLeft);
}

void SampleDicerAudioProcessorEditor::resized()
{
    const auto scale = juce::jmin(static_cast<float>(getWidth()) / designWidth,
                                  static_cast<float>(getHeight()) / designHeight);
    const auto scaledWidth = designWidth * scale;
    const auto scaledHeight = designHeight * scale;
    const auto offsetX = (static_cast<float>(getWidth()) - scaledWidth) * 0.5f;
    const auto offsetY = (static_cast<float>(getHeight()) - scaledHeight) * 0.5f;

    content.setTransform(juce::AffineTransform::scale(scale).translated(offsetX, offsetY));

    triggerButton.setBounds(232, 11, 32, 26);
    outputMeter.setBounds(272, 12, 90, 24);
    dragExportButton.setBounds(370, 11, 86, 26);
    quickExportButton.setBounds(462, 10, 112, 28);
    options.setBounds(580, 12, 68, 24);
    about.setBounds(652, 12, 55, 24);
    masterLabel.setBounds(710, 12, 52, 24);
    masterVolume.setBounds(766, 3, 42, 42);
    auto area = content.getLocalBounds().reduced(20);
    area.removeFromTop(42);
    for (auto& view : slots)
    {
        if (view != nullptr) view->setBounds(area.removeFromTop(145));
        area.removeFromTop(6);
    }
    area.removeFromTop(5);
    auto titleRow = area.removeFromTop(23);
    randomTitle.setBounds(titleRow.removeFromLeft(180));
    area.removeFromTop(3);
    auto randomArea = area.removeFromLeft(510);
    for (size_t i = 0; i < random.size(); ++i)
    {
        auto row = randomArea.removeFromTop(29);
        randomLabels[i].setBounds(row.removeFromLeft(78));
        random[i].setBounds(row);
    }
    randomArea.removeFromTop(3);
    auto performanceRow = randomArea.removeFromTop(39);
    voicesLabel.setBounds(performanceRow.removeFromLeft(58));
    voices.setBounds(performanceRow.removeFromLeft(55).reduced(2, 7));
    performanceRow.removeFromLeft(12);
    burst.setBounds(performanceRow.removeFromLeft(80).reduced(0, 5));
    performanceRow.removeFromLeft(8);
    auto rateArea = performanceRow.removeFromLeft(94);
    burstRateLabel.setBounds(rateArea.removeFromLeft(34));
    burstRate.setBounds(rateArea);
    performanceRow.removeFromLeft(8);
    key.setBounds(performanceRow.removeFromLeft(68).reduced(0, 5));
    performanceRow.removeFromLeft(3);
    pte.setBounds(performanceRow.removeFromLeft(57).reduced(0, 5));
    performanceRow.removeFromLeft(2);
    roundRobin.setBounds(performanceRow.reduced(0, 5));
    auto buttons = area.reduced(12, 0);
    auto generationButtons = buttons.removeFromTop(58);
    back.setBounds(generationButtons.removeFromLeft(42).reduced(0, 2));
    generationButtons.removeFromLeft(4);
    forward.setBounds(generationButtons.removeFromLeft(42).reduced(0, 2));
    generationButtons.removeFromLeft(6);
    dice.setBounds(generationButtons.reduced(0, 2));
    buttons.removeFromTop(4);
    auto actionButtons = buttons.removeFromTop(32);
    samples.setBounds(actionButtons.removeFromLeft(actionButtons.getWidth() / 2).reduced(2, 1));
    params.setBounds(actionButtons.reduced(2, 1));
    buttons.removeFromTop(3);
    masterAdsrTitle.setBounds(buttons.removeFromTop(16));
    auto adsrArea = buttons;
    const auto adsrWidth = adsrArea.getWidth() / static_cast<int>(masterAdsr.size());
    for (size_t i = 0; i < masterAdsr.size(); ++i)
    {
        auto column = i + 1 == masterAdsr.size() ? adsrArea : adsrArea.removeFromLeft(adsrWidth);
        masterAdsrLabels[i].setBounds(column.removeFromTop(14));
        masterAdsr[i].setBounds(column);
    }
    sampleBrowserModal.setBounds(getLocalBounds());
}

void SampleDicerAudioProcessorEditor::timerCallback()
{
    if (exportStatusFrames > 0 && --exportStatusFrames == 0)
    {
        quickExportButton.setButtonText("QUICK EXPORT");
        quickExportButton.setTooltip("Render one C4 trigger of the current four-slot sound (Burst is ignored) to the configured export folder");
    }
    if (const auto loadError = processor.takeLoadError(); loadError.isNotEmpty())
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Sample Load", loadError);
    if (exportStatusFrames == 0 && processor.isExporting() != exportRunning)
    {
        exportRunning = processor.isExporting();
        quickExportButton.setButtonText(exportRunning ? "CANCEL EXPORT" : "QUICK EXPORT");
    }
    const auto glitchEnabled = processor.state.getRawParameterValue("global.glitchMode")->load() > 0.5f;
    if (glitchEnabled != glitchModeWasEnabled)
        setGlitchVisualsEnabled(glitchEnabled);
    const auto generation = processor.glitchVisualGeneration();
    if (glitchEnabled && generation != lastGlitchGeneration)
    {
        lastGlitchGeneration = generation;
        triggerGlitchVisuals(generation);
    }
    if (glitchEnabled && glitchFlashFrames > 0)
    {
        --glitchFlashFrames;
        if ((glitchFlashFrames & 1) == 0)
            applyGlitchThemeFrame();
    }
    outputMeter.updateLevels(processor.consumePeakLevel(0), processor.consumePeakLevel(1));
    back.setEnabled(processor.canGoBack());
    forward.setEnabled(processor.canGoForward());
    for (auto& view : slots)
        if (view != nullptr)
            view->refresh();
}

void SampleDicerAudioProcessorEditor::openSampleBrowserForSlot(int slot)
{
    currentBrowserSlot = juce::jlimit(0, 3, slot);
    sampleBrowserModal.setLoadButtonText("LOAD TO SLOT " + juce::String(currentBrowserSlot + 1));
    sampleBrowserModal.setAssignFolderButtonText("SET FOLDER " + juce::String(currentBrowserSlot + 1));

    const auto currentFolder = processor.sampleFolderForSlot(currentBrowserSlot);
    const auto currentFile = processor.sampleFile(currentBrowserSlot);
    sampleBrowserModal.openBrowser(currentFolder, currentFile);
}

bool SampleDicerAudioProcessorEditor::keyPressed(const juce::KeyPress& keyPress)
{
    if (sampleBrowserModal.isVisible())
        return sampleBrowserModal.keyPressed(keyPress);

    if (keyPress == juce::KeyPress::spaceKey
        && dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) == nullptr)
    {
        processor.triggerUiNote(true);
        processor.triggerUiNote(false);
        return true;
    }

    return AudioProcessorEditor::keyPressed(keyPress);
}
