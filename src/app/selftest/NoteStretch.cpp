// Autoteste de esticar as notas no tempo (12/12; docs/fl-x-whynot-2026-12.md, ferramentas do piano roll):
// - pianoroll.transform stretch factor 2: começo e duração dobram a partir da primeira nota (meia velocidade); as curvas
//   de pitch esticam junto e o padrão cresce para caber; 0,5 volta ao começo;
// - só as notas escolhidas (ids) mudam; fator fora de 0,25 a 4 falha; o desfazer.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runNoteStretchSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Esticar notas no tempo (pesquisa FL x WHYNOT, 12/12)"_t);
    app.run ("project.new");
    app.run ("pattern.setLength", args ({ { "steps", 16 } }));
    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Melodia" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty(), "canal do WHYNOT Synth"_t);

    if (ch.isEmpty())
        return;

    // a partir do tempo 1: Dó de meio tempo, Mi de meio tempo, Sol de um tempo com um bend no meio (t em tempos, como as notas)
    auto sol = noteVar (2, 1, 67, false);
    sol.getDynamicObject()->setProperty ("pitch", juce::Array<juce::var> { args ({ { "t", 0 }, { "v", 0.0 } }), args ({ { "t", 0.5 }, { "v", 2.0 } }) });
    const auto added = app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "unit", "beats" },
                                                              { "notes", juce::Array<juce::var> { noteVar (1, 0.5, 60, false),
                                                                                                  noteVar (1.5, 0.5, 64, false), sol } } }));
    rep.check (added.ok && added.value["ids"].size() == 3, "três notas a partir do tempo 1"_t);

    const auto notes = [&] { return *model.get().currentPatternPtr()->notesFor (ch); };
    const auto describe = [&]
    {
        juce::StringArray s;

        for (auto& n : notes())
            s.add (juce::String (n.start / 960.0, 2) + "+" + juce::String (n.length / 960.0, 2));

        return s.joinIntoString (", ");
    };
    const auto stretch = [&] (double factor, juce::var ids = {})
    {
        auto a = args ({ { "channel", ch }, { "op", "stretch" }, { "factor", factor } });

        if (! ids.isVoid())
            a.getDynamicObject()->setProperty ("ids", ids);

        return app.run ("pianoroll.transform", a);
    };

    const auto start = describe();
    const int lengthBefore = model.get().currentPatternPtr()->lengthTicks();
    auto res = stretch (2.0);
    rep.check (res.ok && describe() == "1.00+1.00, 2.00+1.00, 3.00+2.00",
               "meia velocidade: "_t + start + " vira " + describe() + " (a primeira nota fica no lugar)");
    rep.check (notes()[2].pitch.size() == 2 && notes()[2].pitch[1].t == 960, "o bend do Sol estica junto (o ponto do meio vai para 960)"_t);
    rep.check (model.get().currentPatternPtr()->lengthTicks() > lengthBefore && model.get().currentPatternPtr()->lengthTicks() >= 5 * 960,
               "o padrão cresce para caber as notas esticadas"_t);

    stretch (0.5);
    rep.check (describe() == start && notes()[2].pitch[1].t == 480, "dobro da velocidade volta ao começo ("_t + describe() + ")");

    const int mi = (int) added.value["ids"][1];
    stretch (2.0, juce::Array<juce::var> { mi });
    rep.check (describe() == "1.00+0.50, 1.50+1.00, 2.00+1.00", "só o Mi escolhido: a duração dobra no lugar ("_t + describe() + ")");
    app.run ("edit.undo");
    rep.check (describe() == start, "desfazer volta as notas"_t);

    rep.check (! stretch (8.0).ok && ! stretch (0.1).ok && describe() == start, "fator fora de 0,25 a 4 falha e não mexe nas notas"_t);
    app.run ("project.new");
}

} // namespace whynot::selftest
