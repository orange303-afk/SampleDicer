#include "UiSettings.h"

juce::PropertiesFile::Options updateSettingsOptions()
{
    juce::PropertiesFile::Options options;
    options.applicationName = "Sample Dicer Update Check";
    options.filenameSuffix = "settings";
    options.folderName = "Ilya Orange/Sample Dicer";
    options.osxLibrarySubFolder = "Application Support";
    return options;
}
