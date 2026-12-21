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

    // (20/12, leva 42) O outro lado: congelar o próprio reverb, que recebe o envio da voz e a saída de um pad. O
    // render do congelamento só toca quem sai por ele: o envio da voz ficava de fora do som congelado.
    const auto pad = app.run ("channel.addSynth");
    addNotes (app, pad.value["channel"].toString(), { noteVar (2.5, 1, 67, false) });
    app.run ("mixer.setOutput", args ({ { "track", pad.value["mixerTrack"].toString() }, { "output", bus } }));
    app.run ("mixer.setFrozen", args ({ { "track", bus }, { "on", true } }));
    const auto busProblem = projector.freezeProblems()[bus];
    float busPeak = -200.0f;

    if (projector.isFrozen (bus))
    {
        std::unique_ptr<juce::AudioFormatReader> r (app.getEngine().getAudioFileFormatManager().readFormatManager.createReaderFor (projector.freezeFileFor (bus)));
        Audio a;

        if (r != nullptr)
        {
            a.buffer.setSize ((int) r->numChannels, (int) r->lengthInSamples);
            r->read (&a.buffer, 0, (int) r->lengthInSamples, 0, true, true);
            a.valid = true;
            a.sampleRate = r->sampleRate;
            busPeak = juce::Decibels::gainToDecibels (peakIn (a, 0.0, 0.2), -200.0f);   // só a voz toca aqui; o pad entra depois
        }
    }

    rep.check (projector.isFrozen (bus) ? busPeak > -60.0f : busProblem.contains ("envio"),
               "o reverb que recebe o envio da voz e a saída do pad: congelado, o envio entra no som; ou segue ao vivo e a tela diz por quê ("_t
                   + (projector.isFrozen (bus) ? "congelou, pico " + juce::String (busPeak, 1) + " dB" : "ao vivo: " + busProblem) + ")");

    app.run ("mixer.setFrozen", args ({ { "track", bus }, { "on", false } }));

    // (21/12, leva 43) Trilha sem nada entrando: o motor recusa em inglês ("has nothing to freeze"); a tela diz em português.
    const auto empty = app.run ("mixer.addTrack", args ({ { "name", "Vazia" } })).value["track"].toString();
    app.run ("mixer.setFrozen", args ({ { "track", empty }, { "on", true } }));
    const auto emptyProblem = projector.freezeProblems()[empty];
    rep.check (! projector.isFrozen (empty) && emptyProblem.contains ("congelar") && ! emptyProblem.contains ("freeze"),
               "a trilha vazia não congela, e a tela diz por quê em português: "_t + emptyProblem);

    app.run ("project.new");
}

} // namespace whynot::selftest
