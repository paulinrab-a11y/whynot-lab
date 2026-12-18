// Teste de carga (12/12, estabilidade e desempenho): um projeto grande de verdade, 100 canais e 50 padrões, montado por
// comandos, e o tempo de cada coisa que o produtor faz nele:
// - montar, toJson, salvar e abrir (com outro projeto aberto antes);
// - os comandos do dia a dia (passo, nota, trocar de padrão, volume, duplicar canal, desfazer), cada um com o motor;
// - o motor reconciliando o projeto inteiro sem mudança;
// - o channel rack e a playlist: atualizar e pintar em 1920x1080;
// - a memória do processo depois de abrir e fechar o projeto 6 vezes (vazamento).
// Os números vão para o relatório; os limites são os de "não trava" para quem clica.
// Relógio (22/12): o limite vale para o tempo de CPU da thread (CpuClock.h), que não incha com builds no fundo; o da
// parede ganha 5 vezes o limite e continua pegando trava de verdade (espera por outra thread ou pelo disco). Com a CPU
// em 100%, o da parede deu passo de 229 ms e render a 88%.

#include "SelfTestKit.h"
#include "TimingKit.h"
#include "CpuClock.h"
#include "../../library/SystemMemory.h"
#include "../../model/WnlFormat.h"
#include "../../ui/ChannelRack.h"
#include "../../ui/Playlist.h"
#include "../../ui/Theme.h"

#include <algorithm>
#include <vector>

namespace whynot::selftest
{

namespace
{
    double nowMs()   { return juce::Time::getMillisecondCounterHiRes(); }

    constexpr double wallSlack = 5.0;   // o relógio da parede pode passar o limite em até 5 vezes (a carga da máquina)
    double lastWall = 0.0;              // a mediana da parede da última medianMs

    /** A mediana do tempo de CPU da thread; a da parede fica em lastWall. */
    template <typename F>
    double medianMs (int n, F&& f)
    {
        std::vector<double> times, walls;

        for (int i = 0; i < n; ++i)
        {
            const auto w0 = nowMs();
            const auto t0 = threadCpuMs();
            f (i);
            times.push_back (threadCpuMs() - t0);
            walls.push_back (nowMs() - w0);
        }

        std::sort (times.begin(), times.end());
        std::sort (walls.begin(), walls.end());
        lastWall = walls.empty() ? 0.0 : walls[walls.size() / 2];
        return times.empty() ? 0.0 : times[times.size() / 2];
    }

    /** CPU abaixo do limite e parede abaixo de 5 vezes ele. */
    bool within (double cpu, double wall, double limit)   { return cpu < limit && wall < wallSlack * limit; }

    juce::String ms (double v)   { return juce::String (v, v < 10.0 ? 2 : 1) + " ms"; }

    void pump (int milliseconds)   { juce::MessageManager::getInstance()->runDispatchLoopUntil (milliseconds); }

    constexpr int loadChannels = 100, loadPatterns = 50;
}

void runLoadSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Carga: 100 canais, 50 padrões (12/12)"_t);

    //--------------------------------------------------------------------------
    // Montar por comandos, num gesto só (como a IA faria)
    const auto t0 = nowMs();
    app.run ("project.new");
    juce::Array<juce::File> kit;

    for (auto& c : model.get().channels)
        if (c.samplePath.isNotEmpty())
            kit.add (model.resolveSample (c.samplePath));

