// Autoteste do Separador de ataque e corpo (23/12, leva 23):
// - no mixer: o insert entra com o preset "Kick com clique" e o fx.list mostra os 5 controles;
// - o som: em 0 dB sai igual; ouvir só o ataque e só o corpo somam o som inteiro; o ataque mais alto sobe o pico.

#include "SelfTestKit.h"
#include "../../dsp/FxCatalog.h"
#include "../../dsp/TransientSplit.h"

#include <cmath>

namespace whynot::selftest
{

void runTransientSplitSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    rep.section ("Separador de ataque e corpo: um volume para cada parte (23/12)"_t);

    app.run ("project.new");
    {
        const auto track = app.run ("mixer.addTrack", args ({ { "name", "Kick" } })).value["track"].toString();
        const auto res = app.run ("mixer.addInsert", args ({ { "track", track }, { "type", "split" }, { "preset", "kick-click" } }));
        const auto* m = model.get().findMixer (track);
        const auto* ins = m != nullptr ? m->findInsert (res.value["insert"].toString()) : nullptr;
        const bool stored = ins != nullptr && ins->params.count ("attack") > 0 && ins->params.at ("attack") == 6.0f;
        int params = 0;
        const auto all = app.run ("fx.list");

        if (const auto* effects = all.value["effects"].getArray())
            for (auto& e : *effects)
                if (e["type"].toString() == "split")
                    params = e["params"].size();

        rep.check (res.ok && stored && params == 5,
                   "no mixer: o Separador entra com \"Kick com clique\" (ataque +6 dB) e o fx.list mostra "_t + juce::String (params) + " controles"
                       + (res.ok ? juce::String() : ": " + res.error));
    }

    constexpr double rate = 48000.0;
    constexpr int block = 256, length = 96 * block;   // blocos inteiros: o último não passa do fim
    std::vector<float> dry ((size_t) length, 0.0f);

    for (int hit = 0; hit < 2; ++hit)
        for (int i = 0; i < 6000; ++i)
            dry[(size_t) (hit * 12000 + 2000 + i)] = (float) (0.5 * std::exp (-i / 1500.0) * std::sin (2.0 * juce::MathConstants<double>::pi * 120.0 * i / rate));

    const auto through = [&] (float listen, float attackDb)
    {
        auto p = dsp::createProcessor ("split");
        p->prepare (rate, block);
        p->setParam (dsp::TransientSplitProcessor::listen, listen);
        p->setParam (dsp::TransientSplitProcessor::attack, attackDb);
        p->snapToTargets();
        auto l = dry, r = dry;

        for (int at = 0; at < length; at += block)
        {
            dsp::AudioBlock b { l.data() + at, r.data() + at, block };
            p->process (b);
        }

        return l;
    };

    const auto all = through (0.0f, 0.0f), attack = through (1.0f, 0.0f), body = through (2.0f, 0.0f), louder = through (0.0f, 6.0f);
    double same = 0.0, sum = 0.0, peakDry = 0.0, peakLoud = 0.0;

    for (size_t i = 0; i < dry.size(); ++i)
    {
        same = std::max (same, (double) std::abs (all[i] - dry[i]));
        sum = std::max (sum, (double) std::abs (attack[i] + body[i] - dry[i]));
    }

    for (size_t i = 14000; i < 14480; ++i)
    {
        peakDry = std::max (peakDry, (double) std::abs (dry[i]));
        peakLoud = std::max (peakLoud, (double) std::abs (louder[i]));
    }

    rep.check (same < 1.0e-5 && sum < 1.0e-5 && peakLoud > 1.6 * peakDry,
               "em 0 dB sai igual (diferença "_t + juce::String (same, 7) + "); só o ataque + só o corpo = o som inteiro ("
                   + juce::String (sum, 7) + "); ataque +6 dB sobe o pico " + juce::String (20.0 * std::log10 (peakLoud / peakDry), 1) + " dB");
    app.run ("project.new");
}

} // namespace whynot::selftest
