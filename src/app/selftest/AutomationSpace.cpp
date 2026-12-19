// Autoteste (29/12, leva 31): abrir e apagar espaço na música com automação. Os pontos andavam, mas os clips de
// automação não: o normalise recopiava a origem velha por cima da curva movida (a rampa sumia). E apagar um trecho
// tirava os pontos sem emenda: a curva antes do corte mudava.

#include "SelfTestKit.h"
#include "../../automation/AutomationTarget.h"

namespace whynot::selftest
{

void runAutomationSpaceSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Abrir e apagar espaço com automação (29/12)"_t);

    const int bar = ticksPerBar4;
    auto newLane = [&]
    {
        app.run ("project.new");
        const auto track = app.run ("channel.addSynth").value["mixerTrack"].toString();
        app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "length", 6 }, { "unit", "bars" } }));
        return app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "mixer" }, { "track", track }, { "param", "volume" } }) } }))
            .value["lane"].toString();
    };
    auto at = [&model] (const juce::String& lane, double t)
    {
        const auto* l = model.get().findLane (lane);
        return l != nullptr ? automation::positionAt (automation::pointsOf (*l), t, -1.0f) : -1.0f;
    };
    auto point = [] (int t, double v) { return args ({ { "t", t }, { "v", v } }); };

    // a rampa do compasso 1 repetida no 2 (clip); abrir um compasso no começo: tudo anda um compasso
    {
        const auto lane = newLane();
        app.run ("automation.setPoints", args ({ { "lane", lane }, { "points", juce::Array<juce::var> { point (0, 0.0), point (bar - 1, 1.0) } } }));
        const auto repeated = app.run ("automation.repeat", args ({ { "lane", lane }, { "from", 0 }, { "to", bar }, { "times", 1 } }));
        const auto opened = app.run ("playlist.insertSpace", args ({ { "at", 0 }, { "length", 1 }, { "unit", "bars" } }));
        const float mid = at (lane, bar + bar / 2), copyMid = at (lane, 2 * bar + bar / 2);
        const auto* l = model.get().findLane (lane);
        const bool clipMoved = l != nullptr && l->clips.size() == 1 && l->clips[0].from == bar && l->clips[0].copies == std::vector<int> { 2 * bar };

        rep.check (repeated.ok && opened.ok && std::abs (mid - 0.5f) < 0.02f && std::abs (copyMid - 0.5f) < 0.02f && clipMoved,
                   "abrir um compasso antes da rampa com clip: a rampa e a cópia andam juntas (meio delas: "_t + juce::String (mid, 3) + " e "
                       + juce::String (copyMid, 3) + "; antes a rampa sumia)");
    }

    // 0 -> 1 -> 0 em 4 compassos; apagar os compassos 2 e 3: o compasso 1 fica igual e o resto vem da metade da descida
    {
        const auto lane = newLane();
        app.run ("automation.setPoints", args ({ { "lane", lane }, { "points", juce::Array<juce::var> { point (0, 0.0), point (2 * bar, 1.0),
                                                                                                        point (4 * bar, 0.0) } } }));
        const auto removed = app.run ("playlist.removeSpace", args ({ { "from", 1 }, { "to", 3 }, { "unit", "bars" } }));
        const float early = at (lane, bar / 2), joined = at (lane, bar), late = at (lane, bar + bar / 2);

        rep.check (removed.ok && std::abs (early - 0.25f) < 0.02f && std::abs (joined - 0.5f) < 0.02f && std::abs (late - 0.25f) < 0.02f,
                   "apagar os compassos 2 e 3: o compasso 1 segue a subida (0,25 no meio) e o resto continua de 0,5: "_t
                       + juce::String (early, 3) + ", " + juce::String (joined, 3) + ", " + juce::String (late, 3));
    }

    // (31/12, leva 39) um riser de filtro: 0 -> 1 em 8 compassos com tensão 1 (segura embaixo e sobe no fim). O ponto de
    // emenda tem tensão 0, e o resto do trecho curvo virava reta: o filtro abria muito antes.
    {
        auto riser = [&]
        {
            const auto lane = newLane();
            app.run ("automation.setPoints", args ({ { "lane", lane }, { "points", juce::Array<juce::var> { args ({ { "t", 0 }, { "v", 0.0 }, { "tension", 1.0 } }),
                                                                                                            point (8 * bar, 1.0) } } }));
            return lane;
        };
        const float expected = (float) std::pow (0.75, 8.0);   // no compasso 6 do riser: 0,75 do tempo, 0,75^8 do caminho

        const auto opened = riser();
        const bool insertOk = app.run ("playlist.insertSpace", args ({ { "at", 4 }, { "length", 1 }, { "unit", "bars" } })).ok;
        const float early = at (opened, 2 * bar), moved = at (opened, 7 * bar);

        const auto cut = riser();
        const bool removeOk = app.run ("playlist.removeSpace", args ({ { "from", 2 }, { "to", 3 }, { "unit", "bars" } })).ok;
        const float pulled = at (cut, 5 * bar);

        rep.check (insertOk && removeOk && std::abs (early - (float) std::pow (0.25, 8.0)) < 0.01f && std::abs (moved - expected) < 0.02f
                       && std::abs (pulled - expected) < 0.02f,
                   "riser com tensão: abrir um compasso no 5 e apagar o 3 deixam a curva igual (o que era o compasso 6: "_t
                       + juce::String (moved, 3) + " e " + juce::String (pulled, 3) + ", esperado " + juce::String (expected, 3)
                       + "; antes o resto virava reta, ~0,5)");
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
