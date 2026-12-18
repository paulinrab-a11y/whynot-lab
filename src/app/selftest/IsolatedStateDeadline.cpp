// Autoteste (26/12, leva 26): o estado de um plugin isolado que demora a voltar. Antes o pedido desistia em 5 s e o
// projeto salvava o último estado lido, sem aviso: o que se mudou na janela do plugin depois disso se perdia.
// Agora o prazo é de 30 s, e o filho que passa dele é dado como travado (a barra avisa).

#include "SelfTestKit.h"
#include "../../plugins/IsolatedPlugin.h"

#include <optional>

namespace whynot::selftest
{

void runIsolatedStateDeadlineSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Plugin isolado: estado que demora a voltar (26/12)"_t);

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

    // um plugin pesado leva 8 s para devolver o estado: o que sai é o do filho, não o último lido
    const int savedTimeout = IsolatedPluginInstance::stateTimeoutMs;
    IsolatedPluginInstance::stateDelayForTestMs = 8000;
    const int freshBefore = IsolatedPluginInstance::freshStatesForTest.load();
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    juce::MemoryBlock state;
    iso->getStateInformation (state);
    const double waited = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
    rep.check (IsolatedPluginInstance::freshStatesForTest.load() == freshBefore + 1 && failures == 0
                   && iso->health() == IsolatedPluginInstance::Health::running,
               "o estado que leva 8 s volta do filho (esperou "_t + juce::String (waited, 1) + " s)"
                   + (iso->problem().isNotEmpty() ? ": " + iso->problem() : juce::String()));

    // passou do prazo (encurtado para 2 s): o plugin fica como travado e avisa, em vez de salvar o estado velho calado
    IsolatedPluginInstance::stateTimeoutMs = 2000;
    IsolatedPluginInstance::stateDelayForTestMs = 4000;
    juce::MemoryBlock late;
    iso->getStateInformation (late);
    rep.check (iso->health() == IsolatedPluginInstance::Health::hung && failures == 1 && late == state,
               "o estado que não volta no prazo para o plugin como travado e avisa"_t
                   + (iso->problem().isNotEmpty() ? ": " + iso->problem() : juce::String (" (não avisou)"_t)));

    IsolatedPluginInstance::stateTimeoutMs = savedTimeout;
    IsolatedPluginInstance::stateDelayForTestMs = 0;
    iso.reset();
}

} // namespace whynot::selftest