    std::vector<double> addTimes;
    {
        CommandRegistry::ScopedGesture gesture (app.getCommands(), "Montar o projeto de carga");

        for (int i = (int) model.get().channels.size(); i < loadChannels && ! kit.isEmpty(); ++i)
        {
            const auto start = nowMs();
            app.run ("channel.addSampler", args ({ { "path", kit[i % kit.size()].getFullPathName() }, { "name", "Canal " + juce::String (i + 1) },
                                                   { "rootKey", 60 }, { "detectRoot", false } }));
            addTimes.push_back (nowMs() - start);
        }

        for (int pi = 1; pi < loadPatterns; ++pi)
            app.run ("pattern.add", args ({ { "name", "Padrão "_t + juce::String (pi + 1) } }));

        static const char* const grids[] = { "x...x...x...x...", "....x.......x...", "x.x.x.x.x.x.x.x.", "..x...x...x...x.", "x..x..x...x..x.." };
        const auto channels = model.get().channels;
        const auto patterns = model.get().patterns;

        for (size_t pi = 0; pi < patterns.size(); ++pi)
        {
            app.run ("pattern.select", args ({ { "pattern", patterns[pi].id } }));

            for (size_t k = 0; k < 20; ++k)   // 20 canais com batida em cada padrão, girando
                setGrid (app, channels[(pi * 7 + k * 5) % channels.size()].id, grids[(pi + k) % std::size (grids)]);

            for (size_t k = 0; k < 4; ++k)    // 4 canais com 16 notas
            {
                juce::Array<juce::var> notes;

                for (int n = 0; n < 16; ++n)
                    notes.add (noteVar (n * 0.25, 0.25, 36 + (n * 5 + (int) (pi + k)) % 36, false));

                addNotes (app, channels[(pi * 3 + k * 11 + 50) % channels.size()].id, notes);
            }
        }

        app.run ("pattern.select", args ({ { "pattern", patterns.front().id } }));

        for (int b = 0; b < 100; ++b)   // 100 blocos em 5 raias
            app.run ("playlist.addItem", args ({ { "kind", "pattern" }, { "ref", patterns[(size_t) b % patterns.size()].id },
                                                 { "track", 1 + b % 5 }, { "start", (b / 5) * ticksPerBar4 } }));
    }
    pump (100);
    const double buildMs = nowMs() - t0;
    std::sort (addTimes.begin(), addTimes.end());

    const auto& p = model.get();
    int steps = 0, notes = 0;

    for (auto& pat : p.patterns)
    {
        for (auto& [id, list] : pat.notes)   notes += (int) list.size();
        for (auto& [id, list] : pat.steps)   for (auto& s : list) steps += s.on ? 1 : 0;
    }

    const bool built = (int) p.channels.size() >= loadChannels && (int) p.patterns.size() == loadPatterns && p.playlistItems.size() == 100;
    rep.check (built, juce::String ((int) p.channels.size()) + " canais, " + juce::String ((int) p.patterns.size()) + " padrões, "
                          + juce::String (steps) + " passos, " + juce::String (notes) + " notas, " + juce::String ((int) p.playlistItems.size())
                          + " blocos; montado em " + ms (buildMs) + " (pôr um canal: o primeiro "
                          + ms (addTimes.empty() ? 0.0 : addTimes.front()) + ", a mediana " + ms (addTimes.empty() ? 0.0 : addTimes[addTimes.size() / 2])
                          + ", o último " + ms (addTimes.empty() ? 0.0 : addTimes.back()) + ")");

    if (! built)
        return;

    //--------------------------------------------------------------------------
    // Arquivo
    const auto folder = ctx.work.getChildFile ("carga");
    folder.createDirectory();
    const auto file = folder.getChildFile ("Carga.wnl");
    file.deleteFile();

    const double tJson = medianMs (5, [&] (int) { (void) wnl::toJson (model.get()); });
    app.run ("project.save", args ({ { "path", file.getFullPathName() } }));
    const double tSave = medianMs (3, [&] (int) { app.run ("project.save", args ({ { "path", file.getFullPathName() } })); });
    const double wSave = lastWall;

    std::vector<double> opens, openWalls;
    const int memBefore = library::processMemoryMB();

    for (int i = 0; i < 6; ++i)   // abrir e fechar: o motor monta as 100 trilhas de novo cada vez
    {
        app.run ("project.new");
        pump (20);
        const auto start = nowMs();
        const auto cpu0 = threadCpuMs();
        app.run ("project.open", args ({ { "path", file.getFullPathName() } }));
        opens.push_back (threadCpuMs() - cpu0);
        openWalls.push_back (nowMs() - start);
        pump (20);
    }

    const int memAfter = library::processMemoryMB();
    std::sort (opens.begin(), opens.end());
    std::sort (openWalls.begin(), openWalls.end());
    const double tOpen = opens[opens.size() / 2], wOpen = openWalls[openWalls.size() / 2];

    rep.check (model.get().channels.size() == p.channels.size() && within (tSave, wSave, 2000.0) && within (tOpen, wOpen, 15000.0),
               "toJson "_t + ms (tJson) + ", salvar " + ms (tSave) + ", abrir com outro aberto antes " + ms (tOpen)
                   + " (o pior " + ms (opens.back()) + "; CPU da thread, na parede salvar " + ms (wSave) + " e abrir " + ms (wOpen) + ")");

    // vazamento: as 2 primeiras aberturas aquecem os caches (samples, fontes); as 4 seguintes não podem crescer muito
    rep.check (memBefore < 0 || memAfter - memBefore < 400,
               "memória do processo: "_t + juce::String (memBefore) + " MB antes, " + juce::String (memAfter)
                   + " MB depois de abrir e fechar 6 vezes");

