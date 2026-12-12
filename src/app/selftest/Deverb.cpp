// Autoteste do deverb por bloco (12/12; docs/fl-x-whynot-2026-12.md, seção 3):
// - "voz" de rajadas de 60 ms a cada 0,5 s, com a cauda de um quarto (T60 0,6 s): o vão entre as rajadas cai pelo menos
//   8 dB e a rajada muda menos de 3 dB;
// - o "som de água" (ruído musical) medido pelo LKR, o log da razão da curtose do espectro nos vãos (depois/antes;
//   0 = nada de novo): o padrão fica abaixo de 0,35, e o jeito antigo (piso de -20 dB, sem alisar entre as faixas, força
//   80) passa de 0,6, para provar que o indicador pega a água (leva 18);
// - sem eco nenhum (só as rajadas), a rajada muda menos de 3 dB e o silêncio continua silêncio;
// - audio.deverb num bloco: grava o WAV "_sem-eco" ao lado, o bloco toca ele, o original fica igual; Ctrl+Z volta;
//   força fora da faixa é recusada sem mexer em nada.

#include "SelfTestKit.h"
#include "../../dsp/Deverb.h"

namespace whynot::selftest
{

namespace
{
    constexpr double deverbRate = 48000.0;
    constexpr int bursts = 6, period = 24000, burstLength = 2880;   // a cada 0,5 s, 60 ms

    juce::AudioBuffer<float> roomVoice (bool withRoom)
    {
        juce::AudioBuffer<float> b (1, bursts * period);
        b.clear();
        juce::Random rng (11);

        for (int k = 0; k < bursts; ++k)
            for (int i = 0; i < period; ++i)
            {
                const int at = k * period + i;
                const float dry = i < burstLength ? 0.4f * (rng.nextFloat() * 2.0f - 1.0f) : 0.0f;
                // a cauda do quarto: começa junto com a rajada e cai 60 dB em 0,6 s (barulho sem relação com a rajada)
                const float wet = withRoom ? 0.25f * (rng.nextFloat() * 2.0f - 1.0f) * (float) std::exp (-6.9 * i / (0.6 * deverbRate)) : 0.0f;
                b.setSample (0, at, dry + wet);
            }

        return b;
    }

    // a energia média das rajadas (10 a 55 ms) e dos vãos (de 210 a 480 ms depois do começo), da 2ª rajada em diante
    void measure (const juce::AudioBuffer<float>& b, float& burstDb, float& gapDb)
    {
        double burst = 0.0, gap = 0.0;
        int nb = 0, ng = 0;

        for (int k = 1; k < bursts; ++k)
            for (int i = 0; i < period; ++i)
            {
                const double v = juce::square ((double) b.getSample (0, k * period + i));

                if (i >= 480 && i < 2640) { burst += v; ++nb; }
                else if (i >= 10080 && i < 23040) { gap += v; ++ng; }
            }

        burstDb = (float) (10.0 * std::log10 (burst / nb + 1.0e-20));
        gapDb = (float) (10.0 * std::log10 (gap / ng + 1.0e-20));
    }

    // a curtose do espectro nos vãos: quadros de 2048 (a resolução do deverb), cada quadro dividido pela média dele (a
    // cauda caindo não conta), faixas de 300 Hz a 8 kHz; ruído liso dá 2, faixas isoladas piscando sobem
    double gapKurtosis (const juce::AudioBuffer<float>& b)
    {
        constexpr int order = 11, size = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> frame ((size_t) size * 2);
        double sum = 0.0;
        int count = 0;

        for (int k = 1; k < bursts; ++k)
            for (int from = 6000; from + size <= 22000; from += 512)
            {
                std::fill (frame.begin(), frame.end(), 0.0f);

                for (int i = 0; i < size; ++i)
                    frame[(size_t) i] = b.getSample (0, k * period + from + i)
                                        * (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / (size - 1)));

                fft.performFrequencyOnlyForwardTransform (frame.data());
                double mean = 0.0;

                for (int bin = 13; bin < 342; ++bin)
                    mean += juce::square ((double) frame[(size_t) bin]);

                mean /= 329.0;

                if (mean < 1.0e-14)
                    continue;

                for (int bin = 13; bin < 342; ++bin)
                {
                    sum += juce::square (juce::square ((double) frame[(size_t) bin]) / mean);
                    ++count;
                }
            }

        return count > 0 ? sum / count : 0.0;
    }
}

void runDeverbSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    rep.section ("Deverb: tirar o eco do quarto do bloco (12/12)"_t);

    auto room = roomVoice (true);
    const double kurtosisBefore = gapKurtosis (room);
    auto oldWay = room, loudest = room;   // cópias da voz com eco, antes de processar
    float burstBefore = 0.0f, gapBefore = 0.0f, burstAfter = 0.0f, gapAfter = 0.0f;
    measure (room, burstBefore, gapBefore);
    dsp::deverb::process (room.getWritePointer (0), room.getNumSamples(), deverbRate);
    measure (room, burstAfter, gapAfter);
    dsp::deverb::process (oldWay.getWritePointer (0), oldWay.getNumSamples(), deverbRate, 0.6, 0.8, { -20.0, 1 });
    const double lkr = std::log (gapKurtosis (room) / kurtosisBefore), oldLkr = std::log (gapKurtosis (oldWay) / kurtosisBefore);
    dsp::deverb::process (loudest.getWritePointer (0), loudest.getNumSamples(), deverbRate, 0.6, 1.0);
    const double fullLkr = std::log (gapKurtosis (loudest) / kurtosisBefore);
    rep.check (lkr < 0.35 && fullLkr < 0.35 && oldLkr > 0.6,
               "som de água (LKR nos vãos; 0 = nada de novo): "_t + juce::String (lkr, 2) + " no padrão, " + juce::String (fullLkr, 2)
                   + " na força toda; o jeito antigo (piso de -20 dB, sem alisar entre faixas) dava " + juce::String (oldLkr, 2));
    rep.check (gapAfter < gapBefore - 8.0f && std::abs (burstAfter - burstBefore) < 3.0f,
               "voz com eco de quarto (0,6 s): o vão entre as frases vai de "_t + juce::String (gapBefore, 1) + " para "
                   + juce::String (gapAfter, 1) + " dB; a frase muda " + juce::String (burstAfter - burstBefore, 1) + " dB");

    auto dry = roomVoice (false);
    float dryBurst = 0.0f, dryGap = 0.0f, dryBurstAfter = 0.0f, dryGapAfter = 0.0f;
    measure (dry, dryBurst, dryGap);
    dsp::deverb::process (dry.getWritePointer (0), dry.getNumSamples(), deverbRate);
    measure (dry, dryBurstAfter, dryGapAfter);
    rep.check (std::abs (dryBurstAfter - dryBurst) < 3.0f && dryGapAfter < -100.0f,
               "voz sem eco: a frase muda "_t + juce::String (dryBurstAfter - dryBurst, 1) + " dB e o silêncio fica em "
                   + juce::String (dryGapAfter, 1) + " dB");

    // o comando num bloco da playlist (WAV de 16 bits, como a voz gravada)
    const auto folder = ctx.work.getChildFile ("deverb");
    folder.createDirectory();
    const auto voice = folder.getChildFile ("voz-quarto.wav");
    {
        const auto b = roomVoice (true);
        voice.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (voice.createOutputStream().release());
        juce::WavAudioFormat wav;

        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (deverbRate).withNumChannels (1).withBitsPerSample (16)))
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    app.run ("project.new");
    app.run ("transport.setSongMode", args ({ { "on", true } }));
    const auto item = app.run ("playlist.addItem", args ({ { "kind", "audio" }, { "path", voice.getFullPathName() }, { "track", 1 }, { "start", 0 } }))
                          .value["item"].toString();
    const auto originalBytes = voice.getSize();
    const auto refused = app.run ("audio.deverb", args ({ { "item", item }, { "amount", 150 } }));
    const auto* untouched = model.get().findItem (item);
    const bool refusedClean = ! refused.ok && untouched != nullptr && untouched->file.isEmpty();
    const auto done = app.run ("audio.deverb", args ({ { "item", item } }));
    const auto* it = model.get().findItem (item);
    const auto playedPath = it != nullptr ? it->file : juce::String();
    const auto played = playedPath.isNotEmpty() ? readWav (juce::File (playedPath)) : Audio();
    float playedBurst = 0.0f, playedGap = 0.0f;

    if (played.valid)
        measure (played.buffer, playedBurst, playedGap);

    rep.check (done.ok && playedPath.endsWith ("voz-quarto_sem-eco.wav") && played.valid && playedGap < gapBefore - 8.0f
                   && voice.getSize() == originalBytes && refusedClean,
               "audio.deverb: o bloco toca o WAV _sem-eco ao lado (vão em "_t + juce::String (playedGap, 1) + " dB, "
                   + juce::String ((double) done.value["reductionDb"], 1) + " dB no arquivo); o original fica igual; força 150 é recusada ("
                   + refused.error + ")");

    app.run ("edit.undo");
    const auto* back = model.get().findItem (item);
    rep.check (back != nullptr && back->file.isEmpty(), "Ctrl+Z volta ao original"_t);
}

} // namespace whynot::selftest
