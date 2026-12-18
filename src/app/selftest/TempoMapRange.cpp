// Autoteste (25/12, leva 25): com a curva de andamento (120 BPM no compasso 1, 60 do 2 em diante), o trecho exportado
// e o take gravado no SONG seguem a curva. Antes os dois usavam o BPM do projeto: o compasso 2 saía com 2 s em vez
// de 4, e um take de 3 s ficava com o tamanho de 3 s a 120 BPM.

#include "SelfTestKit.h"
#include "ExportWait.h"
#include "../../record/RecordEngine.h"

namespace whynot::selftest
{

void runTempoMapRangeSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Curva de andamento no trecho exportado e no take gravado (25/12)"_t);

    // 4 compassos na música, uma nota no começo de cada um; 120 BPM no compasso 1, 60 do 2 em diante
    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    const auto synth = app.run ("channel.addSynth").value["channel"].toString();
    addNotes (app, synth, { noteVar (0, 0.25, 60, false) });

    for (int b = 0; b < 4; ++b)
        app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", b }, { "length", 1 }, { "unit", "bars" } }));

    app.run ("transport.setSongMode", args ({ { "on", true } }));
    const int bar = ticksPerBar4;
    const auto lane = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "tempo" }, { "param", "bpm" } }) } }))
                          .value["lane"].toString();
    auto point = [] (int t, double bpm) { return args ({ { "t", t }, { "value", bpm } }); };
    app.run ("automation.setPoints", args ({ { "lane", lane }, { "points", juce::Array<juce::var> { point (0, 120.0), point (bar - 1, 120.0),
                                                                                                    point (bar, 60.0) } } }));

    // o compasso 2 inteiro, a 60 BPM: 4 s
    const auto wav = ctx.work.getChildFile ("trecho-andamento.wav");
    const auto started = app.run ("project.exportWav", args ({ { "path", wav.getFullPathName() }, { "what", "song" }, { "background", true },
                                                               { "from", bar }, { "to", 2 * bar } }));
    const auto done = waitBackgroundExport (app, 120.0);
    const auto audio = readWav (wav);
    const double length = audio.valid ? audio.buffer.getNumSamples() / audio.sampleRate : 0.0;
    rep.check (started.ok && (bool) done["ok"] && std::abs (length - 4.0) < 0.01,
               "o compasso 2 a 60 BPM exportado tem "_t + juce::String (length, 3) + " s (esperado 4)");

    // o take: 3 s de áudio gravados do começo, com 10 ms de latência (480 amostras a 48 kHz)
    auto* rec = app.recorder();
    rep.check (rec != nullptr, "o app tem gravador"_t);

    if (rec == nullptr)
        return;

    constexpr double rate = 48000.0;
    rec->simulateDevice (rate, 128, 352);
    app.run ("record.setLatency", args ({ { "adjustMs", 0.0 } }));
    app.run ("record.setCountIn", args ({ { "bars", 0 } }));
    const auto voz = app.run ("mixer.addTrack", args ({ { "name", "Voz" } })).value["track"].toString();
    app.run ("record.arm", args ({ { "track", voz } }));
    app.run ("transport.record", args ({ { "on", true } }));
    app.run ("transport.play");

    juce::AudioBuffer<float> input (1, 3 * (int) rate);
    juce::Random random (25);

    for (int i = 0; i < input.getNumSamples(); ++i)
        input.setSample (0, i, (random.nextFloat() - 0.5f) * 0.02f);

    for (int pos = 0, n = 0; pos < input.getNumSamples(); pos += 512, ++n)
    {
        const float* ptrs[2] { input.getReadPointer (0, pos), nullptr };
        rec->input().pushInput (ptrs, 1, juce::jmin (512, input.getNumSamples() - pos), pos);

        if (n % 64 == 63)
            juce::Thread::sleep (1);   // o tempo real daria esse fôlego ao escritor
    }

    app.run ("transport.stop");
    app.run ("transport.record", args ({ { "on", false } }));

    const PlaylistItem* take = nullptr;

    for (auto& i : model.get().playlistItems)
        if (i.kind == "audio")
            take = &i;

    // 2 s no compasso 1 (3840 ticks) e 0,99 s a 60 BPM (950,4 ticks): 4790; a 120 BPM o mesmo take teria 5740
    const int expected = bar + (int) std::floor (0.99 * 960.0 + 1.0e-6);
    rep.check (take != nullptr && take->start == 0 && std::abs (take->length - expected) <= 1,
               "o take de 3 s no SONG segue a curva: "_t + juce::String (take != nullptr ? take->length : -1) + " ticks (esperado "
                   + juce::String (expected) + ")");
    app.run ("project.new");
}

} // namespace whynot::selftest
