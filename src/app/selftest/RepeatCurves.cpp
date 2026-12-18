// Autoteste (29/12, leva 29): note repeat numa nota com curva de pitch. Todo golpe copiava a curva inteira, contada do
// começo dele: a subida de 0 a +12 st voltava ao zero a cada golpe (um serrote no lugar da subida).

#include "SelfTestKit.h"
#include "../../engine/Projector.h"
#include "../../model/NoteCurves.h"

namespace whynot::selftest
{

void runRepeatCurvesSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Note repeat numa nota com curva (29/12)"_t);

    app.run ("project.new");
    const auto ch = app.run ("channel.addSynth").value["channel"].toString();
    const juce::Array<juce::var> curve { args ({ { "t", 0 }, { "v", 0.0 } }), args ({ { "t", 960 }, { "v", 12.0 } }) };
    app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "notes", juce::Array<juce::var> {
        args ({ { "t", 0 }, { "len", 960 }, { "key", 60 }, { "repeat", 240 }, { "pitch", curve } }) } } }));

    const auto& p = model.get();
    const auto* pat = p.currentPatternPtr();
    const auto* c = p.findChannel (ch);
    auto played = pat != nullptr && c != nullptr ? Projector::notesFor (p, *pat, *c, pat->lengthTicks()) : std::vector<Note>();
    std::sort (played.begin(), played.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
    juce::String starts;
    bool rising = played.size() == 4;

    for (size_t i = 0; i < played.size(); ++i)
    {
        const float v = curves::valueAt (played[i].pitch, 0);
        starts << juce::String (v, 1) << " ";
        rising = rising && std::abs (v - 3.0f * (float) i) < 0.05f;
    }

    rep.check (rising, "cada golpe começa no ponto da curva em que ele cai (0, 3, 6 e 9 st): "_t + starts.trim());

    app.run ("project.new");
}

} // namespace whynot::selftest
