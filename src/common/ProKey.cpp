#include "ProKey.h"

#include <array>
#include <atomic>
#include <cstring>

namespace whynot::pro
{

namespace
{
    // a pública de produção (tools/pro/chave_pro.py gerar-par, 10/12/2026); a privada fica só com o Paulo
    constexpr const char* productionKey =
        "b2b2f64d6f56ca22242861f42b927b5dbbbd8be7d8ad61e5476bb13151dcfe384dddd4ad88e78d38e07ea3b392b15e57"
        "61f5b56bf16c92e006fb88111bf00cfa201a91be6c3a73a4ce874386d637154469a512862ce12a929dcb302045370c83"
        "09a2110308763ed9fb58f498b1eaf957b2e334e590770aa4133d8f844e5c8d61";

    constexpr const char* prefix = "WNLPRO1|";

   #if JUCE_ANDROID
    std::atomic<bool> lockApplies { true };
   #else
    std::atomic<bool> lockApplies { false };
   #endif

    std::atomic<bool> unlocked { false };
    juce::String email;   // só a thread de mensagens

    juce::PropertiesFile::Options settingsOptions()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = "Pro";
        options.filenameSuffix = ".settings";
        options.folderName = "WHYNOT LAB";
        options.osxLibrarySubFolder = "Application Support";
        return options;
    }
}

bool isProEffect (std::string_view type) noexcept
{
    static constexpr std::array<std::string_view, 13> pro {
        "tune", "voicepitch", "harmony", "doubler", "denoise", "leveler", "dynEq",
        "multiband", "opto", "fet", "vintageEq", "console", "bassplus"
    };

    for (auto p : pro)
        if (p == type)
            return true;

    return false;
}

bool locked() noexcept
{
    return lockApplies.load (std::memory_order_relaxed) && ! unlocked.load (std::memory_order_relaxed);
}

juce::String checkKey (const juce::String& key, const char* publicKeyHex)
{
    const auto hex = key.removeCharacters (" \t\r\n-").toLowerCase();

    if (hex.isEmpty() || hex.length() > 512 || ! hex.containsOnly ("0123456789abcdef"))
        return {};

    juce::BigInteger n, value;
    n.parseString (publicKeyHex != nullptr ? publicKeyHex : productionKey, 16);
    value.parseString (hex, 16);

    if (value.isZero() || value.compareAbsolute (n) >= 0)
        return {};

    value.exponentModulo (juce::BigInteger (65537), n);

    auto messageHex = value.toString (16);

    if (messageHex.length() % 2 != 0)
        messageHex = "0" + messageHex;

    juce::MemoryBlock bytes;
    bytes.loadFromHexString (messageHex);
    const auto text = juce::String::fromUTF8 ((const char*) bytes.getData(), (int) bytes.getSize());

    if (! text.startsWith (prefix) || text.length() <= (int) strlen (prefix))
        return {};

    return text.substring ((int) strlen (prefix));
}

juce::String activate (const juce::String& key)
{
    const auto who = checkKey (key);

    if (who.isEmpty())
        return {};

    juce::PropertiesFile settings (settingsOptions());
    settings.setValue ("key", key.trim());
    settings.saveIfNeeded();

    email = who;
    unlocked.store (true, std::memory_order_relaxed);
    return who;
}

void load()
{
    const auto file = settingsOptions().getDefaultFile();

    if (! file.existsAsFile())
        return;

    juce::PropertiesFile settings (file, settingsOptions());
    email = checkKey (settings.getValue ("key"));
    unlocked.store (email.isNotEmpty(), std::memory_order_relaxed);
}

juce::String activeEmail()
{
    return email;
}

void setLockAppliesForTest (bool applies) noexcept
{
    lockApplies.store (applies, std::memory_order_relaxed);
}

} // namespace whynot::pro
