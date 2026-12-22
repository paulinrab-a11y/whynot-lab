// Autoteste (31/12, leva 38): cortar um áudio na playlist com a curva de andamento. O motor põe o bloco pelo mapa de
// tempo, mas o corte contava os segundos do arquivo pelo BPM do projeto: com o projeto em 120 e a curva em 60, o
// pedaço da direita começava no segundo 4 do arquivo em vez do 8, e a voz repetia 4 s (e os últimos 4 s sumiam).

#include "SelfTestKit.h"
#include "../../model/PlaylistEdit.h"

namespace whynot::selftest
{

namespace
{
    constexpr double rate = 48000.0;
    constexpr double fileSeconds = 16.0;

    // o volume do arquivo sobe reto de 0,05 a 0,25: o pico num ponto diz de que segundo do arquivo o som veio
    double levelAt (double fileSecond)   { return 0.05 + 0.2 * fileSecond / fileSeconds; }

    bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& b);

    bool writeRamp (const juce::File& f)
    {
        juce::AudioBuffer<float> b (1, (int) (fileSeconds * rate));

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, (float) (levelAt (i / rate) * std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / rate)));

        return writeWav (f, b);
    }

    bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& b)
    {
        f.getParentDirectory().createDirectory();
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (f.createOutputStream().release());

        if (stream == nullptr)
            return false;

        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                .withSampleRate (rate)
                                                .withNumChannels (1)
                                                .withBitsPerSample (32)
                                                .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        return w != nullptr && w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
}

void runTempoSplitSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto work = ctx.work.getChildFile ("corte-curva");

    rep.section ("Cortar áudio com a curva de andamento (31/12)"_t);

    // projeto a 120, curva em 60 do começo ao fim: um compasso 4/4 dura 4 s
    const auto voice = work.getChildFile ("voz-rampa.wav");
    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    app.run ("transport.setSongMode", args ({ { "on", true } }));
    const auto lane = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "tempo" }, { "param", "bpm" } }) } }))
                          .value["lane"].toString();
    app.run ("automation.setPoints", args ({ { "lane", lane }, { "points", juce::Array<juce::var> { args ({ { "t", 0 }, { "value", 60.0 } }) } } }));
    const bool wrote = writeRamp (voice);
    const auto added = app.run ("playlist.addItem", args ({ { "kind", "audio" }, { "path", voice.getFullPathName() }, { "track", 1 }, { "start", 0 } }));
    const auto left = added.value["item"].toString();

    // a ferramenta Cortar no compasso 3 (tick de 2 compassos): a 60 BPM, 8 s do começo da música e do arquivo
    const auto split = app.run ("playlist.splitItem", args ({ { "item", left }, { "at", 2 }, { "unit", "bars" } }));
    const auto* right = model.get().findItem (split.value["right"].toString());
    const double offset = right != nullptr ? right->offsetSeconds : -1.0;
    rep.check (wrote && added.ok && split.ok && std::abs (offset - 8.0) < 0.001,
               "o pedaço da direita continua do segundo 8 do arquivo, onde o motor põe o corte ("_t + juce::String (offset, 3)
                   + " s; pelo BPM do projeto saía 4)");

    // (21/12, leva 44) o fade cabe no bloco que o motor toca: o pedaço da esquerda (2 compassos) dura 8 s a 60 BPM.
    // Pelo BPM do projeto ele durava 4, e o fade de 6 s encolhia para 4
    app.run ("audio.setFades", args ({ { "item", left }, { "out", 6.0 } }));
    const auto* leftItem = model.get().findItem (left);
    const double fade = leftItem != nullptr ? leftItem->fadeOut : -1.0;
    rep.check (std::abs (fade - 6.0) < 0.001, "o fade de saída de 6 s no bloco de 8 s (a 60 BPM) fica com 6 s ("_t + juce::String (fade, 3)
                                                 + " s; pelo BPM do projeto saía 4)");
    app.run ("audio.setFades", args ({ { "item", left }, { "out", 0.0 } }));   // o render abaixo mede o nível sem fade

    // de ouvido: aos 10 s da música toca o segundo 10 do arquivo (com o erro, o 6)
    const auto wav = work.getChildFile ("corte.wav");
    app.run ("project.exportWav", args ({ { "path", wav.getFullPathName() }, { "what", "song" } }));
    const auto mix = readWav (wav);
    const float level = peakIn (mix, 9.9, 10.1);
    const float gain = peakIn (mix, 2.9, 3.1) / (float) levelAt (3.0);   // o caminho até o master (o pan, o fader)
    const double heard = (level / juce::jmax (1.0e-6f, gain) - 0.05) / 0.2 * fileSeconds;
    rep.check (mix.valid && std::abs (heard - 10.0) < 0.5,
               "na música, aos 10 s toca o segundo "_t + juce::String (heard, 2) + " do arquivo (esperado 10)");

    // (21/12, leva 45) picotar por ataque com a mesma curva (60, projeto em 120): estalos nos segundos 1, 3 e 5 do
    // arquivo caem nos ticks de 1, 3 e 5 s da música (960, 2880, 4800). Pelo BPM do projeto caíam no dobro.
    {
        juce::AudioBuffer<float> b (1, (int) (8.0 * rate));
        b.clear();

        for (double at : { 1.0, 3.0, 5.0 })
            for (int i = 0; i < 2400; ++i)
                b.setSample (0, (int) (at * rate) + i, 0.8f * std::exp (-(float) i / 300.0f) * (i % 2 == 0 ? 1.0f : -1.0f));

        const auto clicks = work.getChildFile ("estalos.wav");
        const bool wroteClicks = writeWav (clicks, b);
        const auto clip = app.run ("playlist.addItem", args ({ { "kind", "audio" }, { "path", clicks.getFullPathName() }, { "track", 3 }, { "start", 0 } }));
        const auto chop = app.run ("playlist.chopItem", args ({ { "item", clip.value["item"].toString() } }));
        juce::StringArray starts;
        int hits = 0;

        for (const auto& id : *chop.value["items"].getArray())
            if (const auto* piece = model.get().findItem (id.toString()))
            {
                starts.add (juce::String (piece->start));

                for (int want : { 960, 2880, 4800 })
                    hits += std::abs (piece->start - want) <= ticksPerStep / 2 ? 1 : 0;
            }

        rep.check (wroteClicks && chop.ok && hits == 3, "picotar por ataque com a curva em 60: os cortes nos ticks de 1, 3 e 5 s (960, 2880, 4800): "_t
                                                            + starts.joinIntoString (", "));
    }

    // e o crossfade automático: dois áudios na raia 4, com 1 compasso de sobra (4 s a 60 BPM; pelo BPM do projeto, 2)
    {
        const auto a1 = app.run ("playlist.addItem", args ({ { "kind", "audio" }, { "path", voice.getFullPathName() }, { "track", 4 },
                                                             { "start", 0 }, { "length", 2 * ticksPerBar4 } }));
        const auto a2 = app.run ("playlist.addItem", args ({ { "kind", "audio" }, { "path", voice.getFullPathName() }, { "track", 4 },
                                                             { "start", ticksPerBar4 }, { "length", 2 * ticksPerBar4 } }));
        const auto& q = model.get();
        const auto* first = q.findItem (a1.value["item"].toString());
        const auto* second = q.findItem (a2.value["item"].toString());
        const double out = first != nullptr ? playlistedit::autoCrossfade (q, *first).out : -1.0;
        const double in = second != nullptr ? playlistedit::autoCrossfade (q, *second).in : -1.0;
        const auto all = playlistedit::autoCrossfades (q);
        double outAll = -1.0;

        for (size_t k = 0; k < q.playlistItems.size(); ++k)
            if (first != nullptr && q.playlistItems[k].id == first->id)
                outAll = all[k].out;

        rep.check (std::abs (out - 4.0) < 0.001 && std::abs (in - 4.0) < 0.001 && std::abs (outAll - 4.0) < 0.001,
                   "crossfade com a curva em 60: a sobra de 1 compasso dura 4 s ("_t + juce::String (out, 3) + " e " + juce::String (in, 3)
                       + " s; os blocos de uma vez: " + juce::String (outAll, 3) + ")");
    }
}

} // namespace whynot::selftest
