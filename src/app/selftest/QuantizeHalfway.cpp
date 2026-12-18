// Autoteste (29/12, leva 29): quantizar a nota que está no meio do caminho entre duas linhas da grade. O roundToInt do
// JUCE arredonda o .5 para o par: a nota em 360 ia para 480 e a em 600 também (para trás), e as duas ficavam juntas.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runQuantizeHalfwaySelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Quantizar no meio do caminho (29/12)"_t);

    app.run ("project.new");
    const auto ch = app.run ("channel.addSynth").value["channel"].toString();
    app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "notes", juce::Array<juce::var> {
        args ({ { "t", 360 }, { "len", 120 }, { "key", 60 } }), args ({ { "t", 600 }, { "len", 120 }, { "key", 62 } }) } } }));
    const auto res = app.run ("pianoroll.transform", args ({ { "channel", ch }, { "op", "quantize" }, { "amount", 1.0 }, { "rate", "1/16" } }));

    std::vector<int> starts;

    if (const auto* pat = model.get().currentPatternPtr())
        if (const auto* list = pat->notesFor (ch))
            for (auto& n : *list)
                starts.push_back (n.start);

    std::sort (starts.begin(), starts.end());
    rep.check (res.ok && starts == std::vector<int> { 480, 720 },
               "a 1/16, as notas em 360 e 600 vão para 480 e 720, para a frente as duas: "_t
                   + (starts.size() == 2 ? juce::String (starts[0]) + " e " + juce::String (starts[1]) : juce::String ((int) starts.size()) + " notas"));

    app.run ("project.new");
}

} // namespace whynot::selftest
