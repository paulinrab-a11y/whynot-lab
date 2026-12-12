// Autoteste do filtro que segue (12/12; docs/fl-x-whynot-2026-12.md, seção 3, o controlador de pico):
// - o próprio som move o corte: em silêncio fica na base (400 Hz), com o som no talo sobe as 3 oitavas (auto-wah);
// - pelo sidechain: o kick fecha o filtro do 808 (preset "kick-fecha-808"); o agudo de 2 kHz do 808 cai pelo menos 10 dB
//   enquanto o kick bate e volta quando ele para;
// - pelo app: o insert entra com o preset, aparece no fx.list com sidechain e liga na trilha de outro canal.

#include "SelfTestKit.h"
#include "../../dsp/Color.h"
#include "../../dsp/FxCatalog.h"

namespace whynot::selftest
{

namespace
{
    using EF = dsp::EnvFilterProcessor;
    constexpr double efRate = 48000.0;

    /** Roda o efeito em blocos de 512; devolve o canal esquerdo e o corte no fim de cada bloco. */
    std::vector<float> runEnvFilter (const std::vector<float>& in, const dsp::Preset* preset, const std::vector<float>* side,
                                     std::vector<float>* cutoffs = nullptr)
    {
        EF fx;
        fx.prepare (efRate, 512);
        const auto values = dsp::presetValues (EF::staticInfo(), preset);

        for (size_t i = 0; i < values.size(); ++i)
            fx.setParam ((int) i, values[i]);

        fx.snapToTargets();
        std::vector<float> left (in), right (in);

        for (size_t at = 0; at < in.size(); at += 512)
        {
            dsp::AudioBlock block;
            block.left = left.data() + at;
            block.right = right.data() + at;
            block.numSamples = (int) std::min<size_t> (512, in.size() - at);

            if (side != nullptr)
            {
                block.sideLeft = side->data() + at;
                block.sideRight = side->data() + at;
            }

            fx.process (block);

            if (cutoffs != nullptr)
                cutoffs->push_back (fx.meter (0));
        }

        return left;
    }

    // o nível de uma frequência num trecho (Goertzel), em dB
    float toneDb (const std::vector<float>& x, size_t from, size_t to, double hz)
    {
        const double w = 2.0 * std::cos (juce::MathConstants<double>::twoPi * hz / efRate);
        double s1 = 0.0, s2 = 0.0;

        for (size_t i = from; i < to; ++i)
        {
            const double s = x[i] + w * s1 - s2;
            s2 = s1;
            s1 = s;
        }

        const double power = s1 * s1 + s2 * s2 - w * s1 * s2;
        return (float) (10.0 * std::log10 (power / juce::square ((double) (to - from)) + 1.0e-20));
    }
}

void runEnvFilterSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    rep.section ("Filtro que segue: o nível move o corte (12/12)"_t);

    // o próprio som: 0,5 s de silêncio e 0,5 s de ruído no talo, no preset auto-wah (base 350 Hz, 3 oitavas)
    {
        std::vector<float> in (48000, 0.0f), cutoffs;
        juce::Random random (5);

        for (size_t i = 24000; i < in.size(); ++i)
            in[i] = 0.9f * (random.nextFloat() * 2.0f - 1.0f);

        runEnvFilter (in, dsp::findPreset ("envfilter", "auto-wah"), nullptr, &cutoffs);
        const float quiet = cutoffs.size() > 40 ? cutoffs[40] : 0.0f, loud = cutoffs.empty() ? 0.0f : cutoffs.back();
        rep.check (std::abs (quiet - 350.0f) < 10.0f && loud > 350.0f * 6.0f && loud < 350.0f * 8.5f,
                   "auto-wah: em silêncio o corte fica na base ("_t + juce::String (quiet, 0) + " Hz); com o som no talo sobe para "
                       + juce::String (loud, 0) + " Hz (quase 3 oitavas)");
    }

    // o kick no sidechain fecha o 808: 808 = 80 Hz + um agudo de 2 kHz; o kick bate de 0,5 a 1 s
    {
        std::vector<float> bass (72000), kick (72000, 0.0f);

        for (size_t i = 0; i < bass.size(); ++i)
            bass[i] = 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * 80.0 * i / efRate)
                      + 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * 2000.0 * i / efRate);

        for (size_t i = 24000; i < 48000; ++i)
            kick[i] = 0.8f * (float) std::sin (juce::MathConstants<double>::twoPi * 55.0 * i / efRate);

        const auto out = runEnvFilter (bass, dsp::findPreset ("envfilter", "kick-fecha-808"), &kick);
        const float before = toneDb (out, 12000, 24000, 2000.0), during = toneDb (out, 30000, 48000, 2000.0),
                    after = toneDb (out, 60000, 72000, 2000.0), lowDuring = toneDb (out, 30000, 48000, 80.0), lowBefore = toneDb (out, 12000, 24000, 80.0);
        rep.check (during < before - 10.0f && std::abs (after - before) < 1.5f && std::abs (lowDuring - lowBefore) < 1.5f,
                   "o kick no sidechain fecha o 808: o agudo de 2 kHz vai de "_t + juce::String (before, 1) + " para "
                       + juce::String (during, 1) + " dB e volta a " + juce::String (after, 1) + " dB; o grave de 80 Hz muda "
                       + juce::String (lowDuring - lowBefore, 1) + " dB");
    }

    // pelo app
    {
        app.run ("project.new");
        const auto bassCh = app.run ("channel.addSynth");
        const auto kickCh = app.run ("channel.addSynth");
        const auto mx = bassCh.value["mixerTrack"].toString(), source = kickCh.value["mixerTrack"].toString();
        const auto res = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "envfilter" }, { "preset", "kick-fecha-808" } }));
        const auto id = res.value["insert"].toString();
        const auto linked = app.run ("mixer.setInsertSidechain", args ({ { "track", mx }, { "insert", id }, { "source", source } }));
        const auto* m = model.get().findMixer (mx);
        const auto* ins = m != nullptr ? m->findInsert (id) : nullptr;
        const bool stored = ins != nullptr && ins->sidechain == source && ins->params.count ("depth") > 0 && ins->params.at ("depth") == -3.0f;
        bool listed = false;

        const auto all = app.run ("fx.list");   // guardado: o for direto no temporário ficaria com a lista já destruída

        if (const auto* effects = all.value["effects"].getArray())
            for (auto& e : *effects)
                listed = listed || (e["type"].toString() == "envfilter" && (bool) e["sidechain"]);

        rep.check (res.ok && linked.ok && stored && listed,
                   "mixer.addInsert com o preset \"kick-fecha-808\", ligado no sidechain da trilha do kick; o fx.list mostra o efeito com sidechain"_t
                       + " (" + (res.ok ? juce::String ("insert ok") : res.error) + "; " + (linked.ok ? juce::String ("sidechain ok") : linked.error)
                       + "; guardado " + (stored ? "sim" : "não") + "; na lista " + (listed ? "sim" : "não") + ")");
    }
}

} // namespace whynot::selftest
