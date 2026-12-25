// Autoteste da trilha montada já na ordem do Tracktion (24/12, fluido-trilha-ordem).
//
// O Tracktion põe cada clipe novo no fim da trilha, depois dos plugins, e o ClipList reordena a trilha um clipe por vez,
// reordenando a lista inteira a cada movimento: ligar o SONG com 800 blocos levava 89 s, com 2000 mais de 10 min. O
// Projector agora leva os poucos nós de plugin, saída e LFO para o fim de uma vez (Projector::keepTrackOrder) e acha o
// clipe velho de cada clipe novo pelo começo. Aqui: o som e a ordem dos efeitos não mudam, a edição depois de montado
// dá o mesmo que montar do zero, os clipes não trocam de identidade, e o tempo deixou de crescer ao quadrado.

#include "SelfTestKit.h"
#include "../../engine/Projector.h"

#include <algorithm>
#include <set>

namespace whynot::selftest
{

namespace
{
    constexpr double rate = 48000.0;

    double nowMs()   { return juce::Time::getMillisecondCounterHiRes(); }
    void pump (int ms)   { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
    juce::String ms (double v)   { return juce::String (v, 1) + " ms"; }

    juce::File writeTone (const juce::File& f)
    {
        // 1 s de 330 Hz em estéreo: o bloco de áudio
        juce::AudioBuffer<float> b (2, (int) rate);

        for (int i = 0; i < b.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                b.setSample (c, i, 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 330.0 * i / rate));

        f.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (f.createOutputStream().release());
        juce::WavAudioFormat wav;

        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());

        return f;
    }

    /** O render do Exportar (RenderJob::prepare), num Edit que já está montado (o mesmo do BpmLive). */
    bool renderEdit (te::Edit& edit, double seconds, const juce::File& out)
    {
        out.deleteFile();

        te::Renderer::Parameters params (edit);
        params.destFile = out;
        params.audioFormat = edit.engine.getAudioFileFormatManager().getWavFormat();
        params.bitDepth = 24;
        params.sampleRateForAudio = rate;
        params.blockSizeForAudio = 512;
        params.time = { te::TimePosition(), te::TimePosition::fromSeconds (seconds) };
        params.usePlugins = true;
        params.useMasterPlugins = true;
        params.canRenderInMono = false;
        params.checkNodesForAudio = false;
        params.ditheringEnabled = false;

        te::Edit::ScopedRenderStatus status (edit, true);
        std::atomic<float> progress { 0.0f };
        auto task = te::render_utils::createRenderTask (params, "Autoteste da ordem da trilha", &progress, nullptr);

        if (task == nullptr)
            return false;

        while (task->runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain)
        {}

        const bool ok = task->errorMessage.isEmpty();
        task = nullptr;
        return ok && out.existsAsFile();
    }

    /** Um Edit montado do zero por um Projector, como o do Exportar. */
    struct Fresh
    {
        std::unique_ptr<te::Edit> edit;
        std::unique_ptr<Projector> projector;
    };

    Fresh buildFresh (AppController& app, const Project& p, const juce::File& folder)
    {
        Fresh f;
        f.edit = te::Edit::createSingleTrackEdit (app.getEngine(), te::Edit::forRendering);
        f.projector = std::make_unique<Projector> (*f.edit, app.getSampleCache(), Projector::Mode::song, 1, nullptr);
        f.projector->sync (p, folder);
        pump (200);   // o que o Tracktion deixa para depois (a ordem dos clipes, os crossfades)
        return f;
    }

