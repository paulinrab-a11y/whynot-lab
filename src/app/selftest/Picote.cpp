// Autoteste do Picote (08/12; docs/fl-x-whynot-2026-12.md item 5): volume e tempo presos à grade da música.
// - direto no efeito, a 120 BPM e grade de 1/4 (24000 amostras a 48 kHz), com um sinal que se conhece em qualquer ponto:
//   gate rítmico, picote (repete o começo do pedaço), meia velocidade e freio de fita, amostra por amostra;
// - parado, o som passa como está; um pulo na música deixa o pedaço em que caiu ao vivo;
// - pelo app: mixer.addInsert com o preset "tape-stop", e a janela do efeito em picote-janela.png.

#include "SelfTestKit.h"
#include "../../dsp/FxCatalog.h"
#include "../../dsp/Rhythm.h"
#include "../../ui/Theme.h"
#include "../../ui/fx/FxEditor.h"

namespace whynot::selftest
{

namespace
{
    constexpr double rate = 48000.0;
    constexpr int window = 24000;   // 1/4 a 120 BPM

    float inAt (int i) noexcept   { return (float) ((i % 977) - 488) / 1024.0f; }

    /** Roda o efeito do começo da música por `total` amostras, em blocos de 512, e devolve o lado esquerdo. */
    std::vector<float> runRhythm (std::initializer_list<std::pair<int, float>> params, int total, bool playing = true, int jumpAt = -1)
    {
        auto proc = dsp::createProcessor ("picote");
        proc->prepare (rate, 512);
        proc->setParam (dsp::RhythmProcessor::bpm, 120.0f);

        for (auto [id, v] : params)
            proc->setParam (id, v);

        std::vector<float> left ((size_t) total), right ((size_t) total);

        for (int i = 0; i < total; ++i)
            left[(size_t) i] = right[(size_t) i] = inAt (i);

        double seconds = 0.0;

        for (int start = 0; start < total; start += 512)
        {
            const int n = juce::jmin (512, total - start);

            if (jumpAt >= 0 && start == jumpAt)
                seconds += 0.25;   // Ctrl+clique na régua: a música pula para frente

            proc->setTransport (seconds, playing);
            dsp::AudioBlock block { left.data() + start, right.data() + start, n };
            proc->process (block);
            seconds += n / rate;
        }

        return left;
    }

    /** A maior diferença entre out[at + k] e o esperado, para k em [from, to). */
    template <typename Expected>
    float worst (const std::vector<float>& out, int at, int from, int to, Expected expected)
    {
        float w = 0.0f;

        for (int k = from; k < to; ++k)
            w = juce::jmax (w, std::abs (out[(size_t) (at + k)] - expected (k)));

        return w;
    }

    juce::String err (float v)   { return juce::String (v, 6); }

    bool savePng (juce::Component& c, const juce::File& file)
    {
        juce::Image image (juce::Image::ARGB, juce::jmax (1, c.getWidth()), juce::jmax (1, c.getHeight()), true);
        {
            juce::Graphics g (image);
            g.fillAll (theme::colour::panel);
            g.drawImageAt (c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f), 0, 0);
        }
        file.deleteFile();

        if (juce::FileOutputStream out (file); out.openedOk())
        {
            juce::PNGImageFormat png;
            return png.writeImageToStream (image, out) && image.getWidth() > 0;
        }

        return false;
    }
}

