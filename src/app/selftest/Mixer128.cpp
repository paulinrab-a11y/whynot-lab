// Autoteste (31/12, leva 37): o mixer com 128 canais, cada um na sua trilha. Mede a tela (atualizar e pintar o mixer),
// o solo e o mudo em massa (um comando por trilha, como quem clica em todas) e o render do padrão (a CPU do áudio).
// O plano do solo roda em todo sync: com muitas trilhas em solo ele perguntava, para cada trilha, se ela chega em cada
// trilha em solo (reaches), várias vezes. O limite: com as 128 em solo, o sync do mixer custa no máximo um pouco mais
// do que sem nenhuma.

#include "SelfTestKit.h"
#include "CpuClock.h"
#include "TimingKit.h"
#include "../../engine/Exporter.h"
#include "../../model/ProjectChange.h"
#include "../../model/WnlFormat.h"
#include "../../ui/MixerView.h"
#include "../../ui/Theme.h"

#include <algorithm>
#include <vector>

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
        std::vector<double> loads;
        bool allRendered = true;
        double audioMs = 0.0;

        for (int take = 1; take <= 5; ++take)
        {
            const auto wav = ctx.work.getNonexistentChildFile ("mixer128", ".wav", false);
            juce::Result error = juce::Result::ok();
            const auto prepareStart = nowMs();
            auto job = RenderJob::prepare (app.getEngine(), app.getSampleCache(), model.get(), model.projectFolder(), false, 1, wav,
                                           &app.getPluginCatalog(), { 48000.0, 32 }, error);
            const double prepareMs = nowMs() - prepareStart;

            const auto start = nowMs();
            const auto cpu0 = processCpuMs();
            const auto m0 = machineBusyMs();
            const bool rendered = job != nullptr && job->run().wasOk();
            const double wall = nowMs() - start, cpu = processCpuMs() - cpu0;
            const double others = std::max (0.0, (machineBusyMs() - m0 - cpu) / std::max (1.0, wall * juce::SystemStats::getNumCpus()));
            job = nullptr;   // o grafo sai e o arquivo fecha antes de reler

            audioMs = 0.0;

            if (rendered)
            {
                juce::WavAudioFormat format;

                if (std::unique_ptr<juce::AudioFormatReader> reader (format.createReaderFor (wav.createInputStream().release(), true));
                    reader != nullptr && reader->sampleRate > 0.0)
                    audioMs = 1000.0 * (double) reader->lengthInSamples / reader->sampleRate;
            }

            wav.deleteFile();
            allRendered = allRendered && audioMs > 0.0;
            const auto share = [&] (double v) { return juce::String (audioMs > 0.0 ? 100.0 * v / audioMs : 0.0, 1) + "%"; };
            loads.push_back (audioMs > 0.0 ? std::min (wall, cpu) / audioMs : 1.0);
            rep.lines.add ("  render "_t + juce::String (take) + " de 5: parede " + ms (wall) + " (" + share (wall) + "), CPU do processo "
                           + ms (cpu) + " (" + share (cpu) + "); montar o Edit " + ms (prepareMs) + "; outros processos "
                           + juce::String (juce::roundToInt (100.0 * others)) + "% da máquina");
        }

        const double load = median (loads);
        rep.check (allRendered && load < 1.0, "render do padrão com 128 canais: "_t + juce::String (audioMs / 1000.0, 2) + " s de áudio, "
                                                  + juce::String (100.0 * load, 1) + "% de um núcleo na mediana das 5 (a menor entre a parede e a CPU)");
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
