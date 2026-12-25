// Maratona (24/12, noite da 1.0): uma sessão longa de produtor, à procura do que só aparece depois de horas: memória,
// handles, objetos GDI/USER e threads que sobem a cada volta, e o abrir, o salvar e o quadro que ficam mais lentos.
// Não roda no autoteste normal: só com WHYNOT_MARATONA=<minutos> no ambiente (o workflow maratona.yml, por
// workflow_dispatch), e então só ela. Cada volta: abrir o projeto, tocar, editar, desfazer e refazer, trocar as telas
// (a janela principal fora da tela), pôr e tirar o plugin de teste, autosave, salvar, exportar WAV (e MP3 a cada 5),
// projeto novo. Os números de cada volta vão para o relatório e para maratona.csv ao lado dele; o começo (depois de
// aquecer) é comparado com o fim. Crescimento que segue até o fim é falha.

#include "SelfTestKit.h"
#include <map>
#include "ProcessCounters.h"
#include "../../model/WnlFormat.h"
#include "../../engine/WhynotSampler.h"
#include "../../ui/MainComponent.h"

namespace whynot::selftest
{

namespace
{
    struct Lap
    {
        double minutes = 0;
        ProcessCounters counters;
        double openMs = 0, saveMs = 0, frameMs = 0, exportMs = 0;
        double loadMs = 0, playMs = 0, editMs = 0, screenMs = 0, pluginMs = 0, newMs = 0;   // as partes, para achar quem cresce
        int editUndo = 0;
        int pluginCache = 0;
        int editNodes = 0;     // nós na árvore de estado do Edit depois do projeto novo   // plugins vivos no PluginCache do Edit: o que ninguém segura sai sozinho (timer de 1 s)   // ações guardadas no desfazer do Edit do Tracktion (o app não usa: devia ficar parado)
    };

    /** Quantos nós de cada tipo há na árvore de estado do Edit (o que se acumula de um projeto para o outro). */
    void countNodes (const juce::ValueTree& v, std::map<juce::String, int>& out)
    {
        ++out[v.getType().toString()];

        for (const auto& child : v)
            countNodes (child, out);
    }

    int total (const std::map<juce::String, int>& m)
    {
        int n = 0;

        for (auto& [type, count] : m)
            n += count;

        return n;
    }

    double msSince (double startMs)   { return juce::Time::getMillisecondCounterHiRes() - startMs; }

    double median (std::vector<double> v)
    {
        if (v.empty())
            return 0;

        std::sort (v.begin(), v.end());
        return v[v.size() / 2];
    }

    /** Inclinação dos mínimos quadrados, por volta. */
    double slope (const std::vector<double>& y)
    {
        const double n = (double) y.size();

        if (n < 2)
            return 0;

        double sx = 0, sy = 0, sxy = 0, sxx = 0;

        for (size_t i = 0; i < y.size(); ++i)
        {
            sx += (double) i; sy += y[i]; sxy += (double) i * y[i]; sxx += (double) i * (double) i;
        }

        const double d = n * sxx - sx * sx;
        return d != 0 ? (n * sxy - sx * sy) / d : 0;
    }

    bool writeTone (const juce::File& f, double hz, double seconds)
    {
        const double rate = 48000.0;
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate)
                                   * (1.0f - (float) i / (float) b.getNumSamples()));

        f.getParentDirectory().createDirectory();
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (f.createOutputStream().release());

        if (stream == nullptr)
            return false;

        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        return w != nullptr && w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
}