void runPicoteSelfTest (SelfTestContext& ctx)
{
    using R = dsp::RhythmProcessor;
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Picote: gate, stutter, freio de fita e meia velocidade na grade (pesquisa FL x WHYNOT, 08/12)"_t);

    const int total = 2 * window;
    const auto pass = [] (int k) { return inAt (window + k); };

    // gate em 50%: a primeira metade do pedaço passa, a segunda cala (com a rampa de 1 ms nas pontas)
    {
        const auto out = runRhythm ({ { R::mode, (float) R::gate }, { R::division, 2.0f }, { R::amount, 50.0f } }, total);
        const float open = worst (out, window, 1000, 11000, pass);
        const float shut = worst (out, window, 13000, 23000, [] (int) { return 0.0f; });
        rep.check (open < 1.0e-4f && shut < 1.0e-4f,
                   "gate rítmico em 50%: abre na primeira metade de cada 1/4 e cala na segunda (erro "_t + err (open) + " e " + err (shut) + ")");
    }

    // picote com pedaço de 1/16 (6000 amostras): o segundo 1/16 do pedaço repete o primeiro
    {
        const auto out = runRhythm ({ { R::mode, (float) R::stutter }, { R::division, 2.0f }, { R::slice, 2.0f } }, total);
        const float first = worst (out, window, 100, 5900, pass);
        const float again = worst (out, window + 6000, 100, 5900, pass);
        rep.check (first < 1.0e-3f && again < 1.0e-3f,
                   "picote de 1/16: o começo do pedaço toca e depois se repete, amostra por amostra (erro "_t + err (again) + ")");
    }

    // meia velocidade: a amostra 2k do pedaço é a amostra k da entrada
    {
        const auto out = runRhythm ({ { R::mode, (float) R::halfSpeed }, { R::division, 2.0f } }, total);
        float even = 0.0f;

        for (int k = 100; k < 11800; ++k)
            even = juce::jmax (even, std::abs (out[(size_t) (window + 2 * k)] - inAt (window + k)));

        rep.check (even < 1.0e-3f, "meia velocidade: cada pedaço toca na metade do tempo (erro "_t + err (even) + ")");
    }

    // freio de fita no pedaço inteiro: na metade, a fita andou 3/4 do caminho (9000 amostras) com metade do volume
    {
        const auto out = runRhythm ({ { R::mode, (float) R::tapeStop }, { R::division, 2.0f }, { R::amount, 100.0f } }, total);
        const float mid = std::abs (out[(size_t) (window + 12000)] - 0.5f * inAt (window + 9000));
        const float start = worst (out, window, 1, 50, pass);
        const float end = std::abs (out[(size_t) (window + 23800)]);
        rep.check (mid < 1.0e-3f && start < 2.0e-3f && end < 0.02f,
                   "freio de fita: começa no som de agora, na metade do pedaço está em 3/4 do caminho com metade do volume e termina parado (erro "_t
                       + err (mid) + ", fim " + err (end) + ")");
    }

    // parado, nada muda; e um pulo na música deixa o pedaço em que caiu ao vivo
    {
        const auto still = runRhythm ({ { R::mode, (float) R::tapeStop }, { R::division, 2.0f }, { R::amount, 100.0f } }, total, false);
        const float w = worst (still, 0, 0, total, [] (int k) { return inAt (k); });

        // pulo de 0,25 s no bloco que começa em 6144: a música cai em 0,378 s, no meio do primeiro 1/4 (que vai até 0,5 s)
        const auto jumped = runRhythm ({ { R::mode, (float) R::stutter }, { R::division, 2.0f }, { R::slice, 2.0f } }, total, true, 6144);
        const float live = worst (jumped, 0, 6144, 12000, [] (int k) { return inAt (k); });
        rep.check (w == 0.0f && live == 0.0f,
                   "parado, o som passa intacto; depois de um pulo, o resto do pedaço fica ao vivo (sem memória certa para picotar)"_t);
    }

    // pelo app: o efeito e o preset de freio no compasso, e a janela
    {
        app.run ("project.new");
        const auto added = app.run ("channel.addSynth");
        const auto mx = added.ok ? added.value["mixerTrack"].toString() : juce::String();
        const auto res = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "picote" }, { "preset", "tape-stop" } }));
        const auto id = res.value["insert"].toString();
        const auto* m = model.get().findMixer (mx);
        const auto* ins = m != nullptr ? m->findInsert (id) : nullptr;
        const auto param = [ins] (const char* p) { return ins != nullptr && ins->params.count (p) > 0 ? ins->params.at (p) : -1.0f; };
        rep.check (res.ok && ins != nullptr && param ("mode") == 2.0f && param ("division") == 4.0f && param ("amount") == 50.0f,
                   "mixer.addInsert com o preset \"tape-stop\": freio na segunda metade do compasso"_t + (res.ok ? juce::String() : ": " + res.error));

        bool shot = false;

        if (auto* fx = res.ok ? app.getProjector().fxFor (mx, id) : nullptr)
        {
            theme::LookAndFeel laf;
            juce::Component stage;   // fora da área de trabalho: não rouba o foco
            stage.setLookAndFeel (&laf);
            {
                FxEditor editor (app, *fx);
                stage.setSize (editor.getWidth(), editor.getHeight());
                stage.addAndMakeVisible (editor);
                shot = savePng (stage, ctx.work.getChildFile ("picote-janela.png"));
                stage.removeChildComponent (&editor);
            }
            stage.setLookAndFeel (nullptr);
        }

        rep.check (shot, "captura da janela do Picote (picote-janela.png)"_t);
        app.run ("project.new");
    }
}

} // namespace whynot::selftest
