#pragma once

#include <JuceHeader.h>

#include "Theme.h"
#include "UiSettings.h"

class AboutPanel : public juce::Component
{
public:
    explicit AboutPanel(const DicerTheme& selectedTheme)
        : theme(selectedTheme),
          getPro("Get Sample Dicer PRO", juce::URL("https://ilyaorange.gumroad.com/l/sampledicerpro")),
          productWebsite("sampledicer.pro", juce::URL("https://sampledicer.pro/")),
          website("ilyaorange.tilda.ws", juce::URL("https://ilyaorange.tilda.ws")),
          bandcamp("ilyaorange.bandcamp.com", juce::URL("https://ilyaorange.bandcamp.com")),
          gumroad("ilyaorange.gumroad.com", juce::URL("https://ilyaorange.gumroad.com")),
          donate("Donate via PayPal", juce::URL("https://www.paypal.com/paypalme/ilyaorange303")),
          kofi("Donate via Ko-fi", juce::URL("https://ko-fi.com/ilyaorange"))
    {
        title.setText("Sample Dicer " + juce::String(JucePlugin_VersionString) + " by Ilya Orange",
                      juce::dontSendNotification);
        title.setJustificationType(juce::Justification::centred);
        title.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        title.setColour(juce::Label::textColourId, theme.primaryText);
        addAndMakeVisible(title);
        getPro.setFont(juce::FontOptions(13.0f, juce::Font::bold), false);
        for (auto* link : { &getPro, &productWebsite, &website, &bandcamp, &gumroad, &donate, &kofi })
        {
            link->setColour(juce::HyperlinkButton::textColourId, theme.accent);
            addAndMakeVisible(link);
        }
        crypto.setMultiLine(true);
        crypto.setReadOnly(true);
        crypto.setScrollbarsShown(false);
        crypto.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        crypto.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        crypto.setColour(juce::TextEditor::textColourId, theme.secondaryText);
        crypto.setFont(juce::FontOptions(12.0f));
        crypto.setJustification(juce::Justification::centredTop);
        crypto.setText("BTC: bc1qyslgnxddg0d0wtdt028sk58zzu3pezlvqu50zs\n\n"
                       "ETH: 0x0d24ca73E4A61aaA1d54695C740B9e78C73F79e6\n\n"
                       "USDT (TRC20): TR2t7ivAzwAcvsbYXSHCCifyAggrWqELXt",
                       false);
        addAndMakeVisible(crypto);
        setSize(520, 345);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(theme.panel);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(14);
        title.setBounds(area.removeFromTop(31));
        area.removeFromTop(3);
        for (auto* link : { &getPro, &productWebsite, &website, &bandcamp, &gumroad, &donate, &kofi })
            link->setBounds(area.removeFromTop(27));
        area.removeFromTop(5);
        crypto.setBounds(area);
    }

private:
    DicerTheme theme;
    juce::Label title;
    juce::HyperlinkButton getPro, productWebsite, website, bandcamp, gumroad, donate, kofi;
    juce::TextEditor crypto;
};