    //--------------------------------------------------------------------------
    // O dia a dia, cada comando com o desfazer e o motor
    app.run ("transport.setSongMode", args ({ { "on", false } }));
    const auto& q = model.get();
    const auto kick = q.channels.front().id, lead = q.channels[60].id, last = q.channels.back().id;
    const auto patA = q.patterns[10].id, patB = q.patterns[40].id;
    juce::String track;

    for (auto& m : q.mixer)
        if (! m.isMaster() && track.isEmpty())
            track = m.id;

    const auto reuse0 = app.getCommands().snapshotReuseCount();
    const double tStep = medianMs (11, [&] (int i) { app.run ("steps.set", args ({ { "channel", kick }, { "index", 1 + 2 * (i % 7) }, { "on", i % 2 == 0 } })); pump (0); });
    const double wStep = lastWall;
    const double tNote = medianMs (11, [&] (int i) { addNotes (app, lead, { noteVar (8.0 + i * 0.25, 0.25, 48 + i % 12, false) }); pump (0); });
    const double wNote = lastWall;
    const auto reuse1 = app.getCommands().snapshotReuseCount();
    const double tSelect = medianMs (11, [&] (int i) { app.run ("pattern.select", args ({ { "pattern", i % 2 == 0 ? patA : patB } })); pump (0); });
    const double wSelect = lastWall;
    const double tVolume = medianMs (11, [&] (int i) { app.run ("mixer.setVolume", args ({ { "track", track }, { "db", -3.0 - 0.5 * (i % 5) } })); pump (0); });
    const double wVolume = lastWall;
    const double tDup = medianMs (3, [&] (int) { app.run ("channel.duplicate", args ({ { "channel", last } })); pump (0); });
    const double wDup = lastWall;
    const double tUndo = medianMs (3, [&] (int) { app.run ("edit.undo"); pump (0); });
    const double wUndo = lastWall;
    // um comando que não muda nada (trocar para o padrão que já está aberto) não tira foto nenhuma (12/12)
    const auto current = model.get().currentPattern;
    const double tSync = medianMs (5, [&] (int) { app.getProjector().sync (model.get(), model.projectFolder()); });
    juce::String syncParts;

    for (auto& [name, t] : app.getProjector().lastSyncTimes)
        syncParts << juce::String::fromUTF8 (name) << " " << ms (t) << ", ";

    rep.check (true, "o motor reconciliando sem mudança, por etapa: "_t + syncParts.dropLastCharacters (2));

    // aviso por parte (12/12): mexer só no mixer não reconcilia os 100 canais; mexer num padrão, sim
    {
        const auto hasChannels = [&]
        {
            const auto& times = app.getProjector().lastSyncTimes;
            return std::any_of (times.begin(), times.end(), [] (const auto& t) { return juce::String::fromUTF8 (t.first) == "canais"; });
        };

        app.run ("mixer.setVolume", args ({ { "track", track }, { "db", -4.5 } }));
        const bool mixerSkips = ! hasChannels();
        app.run ("steps.set", args ({ { "channel", kick }, { "index", 7 }, { "on", true } }));
        const bool patternSyncs = hasChannels();
        app.run ("edit.undo");
        rep.check (mixerSkips && patternSyncs, "o volume não reconcilia os canais; o passo, sim"_t);
    }

    // as fotos do desfazer: o texto dos padrões que não mudaram sai do guardado (12/12)
    {
        // o duplicar e o desfazer de canal acima trocaram o rack: o primeiro comando escreve os 50 padrões de novo
        app.run ("steps.set", args ({ { "channel", kick }, { "index", 6 }, { "on", true } }));
        const auto counts0 = app.getCommands().patternJsonCount();
        app.run ("steps.set", args ({ { "channel", kick }, { "index", 5 }, { "on", true } }));
        app.run ("steps.set", args ({ { "channel", kick }, { "index", 5 }, { "on", false } }));
        const auto counts1 = app.getCommands().patternJsonCount();
        wnl::PatternJsonCache cache;
        (void) wnl::toJson (model.get(), &cache);
        // guardada e inteira intercaladas na mesma rodada: a carga da máquina pesa nas duas (TimingKit.h)
        const auto cached = medianRatio (9, [&] (int) { (void) wnl::toJson (model.get(), &cache); }, [&] (int) { (void) wnl::toJson (model.get()); });
        const bool same = wnl::toJson (model.get(), &cache) == wnl::toJson (model.get());
        // a razão dos menores tempos (21/12): com builds no fundo a mediana chegou a 0,82; a dos menores é estável
        rep.check (same && counts1.second - counts0.second <= 2 && cached.best < 0.75,
                   "foto com o texto guardado dos padrões "_t + ms (cached.a) + " (inteira " + ms (cached.b) + ", razão dos menores "
                       + juce::String (cached.best, 2) + ", mediana " + juce::String (cached.ratio, 2) + "), igual byte a byte; em 2 passos, "
                       + juce::String (counts1.first - counts0.first) + " padrões do guardado e " + juce::String (counts1.second - counts0.second)
                       + " escritos");
    }

