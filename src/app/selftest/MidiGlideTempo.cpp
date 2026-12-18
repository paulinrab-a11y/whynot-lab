// Autoteste (29/12, leva 29): o glide do 808 com a curva de andamento. O glide é em milissegundos e vira ticks para o
// pitch bend; a conta usava o BPM do projeto. Com o projeto em 120 e a curva em 60, um glide de 500 ms durava 1 s.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runMidiGlideTempoSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Glide com a curva de andamento (29/12)"_t);

    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    const auto bass = app.run ("channel.addSynth", args ({ { "preset", "3osc-sub" } })).value["channel"].toString();
    app.run ("channel.setMono", args ({ { "channel", bass }, { "on", true } }));
    app.run ("channel.setGlide", args ({ { "channel", bass }, { "ms", 500.0 } }));

    // Dó 2 e um slide para o Sol 2 no tempo 2 (2 s a 60 BPM); o glide acaba em 2,5 s (sem a curva, em 3 s)
    addNotes (app, bass, { noteVar (0, 2, 36, false), noteVar (2, 2, 43, true) });
    app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "length", 1 }, { "unit", "bars" } }));
    app.run ("transport.setSongMode", args ({ { "on", true } }));
    const auto lane = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "tempo" }, { "param", "bpm" } }) } }))
                          .value["lane"].toString();
    app.run ("automation.setPoints", args ({ { "lane", lane }, { "points", juce::Array<juce::var> { args ({ { "t", 0 }, { "value", 60.0 } }) } } }));

    const auto file = ctx.work.getChildFile ("glide-curva.mid");
    file.deleteFile();
    const auto exported = app.run ("project.exportMidi", args ({ { "path", file.getFullPathName() }, { "what", "song" } }));
    const auto* channel = model.get().findChannel (bass);
    const auto name = channel != nullptr ? channel->name : juce::String();

    // o primeiro pitch bend que chega ao Sol (16383, alcance de 7 st), em segundos
    juce::MidiFile midi;
    juce::FileInputStream in (file);
    double reached = -1.0;

    if (exported.ok && in.openedOk() && midi.readFrom (in))
    {
        midi.convertTimestampTicksToSeconds();

        for (int t = 1; t < midi.getNumTracks(); ++t)
        {
            bool mine = false;

            for (auto* e : *midi.getTrack (t))
                mine = mine || (e->message.isTextMetaEvent() && e->message.getTextFromTextMetaEvent() == name);

            if (mine)
                for (auto* e : *midi.getTrack (t))
                    if (reached < 0.0 && e->message.isPitchWheel() && e->message.getPitchWheelValue() == 16383)
                        reached = e->message.getTimeStamp();
        }
    }

    const double glide = reached - 2.0;
    rep.check (std::abs (glide - 0.5) < 0.05,
               "com a curva em 60, o glide de 500 ms chega ao Sol em "_t + juce::String (glide, 3) + " s"
                   + (exported.ok ? juce::String() : ": " + exported.error));

    app.run ("project.new");
}

} // namespace whynot::selftest
