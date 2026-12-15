// Autoteste de zíper e estalo (21/12): o parâmetro movido por um controlador ou por uma forma não pode dar degrau no
// som. A medida: num seno grave (110 Hz), a maior diferença entre duas amostras seguidas, dividida pelo que um seno limpo
// do mesmo pico teria (pico · 2π · f / taxa). Seno limpo dá perto de 1; um degrau de volume dá dezenas.
// - a própria medida pega um degrau de 12 dB (o controle negativo);
// - controlador de pico (o próprio som, que sobe e desce) e controlador de fórmula (frac(t): o valor pula de 1 a 0 a
//   cada tempo) no ganho do Estéreo, de -18 a 0 dB;
// - filtro que segue no mesmo seno que sobe e desce;
// - forma no pan nas notas de um sampler (seno com entrada e saída de 10 ms).
// Tudo no WAV exportado, contra o limite zipperLimit.

#include "SelfTestKit.h"

namespace whynot::selftest
{

namespace
{
    constexpr double zRate = 48000.0, zHz = 110.0;
    constexpr double zipperLimit = 1.6;   // seno limpo: ~1,0 a 1,1; a menor rampa audível de volume passa de 2

    // nível que sobe e desce a cada meio segundo, com rampas de 30 ms (o som que entra não tem estalo)
    float swell (double t, float low, float high)
    {
        const double phase = std::fmod (t, 1.0);
        const double ramp = 0.03;
        double x = phase < 0.5 ? 1.0 : 0.0;

        if (phase < ramp)                          x = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * phase / ramp);
        else if (phase >= 0.5 && phase < 0.5 + ramp) x = 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * (phase - 0.5) / ramp);

        return (float) (low + (high - low) * x);
    }

    bool writeTone (const juce::File& f, double seconds, std::function<float (double)> level, double fadeMs = 0.0)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * zRate));

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / zRate;
            float fade = 1.0f;

            if (fadeMs > 0.0)
                fade = (float) juce::jmin (1.0, t * 1000.0 / fadeMs, (seconds - t) * 1000.0 / fadeMs);

            b.setSample (0, i, fade * level (t) * (float) std::sin (2.0 * juce::MathConstants<double>::pi * zHz * t));
        }

        f.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (f.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (zRate).withNumChannels (1).withBitsPerSample (24));
        return w != nullptr && w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    /** A maior diferença entre amostras seguidas sobre a de um seno limpo de 110 Hz com o mesmo pico, de `from` a `to`. */
    double zipper (const juce::AudioBuffer<float>& b, double rate, double from, double to)
    {
        const int a = juce::jmax (1, (int) (from * rate)), e = juce::jmin (b.getNumSamples(), (int) (to * rate));
        double worst = 0.0;

        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            const float* x = b.getReadPointer (ch);
            float peak = 0.0f, diff = 0.0f;

            for (int i = a; i < e; ++i)
            {
                peak = juce::jmax (peak, std::abs (x[i]));
                diff = juce::jmax (diff, std::abs (x[i] - x[i - 1]));
            }

            if (peak > 1.0e-4f)
                worst = juce::jmax (worst, diff / (peak * 2.0 * juce::MathConstants<double>::pi * zHz / rate));
        }

        return worst;
    }
}

void runZipperCheckSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    rep.section ("Zíper e estalo: o parâmetro movido não dá degrau (21/12)"_t);
    const auto folder = ctx.work.getChildFile ("ziper");
    folder.createDirectory();

    // o controle negativo: a medida vê um degrau de 12 dB e não vê o seno limpo
    {
        juce::AudioBuffer<float> clean (1, 48000), step (1, 48000);

        for (int i = 0; i < 48000; ++i)
        {
            const float s = 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * zHz * i / zRate);
            clean.setSample (0, i, s);
            step.setSample (0, i, i < 24109 ? s : s * 0.25f);   // 24109: no pico do seno (no zero o degrau não aparece)
        }

        const double c = zipper (clean, zRate, 0.1, 0.9), s = zipper (step, zRate, 0.1, 0.9);
        rep.check (c < zipperLimit && s > 3.0 * zipperLimit,
                   "a medida: seno limpo "_t + juce::String (c, 2) + ", com um degrau de 12 dB " + juce::String (s, 1) + " (limite "
                       + juce::String (zipperLimit, 1) + ")");
    }

    // uma trilha com o som e os efeitos; devolve a medida no render inteiro (sem as bordas)
    auto run = [&] (const juce::String& name, std::function<float (double)> level,
                    std::function<juce::String (const juce::String& mx)> setup, juce::String& error)
    {
        app.run ("project.new");
        app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
        app.run ("transport.setSongMode", args ({ { "on", true } }));
        const auto source = folder.getChildFile (name + "-in.wav");
        writeTone (source, 4.2, std::move (level));
        const auto added = app.run ("playlist.addItem", args ({ { "path", source.getFullPathName() }, { "track", 1 }, { "start", 0 },
                                                                { "length", 2 }, { "unit", "bars" } }));
        const auto* ch = model.get().findChannel (added.value["ref"].toString());
        error = setup (ch != nullptr ? ch->output : juce::String());
        const auto out = folder.getChildFile (name + ".wav");
        app.run ("project.exportWav", args ({ { "path", out.getFullPathName() }, { "what", "song" } }));
        const auto audio = readWav (out);
        return audio.valid ? zipper (audio.buffer, audio.sampleRate, 0.05, 3.9) : 999.0;
    };

    auto controller = [&] (const char* type, const char* formula)
    {
        return [&app, type, formula] (const juce::String& mx) -> juce::String
        {
            const auto ctl = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", type } })).value["insert"].toString();
            const auto stereo = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "stereo" } })).value["insert"].toString();

            if (formula != nullptr)
                app.run ("mixer.setFormula", args ({ { "track", mx }, { "insert", ctl }, { "formula", formula } }));

            const auto linked = app.run ("mixer.linkController", args ({ { "track", mx }, { "controller", ctl }, { "insert", stereo },
                                                                         { "param", "gain" }, { "min", -18 }, { "max", 0 } }));
            return linked.ok ? juce::String() : linked.error;
        };
    };

    juce::String e1, e2, e3;
    const double peak = run ("pico", [] (double t) { return swell (t, 0.03f, 0.5f); }, controller ("peak", nullptr), e1);
    const double formula = run ("formula", [] (double) { return 0.4f; }, controller ("formula", "frac(t)"), e2);
    const double envfilter = run ("segue", [] (double t) { return swell (t, 0.03f, 0.5f); }, [&app] (const juce::String& mx) -> juce::String
    {
        const auto fx = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "envfilter" } }));
        auto params = new juce::DynamicObject();
        params->setProperty ("base", 60);
        params->setProperty ("depth", 6);
        app.run ("mixer.setInsertParam", args ({ { "track", mx }, { "insert", fx.value["insert"] }, { "params", juce::var (params) } }));
        return fx.ok ? juce::String() : fx.error;
    }, e3);

    rep.check (e1.isEmpty() && e2.isEmpty() && e3.isEmpty() && peak < zipperLimit && formula < zipperLimit && envfilter < zipperLimit,
               "sem zíper no render: pico no ganho "_t + juce::String (peak, 2) + ", fórmula frac(t) no ganho " + juce::String (formula, 2)
                   + ", filtro que segue " + juce::String (envfilter, 2) + " (limite " + juce::String (zipperLimit, 1) + ")"
                   + (e1 + e2 + e3).trim());

    // a forma no pan: notas de um sampler com o seno, de um lado ao outro
    {
        app.run ("project.new");
        app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
        const auto hit = folder.getChildFile ("pan-nota.wav");
        writeTone (hit, 0.4, [] (double) { return 0.5f; }, 10.0);
        const auto ch = app.run ("channel.addSampler", args ({ { "path", hit.getFullPathName() }, { "name", "Seno" } })).value["channel"].toString();
        juce::Array<juce::var> notes;

        for (int beat = 0; beat < 4; ++beat)
            notes.add (juce::var (args ({ { "t", beat }, { "len", 1 }, { "key", 45 } })));   // Lá 2 = 110 Hz: o sampler acha o tom do seno

        addNotes (app, ch, notes);
        const auto shaped = app.run ("pianoroll.transform", args ({ { "channel", ch }, { "op", "velocity" }, { "shape", "up" }, { "rate", "1/4" },
                                                                    { "amount", 1.0 }, { "lane", "pan" } }));
        const auto out = folder.getChildFile ("pan.wav");
        app.run ("project.exportWav", args ({ { "path", out.getFullPathName() }, { "what", "pattern" } }));
        const auto audio = readWav (out);
        const double pan = audio.valid ? zipper (audio.buffer, audio.sampleRate, 0.0, 1.95) : 999.0;
        rep.check (shaped.ok && pan < zipperLimit,
                   "forma no pan: notas de um lado ao outro sem estalo ("_t + juce::String (pan, 2) + ")");
    }
}

} // namespace whynot::selftest
