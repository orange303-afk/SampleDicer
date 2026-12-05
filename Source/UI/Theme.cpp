#include "Theme.h"

const std::array<DicerTheme, 20>& availableThemes()
{
    static const std::array<DicerTheme, 20> themes {{
        { "Midnight Gold", 0xff14171c, 0xff242831, 0xff181b21, 0xffffb000, 0xfff1b935,
          0xfff0f1f4, 0xffc8ccd5, 0xff9299a5, 0xff454b57, 0xff343943, 0xffe35f6f, 0xff45c8ff },
        { "Porcelain", 0xffeceff3, 0xfffafbfc, 0xffe3e7ec, 0xffd27a00, 0xffba7100,
          0xff20242b, 0xff4c5561, 0xff737d89, 0xffc2c9d1, 0xffd9dee5, 0xffc94f61, 0xff087fa8 },
        { "Deep Ocean", 0xff071a21, 0xff102b34, 0xff091f27, 0xff24c7b1, 0xff62dfcb,
          0xffe7fbf7, 0xffb5d8d3, 0xff739d99, 0xff31535a, 0xff1a3b44, 0xffff7d6e, 0xff5ab8ff },
        { "Velvet Plum", 0xff1b1421, 0xff302339, 0xff22182a, 0xffd69aff, 0xffe8b2ff,
          0xfffff7ff, 0xffdbcce3, 0xffa28eaa, 0xff58435f, 0xff45324e, 0xffff718f, 0xff6ed8ff },
        { "Forest Moss", 0xff101a15, 0xff223128, 0xff17241d, 0xff9ecb62, 0xffbada7d,
          0xfff1f6ed, 0xffcbd7c6, 0xff8d9e88, 0xff46584a, 0xff34483a, 0xffff846f, 0xff65c9d5 },
        { "Graphite Cyan", 0xff101316, 0xff252a2e, 0xff181c20, 0xff28c7e8, 0xff62d9ef,
          0xfff2f6f7, 0xffc8d1d4, 0xff879398, 0xff465057, 0xff343c42, 0xffff6f91, 0xffffcf5a },
        { "Rosewood", 0xff211515, 0xff382525, 0xff281a1a, 0xffe99b72, 0xffffba91,
          0xfffff4ed, 0xffe2cbc0, 0xffaa8f84, 0xff624843, 0xff503633, 0xffff7082, 0xff75cce8 },
        { "Electric Indigo", 0xff101225, 0xff222642, 0xff171a31, 0xff8f9cff, 0xffaeb8ff,
          0xfff3f4ff, 0xffcdd1ed, 0xff9197bd, 0xff444b72, 0xff343a60, 0xffff6fa5, 0xff54e2cf },
        { "Warm Sand", 0xffe8dfd0, 0xfff7f0e5, 0xffded3c3, 0xffb55f36, 0xffc9774d,
          0xff302820, 0xff5d5146, 0xff807267, 0xffc4b5a4, 0xffd9ccbb, 0xffb84055, 0xff167b86 },
        { "Nord Aurora", 0xff242933, 0xff343b49, 0xff292f3a, 0xff88c0d0, 0xff8fbcbb,
          0xffeceff4, 0xffd8dee9, 0xff9da9b9, 0xff4c566a, 0xff434c5e, 0xffbf616a, 0xffebcb8b },
        { "Solar Flare", 0xff1d140e, 0xff33251a, 0xff241910, 0xffff8a32, 0xffffb052,
          0xfffff5e9, 0xffe7ccb3, 0xffa98d76, 0xff5a4535, 0xff473329, 0xffff596d, 0xff63d5dc },
        { "Mint Chocolate", 0xff171b18, 0xff29312c, 0xff1d241f, 0xff66d6a2, 0xff8be8ba,
          0xfff2faf5, 0xffc9ddd1, 0xff8ca397, 0xff46564d, 0xff39473f, 0xffff7f8d, 0xffffc46b },
        { "Lavender Fog", 0xffe9e6f0, 0xfff7f5fb, 0xffded9e8, 0xff7968b2, 0xff8e7bc3,
          0xff282332, 0xff5d566b, 0xff80788f, 0xffc1bacd, 0xffd8d2e2, 0xffc34e73, 0xff27829a },
        { "Tokyo Night", 0xff16161e, 0xff24283b, 0xff1b1e2c, 0xff7aa2f7, 0xffbb9af7,
          0xffc0caf5, 0xffa9b1d6, 0xff737da3, 0xff414868, 0xff343b58, 0xffff6c8b, 0xff7dcfff },
        { "Cherry Cola", 0xff1e1015, 0xff351d25, 0xff27151c, 0xffff6b8a, 0xffff91a8,
          0xfffff1f4, 0xffe4c4cc, 0xffaa8590, 0xff60404b, 0xff4b3039, 0xffffb15c, 0xff6ed5dc },
        { "Mediterranean", 0xff071923, 0xff112f3d, 0xff0a222e, 0xff21b7a8, 0xff50d3c1,
          0xffeafaf8, 0xffbeddd9, 0xff7eaaa5, 0xff315866, 0xff204452, 0xffff826d, 0xffffd166 },
        { "Coffee Cream", 0xff2a211d, 0xff41352e, 0xff302722, 0xffd5a66f, 0xffe6bd8a,
          0xfffff5e9, 0xffdfcdbb, 0xffa5907d, 0xff67574a, 0xff55443a, 0xffdf6874, 0xff7fcbd0 },
        { "Ice Blue", 0xffe7f1f5, 0xfff7fbfc, 0xffd9e8ee, 0xff1686b0, 0xff36a1c4,
          0xff1d3038, 0xff4b626c, 0xff708892, 0xffb7ccd4, 0xffd0e0e6, 0xffd04e68, 0xff7a62b3 },
        { "Cyber Lime", 0xff10140f, 0xff222a20, 0xff171d15, 0xffa7dc4f, 0xffc1ed70,
          0xfff4faed, 0xffccd9bd, 0xff8f9e81, 0xff44503d, 0xff333e2e, 0xffff6687, 0xff55d6cf },
        { "Dusty Rose", 0xffefe4e3, 0xfffbf5f4, 0xffe4d5d4, 0xffae6272, 0xffc67887,
          0xff34262a, 0xff68545a, 0xff8b737a, 0xffccb8ba, 0xffe1d0d0, 0xffb7425d, 0xff2b8490 }
    }};
    return themes;
}