    const int reused = reuse1.first - reuse0.first, missed = reuse1.second - reuse0.second;
    rep.check (reused >= 18, "a foto do antes reaproveitada da do comando anterior: "_t + juce::String (reused) + " vezes, "
                                 + juce::String (missed) + " com toJson, em 22 passos e notas");
    rep.check (within (tStep, wStep, 100.0) && within (tNote, wNote, 100.0) && within (tSelect, wSelect, 100.0) && within (tVolume, wVolume, 100.0),
               "passo "_t + ms (tStep) + ", nota " + ms (tNote) + ", trocar de padrão " + ms (tSelect) + ", volume " + ms (tVolume)
                   + " (CPU da thread; na parede " + ms (wStep) + ", " + ms (wNote) + ", " + ms (wSelect) + ", " + ms (wVolume) + ")");
    // de onde vem o tempo de um comando: as fotos do desfazer, o normalise e quem escuta o modelo
    const double tCopy = medianMs (5, [&] (int) { Project c = model.get(); (void) (c == model.get()); });
    const double tNotifyMixer = medianMs (5, [&] (int) { model.changed (change::mixer); });
    const double tNotifyPatterns = medianMs (5, [&] (int) { model.changed (change::patterns); });
    const double tNotifyAll = medianMs (3, [&] (int) { model.changed(); });
    // o normalise procurava o canal varrendo a lista em cada raia de cada padrão: custava o mesmo que uma foto (12/12);
    // hoje custa ~metade (razão abaixo de 0,75, medida com as duas intercaladas)
    // normalise e foto intercalados na mesma rodada (TimingKit.h). A razão dos menores tempos (25/12), como a da foto
    // guardada (21/12): com o PC carregado a mediana das razões passou do limite numa integração; o menor de cada lado não sente a carga
    const auto normaliseVsJson = medianRatio (9, [&] (int) { wnl::normalise (model.data()); }, [&] (int) { (void) wnl::toJson (model.get()); });
    rep.check (normaliseVsJson.best < 0.75, "por comando: 2 fotos toJson "_t + ms (2 * normaliseVsJson.b) + ", normalise " + ms (normaliseVsJson.a)
                         + " (razão dos menores " + juce::String (normaliseVsJson.best, 2) + ", mediana " + juce::String (normaliseVsJson.ratio, 2)
                         + " na mesma rodada), copiar e comparar o projeto "
                         + ms (tCopy) + "; avisar quem escuta: mixer " + ms (tNotifyMixer) + ", padrões " + ms (tNotifyPatterns) + ", tudo "
                         + ms (tNotifyAll));

    // "não tira foto" se prova pelos contadores, não pelo tempo: o normalise e a cópia com a comparação já custam perto de
    // uma foto, e a razão dos tempos oscilava em volta de 1 (0,8 a 1,2 na mesma rodada, 12/12)
    const auto shots0 = app.getCommands().snapshotReuseCount();
    const auto json0 = app.getCommands().patternJsonCount();
    const auto sameVsJson = medianRatio (9, [&] (int) { app.run ("pattern.select", args ({ { "pattern", current } })); },
                                         [&] (int) { (void) wnl::toJson (model.get()); });
    const auto shots1 = app.getCommands().snapshotReuseCount();
    const auto json1 = app.getCommands().patternJsonCount();
    const bool noShots = shots1 == shots0 && json1 == json0;
    rep.check (noShots && within (tDup, wDup, 1000.0) && within (tUndo, wUndo, 1000.0) && model.get().channels.size() == p.channels.size(),
               "comando que não muda nada: "_t + (noShots ? "nenhuma foto e nenhum padrão escrito em 9 vezes" : "tirou foto") + ", "
                   + ms (sameVsJson.a) + " (razão " + juce::String (sameVsJson.ratio, 2) + " de uma foto, só informativo)" + ", duplicar canal " + ms (tDup) + ", desfazer " + ms (tUndo) + "; o motor reconciliando tudo sem mudança " + ms (tSync));