void runMaratonaSelfTest (SelfTestContext& ctx, double minutes)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };

    rep.section ("Maratona: "_t + juce::String (minutes, 0) + " min de sessão de produtor, à procura de vazamento e lentidão"_t);

    const auto folder = ctx.work.getChildFile ("maratona");
    folder.deleteRecursively();
    const auto tone = folder.getChildFile ("sons").getChildFile ("tom.wav");
    const auto clip = folder.getChildFile ("sons").getChildFile ("voz.wav");
    writeTone (tone, 220.0, 0.8);
    writeTone (clip, 330.0, 2.0);

    // o plugin de teste (build/test_plugins, ao lado do build do app), sem janela na tela
    const auto testPlugins = juce::File::getSpecialLocation (juce::File::currentApplicationFile)
                                 .getParentDirectory().getParentDirectory().getParentDirectory().getChildFile ("test_plugins");
    app.run ("plugins.setFolders", args ({ { "folders", juce::Array<juce::var> { testPlugins.getFullPathName() } } }));
    app.run ("plugins.scan", args ({ { "wait", true }, { "timeoutSeconds", 6 } }));
    app.setPluginWindowFactory ([] (te::Plugin&) { return std::unique_ptr<juce::Component>(); });
    juce::String synthId;
    const auto listed = app.run ("plugins.list");

    if (auto* list = listed.value["plugins"].getArray())
        for (auto& d : *list)
            if (d["name"].toString() == "WHYNOT Teste Synth")
                synthId = d["id"];

    rep.check (synthId.isNotEmpty(), "plugin de teste no catálogo ("_t + testPlugins.getFullPathName() + ")");

    // o projeto da sessão: kit, 808 com slide, synth, sampler, plugin, dois padrões, playlist com áudio, efeitos, automação
    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 140.0 } }));
    const auto kick = channelId (model.get(), "Kick"), hat = channelId (model.get(), "Hat"), b808 = channelId (model.get(), "808");
    setGrid (app, kick, "x.....x...x.....", 110);
    setGrid (app, hat, "x.x.x.x.x.x.x.x.", 80);
    addNotes (app, b808, { noteVar (0, 1.5, 33, false), noteVar (1.5, 1, 40, true), noteVar (3, 1, 36, false) });
    const auto synth = app.run ("channel.addSynth").value["channel"].toString();
    addNotes (app, synth, { noteVar (0, 2, 57, false), noteVar (0, 2, 60, false), noteVar (2, 2, 55, false) });
    const auto sampler = app.run ("channel.addSampler", args ({ { "path", tone.getFullPathName() }, { "name", "Tom" }, { "detectRoot", false } }))
                             .value["channel"].toString();
    addNotes (app, sampler, { noteVar (0.5, 0.5, 60, false), noteVar (2.5, 0.5, 67, false) });

    if (synthId.isNotEmpty())
    {
        const auto plugged = app.run ("channel.addPlugin", args ({ { "plugin", synthId } })).value["channel"].toString();
        addNotes (app, plugged, { noteVar (1, 1, 64, false) });
    }

    const auto firstPattern = model.get().currentPattern;
    app.run ("pattern.add");
    const auto secondPattern = model.get().currentPattern;
    setGrid (app, kick, "x.x...x.x.x.....", 110);
    app.run ("pattern.select", args ({ { "pattern", firstPattern } }));

    for (int bar = 0; bar < 4; ++bar)
        app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", bar }, { "unit", "bars" },
                                             { "ref", bar % 2 == 0 ? firstPattern : secondPattern } }));

    app.run ("playlist.addItem", args ({ { "track", 2 }, { "start", 1 }, { "unit", "bars" }, { "path", clip.getFullPathName() } }));
    const auto bus = app.run ("mixer.addTrack", args ({ { "name", "Bus" } })).value["track"].toString();
    app.run ("channel.setOutput", args ({ { "channel", kick }, { "track", bus } }));
    app.run ("mixer.addInsert", args ({ { "track", bus }, { "type", "comp" } }));
    app.run ("mixer.addInsert", args ({ { "track", masterTrackId }, { "type", "reverb" } }));
    const auto lane = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "mixer" }, { "track", bus }, { "param", "volume" } }) } }))
                          .value["lane"].toString();
    app.run ("automation.setPoints", args ({ { "lane", lane }, { "unit", "bars" },
                                             { "points", juce::Array<juce::var> { args ({ { "t", 0 }, { "value", -12.0 } }),
                                                                                  args ({ { "t", 4 }, { "value", 0.0 } }) } } }));
    app.run ("transport.setSongMode", args ({ { "on", true } }));

    const auto project = folder.getChildFile ("sessao.wnl");
    rep.check (app.run ("project.save", args ({ { "path", project.getFullPathName() } })).ok, "projeto da sessão salvo"_t);
    const auto openedSize = wnl::toJson (model.get()).length();
    // cada volta salva numa cópia de trabalho (por cima, com o history/): o projeto aberto é sempre o mesmo, senão o
    // que cresce é o projeto e não um vazamento (a primeira rodada salvava por cima dele: +1 nota por volta)
    const auto working = folder.getChildFile ("sessao-trabalho.wnl");
    int changedOpens = 0;

    // (25/12) Modo blocos (WHYNOT_MARATONA_BLOCOS=1): qual atividade e qual tipo de projeto fazem o abrir ficar lento.
    // Cada bloco repete abrir + uma atividade + projeto novo; a inclinação do tempo de abrir dentro do bloco diz se
    // aquela atividade acumula alguma coisa (o acumulado dos blocos de antes só desloca o nível, não a inclinação).
    if (juce::SystemStats::getEnvironmentVariable ("WHYNOT_MARATONA_BLOCOS", {}).isNotEmpty())
    {
        // os projetos de um tipo só, a partir do novo sem nenhum canal
        auto emptyProject = [&]
        {
            app.run ("project.new");

            while (! model.get().channels.empty())
                if (! app.run ("channel.remove", args ({ { "channel", model.get().channels.front().id } })).ok)
                    break;
        };
        auto saveAs = [&] (const char* name) { const auto f = folder.getChildFile (name); app.run ("project.save", args ({ { "path", f.getFullPathName() } })); return f; };

        emptyProject();
        const auto onlyEmpty = saveAs ("so-vazio.wnl");
        app.run ("project.new");
        const auto onlySampler = saveAs ("so-sampler.wnl");
        emptyProject();
        if (synthId.isNotEmpty()) app.run ("channel.addPlugin", args ({ { "plugin", synthId } }));
        const auto onlyVst = saveAs ("so-vst3.wnl");
        emptyProject();
        app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "unit", "bars" }, { "path", clip.getFullPathName() } }));
        const auto onlyAudio = saveAs ("so-audio.wnl");

        auto openMs = [&] (const juce::File& f)
        {
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            app.run ("project.open", args ({ { "path", f.getFullPathName() } }));
            return msSince (t0);
        };

        auto block = [&] (const juce::String& name, const juce::File& opened, int count, std::function<void (int)> activity)
        {
            std::vector<double> times;
            const auto nodes0 = [&] { std::map<juce::String, int> m; countNodes (app.getEdit().state, m); return total (m); }();
            const double mb0 = processCounters().privateMB;

            for (int i = 0; i < count; ++i)
            {
                times.push_back (openMs (opened));
                activity (i);
                app.run ("project.new");
                pump (20);
            }

            // as 10 primeiras voltas aquecem; a inclinação das outras, em ms por 100 voltas
            const std::vector<double> rest (times.begin() + juce::jmin (10, count / 2), times.end());
            const double per100 = slope (rest) * 100.0;
            std::map<juce::String, int> m;
            countNodes (app.getEdit().state, m);
            rep.lines.add ("  bloco " + name + ": " + juce::String (count) + " voltas, abrir de " + juce::String (median (std::vector<double> (rest.begin(), rest.begin() + 5)), 1)
                           + " a " + juce::String (median (std::vector<double> (rest.end() - 5, rest.end())), 1) + " ms (" + juce::String (per100, 2) + " ms por 100 voltas), memória "_t
                           + juce::String (processCounters().privateMB - mb0, 1) + " MB, nós do Edit "_t + juce::String (nodes0) + " -> " + juce::String (total (m)));
            rep.flush();
            return per100;
        };

        juce::StringArray growing;
        auto note = [&] (const juce::String& name, double per100) { if (per100 > 1.0) growing.add (name + " (+" + juce::String (per100, 1) + " ms/100)"); };

        // (25/12, 2ª rodada de blocos) a 1ª mostrou que só abrir e novo já sobe (+3,9 ms/100 com o projeto da sessão,
        // +1,4 com só o kit; vazio, só VST3 e só áudio ficam planos). Agora: qual etapa da sincronia do Projector
        // sobe (lastSyncTimes da última sincronia do abrir), e quanto do abrir fica fora dela.
        auto stages = [&] (const juce::String& name, const juce::File& opened, int count, bool clearEditUndo)
        {
            std::map<juce::String, std::vector<double>> byStage;
            std::vector<double> outside, whole;

            for (int i = 0; i < count; ++i)
            {
                const double ms = openMs (opened);
                double inSync = 0;

                for (auto& [stage, t] : app.getProjector().lastSyncTimes)
                {
                    byStage[juce::String::fromUTF8 (stage)].push_back (t);   // os nomes das etapas têm acento
                    inSync += t;
                }

                whole.push_back (ms);
                outside.push_back (ms - inSync);
                app.run ("project.new");
                pump (20);

                // (5ª) o histórico de desfazer do Edit do Tracktion: o app nunca o limpa; tirá-lo acaba com a subida?
                if (clearEditUndo)
                    app.getEdit().getUndoManager().clearUndoHistory();
            }

            auto per100 = [] (const std::vector<double>& v) { return slope (std::vector<double> (v.begin() + juce::jmin ((int) v.size() / 2, 20), v.end())) * 100.0; };
            juce::StringArray parts;
            auto& um = app.getEdit().getUndoManager();
            {
                // (6ª) o Settings.xml do Tracktion (PropertiesFile: busca linear nas chaves): cada trilha guarda ali as
                // entradas de áudio e MIDI dela? Quantas chaves, de que tipo, e quanto custa uma busca
                auto& props = app.getEngine().getPropertyStorage().getPropertiesFile().getAllProperties();
                std::map<juce::String, int> byPrefix;

                for (auto& k : props.getAllKeys())
                    ++byPrefix[k.upToFirstOccurrenceOf ("_", false, false)];

                juce::StringArray kinds;

                for (auto& [prefix, n] : byPrefix)
                    kinds.add (prefix + " x" + juce::String (n));

                const auto t0 = juce::Time::getMillisecondCounterHiRes();

                for (int k = 0; k < 100; ++k)
                    juce::ignoreUnused (props.getValue ("nao_existe_" + juce::String (k), {}));

                parts.add ("Settings.xml: "_t + juce::String (props.size()) + " chaves (" + kinds.joinIntoString (", ") + "), busca "
                           + juce::String (msSince (t0) / 100.0, 4) + " ms");
            }
            parts.add ("desfazer do Edit no fim: "_t + juce::String (um.getNumberOfUnitsTakenUpByStoredCommands()) + " unidades, pode desfazer "
                       + juce::String (um.canUndo() ? "sim" : "não"_t));

            for (auto& [stage, v] : byStage)
                parts.add (stage + " " + juce::String (per100 (v), 2));

            rep.lines.add ("  bloco " + name + ": " + juce::String (count) + " voltas; abrir " + juce::String (per100 (whole), 2)
                           + " ms por 100 voltas, fora da sincronia " + juce::String (per100 (outside), 2) + "; por etapa: "_t + parts.joinIntoString (", "));
            rep.flush();
            note (name, per100 (whole));
        };

        // (25/12, 3ª rodada) a 2ª mostrou que o que sobe é a sincronia de canais e a de mixer, meio a meio: as duas criam
        // e apagam trilhas do Tracktion. Aqui, só isso, sem o app: criar e apagar trilhas num Edit novo, num segundo
        // Edit novo (o motor guarda algo entre Edits?) e no Edit do app. Inclinação em ms por 100 ciclos.
        auto tracksCycle = [&] (te::Edit& edit, const juce::String& name, int count, bool withSampler)
        {
            std::vector<double> ins, del;

            for (int i = 0; i < count; ++i)
            {
                auto t0 = juce::Time::getMillisecondCounterHiRes();
                auto tracks = te::getAudioTracks (edit);
                auto track = edit.insertNewAudioTrack (te::TrackInsertPoint (nullptr, tracks.isEmpty() ? nullptr : tracks.getLast()), nullptr);

                // (4ª rodada) só criar e apagar não sobe: agora o que o syncMixer e o syncChannels fazem a mais,
                // nome, fader e pan, e (variante "com sampler") o instrumento do canal
                if (track != nullptr)
                {
                    track->setName ("Trilha " + juce::String (i % 9));

                    if (auto* vol = track->getVolumePlugin())
                    {
                        vol->setVolumeDb (-6.0f + (float) (i % 5));
                        vol->setPan (0.1f * (float) (i % 3));
                    }

                    if (withSampler)
                        if (auto plugin = edit.getPluginCache().createNewPlugin (WhynotSamplerPlugin::xmlTypeName, {}))
                            track->pluginList.insertPlugin (plugin, 0, nullptr);
                }

                ins.push_back (msSince (t0));

                t0 = juce::Time::getMillisecondCounterHiRes();
                edit.deleteTrack (track.get());
                track = nullptr;
                del.push_back (msSince (t0));

                if (i % 20 == 19)
                    pump (5);   // os timers do Edit e do cache de plugins andam como no app
            }

            auto per100 = [] (const std::vector<double>& v) { return slope (std::vector<double> (v.begin() + juce::jmin ((int) v.size() / 2, 20), v.end())) * 100.0; };
            auto first = [] (const std::vector<double>& v) { return median (std::vector<double> (v.begin(), v.begin() + juce::jmin ((int) v.size(), 20))); };
            rep.lines.add ("  trilhas " + name + ": " + juce::String (count) + " ciclos; criar começa em " + juce::String (first (ins), 3) + " ms e sobe "
                           + juce::String (per100 (ins), 3) + " ms por 100; apagar começa em " + juce::String (first (del), 3) + " ms e sobe "
                           + juce::String (per100 (del), 3) + " ms por 100");
            rep.flush();
            note ("trilhas " + name, per100 (ins) + per100 (del));
        };

        {
            auto fresh = te::Edit::createSingleTrackEdit (app.getEngine());
            tracksCycle (*fresh, "com nome, fader e pan, num Edit novo"_t, 1000, false);
            tracksCycle (*fresh, "com sampler, no mesmo Edit novo"_t, 1000, true);
        }
        tracksCycle (app.getEdit(), "com nome, fader e pan, no Edit do app"_t, 600, false);
        tracksCycle (app.getEdit(), "com sampler, no Edit do app"_t, 600, true);
        app.run ("project.new");

        stages ("projeto da sessão"_t, project, 300, false);

        // (7ª) quanto o desfazer do Edit do Tracktion (nunca limpo pelo app) ocupa: a memória antes e depois de limpar
        {
            app.run ("project.open", args ({ { "path", project.getFullPathName() } }));
            pump (200);
            auto& um = app.getEdit().getUndoManager();
            const auto units = um.getNumberOfUnitsTakenUpByStoredCommands();
            const double before = processCounters().privateMB;
            um.clearUndoHistory();
            pump (500);
            const double after = processCounters().privateMB;
            rep.lines.add ("  desfazer do Edit: "_t + juce::String (units) + " unidades; memória privada "_t + juce::String (before, 1) + " -> "
                           + juce::String (after, 1) + " MB ao limpar ("_t + juce::String (before - after, 1) + " MB)");
            rep.flush();
        }

        juce::ignoreUnused (onlyEmpty, onlyVst, onlyAudio, block);   // os blocos por atividade da 1ª rodada ficam para a próxima caçada

        rep.check (growing.isEmpty(), "nenhum bloco faz o abrir subir mais de 1 ms por 100 voltas"_t
                                          + (growing.isEmpty() ? juce::String() : ": " + growing.joinIntoString (", ")));
        app.run ("project.new");
        return;
    }

    // a janela de cada volta: pinta numa imagem de software do tamanho dela (o trabalho de CPU do paint, como no Fluidity)
    juce::Image canvas;
    auto paintMs = [&canvas] (juce::Component& c)
    {
        if (canvas.getWidth() != c.getWidth() || canvas.getHeight() != c.getHeight())
            canvas = juce::Image (juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());

        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        juce::Graphics g (canvas);
        c.paintEntireComponent (g, true);
        return msSince (t0);
    };

    std::vector<Lap> laps;
    const auto csv = rep.file.getSiblingFile ("maratona.csv");
    csv.replaceWithText ("volta;minutos;memoria_mb;handles;gdi;user;threads;abrir_ms;salvar_ms;quadro_ms;exportar_ms;ler_wnl_ms;tocar_ms;editar_ms;telas_ms;plugin_ms;novo_ms;desfazer_edit;plugins_no_cache;nos_do_edit\n");
    const auto wavOut = folder.getChildFile ("render").getChildFile ("volta.wav");
    const auto mp3Out = folder.getChildFile ("render").getChildFile ("volta.mp3");
    wavOut.getParentDirectory().createDirectory();
    const auto started = juce::Time::getMillisecondCounterHiRes();
    int refused = 0;
    std::map<juce::String, int> nodesEarly;
    juce::String firstRefusal;

    auto run = [&] (const juce::String& cmd, const juce::var& a = {})
    {
        const auto r = app.run (cmd, a);

        if (! r.ok && refused++ == 0)
            firstRefusal = cmd + " (" + r.error + ")";

        return r;
    };

    for (int i = 0; msSince (started) < minutes * 60000.0; ++i)
    {
        Lap lap;

        auto t = juce::Time::getMillisecondCounterHiRes();
        {
            Project scratch;   // só a leitura do arquivo, sem o app: separa o parse do resto do abrir
            wnl::load (project, scratch, nullptr);
        }
        lap.loadMs = msSince (t);

        t = juce::Time::getMillisecondCounterHiRes();
        run ("project.open", args ({ { "path", project.getFullPathName() } }));
        lap.openMs = msSince (t);

        if (wnl::toJson (model.get()).length() != openedSize)
            ++changedOpens;

        t = juce::Time::getMillisecondCounterHiRes();
        run ("transport.play");
        pump (250);
        run ("transport.stop");
        lap.playMs = msSince (t);
        t = juce::Time::getMillisecondCounterHiRes();

        // editar, desfazer e refazer: notas, passos, efeito e volume (cada volta um pouco diferente)
        const auto k808 = channelId (model.get(), "808"), kHat = channelId (model.get(), "Hat");
        addNotes (app, k808, { noteVar (2 + (i % 4) * 0.25, 0.25, 36 + i % 7, i % 2 == 0) });
        setGrid (app, kHat, i % 2 == 0 ? "xxxxxxxxxxxxxxxx" : "x...x...x...x...", 70 + i % 30);
        run ("mixer.addInsert", args ({ { "track", masterTrackId }, { "type", i % 2 == 0 ? "delay" : "eq" } }));
        run ("mixer.setVolume", args ({ { "track", masterTrackId }, { "db", -1.0 - (i % 6) } }));
        run ("edit.undo");
        run ("edit.undo");
        run ("edit.undo");
        run ("edit.redo");
        lap.editMs = msSince (t);
        t = juce::Time::getMillisecondCounterHiRes();

        // trocar de tela: a janela principal nasce, mostra as quatro telas e morre a cada volta
        {
            MainComponent screen (app);
            screen.setSize (1440, 900);
            double worst = 0;

            for (auto v : { View::playlist, View::channelRack, View::pianoRoll, View::projects })
            {
                screen.showView (v);
                pump (10);
                paintMs (screen);   // a primeira pintura da tela aquece os caches
                worst = juce::jmax (worst, median ({ paintMs (screen), paintMs (screen), paintMs (screen) }));
            }

            lap.frameMs = worst;
        }

        lap.screenMs = msSince (t);
        t = juce::Time::getMillisecondCounterHiRes();

        // pôr e tirar o plugin de teste
        if (synthId.isNotEmpty())
        {
            const auto ch = run ("channel.addPlugin", args ({ { "plugin", synthId } })).value["channel"].toString();
            run ("plugin.setParameter", args ({ { "channel", ch }, { "parameter", "Volume" }, { "value", 0.2 + 0.01 * (i % 50) } }));
            run ("channel.remove", args ({ { "channel", ch } }));
        }

        lap.pluginMs = msSince (t);
        app.makeAutosaveDue();
        app.serviceAutosave();

        t = juce::Time::getMillisecondCounterHiRes();
        run ("project.save", args ({ { "path", working.getFullPathName() } }));
        lap.saveMs = msSince (t);

        t = juce::Time::getMillisecondCounterHiRes();
        run ("project.exportWav", args ({ { "path", wavOut.getFullPathName() } }));
        lap.exportMs = msSince (t);

        if (i % 5 == 4)
            run ("project.exportMp3", args ({ { "path", mp3Out.getFullPathName() } }));

        t = juce::Time::getMillisecondCounterHiRes();
        run ("project.new");
        lap.newMs = msSince (t);
        pump (50);   // o que se solta depois (mensagens assíncronas) sai antes da medida

        lap.counters = processCounters();
        lap.editUndo = app.getEdit().getUndoManager().getNumActionsInCurrentTransaction();
        lap.pluginCache = app.getEdit().getPluginCache().getPlugins().size();
        std::map<juce::String, int> nodes;
        countNodes (app.getEdit().state, nodes);
        lap.editNodes = total (nodes);

        if (i == 20)
            nodesEarly = nodes;   // depois de aquecer: a base para ver o que cresce
        lap.minutes = msSince (started) / 60000.0;
        laps.push_back (lap);

        const auto& c = lap.counters;
        const auto row = juce::StringArray { juce::String (i + 1), juce::String (lap.minutes, 2), juce::String (c.privateMB, 1),
                                             juce::String (c.handles), juce::String (c.gdi), juce::String (c.user), juce::String (c.threads),
                                             juce::String (lap.openMs, 1), juce::String (lap.saveMs, 1), juce::String (lap.frameMs, 2),
                                             juce::String (lap.exportMs, 0), juce::String (lap.loadMs, 1), juce::String (lap.playMs, 0),
                                             juce::String (lap.editMs, 1), juce::String (lap.screenMs, 0), juce::String (lap.pluginMs, 1),
                                             juce::String (lap.newMs, 1), juce::String (lap.editUndo), juce::String (lap.pluginCache), juce::String (lap.editNodes) };
        csv.appendText (row.joinIntoString (";") + "\n");
        // uma linha por volta: o vigia de travada olha a hora do relatório
        rep.lines.add ("  volta " + row[0] + " (" + row[1] + " min): " + row[2] + " MB, " + row[3] + " handles, GDI " + row[4]
                       + ", USER " + row[5] + ", " + row[6] + " threads; abrir " + row[7] + " ms, salvar " + row[8] + " ms, quadro "
                       + row[9] + " ms, exportar " + row[10] + " ms; ler " + row[11] + ", editar " + row[13] + ", plugin " + row[15]
                       + ", novo " + row[16] + " ms; desfazer do Edit " + row[17] + ", plugins no cache " + row[18] + ", nós do Edit "_t + row[19]);
        rep.flush();
    }

    const int n = (int) laps.size();

    // quem está no cache no fim, por tipo: o que sobra é o que alguém segura
    {
        std::map<juce::String, int> byType;

        for (auto* plugin : app.getEdit().getPluginCache().getPlugins())
            ++byType[plugin->getPluginType() + " (" + plugin->getName() + ")"];

        juce::StringArray parts;

        for (auto& [type, count] : byType)
            parts.add (type + " x" + juce::String (count));

        rep.lines.add ("  plugins no cache do Edit no fim, por tipo: "_t + parts.joinIntoString (", "));

        std::map<juce::String, int> nodesLate;
        countNodes (app.getEdit().state, nodesLate);
        juce::StringArray grew;

        for (auto& [type, count] : nodesLate)
            if (count != nodesEarly[type])
                grew.add (type + " " + juce::String (nodesEarly[type]) + " -> " + juce::String (count));

        rep.lines.add ("  nós do Edit que mudaram da volta 21 ao fim: "_t + (grew.isEmpty() ? juce::String ("nenhum") : grew.joinIntoString (", ")));
        rep.flush();
    }
    rep.check (changedOpens == 0, "o projeto aberto em cada volta é sempre o mesmo ("_t + juce::String (changedOpens) + " voltas diferentes)");
    rep.check (refused == 0, "nenhum comando recusado nas voltas"_t + (refused == 0 ? juce::String() : ": " + juce::String (refused) + ", o primeiro " + firstRefusal));

    if (n < 15)
    {
        rep.check (false, "voltas suficientes para comparar: "_t + juce::String (n) + " (mínimo 15)"_t);
        return;
    }

    // aquecer: o primeiro quinto (no mínimo 3 voltas) enche caches, fontes e pools; depois disso, o começo contra o fim
    const int warm = juce::jmax (3, n / 5);
    const int window = juce::jmax (5, (n - warm) / 5);
    const auto load = juce::String (n) + " voltas em " + juce::String (laps.back().minutes, 1) + " min, aquecimento de "_t
                      + juce::String (warm) + ", média de "_t + juce::String (window) + " voltas no começo e no fim"_t;

    auto compare = [&] (const juce::String& what, auto get, double allowed, const char* unit, bool timing)
    {
        std::vector<double> all, head, tail;

        for (int i = warm; i < n; ++i)
            all.push_back (get (laps[(size_t) i]));

        head.assign (all.begin(), all.begin() + window);
        tail.assign (all.end() - window, all.end());
        const double a = median (head), b = median (tail), perLap = slope (all);
        const double limit = timing ? a * 0.5 + allowed : allowed;
        // falha só se o fim está acima do começo E a reta de todas as voltas sobe o mesmo tanto: um pico solto não conta
        const bool grows = b - a > limit && perLap * (double) all.size() > limit;
        rep.check (! grows, what + ": começo "_t + juce::String (a, timing ? 1 : 0) + " " + unit + ", fim " + juce::String (b, timing ? 1 : 0)
                                + " " + unit + " (" + juce::String (perLap, 3) + " " + unit + " por volta; limite +" + juce::String (limit, 1) + " " + unit
                                + "; " + load + ")");
    };

    compare ("memória privada"_t, [] (const Lap& l) { return l.counters.privateMB; }, 25.0, "MB", false);
    compare ("handles"_t, [] (const Lap& l) { return (double) l.counters.handles; }, 50.0, "", false);
    compare ("objetos GDI"_t, [] (const Lap& l) { return (double) l.counters.gdi; }, 25.0, "", false);
    compare ("objetos USER"_t, [] (const Lap& l) { return (double) l.counters.user; }, 25.0, "", false);
    compare ("threads"_t, [] (const Lap& l) { return (double) l.counters.threads; }, 4.0, "", false);
    compare ("tempo de abrir"_t, [] (const Lap& l) { return l.openMs; }, 5.0, "ms", true);
    compare ("tempo de salvar"_t, [] (const Lap& l) { return l.saveMs; }, 5.0, "ms", true);
    compare ("tempo do quadro (pior tela)"_t, [] (const Lap& l) { return l.frameMs; }, 2.0, "ms", true);
    compare ("tempo de ler o .wnl (sem o app)"_t, [] (const Lap& l) { return l.loadMs; }, 2.0, "ms", true);
    compare ("tempo de editar e desfazer"_t, [] (const Lap& l) { return l.editMs; }, 5.0, "ms", true);
    compare ("tempo de pôr e tirar o plugin"_t, [] (const Lap& l) { return l.pluginMs; }, 5.0, "ms", true);
    compare ("tempo do projeto novo"_t, [] (const Lap& l) { return l.newMs; }, 5.0, "ms", true);
    compare ("nós na árvore do Edit depois do projeto novo"_t, [] (const Lap& l) { return (double) l.editNodes; }, 50.0, "", false);
    compare ("plugins vivos no cache do Edit"_t, [] (const Lap& l) { return (double) l.pluginCache; }, 20.0, "", false);
    compare ("ações no desfazer do Edit do Tracktion"_t, [] (const Lap& l) { return (double) l.editUndo; }, 200.0, "", false);
    compare ("tempo de exportar"_t, [] (const Lap& l) { return l.exportMs; }, 50.0, "ms", true);

    app.run ("project.new");
}

} // namespace whynot::selftest
