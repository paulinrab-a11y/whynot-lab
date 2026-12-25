// Autoteste (31/12, leva 37): o mixer com 128 canais, cada um na sua trilha. Mede a tela (atualizar e pintar o mixer),
// o solo e o mudo em massa (um comando por trilha, como quem clica em todas) e o render do padrão (a CPU do áudio).
// O plano do solo roda em todo sync: com muitas trilhas em solo ele perguntava, para cada trilha, se ela chega em cada
// trilha em solo (reaches), várias vezes. O limite: com as 128 em solo, o sync do mixer custa no máximo um pouco mais
// do que sem nenhuma.

#include "SelfTestKit.h"
#include "CpuClock.h"
#include "TimingKit.h"
#include "../../engine/Exporter.h"
#include "../../engine/SynthState.h"
#include "../../model/ProjectChange.h"
#include "../../model/WnlFormat.h"
#include "../../synth/Synth.h"
#include "../../ui/MixerView.h"
#include "../../ui/Theme.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <vector>

#if JUCE_MAC
 #include <mach/mach.h>
 #include <mach/thread_policy.h>
 #include <pthread.h>
#endif

namespace whynot::selftest
{

namespace
{
    double nowMs()   { return juce::Time::getMillisecondCounterHiRes(); }
    juce::String ms (double v)   { return juce::String (v, v < 10.0 ? 2 : 1) + " ms"; }

    double median (std::vector<double> v)
    {
        std::sort (v.begin(), v.end());
        return v.empty() ? 0.0 : v[v.size() / 2];
    }

    // No Mac, a thread está na política de tempo real (THREAD_TIME_CONSTRAINT_POLICY)? Fora do Mac: não.
    bool threadIsRealtime()
    {
       #if JUCE_MAC
        thread_time_constraint_policy_data_t policy {};
        mach_msg_type_number_t size = THREAD_TIME_CONSTRAINT_POLICY_COUNT;
        boolean_t isDefault = true;
        return thread_policy_get (pthread_mach_thread_np (pthread_self()), THREAD_TIME_CONSTRAINT_POLICY,
                                  (thread_policy_t) &policy, &size, &isDefault) == KERN_SUCCESS && ! isDefault;
       #else
        return false;
       #endif
    }

    // Volta a thread para a política normal (no Mac); fora dele não faz nada.
    void makeThreadNormal()
    {
       #if JUCE_MAC
        thread_standard_policy_data_t policy {};
        thread_policy_set (pthread_mach_thread_np (pthread_self()), THREAD_STANDARD_POLICY, (thread_policy_t) &policy,
                           THREAD_STANDARD_POLICY_COUNT);
       #endif
    }
}

void runMixer128SelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Mixer com 128 canais: tela, solo e mudo em massa, áudio (31/12)"_t);

    app.run ("project.new");
    constexpr int count = 128;
    const auto t0 = nowMs();
    juce::StringArray tracks;

