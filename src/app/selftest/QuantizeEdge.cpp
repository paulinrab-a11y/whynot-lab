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

    app.run ("project.new");
}

} // namespace whynot::selftest
