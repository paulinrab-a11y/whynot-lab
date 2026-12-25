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
#include <tuple>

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
            // a trilha escondida do sidechain do solo (main, 25/12) nasce no Edit vivo na 1ª vez que um solo cala uma fonte de
            // sidechain e fica nele, muda e sem clipes; o montado do zero não passou por solo
            if (t->getName() == "(sidechain do solo)")
            {
                // a exceção não esconde nada: se ela tiver clipe ou som, entra na assinatura e a conferência falha
                auto* vol = t->getVolumePlugin();

                if (t->getClips().size() > 0 || vol == nullptr || vol->getVolumeDb() > -90.0f)
                    tracks.add ("!sidechain-do-solo-com-clipe-ou-som: " + juce::String (t->getClips().size()) + " clipes, "
                                + (vol != nullptr ? juce::String (vol->getVolumeDb(), 1) + " dB" : juce::String ("sem fader")));

                continue;
            }

            // Os clipes seguem a ordem da árvore, que tem de ser a do tempo (começo nunca decrescente; senão a
            // assinatura ganha "!fora-de-ordem" e a conferência falha). Só o empate de começo é ordenado: o Tracktion
            // ordena pelo começo, e entre dois de mesmo começo (blocos de raias diferentes) a ordem não muda o som.
            juce::StringArray nodes;
            std::vector<std::pair<double, juce::String>> clips;

            for (int i = 0; i <= t->state.getNumChildren(); ++i)
            {
                const auto c = t->state.getChild (i);

                if (i < t->state.getNumChildren() && te::Clip::isClipState (c))
                {
                    const double start = c[te::IDs::start];
                    clips.push_back ({ start, "clip@" + juce::String (start, 6) + "+" + juce::String ((double) c[te::IDs::length], 6) });
                    continue;
                }

                if (! std::is_sorted (clips.begin(), clips.end(), [] (auto& x, auto& y) { return x.first < y.first; }))
                    nodes.add ("!fora-de-ordem");
                else
                    for (size_t from = 0; from < clips.size();)
                    {
                        auto to = from;

                        while (to < clips.size() && clips[to].first == clips[from].first)
                            ++to;

                        juce::StringArray tie;

                        for (auto k = from; k < to; ++k)
                            tie.add (clips[k].second);

                        tie.sort (false);
                        nodes.addArray (tie);
                        from = to;
                    }

                clips.clear();

                if (i == t->state.getNumChildren())
                    break;

                nodes.add (c.hasType (te::IDs::PLUGIN) ? "fx:" + c[te::IDs::type].toString() : c.getType().toString());
            }

            tracks.add (t->getName() + ": " + nodes.joinIntoString (" "));
        }

        tracks.sort (false);
        return tracks.joinIntoString ("\n");
    }

    /** As duas iguais e com os clipes na ordem do tempo. */
    bool sameTracks (const juce::String& a, const juce::String& b)
    {
        return a == b && ! a.contains ("!fora-de-ordem");
    }

    /** "" se iguais; senão a primeira trilha diferente das duas, para o relatório dizer onde. */
    juce::String firstDifference (const juce::String& a, const juce::String& b)
    {
        const auto x = juce::StringArray::fromLines (a), y = juce::StringArray::fromLines (b);

        for (int i = 0; i < juce::jmax (x.size(), y.size()); ++i)
            if (x[i] != y[i] || x[i].contains ("!fora-de-ordem"))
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
        rep.check (sameTracks (a, b) && a.contains ("fx:") && a.contains ("clip@"),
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
        rep.check (sameTracks (liveSig, freshSig), "e a trilha fica igual à de um projeto montado do zero: nenhum clipe velho para trás, cada um no seu começo"_t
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
        rep.check (edited && sameTracks (liveSig, freshSig),
                   "depois de pôr, mover, dividir e apagar bloco, trocar a ordem dos efeitos e pôr um novo: a trilha é a de um projeto montado do zero"_t
                       + firstDifference (liveSig, freshSig));
        rep.check (rendered && live.valid && zero.valid && live.buffer.getNumSamples() == zero.buffer.getNumSamples() && maxDiff (live, zero) == 0.0f
                       && peakDb (live) > -30.0f,
                   "e o som também, amostra por amostra (diferença "_t + juce::String (live.valid && zero.valid ? maxDiff (live, zero) : -1.0f) + ")");
    }

    // 5) clipe novo já no lugar (25/12, fluido-pintar-lugar): pintar um bloco no meio do projeto com efeitos, como antes
    // e no lugar, e desfazer e refazer. Cada cenário abre o projeto salvo e renderiza o Edit vivo uma vez só: o segundo
    // render do mesmo Edit vivo não repete o primeiro (o efeito guarda a cauda; medido 25/12: até 0,03 entre dois
    // seguidos, até depois do Ctrl+Z, sem clipe novo). A régua é o mesmo projeto montado do zero, com e sem o clipe no
    // lugar: a trilha (clipes antes dos efeitos) e o WAV, amostra por amostra.
    {
        const auto seconds = juce::jmax (1.0, app.getProjector().lengthSeconds()) + 2.0;
        const auto base = folder.getChildFile ("pintar-base.wnl");
        const bool savedBase = app.run ("project.save", args ({ { "path", base.getFullPathName() } })).ok;
        int n = 0;

        auto scenario = [&] (const juce::String& what, bool place, int undos, int redos)
        {
            const auto tag = juce::String (++n);
            bool ok = savedBase && app.run ("project.open", args ({ { "path", base.getFullPathName() } })).ok;
            pump (200);
            const auto opened = model.get().playlistItems.size();
            Projector::placeNewClips = place;
            ok = ok && app.run ("playlist.addItem", args ({ { "kind", "pattern" }, { "track", 1 }, { "start", 2 * ticksPerBar4 + ticksPerBar4 / 2 } })).ok;
            pump (300);

            for (int k = 0; k < undos; ++k)
                ok = ok && app.run ("edit.undo").ok;

            for (int k = 0; k < redos; ++k)
                ok = ok && app.run ("edit.redo").ok;

            pump (300);
            Projector::placeNewClips = true;

            const auto liveFile = folder.getChildFile ("pintar-vivo-" + tag + ".wav");
            renderEdit (app.getEdit(), seconds, liveFile);
            const auto live = readWav (liveFile);
            const auto liveSig = signature (app.getEdit());
            ok = ok && live.valid && peakDb (live) > -30.0f && model.get().playlistItems.size() == opened + (undos > redos ? 0u : 1u);
            juce::String detail;

            for (const bool zeroPlace : { false, true })
            {
                Projector::placeNewClips = zeroPlace;
                auto fresh = buildFresh (app, model.get(), model.projectFolder());
                Projector::placeNewClips = true;
                const auto f = folder.getChildFile ("pintar-zero-" + tag + (zeroPlace ? "-no-lugar.wav" : "-como-antes.wav"));
                renderEdit (*fresh.edit, seconds, f);
                const auto zero = readWav (f);
                const auto zeroSig = signature (*fresh.edit);
                ok = ok && zero.valid && live.buffer.getNumSamples() == zero.buffer.getNumSamples() && maxDiff (live, zero) == 0.0f
                     && sameTracks (liveSig, zeroSig);
                detail << (zeroPlace ? ", no lugar " : " (diferença para o do zero como antes ")
                       << (zero.valid && live.valid ? juce::String (maxDiff (live, zero)) : juce::String ("sem WAV"))
                       << firstDifference (liveSig, zeroSig);
            }

            rep.check (ok, what + detail + ")");
        };

        scenario ("pintar um bloco no meio do projeto com efeitos, como antes: trilha e som do montado do zero"_t, false, 0, 0);
        scenario ("e com o clipe novo já no lugar: os mesmos"_t, true, 0, 0);
        scenario ("e depois do Ctrl+Z"_t, true, 1, 0);
        scenario ("e depois do Ctrl+Z e do Ctrl+Y"_t, true, 1, 1);
    }

    // 6) bloco arrastado já no lugar (25/12, fluido-passo-lugar): arrastar um bloco do projeto com efeitos por cima dos
    // vizinhos, num gesto, como antes e no lugar, e desfazer e refazer. Como no 5: um render do Edit vivo por cenário,
    // contra o mesmo projeto montado do zero (a trilha e o WAV, amostra por amostra).
    {
        const auto base = folder.getChildFile ("pintar-base.wnl");
        int n = 0;

        auto scenario = [&] (const juce::String& what, bool place, int undos, int redos)
        {
            const auto tag = juce::String (++n);
            bool ok = app.run ("project.open", args ({ { "path", base.getFullPathName() } })).ok;
            pump (200);
            const auto seconds = juce::jmax (1.0, app.getProjector().lengthSeconds()) + 4.0;
            const auto& items = model.get().playlistItems;
            const auto picked = std::find_if (items.begin(), items.end(), [] (const PlaylistItem& i) { return i.start == ticksPerBar4; });
            ok = ok && picked != items.end();
            const auto itemId = ok ? picked->id : juce::String();
            Projector::placeMovedClips = place;

            if (ok)
            {
                CommandRegistry::ScopedGesture gesture (app.getCommands(), "Arrastar bloco");

                for (int k : { 1, 2, 3, 2 })
                {
                    ok = ok && app.run ("playlist.updateItem", args ({ { "item", itemId }, { "start", ticksPerBar4 + k * (ticksPerBar4 + ticksPerStep) } })).ok;
                    app.flushDeferredSyncForTest();
                    pump (40);
                }
            }

            pump (300);

            for (int k = 0; k < undos; ++k)
                ok = ok && app.run ("edit.undo").ok;

            for (int k = 0; k < redos; ++k)
                ok = ok && app.run ("edit.redo").ok;

            pump (300);
            Projector::placeMovedClips = true;
            const auto& after = model.get().playlistItems;
            const auto moved = std::find_if (after.begin(), after.end(), [&] (const PlaylistItem& i) { return i.id == itemId; });
            ok = ok && moved != after.end() && moved->start == (undos > redos ? ticksPerBar4 : ticksPerBar4 + 2 * (ticksPerBar4 + ticksPerStep));

            const auto liveFile = folder.getChildFile ("arrastar-vivo-" + tag + ".wav");
            renderEdit (app.getEdit(), seconds, liveFile);
            const auto live = readWav (liveFile);
            const auto liveSig = signature (app.getEdit());
            ok = ok && live.valid && peakDb (live) > -30.0f;
            auto fresh = buildFresh (app, model.get(), model.projectFolder());
            const auto f = folder.getChildFile ("arrastar-zero-" + tag + ".wav");
            renderEdit (*fresh.edit, seconds, f);
            const auto zero = readWav (f);
            const auto zeroSig = signature (*fresh.edit);
            ok = ok && zero.valid && live.buffer.getNumSamples() == zero.buffer.getNumSamples() && maxDiff (live, zero) == 0.0f
                 && sameTracks (liveSig, zeroSig);
            rep.check (ok, what + " (diferença " + (zero.valid && live.valid ? juce::String (maxDiff (live, zero)) : juce::String ("sem WAV"))
                               + firstDifference (liveSig, zeroSig) + ")");
        };

        scenario ("arrastar um bloco por cima dos vizinhos no projeto com efeitos, como antes: trilha e som do montado do zero"_t, false, 0, 0);
        scenario ("e com o bloco arrastado já no lugar: os mesmos"_t, true, 0, 0);
        scenario ("e depois do Ctrl+Z"_t, true, 1, 0);
        scenario ("e depois do Ctrl+Z e do Ctrl+Y"_t, true, 1, 1);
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

    // o gesto mais comum (revisão, 25/12): pintar mais um bloco no SONG já montado. A arrumação move o lado menor (sobe
    // o clipe novo); desligada, o Tracktion leva o clipe novo para antes dos plugins sozinho, como antes do conserto.
    for (const int bars : { 5, 50 })
    {
        app.run ("project.new");
        fillKit (app);
        fillPlaylist (app, 40, bars);
        app.run ("transport.setSongMode", args ({ { "on", true } }));
        pump (50);

        std::vector<double> now, before;

        for (int k = 0; k < 6; ++k)
        {
            const bool keep = k % 2 == 1;   // alternados: a carga do PC pesa igual nos dois

            if (! keep && ! before.empty() && ! now.empty() && before.front() > 10.0 * now.front())
                continue;   // o antigo já perdeu por 10 vezes (2000 blocos: mais de 2 min cada): uma medida basta
            Projector::keepTrackOrder = keep;
            const auto t0 = nowMs();
            app.run ("playlist.addItem", args ({ { "kind", "pattern" }, { "track", 1 + k }, { "start", (bars + k) * ticksPerBar4 } }));
            pump (5);   // a ordem que o Tracktion deixa para a fila de mensagens entra na conta
            (keep ? now : before).push_back (nowMs() - t0);
            pump (200);   // fora do relógio: a ordem que ficou na fila não cai na medida do próximo
            Projector::keepTrackOrder = true;
        }

        std::sort (now.begin(), now.end());
        std::sort (before.begin(), before.end());
        const double newMs = now[now.size() / 2], oldMs = before[before.size() / 2];
        rep.check (newMs <= oldMs * 1.25 + 2.0,
                   "pintar mais um bloco com "_t + juce::String ((int) model.get().playlistItems.size() - 6) + " já montados: "
                       + ms (newMs) + " com a arrumação, " + ms (oldMs) + " sem (mediana de "
                       + juce::String ((int) now.size()) + " e de " + juce::String ((int) before.size()) + ", alternados; no máximo 25% + 2 ms acima)");
    }

    // pintar no meio do SONG com 800 blocos (25/12, fluido-pintar-lugar): o clipe novo já nasce no lugar, sem nenhuma
    // mudança de lugar nas trilhas (cada uma reordenava a lista inteira de clipes). A prova é a contagem; o tempo vai junto.
    {
        struct OrderCount : juce::ValueTree::Listener
        {
            int moves = 0;
            void valueTreeChildOrderChanged (juce::ValueTree& parent, int, int) override   { moves += parent.hasType (te::IDs::TRACK) ? 1 : 0; }
        };

        app.run ("project.new");
        fillKit (app);
        fillPlaylist (app, 40, 20);
        app.run ("transport.setSongMode", args ({ { "on", true } }));
        pump (50);

        auto paint = [&] (bool place, int k)
        {
            Projector::placeNewClips = place;
            OrderCount count;
            auto root = app.getEdit().state;
            root.addListener (&count);
            const auto t0 = nowMs();
            const bool ok = app.run ("playlist.addItem", args ({ { "kind", "pattern" }, { "track", 1 + k },
                                                                  { "start", (2 + k) * ticksPerBar4 + ticksPerBar4 / 2 } })).ok;
            pump (5);   // o sortClips que o Tracktion deixa para a fila de mensagens entra na conta
            const auto t = nowMs() - t0;
            // fora do relógio, ainda contando: o sortClips que num runner lento não coube nos 5 ms é deste pintar, não do
            // próximo (Mac arm64, 25/12: 11 como antes e 1 no lugar, a 12ª do Windows atrasada)
            pump (200);
            root.removeListener (&count);
            Projector::placeNewClips = true;
            return std::tuple<bool, int, double> { ok, count.moves, t };
        };

        const auto [oldOk, oldMoves, oldMs] = paint (false, 0);
        std::vector<double> times;
        int moves = 0;
        bool ok = oldOk;

        for (int k = 1; k <= 5; ++k)
        {
            const auto [o, m, t] = paint (true, k);
            ok = ok && o;
            moves += m;
            times.push_back (t);
        }

        std::sort (times.begin(), times.end());
        rep.check (ok && oldMoves > 0 && moves == 0,
                   "pintar no meio do SONG com 800 blocos: "_t + juce::String (moves) + " mudanças de lugar nas trilhas em 5 blocos com o clipe novo no lugar, "
                       + juce::String (oldMoves) + " em 1 como antes");
        rep.check (times[times.size() / 2] < 50.0,
                   "e o tempo de pintar: "_t + ms (times[times.size() / 2]) + " (mediana de 5; como antes " + ms (oldMs) + "; meta 50 ms)");
    }

    // arrastar um bloco no SONG com 800 blocos (25/12, fluido-passo-lugar): cada clipe que muda de começo mudava de lugar
    // na trilha pelo sortClips do Tracktion, e cada mudança reordena a lista inteira de clipes (~40 ms com 800). A conta
    // é pelas mudanças de lugar, não pelo tempo; o tempo vem ao lado, com a meta de 50 ms por passo.
    {
        struct OrderCount : juce::ValueTree::Listener
        {
            int moves = 0;
            void valueTreeChildOrderChanged (juce::ValueTree& parent, int, int) override   { moves += parent.hasType (te::IDs::TRACK) ? 1 : 0; }
        };

        app.run ("project.new");
        fillKit (app);
        fillPlaylist (app, 40, 20);
        app.run ("transport.setSongMode", args ({ { "on", true } }));
        pump (50);
        const auto& items = model.get().playlistItems;
        const auto itemId = items[items.size() / 2].id;
        const int itemStart = items[items.size() / 2].start;

        auto drag = [&] (const juce::String& name)
        {
            std::vector<int> moves;
            std::vector<double> times;
            auto root = app.getEdit().state;
            CommandRegistry::ScopedGesture gesture (app.getCommands(), name);

            for (int i : { 1, 2, 3, 0 })
            {
                OrderCount count;
                root.addListener (&count);
                const auto t0 = nowMs();
                app.run ("playlist.updateItem", args ({ { "item", itemId }, { "start", itemStart + i * (ticksPerBar4 + ticksPerStep) } }));
                const bool synced = app.flushDeferredSyncForTest();   // no gesto, o motor remonta até 30 ms depois
                pump (5);   // o sortClips que o Tracktion deixa para a fila de mensagens entra na conta
                times.push_back (nowMs() - t0);
                pump (200);   // fora do relógio, ainda contando (como no pintar)
                root.removeListener (&count);
                moves.push_back (synced ? count.moves : -1);
            }

            return std::pair { moves, times };
        };

        Projector::placeMovedClips = false;
        const auto [oldMoves, oldTimes] = drag ("Arrastar bloco como antes");
        Projector::placeMovedClips = true;
        const auto [moves, times] = drag ("Arrastar bloco");
        juce::String list, timeList;

        for (size_t k = 0; k < moves.size(); ++k)
        {
            list << (k > 0 ? ", " : "") << moves[k];
            timeList << (k > 0 ? ", " : "") << ms (times[k]);
        }

        juce::String oldList, oldTimeList;

        for (size_t k = 0; k < oldMoves.size(); ++k)
        {
            oldList << (k > 0 ? ", " : "") << oldMoves[k];
            oldTimeList << (k > 0 ? ", " : "") << ms (oldTimes[k]);
        }

        rep.check (std::all_of (moves.begin(), moves.end(), [] (int m) { return m == 0; }) && oldMoves.front() > 0,
                   "arrastar um bloco no SONG com 800 blocos, 4 passos de 1 compasso e 1 passo (passa os vizinhos): mudanças de lugar nas trilhas por passo "_t
                       + list + " com o bloco no lugar; " + oldList + " como antes");
        rep.check (*std::max_element (times.begin(), times.end()) < 50.0,
                   "e o tempo de cada passo: "_t + timeList + " (como antes " + oldTimeList + "; meta 50 ms)");
    }

    // pintar com o transporte tocando: no fim, o som é o de um projeto montado do zero
    {
        app.run ("project.new");
        fillKit (app);
        fillPlaylist (app, 4, 4);
        app.run ("transport.setSongMode", args ({ { "on", true } }));
        pump (50);
        const bool playing = app.run ("transport.play").ok;
        bool painted = true;

        for (int k = 0; k < 8; ++k)
        {
            painted = painted && app.run ("playlist.addItem", args ({ { "kind", "pattern" }, { "track", 1 + k % 4 },
                                                                      { "start", (4 + k) * ticksPerBar4 + (k % 3) * (ticksPerBar4 / 4) } })).ok;
            pump (40);
        }

        app.run ("transport.stop");
        pump (100);
        auto fresh = buildFresh (app, model.get(), model.projectFolder());
        const auto seconds = juce::jmax (1.0, app.getProjector().lengthSeconds()) + 1.0;
        const auto liveFile = folder.getChildFile ("tocando-vivo.wav"), freshFile = folder.getChildFile ("tocando-do-zero.wav");
        const bool rendered = renderEdit (app.getEdit(), seconds, liveFile) && renderEdit (*fresh.edit, seconds, freshFile);
        const auto live = readWav (liveFile), zero = readWav (freshFile);
        const auto liveSig = signature (app.getEdit()), freshSig = signature (*fresh.edit);
        rep.check (playing && painted && sameTracks (liveSig, freshSig), "pintar 8 blocos com o transporte tocando: a trilha é a de um projeto montado do zero"_t
                                                                   + firstDifference (liveSig, freshSig));
        rep.check (rendered && live.valid && zero.valid && live.buffer.getNumSamples() == zero.buffer.getNumSamples() && maxDiff (live, zero) == 0.0f
                       && peakDb (live) > -40.0f,
                   "e o som, amostra por amostra (diferença "_t + juce::String (live.valid && zero.valid ? maxDiff (live, zero) : -1.0f) + ")");
    }

    // blocos de áudio: o casamento do clipe velho ainda é de todos com todos (Projector::rebuildClips). Só a medida, com 500
    {
        app.run ("project.new");
        app.run ("transport.setSongMode", args ({ { "on", true } }));
        while (model.get().playlistTracks.size() < 11 && app.run ("playlist.addTrack").ok) {}

        const auto tone500 = writeTone (folder.getChildFile ("tom-500.wav"));
        const auto first = app.run ("playlist.addItem", args ({ { "path", tone500.getFullPathName() }, { "track", 1 }, { "start", 0 } }));
        const auto channel = first.value["ref"].toString();

        {
            CommandRegistry::ScopedGesture gesture (app.getCommands(), "500 blocos de áudio");

            for (int k = 1; k < 500; ++k)
                app.run ("playlist.addItem", args ({ { "kind", "audio" }, { "ref", channel }, { "track", 1 + k % 10 }, { "start", (k / 10) * ticksPerBar4 } }));
        }

        pump (100);
        const auto count = (int) model.get().playlistItems.size();
        const auto t0 = nowMs();
        app.run ("playlist.addItem", args ({ { "kind", "audio" }, { "ref", channel }, { "track", 11 }, { "start", 0 } }));
        pump (5);
        const auto t1 = nowMs();
        app.run ("playlist.updateItem", args ({ { "item", model.get().playlistItems.back().id }, { "start", ticksPerBar4 } }));
        pump (5);
        const auto t2 = nowMs();
        rep.check (first.ok && count == 500 && t2 - t0 < 10000.0,
                   "medida, sem meta: com 500 blocos de áudio num canal, pôr mais um "_t + ms (t1 - t0) + ", mover um " + ms (t2 - t1));
    }

    Projector::keepTrackOrder = true;
    app.run ("project.new");
}

} // namespace whynot::selftest
