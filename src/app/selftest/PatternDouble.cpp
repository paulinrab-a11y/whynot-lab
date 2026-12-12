// Autoteste de dobrar o padrão repetindo (12/12; o loop de 1 compasso vira 2 para variar a segunda metade):
// - pattern.setLength repeat: os passos (com a força), a grade de tercina e as notas do trecho antigo se repetem até o fim,
//   as notas copiadas com ids novos; sem repeat, a parte nova fica vazia como antes;
// - diminuir com repeat só corta; o desfazer volta o tamanho e o conteúdo.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runPatternDoubleSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Dobrar o padrão repetindo (12/12)"_t);
    app.run ("project.new");
    app.run ("pattern.setLength", args ({ { "steps", 8 } }));
    const auto hat = app.run ("channel.addSynth", args ({ { "name", "Hat" } })).value["channel"].toString();
    const auto tri = app.run ("channel.addSynth", args ({ { "name", "Tercina" } })).value["channel"].toString();
    const auto bass = app.run ("channel.addSynth", args ({ { "name", "Baixo" } })).value["channel"].toString();
    rep.check (hat.isNotEmpty() && tri.isNotEmpty() && bass.isNotEmpty(), "três canais num padrão de 8 passos"_t);

    if (hat.isEmpty() || tri.isEmpty() || bass.isEmpty())
        return;

    app.run ("steps.setGrid", args ({ { "channel", hat }, { "grid", "x...x.x." } }));
    app.run ("steps.set", args ({ { "channel", hat }, { "index", 6 }, { "velocity", 50 } }));
    app.run ("steps.setResolution", args ({ { "channel", tri }, { "grid", "1/16t" } }));
    app.run ("steps.setGrid", args ({ { "channel", tri }, { "grid", "x.xx........" } }));
    app.run ("pianoroll.addNotes", args ({ { "channel", bass }, { "unit", "beats" },
                                           { "notes", juce::Array<juce::var> { noteVar (0, 1, 36, false), noteVar (1.5, 0.5, 43, false) } } }));

    const auto pat = [&] { return model.get().currentPatternPtr(); };
    const auto grid = [&] (const juce::String& ch)
    {
        juce::String g;

        for (auto& s : pat()->steps.at (ch))
            g << (s.on ? "x" : ".");

        return g;
    };
    const auto notes = [&]
    {
        juce::StringArray s;

        for (auto& n : *pat()->notesFor (bass))
            s.add (juce::String (n.start / 960.0, 1) + ":" + juce::String (n.key));

        return s.joinIntoString (" ");
    };

    auto res = app.run ("pattern.setLength", args ({ { "steps", 16 }, { "repeat", true } }));
    rep.check (res.ok && pat()->lengthSteps == 16 && grid (hat) == "x...x.x.x...x.x." && pat()->steps.at (hat)[14].velocity == 50,
               "o hat se repete com a força ("_t + grid (hat) + ")");
    rep.check (grid (tri) == "x.xx........x.xx........", "a tercina se repete na grade dela ("_t + grid (tri) + ")");
    rep.check (notes() == "0.0:36 1.5:43 2.0:36 3.5:43", "as notas do baixo se repetem ("_t + notes() + ")");

    std::set<int> ids;

    for (auto& n : *pat()->notesFor (bass))
        ids.insert (n.id);

    rep.check (ids.size() == 4, "as notas copiadas ganham ids novos"_t);

    app.run ("edit.undo");
    rep.check (pat()->lengthSteps == 8 && grid (hat) == "x...x.x." && notes() == "0.0:36 1.5:43", "desfazer volta os 8 passos e o conteúdo"_t);

    app.run ("pattern.setLength", args ({ { "steps", 16 } }));
    rep.check (grid (hat) == "x...x.x........." && notes() == "0.0:36 1.5:43", "sem repeat, a parte nova fica vazia como antes"_t);
    app.run ("edit.undo");

    app.run ("pattern.setLength", args ({ { "steps", 4 }, { "repeat", true } }));
    rep.check (pat()->lengthSteps == 4 && grid (hat) == "x...", "diminuir com repeat só corta ("_t + grid (hat) + ")");
    app.run ("project.new");
}

} // namespace whynot::selftest
