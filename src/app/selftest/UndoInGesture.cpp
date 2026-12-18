// Autoteste (24/12, leva 24): Ctrl+Z no meio de um arraste. O gesto guardou o antes dele; desfazer ali e fechar o
// gesto depois trazia de volta o passo desfeito, com o nome vazio. Agora o desfazer espera o arraste acabar.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runUndoInGestureSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    auto& reg = app.getCommands();

    rep.section ("Desfazer no meio de um arraste (24/12)"_t);
    app.run ("project.new");
    const double bpm0 = model.get().bpm;
    app.run ("transport.setBpm", args ({ { "bpm", 150 } }));

    reg.beginGesture ("Arrastar o BPM");
    app.run ("transport.setBpm", args ({ { "bpm", 151 } }));
    const auto midDrag = app.run ("edit.undo");
    app.run ("transport.setBpm", args ({ { "bpm", 152 } }));
    reg.endGesture();

    rep.check (! midDrag.ok && midDrag.error.contains ("Solte"_t),
               "Ctrl+Z com o arraste aberto espera ("_t + (midDrag.ok ? juce::String ("desfez") : midDrag.error) + ")");

    const auto name = reg.undoDescription();
    app.run ("edit.undo");
    const double afterOne = model.get().bpm;
    app.run ("edit.undo");
    rep.check (name.isNotEmpty() && afterOne == 150.0 && model.get().bpm == bpm0,
               "depois: o arraste desfaz num passo com nome ("_t + name + "), volta a 150 e depois ao começo ("
                   + juce::String (afterOne) + ", " + juce::String (model.get().bpm) + ")");
    app.run ("project.new");
}

} // namespace whynot::selftest
