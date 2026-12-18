// Autoteste (25/12, leva 25): fechar a janela que o app mostra para um plugin isolado esconde a janela do plugin,
// que é do processo filho. Antes ela ficava aberta, sempre na frente, e o que se mudava nela depois de salvar
// não marcava o projeto: fechar o app perdia as mudanças sem perguntar.

#include "SelfTestKit.h"
#include "../../plugins/IsolatedPlugin.h"

#include <optional>

namespace whynot::selftest
{

void runIsolatedWindowHideSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Plugin isolado: fechar a janela do app esconde a do plugin (25/12)"_t);

   #if ! JUCE_WINDOWS
    rep.lines.add ("  (pulado: rodar isolado só existe no Windows)"_t);
    rep.flush();
    juce::ignoreUnused (app);
    return;
   #endif

    std::optional<juce::PluginDescription> gain;

    for (auto& d : app.knownPlugins())
        if (d.name == "WHYNOT Teste Ganho")
            gain = d;

    juce::String error;
    auto iso = gain.has_value() ? IsolatedPluginInstance::create (*gain, 48000.0, 512, error) : nullptr;
    rep.check (iso != nullptr, "o Ganho abre isolado"_t + (error.isNotEmpty() ? ": " + error : juce::String()));

    if (iso == nullptr)
        return;

    iso->prepareToPlay (48000.0, 512);
    IsolatedPluginInstance::offscreenEditorForTest = true;   // a janela do filho abre fora da tela
    std::unique_ptr<juce::AudioProcessorEditor> editor (iso->createEditor());
    const bool shown = iso->childEditorVisibleForTest();
    editor.reset();
    const bool hidden = ! iso->childEditorVisibleForTest();
    IsolatedPluginInstance::offscreenEditorForTest = false;

    rep.check (shown && hidden, "a janela do plugin abre com a do app ("_t + (shown ? "sim" : "não") + ") e fecha junto ("
                                    + (hidden ? "sim" : "não, ficou aberta") + ")");
    iso.reset();
}

} // namespace whynot::selftest
