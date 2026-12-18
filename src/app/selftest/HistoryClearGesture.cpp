// Autoteste (24/12, leva 24): projeto novo (ou aberto) com um arraste aberto. O histórico zerava mas o gesto ficava;
// fechado depois, ele virava um passo com o projeto ANTERIOR como o antes, e o Ctrl+Z trazia o outro projeto de volta.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runHistoryClearGestureSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    auto& reg = app.getCommands();

    rep.section ("Projeto novo no meio de um arraste: o desfazer não traz o projeto anterior (24/12)"_t);
    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 97 } }));

    reg.beginGesture ("Arrastar o BPM");
    app.run ("transport.setBpm", args ({ { "bpm", 98 } }));
    app.run ("project.new");
    const double fresh = model.get().bpm;
    reg.endGesture();

    rep.check (! reg.canUndo() && reg.gestureLevels() == 0,
               "o projeto novo começa sem passo para desfazer e sem gesto aberto"_t);

    app.run ("edit.undo");
    rep.check (model.get().bpm == fresh, "Ctrl+Z não traz o BPM do projeto anterior ("_t + juce::String (model.get().bpm) + ")");
    app.run ("project.new");
}

} // namespace whynot::selftest
