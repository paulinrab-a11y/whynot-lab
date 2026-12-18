// Autoteste (28/12, leva 28): o plugin isolado que muda a própria latência depois de aberto (um limitador com a
// antecipação ligada). O app só lia a latência ao abrir e no prepare: a mixagem seguia compensando a antiga.

#include "SelfTestKit.h"
#include "../../plugins/IsolatedPlugin.h"

#include <optional>

namespace whynot::selftest
{

void runIsolatedLatencyChangeSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Plugin isolado que muda a latência (28/12)"_t);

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
    const int before = iso->getLatencySamples();

    // o plugin liga a antecipação dele: 256 amostras a mais
    iso->changeChildLatencyForTest (256);

    for (int i = 0; i < 100 && iso->getLatencySamples() == before; ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);

    rep.check (iso->getLatencySamples() == before + 256,
               "a antecipação ligada no plugin chega à compensação da mixagem: "_t + juce::String (before) + " -> "
                   + juce::String (iso->getLatencySamples()) + " amostras (esperado " + juce::String (before + 256) + ")");

    iso.reset();
}

} // namespace whynot::selftest