    /** Cada trilha (por nome: a ordem das trilhas no Edit é a de criação, que não muda o som), e dentro dela os nós na
        ordem da árvore: clipes (começo e duração), plugins (tipo) e os outros. */
    juce::String signature (te::Edit& edit)
    {
        juce::StringArray tracks;

        for (auto* t : te::getAudioTracks (edit))
        {
            juce::String s;
            s << t->getName() << ":";

            for (int i = 0; i < t->state.getNumChildren(); ++i)
            {
                const auto c = t->state.getChild (i);

                if (te::Clip::isClipState (c))
                    s << " clip@" << juce::String ((double) c[te::IDs::start], 6) << "+" << juce::String ((double) c[te::IDs::length], 6);
                else if (c.hasType (te::IDs::PLUGIN))
                    s << " fx:" << c[te::IDs::type].toString();
                else
                    s << " " << c.getType().toString();
            }

            tracks.add (s);
        }

        tracks.sort (false);
        return tracks.joinIntoString ("\n");
    }

    /** "" se iguais; senão a primeira trilha diferente das duas, para o relatório dizer onde. */
    juce::String firstDifference (const juce::String& a, const juce::String& b)
    {
        const auto x = juce::StringArray::fromLines (a), y = juce::StringArray::fromLines (b);

        for (int i = 0; i < juce::jmax (x.size(), y.size()); ++i)
            if (x[i] != y[i])
                return " [vivo: " + x[i].substring (0, 160) + " | do zero: " + y[i].substring (0, 160) + "]";

        return {};
    }

    /** Os passos em todos os canais do kit: cada bloco de padrão vira um clipe em cada trilha. */
    void fillKit (AppController& app)
    {
        for (auto& c : app.getModel().get().channels)
            if (c.kind == "sampler")
                setGrid (app, c.id, "x...x.x.x...x.x.");
    }

    /** `lanes` raias com `bars` blocos do padrão atual cada, compasso a compasso. */
    void fillPlaylist (AppController& app, int lanes, int bars)
    {
        auto& model = app.getModel();

        while ((int) model.get().playlistTracks.size() < lanes)
            if (! app.run ("playlist.addTrack").ok)
                return;

        for (int lane = 1; lane <= lanes; ++lane)
            for (int bar = 0; bar < bars; ++bar)
                app.run ("playlist.addItem", args ({ { "kind", "pattern" }, { "track", lane }, { "start", bar * ticksPerBar4 } }));
    }
}

void runTrackOrderSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto folder = ctx.work.getChildFile ("trilha-ordem");
    folder.createDirectory();

    rep.section ("Trilha já na ordem do Tracktion: o som igual e o SONG com muitos blocos sem travar (24/12)"_t);

    //--------------------------------------------------------------------------
    // Um projeto com tudo que monta a trilha: efeitos em fila, envio, automação, LFO, fader, pan, áudio e padrão
    app.run ("project.new");
    fillKit (app);
    const auto& p0 = model.get();
    const auto kick = channelId (p0, "Kick"), clap = channelId (p0, "Clap"), hat = channelId (p0, "Hat");
    const auto kickMx = p0.findChannel (kick) != nullptr ? p0.findChannel (kick)->output : juce::String();
    const auto clapMx = p0.findChannel (clap) != nullptr ? p0.findChannel (clap)->output : juce::String();

