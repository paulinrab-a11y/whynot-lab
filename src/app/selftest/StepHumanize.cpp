// Autoteste de humanizar a força dos passos (12/12; o hat de trap que não soa de máquina):
// - steps.transform humanize: cada passo ligado varia até amount para cima ou para baixo, dentro de 1 a 127;
//   os desligados não mudam; a mesma semente dá o mesmo resultado e outra semente dá outro;
// - amount fora de 1 a 60 e canal sem passo ligado falham; o desfazer volta as forças.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runStepHumanizeSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Humanizar a força dos passos (12/12)"_t);
    app.run ("project.new");
    app.run ("pattern.setLength", args ({ { "steps", 16 } }));
    const auto hat = app.run ("channel.addSynth", args ({ { "name", "Hat" } })).value["channel"].toString();
    const auto empty = app.run ("channel.addSynth", args ({ { "name", "Vazio" } })).value["channel"].toString();
    rep.check (hat.isNotEmpty() && empty.isNotEmpty(), "dois canais do WHYNOT Synth"_t);

    if (hat.isEmpty() || empty.isEmpty())
        return;

    app.run ("steps.setGrid", args ({ { "channel", hat }, { "grid", "xxxxxxxxxxxxxxx." } }));
    app.run ("steps.set", args ({ { "channel", hat }, { "index", 0 }, { "velocity", 127 } }));
    app.run ("steps.set", args ({ { "channel", hat }, { "index", 1 }, { "velocity", 1 } }));

    const auto velocities = [&]
    {
        std::vector<int> v;

        for (auto& s : model.get().currentPatternPtr()->steps.at (hat))
            v.push_back (s.velocity);

        return v;
    };
    const auto before = velocities();
    const auto humanize = [&] (int amount, int seed)
    {
        return app.run ("steps.transform", args ({ { "channel", hat }, { "mode", "humanize" }, { "amount", amount }, { "seed", seed } }));
    };

    const auto res = humanize (10, 7);
    const auto after = velocities();
    bool inRange = true, offKept = after[15] == before[15];
    int changed = 0;

    for (size_t i = 0; i < 15; ++i)
    {
        inRange = inRange && after[i] >= 1 && after[i] <= 127 && std::abs (after[i] - before[i]) <= 10;
        changed += after[i] != before[i] ? 1 : 0;
    }

    rep.check (res.ok && inRange, "cada passo ligado varia no máximo 10 e fica entre 1 e 127"_t);
    rep.check (changed >= 10, "a maioria dos passos mudou ("_t + juce::String (changed) + " de 15)");
    rep.check (offKept, "o passo desligado não muda"_t);

    app.run ("edit.undo");
    rep.check (velocities() == before, "desfazer volta as forças"_t);

    humanize (10, 7);
    const auto again = velocities();
    app.run ("edit.undo");
    humanize (10, 8);
    const auto other = velocities();
    app.run ("edit.undo");
    rep.check (again == after && other != after, "a mesma semente repete o resultado, outra semente dá outro"_t);

    rep.check (! humanize (0, 1).ok && ! humanize (61, 1).ok && velocities() == before, "amount fora de 1 a 60 falha sem mexer"_t);
    rep.check (! app.run ("steps.transform", args ({ { "channel", empty }, { "mode", "humanize" } })).ok,
               "canal sem passo ligado falha"_t);
    app.run ("project.new");
}

} // namespace whynot::selftest