juce::String makeZalgoText(const juce::String& source, uint32_t seed)
{
    static constexpr std::array<juce_wchar, 18> marks {
        0x0300, 0x0301, 0x0302, 0x0304, 0x0307, 0x0308,
        0x0311, 0x0315, 0x031B, 0x0323, 0x0324, 0x0325,
        0x032D, 0x0330, 0x0334, 0x0335, 0x034F, 0x035C
    };
    juce::Random random(static_cast<int64>(seed));
    juce::String result;
    for (auto character : source)
    {
        result += juce::String::charToString(character);
        if (juce::CharacterFunctions::isLetterOrDigit(character) && random.nextFloat() < 0.72f)
        {
            const auto count = 1 + random.nextInt(3);
            for (int i = 0; i < count; ++i)
                result += juce::String::charToString(marks[static_cast<size_t>(random.nextInt(static_cast<int>(marks.size())))]);
        }
    }
    return result;
}

DicerLookAndFeel::DicerLookAndFeel()
{
    setTheme(availableThemes().front());
}

void DicerLookAndFeel::setTheme(const DicerTheme& newTheme)
{
    theme = newTheme;
    setColour(juce::Slider::textBoxTextColourId, theme.primaryText);
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::thumbColourId, theme.accent);
    setColour(juce::Slider::trackColourId, theme.accent.withAlpha(0.72f));
    setColour(juce::Slider::backgroundColourId, theme.controlTrack.withAlpha(0.65f));
    setColour(juce::TextButton::textColourOffId, theme.primaryText);
    setColour(juce::ComboBox::backgroundColourId, theme.button);
    setColour(juce::ComboBox::textColourId, theme.primaryText);
    setColour(juce::ComboBox::outlineColourId, theme.controlTrack);
    setColour(juce::PopupMenu::backgroundColourId, theme.panel);
    setColour(juce::PopupMenu::textColourId, theme.primaryText);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, theme.accent.withAlpha(0.30f));
}

void DicerLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                                        float position, float start, float end, juce::Slider&)
{
    const auto size = static_cast<float>(juce::jmin(width, height)) - 10.0f;
    const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                               static_cast<float>(width), static_cast<float>(height))
                            .withSizeKeepingCentre(size, size);
    const auto radius = size * 0.5f;
    const auto angle = start + position * (end - start);
    juce::Path background, value;
    background.addCentredArc(bounds.getCentreX(), bounds.getCentreY(), radius, radius, 0.0f,
                             start, end, true);
    value.addCentredArc(bounds.getCentreX(), bounds.getCentreY(), radius, radius, 0.0f,
                        start, angle, true);
    g.setColour(theme.controlTrack);
    g.strokePath(background, juce::PathStrokeType(3.5f, juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));
    g.setColour(theme.accent);
    g.strokePath(value, juce::PathStrokeType(3.5f, juce::PathStrokeType::curved,
                                              juce::PathStrokeType::rounded));
    const auto centre = bounds.getCentre();
    const auto pointer = juce::Point<float>(std::sin(angle), -std::cos(angle)) * (radius - 7.0f);
    g.fillEllipse(juce::Rectangle<float>(5.0f, 5.0f).withCentre(centre + pointer));
}

void DicerLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                            const juce::Colour&, bool highlighted, bool down)
{
    auto colour = button.getButtonText() == "DICE" ? theme.accent : theme.button;
    if (highlighted) colour = colour.brighter(0.10f);
    if (down) colour = colour.darker(0.12f);
    g.setColour(colour);
    g.fillRoundedRectangle(button.getLocalBounds().toFloat(), 7.0f);
}
