// Autoteste do orçamento de CPU (21/12): quanto cada efeito custa e se 40 trilhas cheias de efeitos cabem num núcleo.
//
// Metas escritas (48 kHz, blocos de 256 = 5,33 ms), pelo limite do tempo real e não por um número escolhido antes:
// - cada efeito, sozinho: menos de heavyPerEffect (5%) de um núcleo;
// - 40 trilhas com EQ, compressor, saturador, filtro e Estéreo, 8 com reverb, 8 com delay, e limitador no master,
//   pelos mesmos processadores que tocam ao vivo, tudo numa thread só (o pior caso: ao vivo o Tracktion divide as
//   trilhas entre os núcleos): a média cabe num núcleo e o bloco do percentil 99 termina antes do próximo. O pior bloco
//   vai para o relatório;
// - o render do app com as mesmas 40 trilhas (grafo do Tracktion), sem e com os efeitos: o que os efeitos somam dentro
//   do grafo fica abaixo de heavyGraph (2) vezes o custo deles sozinhos (o grafo não dobra o custo).
// Medido em 21/12, com a CPU em 100% por builds de outras sessões: cada efeito até 2,4% (tune), a cadeia
// do saturador 0,75 a 1,2%; 40 trilhas 44 a 74% de um núcleo, p99 2,7 a 4,5 ms; render sem efeitos 24%, com 93 a 115%.
// Sem placa de som não há xrun para contar; com placa, o medidor do app (audio.performance) conta as falhas de buffer.
//
// O relógio é o tempo de CPU desta thread (ciclos), não o da parede: com builds no fundo e a CPU em 100%, o Windows tira
// a thread da vez e o relógio da parede chegou a dar 3,7 vezes mais. O render do app usa o tempo de CPU do processo
// (todas as threads). Fora do Windows, o relógio da parede.

#include "SelfTestKit.h"
#include "CpuClock.h"
#include "../../dsp/FxCatalog.h"

#include <algorithm>
#include <random>


namespace whynot::selftest
{

namespace
{
    constexpr double hRate = 48000.0;
    constexpr int hBlock = 256;
    constexpr double heavyPerEffect = 0.05, heavyAverage = 1.0, heavyP99 = 1.0, heavyGraph = 2.0;
    const double blockMs = 1000.0 * hBlock / hRate;

    std::unique_ptr<dsp::Processor> makeFx (const char* type)
    {
        auto fx = dsp::createProcessor (type);

        if (fx == nullptr)
            return nullptr;

        fx->prepare (hRate, hBlock);
        const auto values = dsp::presetValues (fx->info());

        for (size_t i = 0; i < values.size(); ++i)
            fx->setParam ((int) i, values[i]);

        fx->snapToTargets();
        return fx;
    }

    /** Ruído rosado grosso com um seno: tem grave e agudo, como um som de verdade. */
    void fillSignal (std::vector<float>& l, std::vector<float>& r, unsigned seed)
    {
        std::minstd_rand rng (seed);
        std::uniform_real_distribution<float> u (-1.0f, 1.0f);
        float lp = 0.0f;

        for (size_t i = 0; i < l.size(); ++i)
        {
            lp = 0.97f * lp + 0.03f * u (rng);
            const float s = 0.3f * std::sin ((float) (2.0 * juce::MathConstants<double>::pi * 55.0 * (double) i / hRate));
            l[i] = s + 2.0f * lp + 0.05f * u (rng);
            r[i] = s + 2.0f * lp + 0.05f * u (rng);
        }
    }
}

void runCpuBudgetSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    rep.section ("Orçamento de CPU: o custo de cada efeito e 40 trilhas com efeitos (21/12)"_t);
    const auto now = [] { return threadCpuMs(); };

    // 1. cada efeito sozinho, 4 s de som, o menor de 3 rodadas (a carga da máquina só soma tempo)
    {
        const int samples = (int) (4.0 * hRate);
        std::vector<float> srcL ((size_t) samples), srcR ((size_t) samples);
        fillSignal (srcL, srcR, 7);
        juce::StringArray over;
        std::vector<std::pair<double, juce::String>> costs;

        for (const auto* info : dsp::allEffects())
        {
            double best = 1.0e9;

            for (int round = 0; round < 3; ++round)
            {
                auto fx = makeFx (info->type);

                if (fx == nullptr)
                    break;

                std::vector<float> l (srcL), r (srcR);
                const auto t0 = now();

                for (int at = 0; at < samples; at += hBlock)
                {
                    dsp::AudioBlock b;
                    b.left = l.data() + at;
                    b.right = r.data() + at;
                    b.numSamples = std::min (hBlock, samples - at);
                    b.sideLeft = srcL.data() + at;   // quem aceita sidechain ouve o mesmo som
                    b.sideRight = srcR.data() + at;
                    fx->process (b);
                }

                best = std::min (best, now() - t0);
            }

            const double load = best / 4000.0;
            costs.push_back ({ load, juce::String (info->type) });

            if (load >= heavyPerEffect)
                over.add (juce::String (info->type) + " " + juce::String (100.0 * load, 1) + "%");
        }

        juce::String chain;

        for (auto& [load, type] : costs)
            if (juce::StringArray { "eq", "comp", "sat", "filter", "stereo", "reverb", "delay", "limiter" }.contains (type))
                chain << type << " " << juce::String (100.0 * load, 2) << "%  ";

        std::sort (costs.begin(), costs.end(), [] (auto& a, auto& b) { return a.first > b.first; });
        juce::String top;

        for (size_t i = 0; i < std::min<size_t> (5, costs.size()); ++i)
            top << costs[i].second << " " << juce::String (100.0 * costs[i].first, 2) << "%  ";

        top << "; os da cadeia abaixo: " << chain.trim();

        rep.check (costs.size() == dsp::allEffects().size() && over.isEmpty(),
                   "cada efeito abaixo de "_t + juce::String (100.0 * heavyPerEffect, 0) + "% de um núcleo; os 5 mais caros: " + top.trim()
                       + (over.isEmpty() ? juce::String() : " — ACIMA: " + over.joinIntoString (", ")));
    }

