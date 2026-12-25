// Autoteste: o tempo de abrir o app por etapa (fluidez, 25/12). Só informativo por enquanto: mede, não julga.
// Monta um AppController novo e a tela principal fora da área de trabalho, como o Main.cpp faz, e lê as marcas
// do StartupTimes.h. Sem janela nem placa de som (AppController sem janela): a abertura da placa, a logo e o
// que o Windows faz antes do initialise() ficam de fora; no app de verdade, o registro da sessão mostra tudo.

#include "SelfTestKit.h"
#include "../../common/StartupTimes.h"
#include "../../ui/MainComponent.h"

namespace whynot::selftest
{
void runStartupSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    rep.section ("Abertura do app: tempo por etapa (informativo)"_t);

    // os dados de um app já usado: o catálogo de plugins do teste vai junto
    const auto data = ctx.work.getChildFile ("abertura-dados");
    data.deleteRecursively();
    data.createDirectory();

    if (const auto catalog = ctx.data.getChildFile ("plugins.xml"); catalog.existsAsFile())
        catalog.copyFileTo (data.getChildFile ("plugins.xml"));

    for (int round = 1; round <= 2; ++round)   // a segunda já com o disco e o JUCE quentes, como abrir de novo
    {
        bool painted = false;
        juce::String times;
        startup::begin();
        auto fresh = std::make_unique<AppController> (true, data);

        {
            MainComponent screen (*fresh);
            screen.setSize (1440, 880);
            painted = screen.createComponentSnapshot (screen.getLocalBounds()).isValid();   // chama o paint: fecha a conta
            times = startup::summary();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        }

        const auto closing = juce::Time::getMillisecondCounterHiRes();
        fresh = nullptr;
        const auto closeMs = juce::Time::getMillisecondCounterHiRes() - closing;
        const bool allStages = times.contains ("catálogo de plugins"_t) && times.contains ("comandos") && times.contains ("painéis da tela"_t)
                               && times.contains ("primeira pintura");

        rep.check (painted && allStages, "abrir (volta "_t + juce::String (round) + "), da mais cara para a mais barata: " + times
                                             + "; fechar " + juce::String (closeMs, 0) + " ms");
    }

    startup::finish();
}
}
