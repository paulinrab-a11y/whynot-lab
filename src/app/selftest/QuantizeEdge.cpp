// Autoteste (31/12, leva 36): quantizar a nota tocada um pouco antes do fim do padrão. A linha mais perto era a do fim:
// a nota ia para fora do padrão, e ele crescia um compasso (o loop de 1 compasso virava de 2, com um compasso mudo).

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runQuantizeEdgeSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Quantizar na borda do padrão (31/12)"_t);

    app.run ("project.new");
    const auto ch = app.run ("channel.addSynth").value["channel"].toString();
    const int before = model.get().currentPatternPtr() != nullptr ? model.get().currentPatternPtr()->lengthSteps : 0;
    const int end = before * ticksPerStep;

    // a última nota, 60 ticks antes do fim (a 1/16, a linha mais perto é a do fim)
    app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "notes", juce::Array<juce::var> {
        args ({ { "t", 0 }, { "len", 120 }, { "key", 60 } }), args ({ { "t", end - 60 }, { "len", 60 }, { "key", 62 } }) } } }));
    const auto res = app.run ("pianoroll.transform", args ({ { "channel", ch }, { "op", "quantize" }, { "amount", 1.0 }, { "rate", "1/16" } }));

    int last = -1, after = 0;

    if (const auto* pat = model.get().currentPatternPtr())
    {
        after = pat->lengthSteps;

        if (const auto* list = pat->notesFor (ch))
            for (auto& n : *list)
                last = juce::jmax (last, n.start);
    }

    rep.check (res.ok && before > 0 && after == before && last == end - ticksPerStep,
               "a nota perto do fim fica na última linha de dentro ("_t + juce::String (last) + ", fim em " + juce::String (end)
                   + ") e o padrão continua com " + juce::String (before) + " passos (" + juce::String (after) + ")");

    // (21/12, leva 44) a nota que vai até o fim (o 808 tocado um pouco antes e segurado até a volta): o começo ia para
    // a linha, a duração ficava, o fim saía do padrão e ele crescia um compasso. Com o humanizar, o mesmo.
    const auto endsAtLoop = [&] (const juce::String& op, int seed)
    {
        app.run ("project.new");
        const auto c = app.run ("channel.addSynth").value["channel"].toString();
        const auto* p0 = model.get().currentPatternPtr();
        const int steps = p0 != nullptr ? p0->lengthSteps : 0, loop = steps * ticksPerStep;
        app.run ("pianoroll.addNotes", args ({ { "channel", c }, { "notes", juce::Array<juce::var> {
            args ({ { "t", 0 }, { "len", 120 }, { "key", 60 } }), args ({ { "t", loop - 290 }, { "len", 290 }, { "key", 36 } }) } } }));
        auto t = args ({ { "channel", c }, { "op", op }, { "amount", 1.0 }, { "rate", "1/16" } });
        if (seed > 0)
            t.getDynamicObject()->setProperty ("seed", seed);
        const bool ok = app.run ("pianoroll.transform", t).ok;
        int lastEnd = 0;
        const auto* p1 = model.get().currentPatternPtr();
        if (p1 != nullptr)
            if (const auto* list = p1->notesFor (c))
                for (auto& n : *list)
                    lastEnd = juce::jmax (lastEnd, n.end());
        return ok && steps > 0 && p1 != nullptr && p1->lengthSteps == steps && lastEnd <= loop;
    };

    rep.check (endsAtLoop ("quantize", 0), "quantizar a nota que vai até o fim do padrão: ela continua terminando nele, e o padrão não cresce"_t);

    bool humanOk = true;
    for (int seed = 1; seed <= 8; ++seed)
        humanOk = endsAtLoop ("humanize", seed) && humanOk;
    rep.check (humanOk, "humanizar (8 sementes) a nota que vai até o fim do padrão: o padrão não cresce"_t);

    app.run ("project.new");
}

} // namespace whynot::selftest
