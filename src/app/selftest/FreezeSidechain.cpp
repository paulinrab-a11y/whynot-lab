// Autoteste (28/12, leva 28): congelar a trilha que tem o ducking pelo sidechain de outra. O render do congelamento
// só toca a própria trilha: o sidechain chegava mudo e a trilha congelada tocava sem o ducking.

#include "SelfTestKit.h"
#include "../../engine/Projector.h"

namespace whynot::selftest
{

void runFreezeSidechainSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Trilha congelada com sidechain (28/12)"_t);

    app.run ("project.new");
    const auto bass = app.run ("channel.addSynth");
    const auto kick = app.run ("channel.addSynth");
    const auto channel = bass.value["channel"].toString();
    const auto mx = bass.value["mixerTrack"].toString(), source = kick.value["mixerTrack"].toString();
    const auto ins = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "envfilter" }, { "preset", "kick-fecha-808" } }));
    const auto linked = app.run ("mixer.setInsertSidechain", args ({ { "track", mx }, { "insert", ins.value["insert"].toString() },
                                                                     { "source", source } }));
    app.run ("transport.setSongMode", args ({ { "on", true } }));

    auto& projector = app.getProjector();
    app.run ("channel.setFrozen", args ({ { "channel", channel }, { "on", true } }));
    const auto problem = projector.freezeProblems()[mx];

    rep.check (ins.ok && linked.ok && ! projector.isFrozen (mx) && problem.contains ("sidechain"),
               "a trilha com o ducking pelo sidechain segue ao vivo, e a tela diz por quê: "_t
                   + (problem.isEmpty() ? juce::String ("congelou, sem o ducking") : problem));

    app.run ("channel.setFrozen", args ({ { "channel", channel }, { "on", false } }));
    app.run ("project.new");
}

} // namespace whynot::selftest
