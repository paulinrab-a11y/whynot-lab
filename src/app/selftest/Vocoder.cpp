// Autoteste do vocoder (12/12), direto no efeito a 48 kHz e pelo app:
// - a energia por banda segue a voz: com a voz em 300 Hz a saída fica no grave (abaixo de 600 Hz), com a voz em 3 kHz
//   ela vai para o agudo (acima de 1,5 kHz), com pelo menos 15 dB de diferença nos dois sentidos;
// - silêncio na voz, silêncio na saída (a portadora sozinha não vaza);
// - a altura vem da portadora: com ruído no lugar da voz, a saída é periódica no Lá 3 (220 Hz), e o ruído seco não;
// - portadora de outra trilha (sidechain): um seno de 440 Hz no sidechain faz a saída periódica em 440 Hz; sem o
//   sidechain ligado, vale a nota no tom (Lá 3, 220 Hz);
// - pelo app: o preset "funk-robot" entra com o tom do projeto, e mudar o tom do projeto muda o do vocoder; o sidechain
//   liga na trilha de um synth.

#include "SelfTestKit.h"
#include "../../dsp/FxCatalog.h"
#include "../../dsp/Svf.h"
#include "../../dsp/Vocoder.h"

#include <cmath>

namespace whynot::selftest
{

namespace
{
    constexpr double rate = 48000.0;
    using V = dsp::VocoderProcessor;

    std::vector<float> runVocoder (const std::vector<float>& voice, std::initializer_list<std::pair<int, float>> params,
                                   const std::vector<float>* side = nullptr)
    {
        auto proc = dsp::createProcessor ("vocoder");
        proc->prepare (rate, 512);

        for (auto [id, v] : params)
            proc->setParam (id, v);

        proc->snapToTargets();
        auto left = voice, right = voice;

        for (size_t start = 0; start < voice.size(); start += 512)
        {
            const int n = (int) juce::jmin ((size_t) 512, voice.size() - start);
            dsp::AudioBlock block { left.data() + start, right.data() + start, n };

            if (side != nullptr)
                block.sideLeft = block.sideRight = side->data() + start;

            proc->process (block);
        }

        return left;
    }

    /** Energia (média do quadrado, em dB) de out[from, to) depois de um filtro de 2ª ordem. */
    double bandDb (const std::vector<float>& out, size_t from, size_t to, dsp::FilterType type, double hz)
    {
        const auto c = dsp::SvfCoeffs::make (type, hz, 0.707, 0.0, rate);
        dsp::Svf a, b;
        double sum = 0.0;

        for (size_t i = 0; i < to; ++i)
        {
            const double y = b.process (a.process (out[i], c), c);

            if (i >= from)
                sum += y * y;
        }

        return 10.0 * std::log10 (sum / (double) (to - from) + 1.0e-20);
    }

    /** Autocorrelação normalizada de x[from, to) no atraso `lag`. */
    double autocorr (const std::vector<float>& x, size_t from, size_t to, int lag)
    {
        double xy = 0.0, xx = 0.0, yy = 0.0;

        for (size_t i = from; i + (size_t) lag < to; ++i)
        {
            xy += (double) x[i] * x[i + (size_t) lag];
            xx += (double) x[i] * x[i];
            yy += (double) x[i + (size_t) lag] * x[i + (size_t) lag];
        }

        return xy / std::sqrt (xx * yy + 1.0e-30);
    }

    juce::String db (double v)   { return juce::String (v, 1) + " dB"; }
}

void runVocoderSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Vocoder: a voz robô do funk (12/12)"_t);

    const size_t half = (size_t) rate / 2;

    // a energia por banda segue a voz: meio segundo em 300 Hz, meio segundo em 3 kHz
    {
        std::vector<float> voice (2 * half);

        for (size_t i = 0; i < voice.size(); ++i)
            voice[i] = 0.3f * (float) std::sin (2.0 * dsp::pi * (i < half ? 300.0 : 3000.0) * (double) i / rate);

        const auto out = runVocoder (voice, { { V::carrier, (float) V::chord }, { V::clarity, 0.0f } });
        const size_t settle = half / 3;   // os envelopes e os filtros assentam antes de medir
        const double lowA = bandDb (out, settle, half, dsp::FilterType::lowpass, 600.0);
        const double highA = bandDb (out, settle, half, dsp::FilterType::highpass, 1500.0);
        const double lowB = bandDb (out, half + settle, 2 * half, dsp::FilterType::lowpass, 600.0);
        const double highB = bandDb (out, half + settle, 2 * half, dsp::FilterType::highpass, 1500.0);
        rep.check (lowA - highA > 15.0 && highB - lowB > 15.0,
                   "a energia segue a voz: voz em 300 Hz, grave "_t + db (lowA) + " e agudo " + db (highA)
                       + "; voz em 3 kHz, grave " + db (lowB) + " e agudo " + db (highB));
    }

    // silêncio entra, silêncio sai: a portadora não vaza sozinha
    {
        const auto out = runVocoder (std::vector<float> (half, 0.0f), { { V::carrier, (float) V::chord } });
        float peak = 0.0f;

        for (auto v : out)
            peak = juce::jmax (peak, std::abs (v));

        rep.check (peak < 1.0e-6f, "voz calada: a saída fica em silêncio (pico "_t + juce::String (peak, 8) + ")");
    }