class OptionsPanel : public juce::Component
{
public:
    OptionsPanel(juce::AudioProcessorValueTreeState& state,
                 int initialScale,
                 int initialTheme,
                 bool initialDiceSubfolders,
                 std::function<void(int)> scaleCallback,
                 std::function<void(int)> themeCallback,
                 std::function<void(bool)> glitchCallback,
                 std::function<void(bool)> disableFadesCallback,
                 std::function<void(bool)> diceSubfoldersCallback)
        : scaleIndex(juce::jlimit(0, static_cast<int>(scalePresets.size()) - 1, initialScale)),
          themeIndex(juce::jlimit(0, static_cast<int>(availableThemes().size()) - 1, initialTheme)),
          onScaleChanged(std::move(scaleCallback)),
          onThemeChanged(std::move(themeCallback)),
          onGlitchChanged(std::move(glitchCallback)),
          onDisableFadesChanged(std::move(disableFadesCallback)),
          onDiceSubfoldersChanged(std::move(diceSubfoldersCallback))
    {
        heading.setText("OPTIONS", juce::dontSendNotification);
        heading.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        heading.setJustificationType(juce::Justification::centred);
        scaleTitle.setText("INTERFACE SCALE", juce::dontSendNotification);
        themeTitle.setText("COLOUR SCHEME", juce::dontSendNotification);
        for (auto* label : { &scaleTitle, &themeTitle })
        {
            label->setFont(juce::FontOptions(10.5f, juce::Font::bold));
            label->setJustificationType(juce::Justification::centredLeft);
        }
        scaleValue.setJustificationType(juce::Justification::centred);
        themeValue.setJustificationType(juce::Justification::centred);
        scaleDown.setButtonText("-"); scaleUp.setButtonText("+");
        themeDown.setButtonText("<"); themeUp.setButtonText(">");
        scaleDown.onClick = [this] { changeScale(-1); };
        scaleUp.onClick = [this] { changeScale(1); };
        themeDown.onClick = [this] { changeTheme(-1); };
        themeUp.onClick = [this] { changeTheme(1); };

        glitch.setButtonText("GLITCH MODE");
        glitch.setTooltip("Wild per-note visuals and realtime-safe delay, stutter and crackle processing");
        glitch.onClick = [this] { if (onGlitchChanged) onGlitchChanged(glitch.getToggleState()); };
        glitchLink = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            state, "global.glitchMode", glitch);

        disableFades.setButtonText("DISABLE FADE-IN / FADE-OUT (0 MS)");
        disableFades.setTooltip("Hard-bypass slot fade-in and fade-out across all 4 slots to preserve transients");
        if (auto* parameter = state.getParameter("global.disableMinFade"))
        {
            disableFadesLink = std::make_unique<juce::ParameterAttachment>(
                *parameter,
                [this](float newValue)
                {
                    disableFades.setToggleState(newValue >= 0.5f, juce::dontSendNotification);
                },
                state.undoManager);
            disableFadesLink->sendInitialUpdate();
        }
        disableFades.onClick = [this]
        {
            const bool enabled = disableFades.getToggleState();
            if (disableFadesLink != nullptr)
                disableFadesLink->setValueAsCompleteGesture(enabled ? 1.0f : 0.0f);
            if (onDisableFadesChanged)
                onDisableFadesChanged(enabled);
        };

