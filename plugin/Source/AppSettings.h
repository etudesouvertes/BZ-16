// アプリの設定 (プリセットとは別)。%APPDATA%\Etudes ouvertes\BZ-16\settings.xml (Standalone と VST3 で共通)
//   lastPresetFolder: Save... / Load... で最後に使ったフォルダー、language: 画面の言語 ("ja" / "en")、uiScale: 画面の拡大率
#pragma once
#include <juce_data_structures/juce_data_structures.h>

namespace AppSettings {

inline std::unique_ptr<juce::PropertiesFile> open()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "settings";
    o.filenameSuffix = "xml";
    o.folderName = "Etudes ouvertes/BZ-16";
    o.osxLibrarySubFolder = "Application Support";
    o.storageFormat = juce::PropertiesFile::storeAsXML;
    return std::make_unique<juce::PropertiesFile>(o);
}

inline juce::String getString(const juce::String& key) { return open()->getValue(key); }

inline void setString(const juce::String& key, const juce::String& value)
{
    auto s = open();
    s->setValue(key, value);
    s->saveIfNeeded();
}

}  // namespace AppSettings
