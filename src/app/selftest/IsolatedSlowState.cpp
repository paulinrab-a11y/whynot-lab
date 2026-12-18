// Autoteste (25/12, leva 25): um plugin isolado lento (a thread de mensagem do filho ocupada 12 s, como um estado
// pesado carregando) não é dado como travado. Antes o prepare esperava 10 s, desistia e matava o processo:
// "travou no processo isolado e foi parado".

#include "SelfTestKit.h"
#include "../../plugins/IsolatedPlugin.h"

#include <optional>

namespace whynot::selftest
{

void runIsolatedSlowStateSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Plugin isolado: lento não é travado (25/12)"_t);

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
    const int pid = iso->childPid();
    iso->busyChildForTest (12000);
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    iso->prepareToPlay (48000.0, 1024);   // o prepare chega com o filho ocupado
    const double waited = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;

    rep.check (iso->health() == IsolatedPluginInstance::Health::running && iso->childPid() == pid && iso->extraLatency() == 1024,
               "o prepare esperou o filho largar o trabalho ("_t + juce::String (waited, 1) + " s) e o plugin segue no mesmo processo"
                   + (iso->problem().isNotEmpty() ? ": " + iso->problem() : juce::String()));
    iso.reset();
}

} // namespace whynot::selftest