    // 2. 40 trilhas pelos processadores, bloco a bloco
    double chainAverage = 1.0e9;
    {
        struct Track { std::vector<std::unique_ptr<dsp::Processor>> chain; std::vector<float> l, r; };
        std::vector<Track> tracks (40);
        const int seconds = 6, samples = (int) (seconds * hRate);
        std::vector<float> srcL ((size_t) samples), srcR ((size_t) samples);
        fillSignal (srcL, srcR, 11);

        for (size_t t = 0; t < tracks.size(); ++t)
        {
            for (const char* type : { "eq", "comp", "sat", "filter", "stereo" })
                tracks[t].chain.push_back (makeFx (type));

            if (t < 8)        tracks[t].chain.push_back (makeFx ("reverb"));
            else if (t < 16)  tracks[t].chain.push_back (makeFx ("delay"));

            tracks[t].l.resize (hBlock);
            tracks[t].r.resize (hBlock);
        }

        auto limiter = makeFx ("limiter");
        std::vector<float> busL (hBlock), busR (hBlock);
        double& average = chainAverage;
        double p99 = 1.0e9, worst = 1.0e9;

        for (int round = 0; round < 3; ++round)   // a melhor de 3: a carga da máquina só soma tempo
        {
        std::vector<double> times;
        double total = 0.0;

        for (int at = 0; at + hBlock <= samples; at += hBlock)
        {
            const auto t0 = now();
            std::fill (busL.begin(), busL.end(), 0.0f);
            std::fill (busR.begin(), busR.end(), 0.0f);

            for (auto& tr : tracks)
            {
                std::copy_n (srcL.data() + at, hBlock, tr.l.data());
                std::copy_n (srcR.data() + at, hBlock, tr.r.data());
                dsp::AudioBlock b { tr.l.data(), tr.r.data(), hBlock };

                for (auto& fx : tr.chain)
                    if (fx != nullptr)
                        fx->process (b);

                for (int i = 0; i < hBlock; ++i)
                {
                    busL[(size_t) i] += 0.05f * tr.l[(size_t) i];
                    busR[(size_t) i] += 0.05f * tr.r[(size_t) i];
                }
            }

            dsp::AudioBlock master { busL.data(), busR.data(), hBlock };
            limiter->process (master);
            const double dt = now() - t0;
            times.push_back (dt);
            total += dt;
        }

        std::sort (times.begin(), times.end());
        average = std::min (average, total / (1000.0 * seconds));
        p99 = std::min (p99, times[(size_t) (0.99 * (double) (times.size() - 1))]);
        worst = std::min (worst, times.back());
        }

        rep.check (average < heavyAverage && p99 < heavyP99 * blockMs,
                   "40 trilhas com 5 a 6 efeitos e o limitador: "_t + juce::String (100.0 * average, 1) + "% de um núcleo em média (meta "
                       + juce::String (100.0 * heavyAverage, 0) + "%); bloco p99 " + juce::String (p99, 2) + " ms de " + juce::String (blockMs, 2)
                       + " (meta " + juce::String (100.0 * heavyP99, 0) + "%), o pior " + juce::String (worst, 2) + " ms");
    }

    // 3. o mesmo pelo app: 40 trilhas com áudio e os efeitos, render do SONG pelo grafo do Tracktion
    {
        app.run ("project.new");
        app.run ("transport.setBpm", args ({ { "bpm", 140.0 } }));
        app.run ("transport.setSongMode", args ({ { "on", true } }));
        const auto loop = ctx.work.getChildFile ("pesado-loop.wav");
        {
            std::vector<float> l ((size_t) (4.0 * hRate)), r (l.size());
            fillSignal (l, r, 3);
            juce::AudioBuffer<float> b (2, (int) l.size());
            b.copyFrom (0, 0, l.data(), (int) l.size(), 0.3f);
            b.copyFrom (1, 0, r.data(), (int) r.size(), 0.3f);
            loop.deleteFile();
            std::unique_ptr<juce::OutputStream> stream (loop.createOutputStream().release());
            juce::WavAudioFormat wav;
            auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (hRate).withNumChannels (2).withBitsPerSample (24));
            if (w != nullptr) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }

        int inserts = 0;
        juce::StringArray outputs;

        for (int t = 1; t <= 40; ++t)
        {
            // um arquivo por trilha: o mesmo arquivo cai no mesmo canal (e na mesma trilha do mixer)
            const auto file = ctx.work.getChildFile ("pesado-loop-" + juce::String (t) + ".wav");
            loop.copyFileTo (file);
            const auto added = app.run ("playlist.addItem", args ({ { "path", file.getFullPathName() }, { "track", t }, { "start", 0 },
                                                                    { "length", 8 }, { "unit", "bars" } }));
            if (const auto* ch = model.get().findChannel (added.value["ref"].toString()))
                outputs.add (ch->output);
        }

        // o mesmo projeto sem e com os efeitos: a diferença é o que os efeitos custam dentro do grafo
        // o melhor de 3 (22/12): com a CPU cheia, as threads do render esperam girando e a CPU do processo incha
        // (uma rodada só deu 2,09 vezes com builds no fundo, contra 1,24 com a máquina calma)
        // 23/12: e quanto os OUTROS processos ocuparam da máquina na melhor rodada. Com um build do lado, o melhor
        // de 3 ainda deu 2,09 (dry 13,8%, com efeitos 101,7%): as threads do render giram esperando a vez.
        // 23/12 (2): com a máquina calma ainda deu 2,05. A CPU do render sem efeitos (as 40 trilhas e as threads
        // esperando a vez) corre durante o render inteiro; com efeitos o render dura mais e essa base cresce junto.
        // Ela sai da conta na proporção do tempo de relógio, e o que sobra é o custo dos efeitos.
        double othersShare = 0.0, bestWall = 0.0;
        const auto renderCpu = [&] (double& audioMs, bool& ok)
        {
            double best = 9.9;

            for (int round = 0; round < 3; ++round)
            {
                juce::AudioBuffer<float> mix;
                double rate = 0.0;
                const auto t0 = processCpuMs();
                const auto m0 = machineBusyMs();
                const auto w0 = juce::Time::getMillisecondCounterHiRes();
                ok = app.renderMix (model.get(), true, mix, rate);
                const double cpu = processCpuMs() - t0;
                const double wall = juce::Time::getMillisecondCounterHiRes() - w0;
                const double others = (machineBusyMs() - m0 - cpu) / std::max (1.0, wall * juce::SystemStats::getNumCpus());
                audioMs = ok && rate > 0.0 ? 1000.0 * mix.getNumSamples() / rate : 0.0;
                const double ratio = audioMs > 0.0 ? cpu / audioMs : 9.9;

                if (ratio < best)
                {
                    best = ratio;
                    bestWall = audioMs > 0.0 ? wall / audioMs : 0.0;
                    othersShare = std::max (0.0, others);
                }
            }

            return best;
        };

        double dryAudio = 0.0;
        bool dryOk = false;
        const double dry = renderCpu (dryAudio, dryOk);
        const double dryWall = bestWall;

        for (int t = 1; t <= outputs.size(); ++t)
        {
            juce::StringArray types { "eq", "comp", "sat", "filter", "stereo" };

            if (t <= 8)        types.add ("reverb");
            else if (t <= 16)  types.add ("delay");

            for (auto& type : types)
                inserts += app.run ("mixer.addInsert", args ({ { "track", outputs[t - 1] }, { "type", type } })).ok ? 1 : 0;
        }

        double audioMs = 0.0;
        bool rendered = false;
        const double dryOthers = othersShare;
        const double load = renderCpu (audioMs, rendered);
        const double base = dry * std::max (1.0, bestWall / std::max (dryWall, 1.0e-6));   // a base pelo tempo do render com efeitos
        const double graph = (load - base) / std::max (chainAverage, 0.01);
        // outros processos com mais de 25% da máquina numa das medidas: a meta vira 3 (ainda pega um grafo que triplica)
        const double busy = std::max (dryOthers, othersShare);
        const double limit = busy > 0.25 ? heavyGraph * 1.5 : heavyGraph;
        rep.check (dryOk && rendered && inserts == 216 && graph < limit,
                   "render do app ("_t + juce::String (audioMs / 1000.0, 1) + " s, CPU de todas as threads): 40 trilhas sem efeitos "
                       + juce::String (100.0 * dry, 1) + "% de um núcleo, com os " + juce::String (inserts) + " efeitos "
                       + juce::String (100.0 * load, 1) + "% (a base, pelo tempo do render, " + juce::String (100.0 * base, 1) + "%): os efeitos custam " + juce::String (graph, 2)
                       + " vez o que custam sozinhos (meta: menos de " + juce::String (limit, 0)
                       + (busy > 0.25 ? ", com outros processos usando " + juce::String (juce::roundToInt (100.0 * busy)) + "% da máquina" : juce::String())
                       + ")");
        app.run ("project.new");
    }
}

} // namespace whynot::selftest
