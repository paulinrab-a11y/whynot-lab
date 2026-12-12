// Autoteste do release por nota (12/12; docs/fl-x-whynot-2026-12.md, seção 3):
// - a escala do CC 72: 0 = o do canal; 5 ms a 5 s vão e voltam com menos de 3 % de erro;
// - no sampler (808 que respeita a nota), a nota com release de 1,5 s segura a cauda depois de solta, e a do canal
//   (30 ms) some; no WAV exportado;
// - num synth o release fica guardado e não toca (o CC 72 mudaria o synth inteiro);
// - a op release do pianoroll.transform (um passo de desfazer), o .wnl ida e volta e a recusa fora da faixa.

#include "SelfTestKit.h"
#include "../../engine/Projector.h"
#include "../../model/NoteRelease.h"
#include "../../model/WnlFormat.h"

namespace whynot::selftest
{

namespace
{
    const Note* releaseNoteAt (const Project& p, const juce::String& ch, int start)
    {
        const auto* pat = p.currentPatternPtr();
        const auto* notes = pat != nullptr ? pat->notesFor (ch) : nullptr;

        if (notes != nullptr)
            for (auto& n : *notes)
                if (n.start == start)
                    return &n;

        return nullptr;
    }
}

void runNoteReleaseSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    rep.section ("Release por nota (12/12)"_t);

    bool scaleOk = noterelease::toController (0) == 0 && noterelease::fromController (0) < 0.0f
                   && noterelease::toController (5) == 1 && noterelease::toController (5000) == 127;

    for (int ms : { 5, 20, 80, 250, 600, 1500, 4000, 5000 })
        scaleOk = scaleOk && std::abs (noterelease::fromController (noterelease::toController (ms)) - ms) <= ms * 0.03f;

    rep.check (scaleOk, "CC 72: 0 = o do canal; 5 ms a 5 s vão e voltam com menos de 3 % de erro"_t);

    // um 808 longo (seno de 55 Hz, 3 s), num sampler que respeita o fim da nota
    const auto folder = ctx.work.getChildFile ("release-nota");
    folder.createDirectory();
    const auto sub = folder.getChildFile ("808.wav");
    {
        juce::AudioBuffer<float> b (1, 48000 * 3);

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 55.0 * i / 48000.0));

        sub.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (sub.createOutputStream().release());
        juce::WavAudioFormat wav;

        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    const auto ch = app.run ("channel.addSampler", args ({ { "path", sub.getFullPathName() }, { "name", "808" }, { "oneShot", false } })).value["channel"].toString();
    const auto synth = app.run ("channel.addSynth").value["channel"].toString();
    // tempo 1: o release do canal; tempo 5: 1,5 s (as duas notas duram meio tempo = 0,25 s)
    addNotes (app, ch, { juce::var (args ({ { "t", 0 }, { "len", 0.5 }, { "key", 60 } })),
                         juce::var (args ({ { "t", 4 }, { "len", 0.5 }, { "key", 60 }, { "release", 1500 } })) });
    addNotes (app, synth, { juce::var (args ({ { "t", 0 }, { "len", 1 }, { "key", 60 }, { "release", 1500 } })) });
    app.run ("channel.setMute", args ({ { "channel", synth }, { "on", true } }));

    const auto wavOut = folder.getChildFile ("release.wav");
    app.run ("project.exportWav", args ({ { "path", wavOut.getFullPathName() }, { "what", "pattern" } }));
    const auto audio = readWav (wavOut);
    auto level = [&] (double t0, double t1)
    {
        if (! audio.valid)
            return -200.0f;

        const int a = (int) (t0 * audio.sampleRate), e = juce::jmin (audio.buffer.getNumSamples(), (int) (t1 * audio.sampleRate));
        return e > a ? juce::Decibels::gainToDecibels (audio.buffer.getRMSLevel (0, a, e - a), -200.0f) : -200.0f;
    };
    // a nota acaba em 0,25 s (tempo 1) e em 2,25 s (tempo 5): o trecho de 0,2 a 0,5 s depois do fim
    const float held = level (0.10, 0.20), cut = level (0.45, 0.75), tail = level (2.45, 2.75);
    rep.check (held > -20.0f && cut < -60.0f && tail > -25.0f,
               "no sampler, depois de solta: a do canal some ("_t + juce::String (cut, 1) + " dB) e a de 1,5 s segura a cauda ("
                   + juce::String (tail, 1) + " dB; tocando, " + juce::String (held, 1) + " dB)");

    const auto& p = model.get();
    const auto* pat = p.currentPatternPtr();
    const auto* sc = p.findChannel (synth);
    const auto synthNotes = pat != nullptr && sc != nullptr ? Projector::notesFor (p, *pat, *sc, pat->lengthTicks()) : std::vector<Note>();
    const auto* stored = releaseNoteAt (p, synth, 0);
    rep.check (synthNotes.size() == 1 && synthNotes[0].release == 0 && stored != nullptr && stored->release == 1500,
               "no synth, o release fica guardado na nota mas não toca"_t);

    // a op do piano roll: todas as notas do 808 com 80 ms, um passo de desfazer; fora da faixa, recusa
    const auto set = app.run ("pianoroll.transform", args ({ { "channel", ch }, { "op", "release" }, { "ms", 80 } }));
    const auto* first = releaseNoteAt (model.get(), ch, 0);
    const int firstMs = first != nullptr ? first->release : -1;
    const auto refused = app.run ("pianoroll.transform", args ({ { "channel", ch }, { "op", "release" }, { "ms", 9000 } }));
    const auto json = wnl::toJson (model.get());
    Project back;
    const bool loaded = wnl::fromJson (json, back).wasOk();
    const auto* loadedNote = releaseNoteAt (back, ch, 4 * ticksPerBeat);
    const bool roundTrip = loaded && json == wnl::toJsonReference (model.get()) && loadedNote != nullptr && loadedNote->release == 80;
    app.run ("edit.undo");
    const auto* undone = releaseNoteAt (model.get(), ch, 4 * ticksPerBeat);
    rep.check (set.ok && firstMs == 80 && ! refused.ok && roundTrip && undone != nullptr && undone->release == 1500,
               "op release: as notas ficam com 80 ms, vai e volta no .wnl, 9000 ms é recusado ("_t + refused.error + "); um Ctrl+Z volta");
}

} // namespace whynot::selftest
