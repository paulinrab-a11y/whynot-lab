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

    // (31/12, leva 41) o grupo congelado com o Kick dentro: um fade na curva de volume do Kick muda o som do grupo, que
    // congela de novo. Antes a chave só olhava as curvas dos efeitos do próprio grupo, e ele seguia no render velho.
    {
        const auto group = app.run ("mixer.group", args ({ { "tracks", juce::Array<juce::var> { mx } } })).value["track"].toString();
        app.run ("mixer.setFrozen", args ({ { "track", group }, { "on", true } }));
        const auto before = ctx.work.getChildFile ("grupo-congelado-antes-do-fade.freeze");
        before.deleteFile();
        projector.freezeFileFor (group).copyFileTo (before);

        const auto fade = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "mixer" }, { "track", mx }, { "param", "volume" } }) } }))
                              .value["lane"].toString();
        app.run ("automation.setPoints", args ({ { "lane", fade }, { "points", juce::Array<juce::var> { args ({ { "t", 0 }, { "v", 1.0 } }),
                                                                                                       args ({ { "t", ticksPerBar4 * 2 }, { "v", 0.0 } }) } } }));
        const auto after = projector.freezeFileFor (group);
        rep.check (group.isNotEmpty() && projector.isFrozen (group) && before.existsAsFile() && after.existsAsFile() && ! after.hasIdenticalContentTo (before),
                   "fade no volume do Kick dentro do grupo congelado: o grupo congela de novo, com o fade"_t);
        app.run ("mixer.setFrozen", args ({ { "track", group }, { "on", false } }));
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
