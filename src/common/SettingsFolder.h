#pragma once

#include <JuceHeader.h>

namespace whynot
{
/** A pasta das preferências (os .settings do JUCE e o Settings.xml do Tracktion). No app é "WHYNOT LAB" dentro
    da pasta de dados do usuário; com uma pasta de dados própria (o autoteste, --data) é ela, com o caminho inteiro:
    o getChildFile do PropertiesFile aceita caminho absoluto. Assim o autoteste não grava nas preferências reais. */
inline juce::String& settingsFolderOverride()
{
    static juce::String folder;
    return folder;
}

inline juce::String settingsFolderName()
{
    const auto& folder = settingsFolderOverride();
    return folder.isEmpty() ? juce::String ("WHYNOT LAB") : folder;
}
}
