// Autoteste da duração igual nas notas (12/12; docs/fl-x-whynot-2026-12.md, ferramentas do piano roll):
// - pianoroll.transform lengths rate 1/16: todas as notas passam a durar um 1/16 e o começo não muda (o staccato);
// - só as escolhidas (ids) mudam; 1/4 e 1 (compasso); duração desconhecida falha sem mexer; o desfazer.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runNoteLengthsSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Duração igual nas notas (pesquisa FL x WHYNOT, 12/12)"_t);
    app.run ("project.new");
    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Pluck" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty(), "canal do WHYNOT Synth"_t);

    if (ch.isEmpty())
        return;

    const auto added = app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "unit", "beats" },
                                                              { "notes", juce::Array<juce::var> { noteVar (0, 1, 60, false), noteVar (1, 0.5, 64, false),
                                                                                                  noteVar (1.5, 2, 67, false) } } }));
    rep.check (added.ok && added.value["ids"].size() == 3, "três notas de durações diferentes"_t);

    const auto describe = [&]
    {
        juce::StringArray s;

        for (auto& n : *model.get().currentPatternPtr()->notesFor (ch))
            s.add (juce::String (n.start) + "+" + juce::String (n.length));

        return s.joinIntoString (", ");
    };
    const auto lengths = [&] (const char* rate, juce::var ids = {})
    {
        auto a = args ({ { "channel", ch }, { "op", "lengths" }, { "rate", rate } });

        if (! ids.isVoid())
            a.getDynamicObject()->setProperty ("ids", ids);

        return app.run ("pianoroll.transform", a);
    };

    const auto start = describe();
    auto res = lengths ("1/16");
    rep.check (res.ok && (int) res.value["changed"] == 3 && describe() == "0+240, 960+240, 1440+240",
               "1/16: "_t + start + " vira " + describe() + " (o começo não muda)");

    lengths ("1/4", juce::Array<juce::var> { added.value["ids"][1] });
    rep.check (describe() == "0+240, 960+960, 1440+240", "só o Mi escolhido fica com 1/4 ("_t + describe() + ")");

    lengths ("1");
    rep.check (describe() == "0+3840, 960+3840, 1440+3840", "1 compasso em todas ("_t + describe() + ")");
    app.run ("edit.undo");
    rep.check (describe() == "0+240, 960+960, 1440+240", "desfazer volta as durações de antes"_t);

    const auto before = describe();
    rep.check (! lengths ("1/3").ok && describe() == before, "duração desconhecida falha e não mexe nas notas"_t);
    app.run ("project.new");
}

} // namespace whynot::selftest
