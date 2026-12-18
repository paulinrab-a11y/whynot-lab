// Autoteste (26/12, leva 26): o Recarregar do aviso de queda guarda o endereço do plugin isolado. Antes ele só
// conferia se havia um plugin vivo naquele endereço: depois que o caído saía do projeto, outro aberto no mesmo
// lugar da memória recebia o clique e era reiniciado, perdendo o que se mudou na janela dele. Agora confere também o
// número da instância.

#include "SelfTestKit.h"
#include "../../plugins/IsolatedPlugin.h"

#include <optional>

namespace whynot::selftest
{

void runIsolatedReloadIdentitySelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Plugin isolado: o Recarregar não pega outro plugin no mesmo endereço (26/12)"_t);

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

    // o mesmo endereço com o número de outra instância: é o caso de um plugin novo no lugar do que caiu
    auto* address = iso.get();
    const auto serial = iso->serialNumber();
    rep.check (IsolatedPluginInstance::isAlive (address, serial) && ! IsolatedPluginInstance::isAlive (address, serial + 1),
               "o Recarregar reconhece o plugin pelo número da instância, não só pelo endereço"_t);

    iso.reset();
    rep.check (! IsolatedPluginInstance::isAlive (address, serial), "o plugin que saiu não recebe o Recarregar"_t);
}

} // namespace whynot::selftest
