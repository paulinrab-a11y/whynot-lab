// Autoteste da forma no pan (12/12; docs/fl-x-whynot-2026-12.md, seção 3, Scale levels e LFO na força/pan):
// - pianoroll.transform op velocity com lane pan: "up" leva 4 notas da esquerda (-100) para a direita (+100); a onda
//   alterna os lados; a força fica como estava; raia desconhecida é recusada; Ctrl+Z volta;
// - no render do sampler, a primeira nota sai na esquerda e a última na direita.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runPanShapeSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    rep.section ("Forma no pan: o LFO nas notas (12/12)"_t);

    const auto folder = ctx.work.getChildFile ("pan-forma");
    folder.createDirectory();
    const auto hit = folder.getChildFile ("hat.wav");
    {
        juce::AudioBuffer<float> b (1, 14400);   // ruído de 0,3 s
        juce::Random rng (5);

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, 0.5f * (rng.nextFloat() * 2.0f - 1.0f));

        hit.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (hit.createOutputStream().release());
        juce::WavAudioFormat wav;

        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    const auto ch = app.run ("channel.addSampler", args ({ { "path", hit.getFullPathName() }, { "name", "Hat" } })).value["channel"].toString();
    juce::Array<juce::var> four;

    for (int beat = 0; beat < 4; ++beat)
        four.add (juce::var (args ({ { "t", beat }, { "len", 1 }, { "key", 60 } })));   // força padrão, 100

    addNotes (app, ch, four);

    auto state = [&]
    {
        juce::String out;
        const auto* pat = model.get().currentPatternPtr();

        if (const auto* notes = pat != nullptr ? pat->notesFor (ch) : nullptr)
            for (auto& n : *notes)
                out << n.pan << "/" << n.velocity << " ";

        return out.trim();
    };
    auto shape = [&] (const char* s, const char* rate, double amount, const char* lane)
    {
        return app.run ("pianoroll.transform", args ({ { "channel", ch }, { "op", "velocity" }, { "shape", s }, { "rate", rate },
                                                       { "amount", amount }, { "lane", lane } }));
    };

    const auto up = shape ("up", "1/4", 1.0, "pan");
    const auto afterUp = state();
    const auto wave = shape ("wave", "1/2", 1.0, "pan");   // período de 2 tempos: direita, esquerda, direita, esquerda
    const auto afterWave = state();
    const auto bad = shape ("up", "1/4", 1.0, "volume");
    app.run ("edit.undo");
    const auto undone = state();
    rep.check (up.ok && afterUp == "-100/100 -33/100 33/100 100/100" && wave.ok && afterWave == "100/100 -100/100 100/100 -100/100" && ! bad.ok
                   && undone == afterUp,
               "pianoroll.transform com lane pan: subindo dá "_t + afterUp + "; a onda dá " + afterWave
                   + "; a força fica; raia desconhecida recusada; Ctrl+Z volta");

    // o som: a primeira nota (0 a 0,3 s) na esquerda, a última (1,5 a 1,8 s) na direita
    const auto wavOut = folder.getChildFile ("pan-forma.wav");
    app.run ("project.exportWav", args ({ { "path", wavOut.getFullPathName() }, { "what", "pattern" } }));
    const auto audio = readWav (wavOut);
    auto level = [&] (int channel, double t0, double t1)
    {
        if (! audio.valid || channel >= audio.buffer.getNumChannels())
            return -200.0f;

        const int a = (int) (t0 * audio.sampleRate), e = juce::jmin (audio.buffer.getNumSamples(), (int) (t1 * audio.sampleRate));
        return e > a ? juce::Decibels::gainToDecibels (audio.buffer.getRMSLevel (channel, a, e - a), -200.0f) : -200.0f;
    };
    const float l0 = level (0, 0.02, 0.25), r0 = level (1, 0.02, 0.25), l3 = level (0, 1.52, 1.75), r3 = level (1, 1.52, 1.75);
    rep.check (l0 > -40.0f && r3 > -40.0f && l0 - r0 > 30.0f && r3 - l3 > 30.0f,
               "no render, a primeira nota sai na esquerda ("_t + juce::String (l0, 1) + " contra " + juce::String (r0, 1)
                   + " dB) e a última na direita (" + juce::String (r3, 1) + " contra " + juce::String (l3, 1) + " dB)");
}

} // namespace whynot::selftest
