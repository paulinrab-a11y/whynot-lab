// Autoteste (28/12, leva 28): o plugin isolado com o PC carregado. O ping entre o app e o filho desistia em 3 s:
// um filho sem CPU por uns segundos era dado como caído (o IsolatedStateDeadline falhou assim na integração).

#include "SelfTestKit.h"
#include "../../plugins/IsolatedPlugin.h"

#include <optional>

namespace whynot::selftest
{

void runIsolatedPingLoadSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Plugin isolado com o PC carregado (28/12)"_t);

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
    int failures = 0;
    iso->onFailure = [&failures] (IsolatedPluginInstance&) { ++failures; };

    // o filho parado 6 s, todas as threads: lentidão do PC, não queda
    iso->stallChildForTest (6000);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (1500);   // o temporizador de saúde confere

    const int freshBefore = IsolatedPluginInstance::freshStatesForTest.load();
    juce::MemoryBlock state;
    iso->getStateInformation (state);
    rep.check (failures == 0 && iso->health() == IsolatedPluginInstance::Health::running
                   && IsolatedPluginInstance::freshStatesForTest.load() == freshBefore + 1,
               "o filho parado 6 s segue vivo e devolve o estado"_t
                   + (iso->problem().isNotEmpty() ? ": " + iso->problem() : juce::String()));

    iso.reset();
}

} // namespace whynot::selftest