        softClip.setButtonText("MASTER SOFT CLIPPER");
        softClip.setTooltip("Apply transparent soft clipping on the master output to prevent harsh > 0 dBFS peaks");
        softClipLink = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            state, "global.softClip", softClip);

        diceSubfolders.setButtonText("DICE SEARCH SUBFOLDERS");
        diceSubfolders.setTooltip("Include nested subfolders when randomizing samples with DICE");
        diceSubfolders.setToggleState(initialDiceSubfolders, juce::dontSendNotification);
        diceSubfolders.onClick = [this]
        {
            if (onDiceSubfoldersChanged)
                onDiceSubfoldersChanged(diceSubfolders.getToggleState());
        };

        exportTitle.setText("QUICK EXPORT", juce::dontSendNotification);
        exportTitle.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        exportTitle.setJustificationType(juce::Justification::centredLeft);
        formatTitle.setText("FORMAT", juce::dontSendNotification);
        templateTitle.setText("NAME", juce::dontSendNotification);
        for (auto* label : { &formatTitle, &templateTitle })
        {
            label->setFont(juce::FontOptions(9.5f, juce::Font::bold));
            label->setJustificationType(juce::Justification::centredLeft);
        }
        folderButton.setButtonText("CHANGE FOLDER...");
        folderButton.onClick = [this] { chooseExportFolder(); };
        folderValue.setJustificationType(juce::Justification::centredLeft);
        folderValue.setFont(juce::FontOptions(10.5f));
        format.addItem("WAV", 1);
        format.addItem("AIF", 2);
        format.setSelectedId(readExportFormat() == "aif" ? 2 : 1, juce::dontSendNotification);
        format.onChange = [this]
        {
            juce::PropertiesFile settings(updateSettingsOptions());
            settings.setValue("exportFormat", format.getSelectedId() == 2 ? "aif" : "wav");
            settings.saveIfNeeded();
        };
        nameTemplate.setText(readNameTemplate(), false);
        nameTemplate.setTextToShowWhenEmpty("<name>_<number>", availableThemes()[static_cast<size_t>(themeIndex)].mutedText);
        nameTemplate.setTooltip("Tokens: <name> is the first loaded sample name, <number> is the export counter");
        nameTemplate.onTextChange = [this]
        {
            juce::PropertiesFile settings(updateSettingsOptions());
            settings.setValue("exportNameTemplate", nameTemplate.getText());
            settings.saveIfNeeded();
        };

        const std::array<juce::Component*, 20> components {
            &heading, &scaleTitle, &scaleValue, &themeTitle, &themeValue,
            &scaleDown, &scaleUp, &themeDown, &themeUp,
            &glitch, &disableFades, &softClip, &diceSubfolders,
            &exportTitle, &folderButton, &folderValue, &formatTitle, &format, &templateTitle, &nameTemplate
        };
        for (auto* component : components)
            addAndMakeVisible(component);

        refreshFolderLabel();
        refresh();
        setSize(420, 412);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(theme.panel);
        g.setColour(theme.accent.withAlpha(0.32f));
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 7.0f, 1.0f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(16);
        heading.setBounds(area.removeFromTop(25));
        area.removeFromTop(8);
        layoutRow(area.removeFromTop(40), scaleTitle, scaleDown, scaleValue, scaleUp);
        area.removeFromTop(6);
        layoutRow(area.removeFromTop(40), themeTitle, themeDown, themeValue, themeUp);
        area.removeFromTop(8);
        glitch.setBounds(area.removeFromTop(28).reduced(4, 1));
        area.removeFromTop(4);
        disableFades.setBounds(area.removeFromTop(28).reduced(4, 1));
        area.removeFromTop(4);
        softClip.setBounds(area.removeFromTop(28).reduced(4, 1));
        area.removeFromTop(4);
        diceSubfolders.setBounds(area.removeFromTop(28).reduced(4, 1));
        area.removeFromTop(10);
        exportTitle.setBounds(area.removeFromTop(20));
        auto folderRow = area.removeFromTop(34);
        folderButton.setBounds(folderRow.removeFromLeft(132).reduced(2));
        folderValue.setBounds(folderRow.reduced(6, 0));
        area.removeFromTop(6);
        auto exportRow = area.removeFromTop(34);
        formatTitle.setBounds(exportRow.removeFromLeft(52));
        format.setBounds(exportRow.removeFromLeft(76).reduced(2));
        exportRow.removeFromLeft(6);
        templateTitle.setBounds(exportRow.removeFromLeft(46));
        nameTemplate.setBounds(exportRow.reduced(2));
    }

