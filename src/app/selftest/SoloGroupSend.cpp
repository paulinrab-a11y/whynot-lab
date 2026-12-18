// Autoteste (29/12, leva 29): o bus de reverb em solo com a voz que manda para ele dentro de um grupo. O solo deixava
// a voz tocar, mas calava o grupo; no motor a trilha cujo destino está mudo fica muda, e o envio dela sumia: silêncio.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runSoloGroupSendSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Solo do reverb com a voz num grupo (29/12)"_t);

    app.run ("project.new");
    const auto added = app.run ("channel.addSynth");
    const auto ch = added.value["channel"].toString();
    const auto voice = added.value["mixerTrack"].toString();
    addNotes (app, ch, { noteVar (0, 2, 60, false), noteVar (2, 2, 64, false) });
    const auto group = app.run ("mixer.group", args ({ { "tracks", juce::Array<juce::var> { voice } } })).value["track"].toString();
    const auto bus = app.run ("mixer.addTrack", args ({ { "name", "Reverb" } })).value["track"].toString();
    app.run ("mixer.setSend", args ({ { "track", voice }, { "to", bus }, { "db", -3.0 } }));
    app.run ("mixer.setSolo", args ({ { "track", bus }, { "on", true } }));

    const auto file = ctx.work.getChildFile ("solo-reverb-grupo.wav");
    file.deleteFile();
    app.run ("project.exportWav", args ({ { "path", file.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
    const auto out = readWav (file);

    rep.check (group.isNotEmpty() && bus.isNotEmpty() && out.valid && peakDb (out) > -40.0f,
               "o bus em solo toca a voz que manda para ele de dentro de um grupo: "_t + juce::String (out.valid ? peakDb (out) : -999.0f, 1) + " dBFS");

    app.run ("project.new");
}

} // namespace whynot::selftest