    auto addInsert = [&] (const juce::String& track, const char* type)
    {
        return app.run ("mixer.addInsert", args ({ { "track", track }, { "type", type } })).value["insert"].toString();
    };
    const auto eq = addInsert (kickMx, "eq"), comp = addInsert (kickMx, "comp"), delay = addInsert (kickMx, "delay");
    const auto bus = app.run ("mixer.addTrack", args ({ { "name", "Reverb" } })).value["track"].toString();
    const auto reverb = addInsert (bus, "reverb");
    const bool sent = app.run ("mixer.setSend", args ({ { "track", kickMx }, { "to", bus }, { "db", -6.0 } })).ok;
    const auto lane = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "insert" }, { "track", kickMx }, { "insert", comp },
                                                                                 { "param", "threshold" } }) } })).value["lane"].toString();
    const bool pointsOk = app.run ("automation.setPoints", args ({ { "lane", lane }, { "unit", "bars" },
                                                                   { "points", juce::Array<juce::var> { args ({ { "t", 0 }, { "v", 0.2 } }),
                                                                                                        args ({ { "t", 3 }, { "v", 0.9 } }) } } })).ok;
    const bool lfoOk = app.run ("channel.setSampler", args ({ { "channel", hat }, { "lfoTarget", 2 }, { "lfoHz", 3.0 }, { "lfoAmount", 0.6 } })).ok;
    const bool faderOk = app.run ("mixer.setVolume", args ({ { "track", clapMx }, { "db", -4.0 } })).ok
                         && app.run ("mixer.setPan", args ({ { "track", clapMx }, { "pan", 0.4 } })).ok;

    // duas raias com o mesmo padrão nos mesmos compassos: dois clipes no mesmo começo na mesma trilha
    fillPlaylist (app, 2, 4);
    const auto tone = writeTone (folder.getChildFile ("tom.wav"));
    const bool audioOk = app.run ("playlist.addItem", args ({ { "path", tone.getFullPathName() }, { "track", 3 }, { "start", ticksPerBar4 } })).ok;
    app.run ("transport.setSongMode", args ({ { "on", true } }));
    pump (200);

    rep.check (eq.isNotEmpty() && comp.isNotEmpty() && delay.isNotEmpty() && reverb.isNotEmpty() && sent && lane.isNotEmpty() && pointsOk
                   && lfoOk && faderOk && audioOk && model.get().playlistItems.size() == 9,
               "projeto com 3 efeitos em fila, envio para um reverb, automação do comp, LFO no hat, fader, pan, áudio e 8 blocos de padrão"_t);

    // 1) o som igual: o mesmo projeto exportado com e sem a arrumação, amostra por amostra
    {
        auto exportSong = [&] (bool keep, const char* name)
        {
            Projector::keepTrackOrder = keep;
            const auto f = folder.getChildFile (name);
            app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "what", "song" } }));
            Projector::keepTrackOrder = true;
            return readWav (f);
        };
        const auto before = exportSong (false, "como-antes.wav"), after = exportSong (true, "arrumada.wav");
        rep.check (before.valid && after.valid && before.buffer.getNumSamples() == after.buffer.getNumSamples() && maxDiff (before, after) == 0.0f
                       && peakDb (after) > -30.0f,
                   "exportar com e sem a arrumação dá o mesmo WAV, amostra por amostra (pico "_t + juce::String (peakDb (after), 1) + " dB)");

        Projector::keepTrackOrder = false;
        auto old = buildFresh (app, model.get(), model.projectFolder());
        Projector::keepTrackOrder = true;
        auto now = buildFresh (app, model.get(), model.projectFolder());
        const auto a = signature (*old.edit), b = signature (*now.edit);
        rep.check (a == b && a.contains ("fx:") && a.contains ("clip@"),
                   "e a trilha fica na mesma ordem que o Tracktion deixava sozinho: clipes, plugins e saídas, cada efeito no seu lugar"_t);
    }

    // 3) achar o clipe velho pelo começo: os que não mudaram ficam os mesmos, e nenhum velho fica para trás
    {
        auto clipsOf = [&] (const juce::String& channel)
        {
            std::vector<te::Clip*> out;

            if (auto* t = app.getProjector().trackFor (channel))
                for (auto* c : t->getClips())
                    out.push_back (c);

            return out;
        };
        const auto kickBefore = clipsOf (kick), clapBefore = clipsOf (clap);
        juce::String moved;

        for (auto& item : model.get().playlistItems)
            if (item.kind == "pattern" && item.track == model.get().playlistTracks[1].id && item.start == ticksPerBar4)
                moved = item.id;

        const bool movedOk = app.run ("playlist.updateItem", args ({ { "item", moved }, { "start", 6 * ticksPerBar4 } })).ok;
        pump (200);
        const auto kickAfter = clipsOf (kick), clapAfter = clipsOf (clap);
        auto kept = [] (const std::vector<te::Clip*>& before, const std::vector<te::Clip*>& after)
        {
            const std::set<te::Clip*> now (after.begin(), after.end());
            return (int) std::count_if (before.begin(), before.end(), [&] (te::Clip* c) { return now.count (c) > 0; });
        };
        auto fresh = buildFresh (app, model.get(), model.projectFolder());
        rep.check (movedOk && kickBefore.size() == 8 && kickAfter.size() == 8 && clapAfter.size() == 8
                       && kept (kickBefore, kickAfter) >= 7 && kept (clapBefore, clapAfter) >= 7,
                   "mover um dos dois blocos do mesmo começo: os outros clipes do kick e do clap ficam os mesmos ("_t
                       + juce::String (kept (kickBefore, kickAfter)) + " de " + juce::String ((int) kickBefore.size()) + " e "
                       + juce::String (kept (clapBefore, clapAfter)) + " de " + juce::String ((int) clapBefore.size()) + ")");
        const auto liveSig = signature (app.getEdit()), freshSig = signature (*fresh.edit);
        rep.check (liveSig == freshSig, "e a trilha fica igual à de um projeto montado do zero: nenhum clipe velho para trás, cada um no seu começo"_t
                                            + firstDifference (liveSig, freshSig));
    }

    // 2) editar depois de montado: pôr, mover, dividir e apagar bloco, trocar a ordem dos efeitos e pôr um efeito novo
    {
        const auto& items = model.get().playlistItems;
        const auto first = items.front().id, last = items[items.size() - 2].id;
        const bool edited = app.run ("playlist.addItem", args ({ { "kind", "pattern" }, { "track", 2 }, { "start", 8 * ticksPerBar4 } })).ok
                            && app.run ("playlist.updateItem", args ({ { "item", last }, { "start", 9 * ticksPerBar4 } })).ok
                            && app.run ("playlist.splitItem", args ({ { "item", first }, { "at", 0.5 }, { "unit", "bars" } })).ok
                            && app.run ("playlist.removeItem", args ({ { "item", model.get().playlistItems[2].id } })).ok
                            && app.run ("mixer.moveInsert", args ({ { "track", kickMx }, { "insert", delay }, { "slot", 0 } })).ok
                            && addInsert (kickMx, "sat").isNotEmpty();
        pump (300);

        auto fresh = buildFresh (app, model.get(), model.projectFolder());
        const auto seconds = juce::jmax (1.0, app.getProjector().lengthSeconds()) + 1.0;
        const auto liveFile = folder.getChildFile ("vivo.wav"), freshFile = folder.getChildFile ("do-zero.wav");
        const bool rendered = renderEdit (app.getEdit(), seconds, liveFile) && renderEdit (*fresh.edit, seconds, freshFile);
        const auto live = readWav (liveFile), zero = readWav (freshFile);
        const auto liveSig = signature (app.getEdit()), freshSig = signature (*fresh.edit);
        rep.check (edited && liveSig == freshSig,
                   "depois de pôr, mover, dividir e apagar bloco, trocar a ordem dos efeitos e pôr um novo: a trilha é a de um projeto montado do zero"_t
                       + firstDifference (liveSig, freshSig));
        rep.check (rendered && live.valid && zero.valid && live.buffer.getNumSamples() == zero.buffer.getNumSamples() && maxDiff (live, zero) == 0.0f
                       && peakDb (live) > -30.0f,
                   "e o som também, amostra por amostra (diferença "_t + juce::String (live.valid && zero.valid ? maxDiff (live, zero) : -1.0f) + ")");
    }

    //--------------------------------------------------------------------------
    // 4) a curva: ligar o SONG e a primeira volta da fila com 200, 800 e 2000 blocos
    {
        std::vector<std::pair<int, double>> curve;

        for (const int bars : { 5, 20, 50 })
        {
            app.run ("project.new");
            fillKit (app);
            fillPlaylist (app, 40, bars);
            pump (50);
            const auto t0 = nowMs();
            app.run ("transport.setSongMode", args ({ { "on", true } }));
            pump (50);
            curve.push_back ({ (int) model.get().playlistItems.size(), nowMs() - t0 });
        }

        juce::String text;

        for (auto& [blocks, t] : curve)
            text << (text.isEmpty() ? "" : ", ") << blocks << " blocos " << ms (t);

        const double t200 = juce::jmax (1.0, curve[0].second), t2000 = curve[2].second;
        rep.check (t2000 < 10000.0 && t2000 / t200 < 30.0,
                   "ligar o SONG: "_t + text + " (antes: 1,2 s, 89 s e mais de 10 min); 10 vezes os blocos, no máximo 30 vezes o tempo"_t);
    }

    // e o que a pessoa sente: abrir um projeto salvo em SONG com 800 blocos
    {
        app.run ("project.new");
        fillKit (app);
        fillPlaylist (app, 40, 20);
        app.run ("transport.setSongMode", args ({ { "on", true } }));
        pump (50);
        const auto file = folder.getChildFile ("oitocentos.wnl");
        const bool saved = app.run ("project.save", args ({ { "path", file.getFullPathName() } })).ok;
        app.run ("project.new");
        pump (50);
        const auto t0 = nowMs();
        const bool opened = app.run ("project.open", args ({ { "path", file.getFullPathName() } })).ok;
        pump (50);
        const auto t = nowMs() - t0;
        rep.check (saved && opened && model.get().playlistItems.size() == 800 && t < 10000.0,
                   "abrir um projeto salvo em SONG com 800 blocos: "_t + ms (t) + " (no máximo 10 s)");
    }

    Projector::keepTrackOrder = true;
    app.run ("project.new");
}

void runDragSoundSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto folder = ctx.work.getChildFile ("arrastos-longos");
    folder.createDirectory();

    rep.section ("Arrastos longos com o motor trocando só o clipe do bloco: o som igual ao de um projeto montado do zero (25/12)"_t);

    // Canais que o remendo (Projector::patchMoves) atende e canais que caem no caminho de sempre: grupo de corte, passo
    // com chance e curva de pitch. No meio dos arrastos, o andamento muda (o sync inteiro, e depois o remendo de novo).
    app.run ("project.new");
    fillKit (app);
    juce::StringArray ids;

    for (auto& c : model.get().channels)
        if (c.kind == "sampler")
            ids.add (c.id);

    while (ids.size() < 6 && ids.size() > 0)
        ids.add (app.run ("channel.addSampler", args ({ { "path", model.resolveSample (model.get().findChannel (ids[0])->samplePath).getFullPathName() },
                                                       { "name", "Extra " + juce::String (ids.size()) }, { "detectRoot", false } })).value["channel"].toString());

    if (ids.size() < 6)
    {
        rep.check (false, "o kit tem canais para o teste"_t);
        return;
    }

    setGrid (app, ids[4], "x...x.x.x...x.x.");
    setGrid (app, ids[5], "x...x.x.x...x.x.");
    const auto added = addNotes (app, ids[5], { noteVar (0, 0.5, 48, false) });
    auto* noteIds = added.ok ? added.value["ids"].getArray() : nullptr;
    const bool setupOk = app.run ("channel.setChoke", args ({ { "channel", ids[2] }, { "group", 1 } })).ok
                         && app.run ("channel.setChoke", args ({ { "channel", ids[3] }, { "group", 1 } })).ok
                         && app.run ("steps.set", args ({ { "channel", ids[4] }, { "index", 4 }, { "on", true }, { "chance", 50 } })).ok
                         && noteIds != nullptr && ! noteIds->isEmpty()
                         && app.run ("pianoroll.setNoteCurve", args ({ { "channel", ids[5] }, { "id", (*noteIds)[0] }, { "curve", "pitch" },
                                                                       { "points", juce::Array<juce::var> { args ({ { "t", 0 }, { "v", 0 } }),
                                                                                                            args ({ { "t", 0.5 }, { "v", 2 } }) } },
                                                                       { "unit", "beats" } })).ok;
    fillPlaylist (app, 6, 8);
    app.run ("transport.setSongMode", args ({ { "on", true } }));
    app.flushDeferredSyncForTest();
    pump (200);
    rep.check (setupOk && model.get().playlistItems.size() == 48,
               "6 raias com 8 blocos; corte em dois canais, chance num, curva de pitch noutro, e os outros só com passos"_t);

    {
        CommandRegistry::ScopedGesture gesture (app.getCommands(), "Arrastos longos");
        juce::Random random (2512);
        int steps = 0, patchedMax = 0, patchedMin = 1000, failed = 0;

        for (int s = 0; s < 80; ++s)
        {
            if (s == 40)
            {
                failed += app.run ("transport.setBpm", args ({ { "bpm", 133 } })).ok ? 0 : 1;   // o sync inteiro no meio
                app.flushDeferredSyncForTest();
            }

            const auto& items = model.get().playlistItems;
            const auto item = items[(size_t) random.nextInt ((int) items.size())].id;
            // passo de 1/16 até o compasso 10: muitos caem no começo de outro bloco (o empate na ordem da playlist)
            auto change = args ({ { "item", item }, { "start", random.nextInt (160) * (ticksPerBar4 / 16) } });

            if (s % 7 == 3)   // aparar: o conteúdo do clipe muda, não só o lugar
                change.getDynamicObject()->setProperty ("length", (1 + random.nextInt (4)) * (ticksPerBar4 / 4));

            failed += app.run ("playlist.updateItem", change).ok ? 0 : 1;
            app.flushDeferredSyncForTest();   // o motor a cada passo, como no arrasto de verdade
            ++steps;

            if (s != 40)
            {
                patchedMax = juce::jmax (patchedMax, app.getProjector().lastPatchedChannels);
                patchedMin = juce::jmin (patchedMin, app.getProjector().lastPatchedChannels);
            }
        }

        pump (200);

        // ainda no gesto: o motor é o dos remendos (soltar faz o sync inteiro, que esconderia um erro deles)
        auto fresh = buildFresh (app, model.get(), model.projectFolder());
        const auto seconds = juce::jmax (1.0, app.getProjector().lengthSeconds()) + 1.0;
        const auto liveFile = folder.getChildFile ("vivo.wav"), freshFile = folder.getChildFile ("do-zero.wav");
        const bool rendered = renderEdit (app.getEdit(), seconds, liveFile) && renderEdit (*fresh.edit, seconds, freshFile);
        const auto live = readWav (liveFile), zero = readWav (freshFile);
        const auto liveSig = signature (app.getEdit()), freshSig = signature (*fresh.edit);
        const int plain = ids.size() - 4;

        rep.check (failed == 0 && patchedMax == plain,
                   juce::String (steps) + " arrastos (1 em 7 aparando), o andamento mudado no meio: até "_t + juce::String (patchedMax)
                       + " canais trocaram só o clipe do bloco num passo (mínimo " + juce::String (patchedMin)
                       + "), e os 4 com corte, chance ou curva foram pelo caminho de sempre"_t);
        rep.check (liveSig == freshSig, "depois dos arrastos, a trilha de cada canal é a de um projeto montado do zero"_t + firstDifference (liveSig, freshSig));
        rep.check (rendered && live.valid && zero.valid && live.buffer.getNumSamples() == zero.buffer.getNumSamples() && maxDiff (live, zero) == 0.0f
                       && peakDb (live) > -40.0f,
                   "e o som também, amostra por amostra (diferença "_t + juce::String (live.valid && zero.valid ? maxDiff (live, zero) : -1.0f)
                       + ", pico " + juce::String (live.valid ? peakDb (live) : -200.0f, 1) + " dB)");
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