    // a altura vem da portadora: ruído entra, Lá 3 (220 Hz) sai
    {
        juce::Random random (1212);
        std::vector<float> noise (2 * half);

        for (auto& v : noise)
            v = 0.2f * (random.nextFloat() * 2.0f - 1.0f);

        const auto out = runVocoder (noise, { { V::carrier, (float) V::note }, { V::key, 9.0f }, { V::octave, 0.0f }, { V::clarity, 0.0f } });
        const int lag = (int) std::lround (rate / 220.0);
        const double robot = autocorr (out, half, 2 * half, lag);
        const double dry = autocorr (noise, half, 2 * half, lag);
        const double inDb = bandDb (noise, half, 2 * half, dsp::FilterType::allpass, 1000.0);
        const double outDb = bandDb (out, half, 2 * half, dsp::FilterType::allpass, 1000.0);
        rep.check (robot > 0.5 && std::abs (dry) < 0.1,
                   "a altura vem da portadora: ruído na voz sai periódico em 220 Hz (autocorrelação "_t + juce::String (robot, 2)
                       + "; o ruído seco, " + juce::String (dry, 2) + ")");

        // volume automático (12/12): ligado, o robô sai no volume da voz; desligado, fica uns 10 dB abaixo
        const auto manual = runVocoder (noise, { { V::carrier, (float) V::note }, { V::key, 9.0f }, { V::clarity, 0.0f }, { V::autoGain, 0.0f } });
        const double manualDb = bandDb (manual, half, 2 * half, dsp::FilterType::allpass, 1000.0);
        rep.check (std::abs (outDb - inDb) < 1.5 && manualDb - inDb < -5.0,
                   "volume automático: o robô sai a "_t + db (outDb - inDb) + " da voz (desligado, " + db (manualDb - inDb) + ")");
    }

    // portadora de outra trilha: o seno de 440 Hz do sidechain dá a altura; sem sidechain, a nota no tom (220 Hz)
    {
        juce::Random random (88);
        std::vector<float> noise (2 * half), sine (2 * half);

        for (size_t i = 0; i < noise.size(); ++i)
        {
            noise[i] = 0.2f * (random.nextFloat() * 2.0f - 1.0f);
            sine[i] = 0.5f * (float) std::sin (2.0 * dsp::pi * 440.0 * (double) i / rate);
        }

        const std::initializer_list<std::pair<int, float>> params { { V::carrier, (float) V::sidechain }, { V::key, 9.0f }, { V::clarity, 0.0f } };
        const auto linked = runVocoder (noise, params, &sine);
        const auto alone = runVocoder (noise, params);
        const int at440 = (int) std::lround (rate / 440.0), at220 = (int) std::lround (rate / 220.0);
        // 440 Hz também repete em 2 x 109 amostras; o que separa é o meio período de 220 Hz (109): só o 440 repete ali
        const double linked440 = autocorr (linked, half, 2 * half, at440);
        const double alone440 = autocorr (alone, half, 2 * half, at440);
        const double alone220 = autocorr (alone, half, 2 * half, at220);
        rep.check (dsp::VocoderProcessor::staticInfo().sidechain && linked440 > 0.5 && alone220 > 0.5 && alone440 < 0.2,
                   "portadora de outra trilha: o seno de 440 Hz no sidechain dá a altura (autocorrelação em 440 Hz "_t
                       + juce::String (linked440, 2) + "); sem sidechain, a nota no tom (220 Hz: " + juce::String (alone220, 2)
                       + "; em 440 Hz: " + juce::String (alone440, 2) + ")");
    }

    // pelo app: o preset entra com o tom do projeto e segue quando o tom muda
    {
        app.run ("project.new");
        app.run ("project.setKey", args ({ { "root", "G" }, { "scale", "minor" } }));   // Sol menor
        const auto added = app.run ("channel.addSynth");
        const auto mx = added.ok ? added.value["mixerTrack"].toString() : juce::String();
        const auto res = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "vocoder" }, { "preset", "funk-robot" } }));
        const auto id = res.value["insert"].toString();
        const auto keyOf = [&] {
            const auto* m = model.get().findMixer (mx);
            const auto* ins = m != nullptr ? m->findInsert (id) : nullptr;
            return ins != nullptr && ins->params.count ("key") > 0 ? ins->params.at ("key") : -1.0f;
        };
        const float before = keyOf();
        app.run ("project.setKey", args ({ { "root", "D" }, { "scale", "minor" } }));   // Ré menor
        const float after = keyOf();
        rep.check (res.ok && before == 7.0f && after == 2.0f,
                   "mixer.addInsert com o preset \"funk-robot\": entra em Sol (tom "_t + juce::String (before)
                       + ") e vai para Ré com o projeto (tom " + juce::String (after) + ")" + (res.ok ? juce::String() : ": " + res.error));

        // a portadora de outra trilha: o sidechain do vocoder liga na trilha de um segundo synth
        const auto synth = app.run ("channel.addSynth");
        const auto source = synth.ok ? synth.value["mixerTrack"].toString() : juce::String();
        const auto linked = app.run ("mixer.setInsertSidechain", args ({ { "track", mx }, { "insert", id }, { "source", source } }));
        rep.check (linked.ok, "mixer.setInsertSidechain liga o vocoder na trilha do synth"_t + (linked.ok ? juce::String() : ": " + linked.error));
        app.run ("project.new");
    }
}

} // namespace whynot::selftest
