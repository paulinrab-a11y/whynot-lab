// Autoteste (26/12, leva 26): um passo novo depois de desfazer afasta o ramo de refazer, e o UndoManager do JUCE o
// guarda à parte. Antes o projeto novo ou aberto zerava o histórico, mas essa reserva ficava na memória, com as fotos
// do projeto anterior, até o próximo ramo. Agora o histórico zerado não guarda nada.

#include "SelfTestKit.h"
#include "../../commands/CommandRegistry.h"

namespace whynot::selftest
{

void runUndoStashOnOpenSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Desfazer: o projeto novo não guarda o ramo de refazer do anterior (26/12)"_t);

    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 100.0 } }));
    app.run ("edit.undo");
    app.run ("transport.setBpm", args ({ { "bpm", 110.0 } }));   // o ramo do 100 sai do refazer e vai para a reserva
    const int withHistory = CommandRegistry::liveSnapshots.load();

    app.run ("project.new");
    const int left = CommandRegistry::liveSnapshots.load();
    rep.check (withHistory > 0 && left == 0, "passos do desfazer na memória depois do projeto novo: "_t + juce::String (left)
                                                 + " (antes " + juce::String (withHistory) + ")");
}

} // namespace whynot::selftest
