// Autoteste (31/12, leva 33): duplicar um canal com instrumento VST3 depois de mexer num parâmetro. O estado do plugin
// só ia para o modelo ao salvar, exportar ou fechar a janela; a cópia nascia com o timbre da última leitura (num canal
// novo, o padrão do plugin), não com o que estava tocando.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runPluginDuplicateStateSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Duplicar canal VST3 leva o timbre que está tocando (31/12)"_t);

    // build/whynot_lab_artefacts/Release/WHYNOT LAB.exe -> build/test_plugins (como o autoteste dos plugins)
    const auto testPlugins = juce::File::getSpecialLocation (juce::File::currentApplicationFile)
                                 .getParentDirectory().getParentDirectory().getParentDirectory().getChildFile ("test_plugins");

    if (! testPlugins.isDirectory())
    {
        rep.check (false, "plugins de teste em "_t + testPlugins.getFullPathName() + " (compile o alvo whynot_test_plugins)");
        return;
    }

    app.run ("plugins.setFolders", args ({ { "folders", juce::Array<juce::var> { testPlugins.getFullPathName() } } }));
    app.run ("plugins.scan", args ({ { "wait", true }, { "timeoutSeconds", 6 } }));
    app.run ("project.new");

    const auto added = app.run ("channel.addPlugin", args ({ { "plugin", "WHYNOT Teste Synth" } }));
    const auto ch = added.value["channel"].toString();
    const auto set = app.run ("plugin.setParameter", args ({ { "channel", ch }, { "parameter", "Volume" }, { "value", 0.25 } }));
    const auto copy = app.run ("channel.duplicate", args ({ { "channel", ch } })).value["channel"].toString();

    auto volumeOf = [&] (const juce::String& channel)
    {
        const auto listed = app.run ("plugin.parameters", args ({ { "channel", channel } }));

        if (const auto* list = listed.value["parameters"].getArray())
            for (const auto& p : *list)
                if (p["name"].toString() == "Volume")
                    return (double) p["value"];

        return -1.0;
    };

    const double original = volumeOf (ch), copied = volumeOf (copy);
    rep.check (added.ok && set.ok && copy.isNotEmpty() && std::abs (original - 0.25) < 0.01 && std::abs (copied - 0.25) < 0.01,
               "o Volume em 0,25 vai para a cópia: "_t + juce::String (copied, 2) + " (o original, " + juce::String (original, 2) + ")");
    app.run ("project.new");
}

} // namespace whynot::selftest
