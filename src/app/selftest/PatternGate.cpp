// Autoteste do gate de passos (21/12; docs/fl-x-whynot-2026-12.md, Transporter):
// - tempo: um tom contínuo a 120 BPM, padrão "Um sim, um não" em 1/16: os passos ligados soam, os desligados calam; o
//   padrão 3-3-2 abre nos passos certos; parado, o som passa; sem estalo na troca (a medida do zíper);
// - transiente: rajadas no sidechain abrem um pad contínuo pela "Duração" e só ela; sem sidechain, o próprio som dispara;
// - pelo app: o insert entra pelo mixer.addInsert com o preset e o render do SONG sai em passos.

#include "SelfTestKit.h"
#include "../../dsp/FxCatalog.h"
#include "../../dsp/Rhythm.h"

namespace whynot::selftest
{

namespace
{
    using PG = dsp::PatternGateProcessor;
    constexpr double pgRate = 48000.0;
    constexpr int pgStep = 6000;   // 1/16 a 120 BPM

    float tone (int i) noexcept   { return 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 110.0 * i / pgRate); }

    /** Roda o gate por `total` amostras em blocos de 512; devolve o lado esquerdo. */
    std::vector<float> runGate (std::initializer_list<std::pair<int, float>> params, int total, bool playing,
                                const std::vector<float>* side = nullptr)
    {
        auto proc = dsp::createProcessor ("patterngate");
        proc->prepare (pgRate, 512);
        const auto values = dsp::presetValues (proc->info());

        for (size_t i = 0; i < values.size(); ++i)
            proc->setParam ((int) i, values[i]);

        proc->setParam (PG::bpm, 120.0f);

        for (auto [id, v] : params)
            proc->setParam (id, v);

        proc->reset();
        std::vector<float> left ((size_t) total), right ((size_t) total);

        for (int i = 0; i < total; ++i)
            left[(size_t) i] = right[(size_t) i] = tone (i);

        double seconds = 0.0;

        for (int start = 0; start < total; start += 512)
        {
            const int n = juce::jmin (512, total - start);
            proc->setTransport (seconds, playing);
            dsp::AudioBlock block { left.data() + start, right.data() + start, n };

            if (side != nullptr)
            {
                block.sideLeft = side->data() + start;
                block.sideRight = side->data() + start;
            }

            proc->process (block);
            seconds += n / pgRate;
        }

        return left;
    }

    /** O pico de |x| de `from` a `to`. */
    float peakOf (const std::vector<float>& x, int from, int to)
    {
        float p = 0.0f;

        for (int i = juce::jmax (0, from); i < juce::jmin ((int) x.size(), to); ++i)
            p = juce::jmax (p, std::abs (x[(size_t) i]));

        return p;
    }

    /** A maior diferença entre amostras seguidas sobre a de um seno limpo de 110 Hz com pico 0,5 (a medida do zíper). */
    double zipperOf (const std::vector<float>& x)
    {
        float d = 0.0f;

        for (size_t i = 1; i < x.size(); ++i)
            d = juce::jmax (d, std::abs (x[i] - x[i - 1]));

        return d / (0.5 * 2.0 * juce::MathConstants<double>::pi * 110.0 / pgRate);
    }
}

void runPatternGateSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    rep.section ("Gate de passos: padrão na grade ou aberto por ataque (21/12)"_t);

    // tempo: "Um sim, um não" em 1/16, aberto 60% do passo
    {
        const auto out = runGate ({ { PG::pattern, 1.0f }, { PG::step, 1.0f }, { PG::open, 60.0f } }, 16 * pgStep, true);
        float onWorst = 1.0f, offWorst = 0.0f;

        for (int s = 0; s < 16; ++s)
        {
            const int at = s * pgStep;

            if (s % 2 == 0)
                onWorst = juce::jmin (onWorst, peakOf (out, at + 600, at + 3000));   // depois do ataque, antes de fechar
            else
                offWorst = juce::jmax (offWorst, peakOf (out, at + 3000, at + pgStep));   // 112 ms depois de fechar: 7 vezes a soltura
        }

        const double z = zipperOf (out);
        rep.check (onWorst > 0.48f && offWorst < 0.002f && z < 6.0,
                   "tempo, um sim um não em 1/16: os ligados soam (pico "_t + juce::String (onWorst, 3) + "), os desligados calam ("
                       + juce::String (offWorst, 4) + "), troca sem estalo (" + juce::String (z, 2) + ", ataque de 2 ms)");
    }

    // 3-3-2: os passos 0, 3, 6, 8, 11, 14 abrem
    {
        const auto out = runGate ({ { PG::pattern, 3.0f } }, 16 * pgStep, true);
        juce::String got;

        for (int s = 0; s < 16; ++s)
            got << (peakOf (out, s * pgStep + 600, s * pgStep + 3000) > 0.4f ? "x" : ".");

        const auto stopped = runGate ({ { PG::pattern, 1.0f } }, 4 * pgStep, false);
        rep.check (got == "x..x..x.x..x..x." && got == PG::patternSteps (3) && peakOf (stopped, pgStep + 1500, 2 * pgStep) > 0.49f,
                   "3-3-2 abre nos passos "_t + got + "; parado, o som passa");
    }

    // transiente do sidechain: rajadas de 5 ms a cada 0,5 s abrem o tom por 150 ms
    {
        const int total = (int) (2.0 * pgRate);
        std::vector<float> side ((size_t) total, 0.0f);

        for (int k = 0; k < 4; ++k)
            for (int i = 0; i < 240; ++i)
                side[(size_t) (k * 24000 + 2400 + i)] = (i % 2 == 0 ? 0.8f : -0.8f);

        const auto out = runGate ({ { PG::trigger, 2.0f }, { PG::length, 150.0f }, { PG::release, 10.0f } }, total, false, &side);
        const auto alone = runGate ({ { PG::trigger, 2.0f } }, total, false);
        float openWorst = 1.0f, closedWorst = 0.0f;

        for (int k = 0; k < 4; ++k)
        {
            const int hit = k * 24000 + 2400;
            openWorst = juce::jmin (openWorst, peakOf (out, hit + 480, hit + 6720));            // 10 a 140 ms depois
            closedWorst = juce::jmax (closedWorst, peakOf (out, hit + 12000, hit + 21000));    // 250 a 440 ms depois (10 vezes a soltura)
        }

        // sem sidechain ligado, quem dispara é o próprio som: o tom abre no começo (o ataque dele) e fecha depois da Duração
        rep.check (openWorst > 0.48f && closedWorst < 0.002f && peakOf (alone, 480, 6720) > 0.48f && peakOf (alone, 12000, total) < 0.002f,
                   "o kick do sidechain abre o tom por 150 ms (pico "_t + juce::String (openWorst, 3) + ") e fecha depois ("
                       + juce::String (closedWorst, 4) + "); sem sidechain, o ataque do próprio tom abre uma vez e fecha");
    }

    // pelo app: insert com o preset, render do SONG
    {
        app.run ("project.new");
        app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
        app.run ("transport.setSongMode", args ({ { "on", true } }));
        const auto file = ctx.work.getChildFile ("gate-passos.wav");
        {
            juce::AudioBuffer<float> b (1, (int) (4.5 * pgRate));

            for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample (0, i, tone (i));

            file.deleteFile();
            std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
            juce::WavAudioFormat wav;
            auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (pgRate).withNumChannels (1).withBitsPerSample (24));
            if (w != nullptr) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }

        const auto added = app.run ("playlist.addItem", args ({ { "path", file.getFullPathName() }, { "track", 1 }, { "start", 0 },
                                                                { "length", 2 }, { "unit", "bars" } }));
        const auto* ch = model.get().findChannel (added.value["ref"].toString());
        const auto res = app.run ("mixer.addInsert", args ({ { "track", ch != nullptr ? ch->output : juce::String() }, { "type", "patterngate" },
                                                             { "preset", "808-chop" } }));
        const auto out = ctx.work.getChildFile ("gate-passos-render.wav");
        app.run ("project.exportWav", args ({ { "path", out.getFullPathName() }, { "what", "song" } }));
        const auto audio = readWav (out);
        float onPeak = 0.0f, offPeak = 0.0f;

        if (audio.valid && audio.buffer.getNumSamples() > 8 * 12000)
        {
            std::vector<float> l (audio.buffer.getReadPointer (0), audio.buffer.getReadPointer (0) + audio.buffer.getNumSamples());

            for (int e = 1; e < 7; ++e)   // colcheias (12000 amostras): as pares soam, as ímpares calam
                (e % 2 == 0 ? onPeak : offPeak) = juce::jmax (e % 2 == 0 ? onPeak : offPeak,
                                                              peakOf (l, e * 12000 + (e % 2 == 0 ? 1000 : 11000), e * 12000 + (e % 2 == 0 ? 8000 : 12000)));
        }

        rep.check (res.ok && audio.valid && onPeak > 0.2f && offPeak < 0.01f,
                   "pelo app, o preset 808 picotado: colcheias que soam (pico "_t + juce::String (onPeak, 3) + ") e que calam ("
                       + juce::String (offPeak, 4) + ")" + (res.ok ? juce::String() : " " + res.error));
        app.run ("project.new");
    }
}

} // namespace whynot::selftest
