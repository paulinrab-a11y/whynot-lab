// Autoteste de espelhar e inverter passos (11/12; docs/fl-x-whynot-2026-12.md 2.1, "fill/girar/inverter" do channel rack):
// - steps.transform reverse: a linha de trás para frente, cada passo com a força e o roll junto; duas vezes volta ao começo;
// - steps.transform invert: ligados desligam e desligados ligam; duas vezes volta ao começo;
// - modo errado falha com o motivo; o desfazer.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runStepTransformSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Espelhar e inverter passos (pesquisa FL x WHYNOT, 11/12)"_t);
    app.run ("project.new");
    app.run ("pattern.setLength", args ({ { "steps", 16 } }));
    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Espelho" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty(), "canal do WHYNOT Synth"_t);

    if (ch.isEmpty())
        return;

    const auto steps = [&] { return model.get().currentPatternPtr()->steps.at (ch); };
    const auto grid = [&]
    {
        juce::String g;

        for (auto& s : steps())
            g << (s.on ? "x" : ".");

        return g;
    };
    const auto transform = [&] (const char* mode) { return app.run ("steps.transform", args ({ { "channel", ch }, { "mode", mode } })); };

    app.run ("steps.setGrid", args ({ { "channel", ch }, { "grid", "x..x......x....." } }));
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 3 }, { "velocity", 60 }, { "roll", 3 } }));
    const auto start = grid();

    auto res = transform ("reverse");
    rep.check (res.ok && grid() == ".....x......x..x" && steps()[12].velocity == 60 && steps()[12].roll == 3,
               "espelhar: "_t + start + " vira " + grid() + ", com a força 60 e o roll 3 no passo 13");
    transform ("reverse");
    rep.check (grid() == start, "espelhar duas vezes volta ao começo"_t);

    res = transform ("invert");
    rep.check (res.ok && grid() == ".xx.xxxxxx.xxxxx" && (int) res.value["on"] == 13, "inverter: "_t + grid() + " (13 ligados)");
    transform ("invert");
    rep.check (grid() == start && steps()[3].velocity == 60, "inverter duas vezes volta ao começo, com a força guardada"_t);

    rep.check (! transform ("girar").ok && grid() == start, "modo errado falha e não mexe nos passos"_t);
    transform ("reverse");
    app.run ("edit.undo");
    rep.check (grid() == start, "desfazer volta o espelho"_t);
    app.run ("project.new");
}

} // namespace whynot::selftest