    // a foto reaproveitada não pode ser velha: o projeto mudou por fora de um comando (o motor, uma tela) e o desfazer
    // do comando seguinte volta para o projeto mudado, não para o de antes dele
    {
        app.run ("steps.set", args ({ { "channel", kick }, { "index", 3 }, { "on", false } }));
        const double bpmBefore = model.get().bpm;
        model.data().bpm = bpmBefore + 7.0;
        model.changed (change::transport);
        app.run ("steps.set", args ({ { "channel", kick }, { "index", 3 }, { "on", true } }));
        app.run ("edit.undo");
        const auto* pat = model.get().currentPatternPtr();
        const auto it = pat->steps.find (kick);
        const bool stepBack = it != pat->steps.end() && it->second.size() > 3 && ! it->second[3].on;
        rep.check (stepBack && std::abs (model.get().bpm - (bpmBefore + 7.0)) < 0.001,
                   "desfazer depois de uma mudança por fora do comando volta só o comando (BPM "_t + juce::String (model.get().bpm, 1) + ")");
        model.data().bpm = bpmBefore;
        model.changed (change::transport);
    }

    //--------------------------------------------------------------------------
    // As telas, fora da tela, em 1920x1080
    theme::LookAndFeel laf;
    juce::Component host;
    host.setLookAndFeel (&laf);
    host.setSize (1920, 1080);

    std::vector<double> refreshWalls;
    auto timeView = [&] (juce::Component& view, std::function<void()> refresh)
    {
        host.addAndMakeVisible (view);
        view.setBounds (host.getLocalBounds());
        refresh();
        pump (20);
        (void) view.createComponentSnapshot (view.getLocalBounds(), true, 1.0f);
        const double tRefresh = medianMs (5, [&] (int) { refresh(); });
        refreshWalls.push_back (lastWall);
        const double tPaint = medianMs (5, [&] (int) { (void) view.createComponentSnapshot (view.getLocalBounds(), true, 1.0f); });
        host.removeChildComponent (&view);
        return std::pair<double, double> { tRefresh, tPaint };
    };

    const auto& big = model.get();
    ChannelRack rack (app);
    Playlist list (app);
    const auto tRack = timeView (rack, [&] { rack.refresh (big); });
    const auto tList = timeView (list, [&] { list.refresh (big); });
    host.setLookAndFeel (nullptr);

    rep.check (within (tRack.first, refreshWalls[0], 100.0) && within (tList.first, refreshWalls[1], 100.0),
               "channel rack: atualizar "_t + ms (tRack.first) + ", pintar " + ms (tRack.second) + "; playlist: atualizar " + ms (tList.first)
                   + ", pintar " + ms (tList.second));

    //--------------------------------------------------------------------------
    // O áudio dá conta? (12/12) Sem placa de som no autoteste não há xrun para contar: o render do SONG inteiro, com
    // os 100 canais e os 100 blocos, pelo mesmo grafo do Tracktion que toca ao vivo, diz quanto da CPU de um núcleo o
    // projeto pede em média (tempo de render / duração do áudio, contando montar o Edit do render). O pior bloco ao
    // vivo não aparece aqui; com placa, o medidor do app (audio.performance) conta as falhas de buffer.
    {
        juce::AudioBuffer<float> mix;
        double rate = 0.0;
        const auto start = nowMs();
        const auto cpu0 = processCpuMs();
        const bool rendered = app.renderMix (model.get(), true, mix, rate);
        const double wallMs = nowMs() - start, cpuMs = processCpuMs() - cpu0;
        // o menor dos dois: com a máquina cheia vale a CPU do processo (a parede incha); com o render em várias threads,
        // a parede (a CPU soma as threads). Os dois são tetos do que um núcleo precisaria.
        const double renderMs = std::min (wallMs, cpuMs);
        const double audioMs = rendered && rate > 0.0 ? 1000.0 * mix.getNumSamples() / rate : 0.0;
        const double load = audioMs > 0.0 ? renderMs / audioMs : 1.0;
        const float peak = rendered ? mix.getMagnitude (0, mix.getNumSamples()) : 0.0f;

        rep.check (rendered && peak > 0.01f && load < 0.5,
                   "render do SONG inteiro: "_t + juce::String (audioMs / 1000.0, 1) + " s de áudio em " + ms (renderMs) + " (parede "
                       + ms (wallMs) + ", CPU do processo " + ms (cpuMs) + "), " + juce::String (100.0 * load, 1)
                       + "% de um núcleo em média (pico " + juce::String (peak, 2) + ")");
    }

    app.run ("project.new");
    pump (50);
}

} // namespace whynot::selftest