private:
    static void layoutRow(juce::Rectangle<int> row, juce::Label& title, juce::TextButton& down,
                          juce::Label& value, juce::TextButton& up)
    {
        title.setBounds(row.removeFromLeft(112));
        down.setBounds(row.removeFromLeft(35).reduced(2));
        up.setBounds(row.removeFromRight(35).reduced(2));
        value.setBounds(row.reduced(4, 0));
    }

    void changeScale(int delta)
    {
        scaleIndex = juce::jlimit(0, static_cast<int>(scalePresets.size()) - 1, scaleIndex + delta);
        refresh();
        if (onScaleChanged) onScaleChanged(scaleIndex);
    }

    void changeTheme(int delta)
    {
        const auto count = static_cast<int>(availableThemes().size());
        themeIndex = (themeIndex + delta + count) % count;
        refresh();
        if (onThemeChanged) onThemeChanged(themeIndex);
    }

    void refresh()
    {
        theme = availableThemes()[static_cast<size_t>(themeIndex)];
        scaleValue.setText(juce::String(juce::roundToInt(scalePresets[static_cast<size_t>(scaleIndex)] * 100.0f)) + " %",
                           juce::dontSendNotification);
        themeValue.setText(theme.name, juce::dontSendNotification);
        heading.setColour(juce::Label::textColourId, theme.primaryText);
        scaleTitle.setColour(juce::Label::textColourId, theme.mutedText);
        themeTitle.setColour(juce::Label::textColourId, theme.mutedText);
        scaleValue.setColour(juce::Label::textColourId, theme.primaryText);
        themeValue.setColour(juce::Label::textColourId, theme.primaryText);
        for (auto* button : { &scaleDown, &scaleUp, &themeDown, &themeUp })
        {
            button->setColour(juce::TextButton::buttonColourId, theme.button);
            button->setColour(juce::TextButton::textColourOffId, theme.primaryText);
        }
        for (auto* toggle : { &glitch, &disableFades, &softClip, &diceSubfolders })
        {
            toggle->setColour(juce::ToggleButton::textColourId, theme.primaryText);
            toggle->setColour(juce::ToggleButton::tickColourId, theme.accent);
            toggle->setColour(juce::ToggleButton::tickDisabledColourId, theme.controlTrack);
        }
        exportTitle.setColour(juce::Label::textColourId, theme.mutedText);
        formatTitle.setColour(juce::Label::textColourId, theme.mutedText);
        templateTitle.setColour(juce::Label::textColourId, theme.mutedText);
        folderValue.setColour(juce::Label::textColourId, theme.secondaryText);
        folderButton.setColour(juce::TextButton::buttonColourId, theme.button);
        folderButton.setColour(juce::TextButton::textColourOffId, theme.primaryText);
        nameTemplate.setColour(juce::TextEditor::backgroundColourId, theme.button);
        nameTemplate.setColour(juce::TextEditor::textColourId, theme.primaryText);
        nameTemplate.setColour(juce::TextEditor::outlineColourId, theme.controlTrack);
        repaint();
    }

    static juce::String readExportFormat()
    {
        juce::PropertiesFile settings(updateSettingsOptions());
        return settings.getValue("exportFormat", "wav");
    }

    static juce::String readNameTemplate()
    {
        juce::PropertiesFile settings(updateSettingsOptions());
        return settings.getValue("exportNameTemplate", "<name>_<number>");
    }

    void refreshFolderLabel()
    {
        juce::PropertiesFile settings(updateSettingsOptions());
        const auto path = settings.getValue("exportDirectory");
        const auto text = path.isEmpty() ? "Not selected (asked on first export)" : juce::File(path).getFileName();
        folderValue.setText(text, juce::dontSendNotification);
        folderValue.setTooltip(path);
    }

    void chooseExportFolder()
    {
        juce::PropertiesFile settings(updateSettingsOptions());
        auto initial = juce::File(settings.getValue("exportDirectory"));
        if (!initial.isDirectory()) initial = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
        folderChooser = std::make_unique<juce::FileChooser>("Choose a folder for quick exports", initial, "*", true);
        folderChooser->launchAsync(juce::FileBrowserComponent::openMode |
                                   juce::FileBrowserComponent::canSelectDirectories,
            [safePanel = juce::Component::SafePointer<OptionsPanel>(this)] (const juce::FileChooser& chooser)
            {
                if (safePanel == nullptr) return;
                const auto folder = chooser.getResult();
                if (folder.isDirectory())
                {
                    juce::PropertiesFile exportSettings(updateSettingsOptions());
                    exportSettings.setValue("exportDirectory", folder.getFullPathName());
                    exportSettings.saveIfNeeded();
                    safePanel->refreshFolderLabel();
                }
                safePanel->folderChooser.reset();
            });
    }

    int scaleIndex = 1, themeIndex = 0;
    DicerTheme theme;
    juce::Label heading, scaleTitle, scaleValue, themeTitle, themeValue;
    juce::TextButton scaleDown, scaleUp, themeDown, themeUp;
    juce::ToggleButton glitch, disableFades, softClip, diceSubfolders;
    juce::Label exportTitle, folderValue, formatTitle, templateTitle;
    juce::TextButton folderButton;
    juce::ComboBox format;
    juce::TextEditor nameTemplate;
    std::unique_ptr<juce::FileChooser> folderChooser;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> glitchLink;
    std::unique_ptr<juce::ParameterAttachment> disableFadesLink;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> softClipLink;
    std::function<void(int)> onScaleChanged, onThemeChanged;
    std::function<void(bool)> onGlitchChanged, onDisableFadesChanged, onDiceSubfoldersChanged;
};
