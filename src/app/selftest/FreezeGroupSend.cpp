// Autoteste (29/12, leva 30): congelar o grupo de uma voz que manda para um bus de fora. Congelado, o motor nem
// monta as trilhas que entram no grupo: o envio da voz para o reverb sumia, e o grupo congelado soava diferente do
// vivo. O grupo nesse caso segue ao vivo, e a tela diz por quê.

#include "SelfTestKit.h"
#include "../../engine/Projector.h"

namespace whynot::selftest
{

void runFreezeGroupSendSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Grupo congelado com envio de dentro para fora (29/12)"_t);

    app.run ("project.new");
    const auto added = app.run ("channel.addSynth");
    const auto voice = added.value["mixerTrack"].toString();
    addNotes (app, added.value["channel"].toString(), { noteVar (0, 2, 60, false) });
    const auto group = app.run ("mixer.group", args ({ { "tracks", juce::Array<juce::var> { voice } } })).value["track"].toString();
    const auto bus = app.run ("mixer.addTrack", args ({ { "name", "Reverb" } })).value["track"].toString();
    const auto send = app.run ("mixer.setSend", args ({ { "track", voice }, { "to", bus }, { "db", -6.0 } }));
    app.run ("transport.setSongMode", args ({ { "on", true } }));

    auto& projector = app.getProjector();
    app.run ("mixer.setFrozen", args ({ { "track", group }, { "on", true } }));
    const auto problem = projector.freezeProblems()[group];

    rep.check (send.ok && group.isNotEmpty() && ! projector.isFrozen (group) && problem.contains ("bus de fora"),
               "o grupo com a voz mandando para o reverb segue ao vivo, e a tela diz por quê: "_t
                   + (problem.isEmpty() ? juce::String ("congelou, sem o envio da voz") : problem));

    app.run ("mixer.setFrozen", args ({ { "track", group }, { "on", false } }));
    app.run ("project.new");
}

} // namespace whynot::selftest
