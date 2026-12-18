// Autoteste (27/12, leva 27): a trilha congelada renderiza de novo quando a curva de andamento muda. O congelado é
// em segundos, e a curva muda onde as notas caem; a chave do congelamento não olhava a curva, e a trilha seguia
// tocando o render velho, fora do tempo.

#include "SelfTestKit.h"
#include "../../engine/Projector.h"

namespace whynot::selftest
{

void runFreezeTempoCurveSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Trilha congelada e a curva de andamento (27/12)"_t);

    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    const auto kick = channelId (model.get(), "Kick");
    setGrid (app, kick, "x...x...x...x...");
    app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "length", 2 }, { "unit", "bars" } }));
    app.run ("transport.setSongMode", args ({ { "on", true } }));

    const auto* channel = model.get().findChannel (kick);
    const auto mx = channel != nullptr ? model.get().resolveOutput (channel->output) : juce::String();
    auto& projector = app.getProjector();
    const auto frozen = app.run ("channel.setFrozen", args ({ { "channel", kick }, { "on", true } }));
    rep.check (frozen.ok && projector.isFrozen (mx), "o Kick congela no SONG"_t + (frozen.ok ? juce::String() : ": " + frozen.error));

    const auto first = ctx.work.getChildFile ("congelado-antes-da-curva.freeze");
    first.deleteFile();
    projector.freezeFileFor (mx).copyFileTo (first);

    const auto lane = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "tempo" }, { "param", "bpm" } }) } }))
                          .value["lane"].toString();
    app.run ("automation.setPoints", args ({ { "lane", lane }, { "points", juce::Array<juce::var> { args ({ { "t", 0 }, { "value", 60.0 } }) } } }));

    const auto again = projector.freezeFileFor (mx);
    rep.check (projector.isFrozen (mx) && first.existsAsFile() && again.existsAsFile() && ! again.hasIdenticalContentTo (first),
               "a curva em 60 BPM faz a trilha congelar de novo, com as notas no tempo novo"_t);

    app.run ("channel.setFrozen", args ({ { "channel", kick }, { "on", false } }));
    app.run ("project.new");
}

} // namespace whynot::selftest
