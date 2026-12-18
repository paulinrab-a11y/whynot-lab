// Autoteste (29/12, leva 30): a forma pronta (automation.shape) num trecho do meio da curva. Fora do trecho a curva
// devia ficar como estava; sem os pontos de emenda, os vizinhos iam em rampa até o começo e o fim da forma.

#include "SelfTestKit.h"
#include "../../automation/AutomationTarget.h"

namespace whynot::selftest
{

void runShapeOutsideSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Forma pronta não mexe fora do trecho (29/12)"_t);

    app.run ("project.new");
    const auto track = app.run ("channel.addSynth").value["mixerTrack"].toString();
    const int bar = ticksPerBar4;
    const auto lane = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "mixer" }, { "track", track }, { "param", "volume" } }) } }))
                          .value["lane"].toString();
    app.run ("automation.setPoints", args ({ { "lane", lane }, { "points", juce::Array<juce::var> { args ({ { "t", 0 }, { "v", 0.3 } }),
                                                                                                    args ({ { "t", 3 * bar }, { "v", 0.7 } }) } } }));
    const auto shaped = app.run ("automation.shape", args ({ { "lane", lane }, { "shape", "sine" }, { "from", 1 }, { "to", 2 }, { "unit", "bars" },
                                                             { "cycle", 0.5 }, { "min", 0.4 }, { "max", 0.6 } }));

    float before = -1.0f, after = -1.0f;

    if (const auto* l = model.get().findLane (lane))
    {
        const auto pts = automation::pointsOf (*l);
        before = automation::positionAt (pts, bar / 2, -1.0f);
        after = automation::positionAt (pts, 2.5 * bar, -1.0f);
    }

    rep.check (shaped.ok && std::abs (before - 0.3667f) < 0.01f && std::abs (after - 0.6333f) < 0.01f,
               "a meio compasso antes e depois da forma, a curva segue a reta de antes (0,367 e 0,633): "_t
                   + juce::String (before, 3) + " e " + juce::String (after, 3));

    app.run ("project.new");
}

} // namespace whynot::selftest
