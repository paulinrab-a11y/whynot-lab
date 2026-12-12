// Autoteste do auto pan e do tremolo (12/12): modos 4 e 5 do Picote, uma onda por pedaço da grade, presa à música.
// Direto no efeito, a 120 BPM e grade de 1/4 (24000 amostras a 48 kHz), com entrada constante de 0,5 nos dois lados:
// - auto pan em 100%: no começo do pedaço os dois lados ficam em 0,5; em 1/4 do pedaço o som está todo à direita
//   (esquerda 0, direita 0,5 x raiz de 2); em 3/4, todo à esquerda;
// - tremolo em 100%: cheio no começo, metade em 1/4, silêncio no meio do pedaço;
// - parado, o som passa como está; pelo app, o preset "hat-pan" chega no modo 4.

#include "SelfTestKit.h"
#include "../../dsp/FxCatalog.h"
#include "../../dsp/Rhythm.h"

namespace whynot::selftest
{

namespace
{
    struct Stereo { std::vector<float> left, right; };

    Stereo runLfo (float mode, int total, bool playing = true)
    {
        using R = dsp::RhythmProcessor;
        auto proc = dsp::createProcessor ("picote");
        proc->prepare (48000.0, 512);
        proc->setParam (R::bpm, 120.0f);
        proc->setParam (R::mode, mode);
        proc->setParam (R::division, 2.0f);   // 1/4
        proc->setParam (R::amount, 100.0f);

        Stereo s { std::vector<float> ((size_t) total, 0.5f), std::vector<float> ((size_t) total, 0.5f) };
        double seconds = 0.0;

        for (int start = 0; start < total; start += 512)
        {
            const int n = juce::jmin (512, total - start);
            proc->setTransport (seconds, playing);
            dsp::AudioBlock block { s.left.data() + start, s.right.data() + start, n };
            proc->process (block);
            seconds += n / 48000.0;
        }

        return s;
    }

    bool near (float a, float b) noexcept   { return std::abs (a - b) < 2.0e-3f; }
}

void runAutoPanSelfTest (SelfTestContext& ctx)
{
    using R = dsp::RhythmProcessor;
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Auto pan e tremolo no Picote (12/12)"_t);

    const int w = 24000;   // 1/4 a 120 BPM
    const float edge = 0.5f * std::sqrt (2.0f);

    {
        const auto s = runLfo ((float) R::autoPan, 2 * w);
        const auto at = [&] (int k) { return "(" + juce::String (s.left[(size_t) (w + k)], 3) + ", " + juce::String (s.right[(size_t) (w + k)], 3) + ")"; };
        rep.check (near (s.left[(size_t) w], 0.5f) && near (s.right[(size_t) w], 0.5f)
                       && near (s.left[(size_t) (w + 6000)], 0.0f) && near (s.right[(size_t) (w + 6000)], edge)
                       && near (s.left[(size_t) (w + 18000)], edge) && near (s.right[(size_t) (w + 18000)], 0.0f),
                   "auto pan em 1/4: meio no começo "_t + at (0) + ", direita em 1/4 do pedaço " + at (6000) + ", esquerda em 3/4 " + at (18000));
    }

    {
        const auto s = runLfo ((float) R::tremolo, 2 * w);
        rep.check (near (s.left[(size_t) w], 0.5f) && near (s.left[(size_t) (w + 6000)], 0.25f) && near (s.left[(size_t) (w + 12000)], 0.0f)
                       && s.left == s.right,
                   "tremolo em 1/4: cheio no começo, metade em 1/4 do pedaço e silêncio no meio, igual nos dois lados ("_t
                       + juce::String (s.left[(size_t) (w + 6000)], 3) + ", " + juce::String (s.left[(size_t) (w + 12000)], 3) + ")");
    }

    {
        const auto s = runLfo ((float) R::autoPan, w, false);
        bool intact = true;

        for (size_t i = 0; i < s.left.size(); ++i)
            intact = intact && s.left[i] == 0.5f && s.right[i] == 0.5f;

        rep.check (intact, "parado, o auto pan deixa o som como está"_t);
    }

    {
        app.run ("project.new");
        const auto added = app.run ("channel.addSynth");
        const auto mx = added.ok ? added.value["mixerTrack"].toString() : juce::String();
        const auto res = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "picote" }, { "preset", "hat-pan" } }));
        const auto* m = model.get().findMixer (mx);
        const auto* ins = m != nullptr ? m->findInsert (res.value["insert"].toString()) : nullptr;
        rep.check (res.ok && ins != nullptr && ins->params.count ("mode") > 0 && ins->params.at ("mode") == 4.0f,
                   "mixer.addInsert com o preset \"hat-pan\": Picote no modo auto pan"_t + (res.ok ? juce::String() : ": " + res.error));
        app.run ("project.new");
    }
}

} // namespace whynot::selftest