    for (int i = 0; i < count; ++i)
    {
        const auto added = app.run ("channel.addSynth", args ({ { "name", "S" + juce::String (i + 1) } }));
        const auto ch = added.value["channel"].toString();
        app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "notes", juce::Array<juce::var> {
            args ({ { "t", (i % 16) * 240 }, { "len", 240 }, { "key", 48 + i % 24 } }) } } }));

        if (const auto* c = model.get().findChannel (ch))
            tracks.addIfNotAlreadyThere (c->output);
    }

    const double tBuild = nowMs() - t0;
    rep.check (tracks.size() == count, juce::String (tracks.size()) + " trilhas de mixer, uma por canal, montadas em " + ms (tBuild));

    // a tela: atualizar e pintar o mixer inteiro em 1920x1080
    {
        theme::LookAndFeel laf;
        juce::Component host;   // fora da área de trabalho
        host.setLookAndFeel (&laf);
        host.setSize (1920, 1080);
        MixerView view (app);
        host.addAndMakeVisible (view);
        view.setBounds (host.getLocalBounds());
        view.refresh (model.get());
        (void) view.createComponentSnapshot (view.getLocalBounds(), true, 1.0f);   // aquece as fontes

        std::vector<double> refresh, paint;

        for (int i = 0; i < 5; ++i)
        {
            auto a = threadCpuMs();
            view.refresh (model.get());
            refresh.push_back (threadCpuMs() - a);
            a = threadCpuMs();
            (void) view.createComponentSnapshot (view.getLocalBounds(), true, 1.0f);
            paint.push_back (threadCpuMs() - a);
        }

        // (31/12, leva 38) pintar as 128 faixas de uma vez (mais do que cabe numa tela) dá de 150 a 225 ms com a máquina
        // ocupada: o limite pega só uma piora grande, não a carga do momento
        rep.check (median (refresh) < 100.0 && median (paint) < 400.0,
                   "mixer na tela: atualizar "_t + ms (median (refresh)) + ", pintar inteiro " + ms (median (paint)) + " (CPU da thread)");
        host.removeChildComponent (&view);
        host.setLookAndFeel (nullptr);
    }

    // solo e mudo em massa: um comando por trilha, com o motor
    auto massToggle = [&] (const char* command, bool on)
    {
        std::vector<double> each;

        for (auto& t : tracks)
        {
            const auto a = threadCpuMs();
            app.run (command, args ({ { "track", t }, { "on", on } }));
            each.push_back (threadCpuMs() - a);
        }

        double total = 0.0;
        for (auto v : each) total += v;
        return std::make_pair (total, median (each));
    };

    const auto soloOn = massToggle ("mixer.setSolo", true);
    const auto soloOff = massToggle ("mixer.setSolo", false);
    const auto muteOn = massToggle ("mixer.setMute", true);
    const auto muteOff = massToggle ("mixer.setMute", false);
    rep.check (true, "solo nas 128: "_t + ms (soloOn.first) + " (mediana por clique " + ms (soloOn.second) + "), tirar " + ms (soloOff.first)
                         + "; mudo nas 128: " + ms (muteOn.first) + " (mediana " + ms (muteOn.second) + "), tirar " + ms (muteOff.first));

    // (31/12, leva 38) a foto do desfazer de cada clique: o texto do projeto (~800 KB com 128 canais) era escrito
    // inteiro, e os canais eram quase tudo (~60 ms por clique de solo). Com o texto guardado do que não mudou, a foto
    // de um clique no mixer sai muito mais barata que a inteira, e igual byte a byte.
    {
        wnl::PatternJsonCache cache;
        const auto first = wnl::toJson (model.get(), &cache);
        const bool same = first == wnl::toJson (model.get()) && wnl::toJson (model.get(), &cache) == first;
        const auto cached = medianRatio (9, [&] (int) { (void) wnl::toJson (model.get(), &cache); }, [&] (int) { (void) wnl::toJson (model.get()); });
        rep.check (same && cached.best < 0.4,
                   "a foto de um clique com o texto guardado: "_t + ms (cached.a) + " (inteira " + ms (cached.b) + ", "
                       + juce::String (first.getNumBytesAsUTF8() / 1024) + " KB; razão dos menores " + juce::String (cached.best, 2)
                       + ", mediana " + juce::String (cached.ratio, 2) + "), igual byte a byte");
    }

    // o sync do mixer (o plano do solo junto) com as 128 em solo e sem nenhuma, intercalados
    {
        auto allSolo = model.get();

        for (auto& m : allSolo.mixer)
            if (! m.isMaster())
                m.solo = true;

        const auto none = model.get();
        auto& projector = app.getProjector();

        auto mixerPart = [&] (const Project& p)
        {
            projector.sync (p, model.projectFolder(), change::mixer);

            for (auto& [name, t] : projector.lastSyncTimes)
                if (juce::String (name) == "mixer")
                    return t;

            return 0.0;
        };

        std::vector<double> withSolo, without;

        for (int i = 0; i < 7; ++i)
        {
            if (i % 2 == 0) { withSolo.push_back (mixerPart (allSolo)); without.push_back (mixerPart (none)); }
            else            { without.push_back (mixerPart (none)); withSolo.push_back (mixerPart (allSolo)); }
        }

        projector.sync (model.get(), model.projectFolder());
        const double a = median (withSolo), b = median (without);
        rep.check (a < 3.0 * b + 5.0, "o sync do mixer com as 128 em solo: "_t + ms (a) + "; sem solo: " + ms (b));
    }

    // o áudio: o render do padrão com os 128 canais, pelo grafo que toca ao vivo
    // (21/12, leva 44) com as outras sessões compilando, deu 2531 ms (148%) numa rodada e passou na seguinte. A CPU do
    // processo não salva sozinha: as threads do render giram esperando a vez e ela incha junto com a parede.
    // (24/12) O limite vale para tocar (RenderJob::run); montar o Edit das 128 trilhas (prepare) é medido à parte. No
    // runner do Mac do CI a soma ia de 81% a 181% entre runs, sem relógio de CPU no Mac. Agora o Mac tem a CPU do
    // processo (getrusage) e o render roda 5 vezes: cada uma vai para o relatório com a parede e a CPU lado a lado
    // (CPU bem acima da parede = threads girando à espera; as duas juntas e altas = trabalho de verdade). A carga de
    // cada uma é a menor das duas sobre o áudio, como antes; o limite vale para a mediana das 5.
    {
        struct Take { bool ok = false; double wall = 0.0, cpu = 0.0, prepareMs = 0.0, others = 0.0, audioMs = 0.0; bool realtime = false; };

        // um render do padrão; tweak roda entre montar e tocar (a thread que toca, a estratégia das threads)
        auto renderTake = [&] (const juce::File& wav, const std::function<void()>& tweak)
        {
            Take t;
            juce::Result error = juce::Result::ok();
            const auto prepareStart = nowMs();
            auto job = RenderJob::prepare (app.getEngine(), app.getSampleCache(), model.get(), model.projectFolder(), false, 1, wav,
                                           &app.getPluginCatalog(), { 48000.0, 32 }, error);
            t.prepareMs = nowMs() - prepareStart;

            if (tweak)
                tweak();

            t.realtime = threadIsRealtime();
            const auto start = nowMs();
            const auto cpu0 = processCpuMs();
            const auto m0 = machineBusyMs();
            const bool rendered = job != nullptr && job->run().wasOk();
            t.wall = nowMs() - start;
            t.cpu = processCpuMs() - cpu0;
            t.others = std::max (0.0, (machineBusyMs() - m0 - t.cpu) / std::max (1.0, t.wall * juce::SystemStats::getNumCpus()));
            job = nullptr;   // o grafo sai e o arquivo fecha antes de reler

            if (rendered)
            {
                juce::WavAudioFormat format;

                if (std::unique_ptr<juce::AudioFormatReader> reader (format.createReaderFor (wav.createInputStream().release(), true));
                    reader != nullptr && reader->sampleRate > 0.0)
                    t.audioMs = 1000.0 * (double) reader->lengthInSamples / reader->sampleRate;
            }

            t.ok = t.audioMs > 0.0;
            return t;
        };

        auto share = [] (double v, double audio) { return juce::String (audio > 0.0 ? 100.0 * v / audio : 0.0, 1) + "%"; };
        auto describe = [&] (const Take& t)
        {
            return "parede "_t + ms (t.wall) + " (" + share (t.wall, t.audioMs) + "), CPU do processo " + ms (t.cpu) + " ("
                   + share (t.cpu, t.audioMs) + "); montar o Edit " + ms (t.prepareMs) + "; outros processos "
                   + juce::String (juce::roundToInt (100.0 * t.others)) + "% da máquina" + (t.realtime ? "; a thread que toca em tempo real" : "");
        };

        std::vector<double> loads;
        bool allRendered = true;
        double audioMs = 0.0;
        const auto reference = ctx.work.getNonexistentChildFile ("mixer128-ref", ".wav", false);

        for (int take = 1; take <= 5; ++take)
        {
            const auto wav = take == 1 ? reference : ctx.work.getNonexistentChildFile ("mixer128", ".wav", false);
            const auto t = renderTake (wav, {});

            if (take > 1)
                wav.deleteFile();

            audioMs = t.audioMs;
            allRendered = allRendered && t.ok;
            loads.push_back (t.ok ? std::min (t.wall, t.cpu) / t.audioMs : 1.0);
            rep.lines.add ("  render "_t + juce::String (take) + " de 5: " + describe (t));
        }

        const double load = median (loads);
        rep.check (allRendered && load < 1.0, "render do padrão com 128 canais: "_t + juce::String (audioMs / 1000.0, 2) + " s de áudio, "
                                                  + juce::String (100.0 * load, 1) + "% de um núcleo na mediana das 5 (a menor entre a parede e a CPU)");

        // (24/12, noite) Por etapa, para achar onde o Mac passa de 100%: no Windows o render dá ~54% com a CPU quase
        // igual à parede (o trabalho cabe numa thread), e o DSP do Mac é mais rápido (40 trilhas: 28% contra 59%).
        // - o synth sozinho: as 128 instâncias de synth::Synth numa thread, sem o grafo, em blocos de 512 como o render;
        //   o resto do render (mixer, medidores, grafo e threads) é a diferença;
        // - a thread que toca: no Mac o Tracktion passa para tempo real a thread que cria as threads do grafo (a que
        //   monta o render, e aqui a mesma que toca), com 10,7 ms de computação por período: tocar 1,7 s seguidos não
        //   cabe nisso. Mede o synth e o render com ela em tempo real e normal;
        // - a estratégia das threads: variável de condição (dorme) em vez da padrão (gira, cede e só então dorme).
        // Automação e resample não entram: o padrão não tem automação e o synth toca na taxa do render (48 kHz).
        // Os WAVs de cada jeito são comparados amostra por amostra com o primeiro render: o som não pode mudar.
        {
            const auto& p = model.get();
            const int total = juce::roundToInt (audioMs * 48.0);
            const int step = juce::roundToInt (ticksToSeconds (240.0, p.bpm) * 48000.0);
            std::vector<std::unique_ptr<synth::Synth>> synths;

            for (auto& c : p.channels)
                if (c.kind == "synth")
                {
                    synths.push_back (std::make_unique<synth::Synth>());
                    synths.back()->prepare (48000.0, 512);
                    synths.back()->setAll (synthstate::valuesFor (c, p.bpm));
                }

            // a mesma nota de cada canal (montados acima: o canal i toca no passo i % 16, a tecla 48 + i % 24)
            auto synthAlone = [&]
            {
                for (auto& s : synths)
                    s->reset();

                std::vector<float> l (512), r (512);
                const auto start = nowMs();
                const auto cpu0 = processCpuMs();

                for (int pos = 0; pos < total; pos += 512)
                {
                    const int n = std::min (512, total - pos);

                    for (size_t i = 0; i < synths.size(); ++i)
                    {
                        const int on = (int) (i % 16) * step, off = on + step, key = 48 + (int) (i % 24);
                        synth::Event events[2];
                        int numEvents = 0;

                        if (on >= pos && on < pos + n)   events[numEvents++] = { on - pos, synth::Event::Type::noteOn, key, 0.8f };
                        if (off >= pos && off < pos + n) events[numEvents++] = { off - pos, synth::Event::Type::noteOff, key, 0.0f };

                        synths[i]->process (l.data(), r.data(), n, events, numEvents);
                    }
                }

                const double wall = nowMs() - start, cpu = processCpuMs() - cpu0;
                return "parede "_t + ms (wall) + " (" + share (wall, audioMs) + "), CPU do processo " + ms (cpu) + " (" + share (cpu, audioMs) + ")"
                       + (threadIsRealtime() ? ", em tempo real" : "");
            };

            rep.lines.add ("  por etapa: o synth sozinho (128 synth::Synth numa thread, sem o grafo): "_t + synthAlone());

            if (threadIsRealtime())
            {
                makeThreadNormal();
                rep.lines.add ("  por etapa: o synth sozinho com a thread normal: "_t + synthAlone());
            }

            synths.clear();   // a memória das 128 instâncias sai antes dos renders abaixo, que montam as deles

            juce::AudioBuffer<float> ref;
            auto readWav = [] (const juce::File& f, juce::AudioBuffer<float>& into)
            {
                juce::WavAudioFormat format;
                std::unique_ptr<juce::AudioFormatReader> reader (format.createReaderFor (f.createInputStream().release(), true));

                if (reader == nullptr || reader->lengthInSamples <= 0)
                    return false;

                into.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
                return reader->read (&into, 0, (int) reader->lengthInSamples, 0, true, true);
            };

            bool same = readWav (reference, ref);
            float worst = 0.0f;

            auto variant = [&] (const char* name, const std::function<void()>& before, const std::function<void()>& tweak)
            {
                const auto wav = ctx.work.getNonexistentChildFile ("mixer128-var", ".wav", false);

                if (before)
                    before();

                const auto t = renderTake (wav, tweak);
                juce::AudioBuffer<float> got;
                const bool read = t.ok && readWav (wav, got) && got.getNumChannels() == ref.getNumChannels() && got.getNumSamples() == ref.getNumSamples();

                for (int c = 0; read && c < got.getNumChannels(); ++c)
                    for (int i = 0; i < got.getNumSamples(); ++i)
                        worst = std::max (worst, std::abs (got.getSample (c, i) - ref.getSample (c, i)));

                same = same && read;
                wav.deleteFile();
                rep.lines.add ("  por etapa: render "_t + juce::String (juce::CharPointer_UTF8 (name)) + ": " + describe (t));
            };

            const int strategy = te::EditPlaybackContext::getThreadPoolStrategy();

           #if JUCE_MAC
            variant ("com a thread que toca normal", {}, [] { makeThreadNormal(); });
           #endif
            variant ("com as threads dormindo por variável de condição",
                     [] { te::EditPlaybackContext::setThreadPoolStrategy ((int) tracktion::graph::ThreadPoolStrategy::conditionVariable); },
                     [strategy] { te::EditPlaybackContext::setThreadPoolStrategy (strategy); });
            te::EditPlaybackContext::setThreadPoolStrategy (strategy);

            rep.check (same && worst == 0.0f, "o render das 128 trilhas sai igual amostra por amostra em todos os jeitos de tocar (diferença máxima "_t
                                                  + juce::String (worst, 6) + ")");

            // (25/12) Só medida, fora da conta do som igual: quanto custa cada trilha de mixer e cada insert. Primeiro um
            // EQ em cada uma das 128 trilhas, depois sem as 128 (os canais caem direto no master). A diferença para o
            // primeiro render vai junto, para saber se tirar a trilha mudaria o som.
            auto measure = [&] (const char* name)
            {
                const auto wav = ctx.work.getNonexistentChildFile ("mixer128-med", ".wav", false);
                const auto t = renderTake (wav, {});
                juce::AudioBuffer<float> got;
                juce::String detail = "não comparável"_t;

                if (t.ok && readWav (wav, got) && got.getNumChannels() == ref.getNumChannels() && got.getNumSamples() == ref.getNumSamples())
                {
                    // onde e como muda: a 1ª amostra diferente, os picos e a razão de energia (ganho) entre os dois
                    float diff = 0.0f, peakRef = 0.0f, peakGot = 0.0f;
                    double energyRef = 0.0, energyGot = 0.0;
                    int firstAt = -1;

                    for (int c = 0; c < got.getNumChannels(); ++c)
                        for (int i = 0; i < got.getNumSamples(); ++i)
                        {
                            const float a = ref.getSample (c, i), b = got.getSample (c, i);
                            diff = std::max (diff, std::abs (b - a));
                            peakRef = std::max (peakRef, std::abs (a));
                            peakGot = std::max (peakGot, std::abs (b));
                            energyRef += (double) a * a;
                            energyGot += (double) b * b;

                            if (std::abs (b - a) > 1.0e-6f && (firstAt < 0 || i < firstAt))
                                firstAt = i;
                        }

                    detail = juce::String (diff, 6) + " (1ª amostra diferente " + (firstAt < 0 ? "nenhuma"_t : juce::String (firstAt / 48.0, 2) + " ms")
                             + "; pico " + juce::String (peakRef, 3) + " antes e " + juce::String (peakGot, 3) + " agora; energia "
                             + juce::String (10.0 * std::log10 (std::max (energyGot, 1.0e-30) / std::max (energyRef, 1.0e-30)), 2) + " dB)";
                }

                wav.deleteFile();
                rep.lines.add ("  custo: render "_t + juce::String (juce::CharPointer_UTF8 (name)) + ": " + describe (t) + "; diferença para o primeiro "
                               + detail);
            };

            // (25/12) uma trilha só, a do 1º canal, que tem de estar neutra: 0 dB, centro, sem efeito, sem envio, sem saída própria.
            // A trilha nova do canal nasce em -6 dB (folga para o master): ela vai a 0 dB e o render com isso vira a nova base.
            app.run ("mixer.setVolume", args ({ { "track", tracks[0] }, { "db", 0.0 } }));
            {
                const auto wav = ctx.work.getNonexistentChildFile ("mixer128-base", ".wav", false);
                const bool based = renderTake (wav, {}).ok && readWav (wav, ref);
                wav.deleteFile();
                rep.lines.add (based ? "  custo: nova base com a trilha do 1º canal em 0 dB"_t : "  custo: a nova base não saiu; a comparação abaixo usa a de antes"_t);
            }

            if (const auto* first = model.get().findMixer (tracks[0]))
                rep.lines.add ("  custo: a trilha tirada sozinha: "_t + juce::String (first->volumeDb, 1) + " dB, pan " + juce::String (first->pan, 2) + ", "
                               + juce::String ((int) first->inserts.size()) + " efeito(s), " + juce::String ((int) first->sends.size())
                               + " envio(s), saída \"" + first->output + "\"");

            app.run ("mixer.removeTrack", args ({ { "track", tracks[0] } }));
            measure ("sem a trilha de mixer neutra do 1º canal (ele direto no master)");
            tracks.remove (0);

            for (auto& id : tracks)
                app.run ("mixer.addInsert", args ({ { "track", id }, { "type", "eq" } }));

            measure ("com um EQ em cada uma das outras 127 trilhas de mixer");

            for (auto& id : tracks)
                app.run ("mixer.removeTrack", args ({ { "track", id } }));

            measure ("sem nenhuma trilha de mixer (os canais direto no master)");
            reference.deleteFile();
        }
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
