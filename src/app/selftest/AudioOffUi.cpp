// Fluidez (23/12): soltar um beat, consolidar num WAV e abrir áudio novo sem parar a tela. Mede quanto tempo a
// thread da tela fica presa em cada ação, com um beat de 3 minutos (WAV e MP3), e confere que o resultado continua
// o mesmo: o andamento do beat, o WAV consolidado e um Ctrl+Z só. A meta é menos de 50 ms de tela parada.
// Dono: frente Fluidez do áudio (fluido-analise-fora-da-tela).

#include "SelfTestKit.h"

#include "../../engine/Mp3Encoder.h"
#include "../../ui/Playlist.h"
#include "../../ui/Theme.h"
#include "../../model/WnlFormat.h"
#include "../../app/Session.h"

namespace whynot::selftest
{

namespace
{
    constexpr double screenBudgetMs = 50.0;
    constexpr double beatBpm = 92.0;   // longe dos 140 do projeto novo: o acerto do andamento aparece
    constexpr double beatSeconds = 180.0;

    void pump (int ms)   { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
    double nowMs()       { return juce::Time::getMillisecondCounterHiRes(); }

    /** Um beat de 3 minutos sem o BPM no nome: bumbo em cada tempo, caixa no 2 e no 4, chimbal nos contratempos. */
    bool writeBeat (const juce::File& file)
    {
        constexpr double rate = 48000.0;
        const int n = (int) (rate * beatSeconds);
        const double beat = 60.0 / beatBpm;
        juce::AudioBuffer<float> b (2, n);
        juce::Random rng (23);

        for (int i = 0; i < n; ++i)
        {
            const double t = i / rate;
            const int k = (int) (t / beat);
            const double in = t - k * beat;
            const double kick = std::sin (juce::MathConstants<double>::twoPi * (50.0 + 60.0 * std::exp (-in * 30.0)) * in) * std::exp (-in * 9.0);
            const double snare = k % 2 == 1 ? (rng.nextFloat() * 2.0f - 1.0f) * std::exp (-in * 25.0) * 0.5 : 0.0;
            const double offIn = in - beat * 0.5;
            const double hat = offIn >= 0.0 ? (rng.nextFloat() * 2.0f - 1.0f) * std::exp (-offIn * 80.0) * 0.2 : 0.0;
            const float v = (float) (0.6 * kick + snare + hat);
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }

        file.deleteFile();
        std::unique_ptr<juce::OutputStream> out (file.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
        return w != nullptr && w->writeFromAudioSampleBuffer (b, 0, n);
    }

    /** Espera (girando a fila de mensagens) até a condição valer ou o prazo acabar. */
    bool waitFor (const std::function<bool()>& done, int timeoutMs)
    {
        const auto until = nowMs() + timeoutMs;

        while (! done() && nowMs() < until)
            pump (20);

        return done();
    }

    juce::String ms (double v)   { return juce::String (v, 1) + " ms"; }

    /** O gesto de soltar um arquivo na playlist, como o Playlist::filesDropped faz: o bloco, o SONG e o andamento
        (audio.matchBpm e audio.warpToProject com auto), tudo num passo de desfazer. Devolve o tempo de tela parada. */
    double dropBeat (AppController& app, const juce::File& file, double& addMs)
    {
        const auto t0 = nowMs();
        CommandRegistry::ScopedGesture gesture (app.getCommands(), "Colocar áudio na playlist"_t);
        const auto added = app.run ("playlist.addItem", args ({ { "path", file.getFullPathName() }, { "track", 1 }, { "start", 0 } }));
        addMs = nowMs() - t0;
        const auto item = added.value["item"].toString();

        if (! app.getModel().get().songMode)
            app.run ("transport.setSongMode", args ({ { "on", true } }));

        const auto matched = app.run ("audio.matchBpm", args ({ { "item", item }, { "auto", true }, { "background", true } }));

        if (matched.ok && ! (bool) matched.value["applied"])
            app.run ("audio.warpToProject", args ({ { "item", item }, { "auto", true }, { "background", true } }));

        return nowMs() - t0;
    }

    bool tempoFound (double bpm)   { return std::abs (bpm - 140.0) > 0.5 && bpm >= 40.0 && bpm <= 200.0; }
}

void runAudioOffUiSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    rep.section ("Fluidez: soltar beat, consolidar e abrir áudio sem parar a tela (23/12)"_t);

    const auto folder = ctx.work.getChildFile ("fluidez-audio");
    folder.deleteRecursively();
    folder.createDirectory();
    const auto wav = folder.getChildFile ("beat sem andamento.wav");
    const auto mp3 = folder.getChildFile ("beat sem andamento mp3.mp3");
    Mp3Settings mp3Settings;
    mp3Settings.title = "beat";
    const bool made = writeBeat (wav) && encodeMp3 (wav, mp3, mp3Settings).wasOk();
    rep.check (made, "beat de 3 min a "_t + juce::String (beatBpm, 0) + " BPM em WAV e em MP3, sem o andamento no nome");

    if (! made)
        return;

    // como no app com janela: o sample novo carrega numa thread (sem janela o autoteste decodifica na hora)
    app.getProjector().setAsyncSampleLoads (true);

    // 1) soltar o beat num projeto vazio: o andamento vem da análise (o nome não diz)
    for (const auto& file : { wav, mp3 })
    {
        const auto kind = file.hasFileExtension ("mp3") ? juce::String ("MP3") : juce::String ("WAV");
        app.run ("project.new");
        double addMs = 0.0;
        const double frozen = dropBeat (app, file, addMs);
        rep.lines.add ("  tela parada ao soltar o beat ("_t + kind + " de 3 min): " + ms (frozen) + "; só o playlist.addItem: " + ms (addMs));
        rep.check (frozen < screenBudgetMs, "soltar o beat em "_t + kind + " para a tela menos de 50 ms (" + ms (frozen) + ")");

        const bool found = waitFor ([&] { return tempoFound (model.get().bpm); }, 30000);
        rep.check (found && model.get().playlistItems.size() == 1,
                   kind + ": o projeto vai para o andamento do beat ("_t + juce::String (model.get().bpm, 2) + " BPM)");

        app.run ("edit.undo");
        rep.check (model.get().playlistItems.empty() && std::abs (model.get().bpm - 140.0) < 0.01,
                   kind + ": um Ctrl+Z tira o beat e volta os 140 BPM"_t);
    }

    // 2) consolidar num WAV: três pedaços do beat numa raia viram um arquivo só
    {
        app.run ("project.new");
        juce::Array<juce::var> pieces;

        for (int k = 0; k < 3; ++k)
        {
            const auto added = app.run ("playlist.addItem", args ({ { "path", wav.getFullPathName() }, { "track", 1 },
                                                                    { "start", k * 16 * ticksPerBeat }, { "length", 16 * ticksPerBeat },
                                                                    { "offsetSeconds", k * 10.0 } }));
            pieces.add (added.value["item"]);
        }

        const int stepsBefore = (int) model.get().playlistItems.size();
        const auto t0 = nowMs();
        const auto started = app.run ("audio.consolidate", args ({ { "items", pieces }, { "background", true } }));
        const double frozen = nowMs() - t0;
        rep.lines.add ("  tela parada ao consolidar 3 blocos (48 tempos do beat): "_t + ms (frozen));
        rep.check (started.ok && frozen < screenBudgetMs, "consolidar para a tela menos de 50 ms ("_t + ms (frozen) + ")");

        auto consolidated = [&]
        {
            const auto& items = model.get().playlistItems;
            return items.size() == 1 && items.front().file.contains ("_consolidado");
        };

        rep.check (stepsBefore == 3 && waitFor (consolidated, 60000) && juce::File (model.get().playlistItems.front().file).existsAsFile(),
                   "os 3 blocos viram um bloco só, com o WAV consolidado ao lado do beat"_t);

        app.run ("edit.undo");
        rep.check ((int) model.get().playlistItems.size() == 3, "um Ctrl+Z volta os 3 blocos"_t);
    }

    // 2b) (24/12) pelo menu do bloco, como quem usa o app: a grade pede o consolidar em segundo plano; o bloco novo fica
    // selecionado quando chega, um Ctrl+Z desfaz, e mexer ou apagar um bloco de origem no meio não perde nada
    {
        juce::String lastNotice;
        const auto keepNotice = app.onNotice;
        app.onNotice = [&lastNotice] (const juce::String& text, bool) { lastNotice = text; };

        theme::LookAndFeel laf;
        juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
        host.setLookAndFeel (&laf);
        host.setSize (1400, 420);
        PlaylistGrid grid (app);
        host.addAndMakeVisible (grid);
        grid.setBounds (host.getLocalBounds());

        app.run ("project.new");
        juce::StringArray pieces;
        std::vector<PlaylistItem> original;

        for (int k = 0; k < 3; ++k)
            pieces.add (app.run ("playlist.addItem", args ({ { "path", wav.getFullPathName() }, { "track", 1 },
                                                             { "start", k * 16 * ticksPerBeat }, { "length", 16 * ticksPerBeat },
                                                             { "offsetSeconds", k * 10.0 } })).value["item"].toString());

        for (auto& id : pieces)
            original.push_back (*model.get().findItem (id));

        auto consolidated = [&]
        {
            const auto& items = model.get().playlistItems;
            return items.size() == 1 && items.front().file.contains ("_consolidado");
        };

        auto menuConsolidate = [&]
        {
            grid.refresh (model.get());
            grid.selectAll();
            lastNotice.clear();
            const auto t0 = nowMs();
            grid.consolidate (pieces[0]);
            return nowMs() - t0;
        };

        const double frozen = menuConsolidate();
        rep.lines.add ("  tela parada ao consolidar pelo menu do bloco: "_t + ms (frozen));
        rep.check (frozen < screenBudgetMs, "consolidar pelo menu para a tela menos de 50 ms ("_t + ms (frozen) + ")");
        const bool arrived = waitFor (consolidated, 60000);
        const auto newId = arrived ? model.get().playlistItems.front().id : juce::String();
        rep.check (arrived && grid.getSelection() == std::set<juce::String> { newId },
                   "pelo menu: o bloco consolidado chega e fica selecionado"_t);

        app.run ("edit.undo");
        bool back = model.get().playlistItems.size() == 3;

        for (auto& x : original)
            back = back && model.get().findItem (x.id) != nullptr && *model.get().findItem (x.id) == x;

        rep.check (back, "pelo menu: um Ctrl+Z volta os 3 blocos como eram"_t);

        // mexer num bloco de origem durante o render: nada é posto, o movido fica onde foi, os outros como eram
        menuConsolidate();
        const int movedTo = 60 * ticksPerBeat;
        app.run ("playlist.updateItem", args ({ { "item", pieces[1] }, { "start", movedTo } }));
        waitFor ([&] { return lastNotice.contains ("mudaram"); }, 60000);
        const auto* moved = model.get().findItem (pieces[1]);
        rep.check (model.get().playlistItems.size() == 3 && moved != nullptr && moved->start == movedTo
                       && *model.get().findItem (pieces[0]) == original[0] && *model.get().findItem (pieces[2]) == original[2],
                   "mover um bloco durante o consolidar: nada some, o movido fica onde foi e o WAV não entra"_t);
        app.run ("edit.undo");

        // apagar um bloco de origem durante o render: o apagado sai (Ctrl+Z o volta), os outros ficam, nada é posto
        menuConsolidate();
        app.run ("playlist.removeItem", args ({ { "item", pieces[2] } }));
        waitFor ([&] { return lastNotice.contains ("mudaram"); }, 60000);
        rep.check (model.get().playlistItems.size() == 2 && *model.get().findItem (pieces[0]) == original[0]
                       && *model.get().findItem (pieces[1]) == original[1],
                   "apagar um bloco durante o consolidar: os outros ficam como eram e o WAV não entra"_t);
        app.run ("edit.undo");
        rep.check (model.get().playlistItems.size() == 3, "e um Ctrl+Z volta o bloco apagado"_t);

        host.removeChildComponent (&grid);
        host.setLookAndFeel (nullptr);
        app.onNotice = keepNotice;
    }

    // 3) abrir áudio novo: cada arquivo, ainda não visto, num bloco
    {
        app.run ("project.new");
        const auto copyWav = folder.getChildFile ("outro beat.wav");
        const auto copyMp3 = folder.getChildFile ("outro beat.mp3");
        wav.copyFileTo (copyWav);
        mp3.copyFileTo (copyMp3);

        for (const auto& file : { copyWav, copyMp3 })
        {
            const auto t0 = nowMs();
            const auto added = app.run ("playlist.addItem", args ({ { "path", file.getFullPathName() }, { "track", 1 }, { "start", 0 } }));
            const double frozen = nowMs() - t0;
            const auto* item = model.get().findItem (added.value["item"].toString());
            const double seconds = item != nullptr ? item->length / (double) ticksPerBeat * 60.0 / model.get().bpm : 0.0;
            rep.lines.add ("  tela parada ao abrir "_t + file.getFileName() + ": " + ms (frozen));
            rep.check (added.ok && frozen < screenBudgetMs, "abrir "_t + file.getFileName() + " para a tela menos de 50 ms (" + ms (frozen) + ")");
            rep.check (waitFor ([&] { const auto* i = model.get().findItem (added.value["item"].toString());
                                      return i != nullptr && std::abs (i->length / (double) ticksPerBeat * 60.0 / model.get().bpm - beatSeconds) < 0.1; }, 30000),
                       file.getFileName() + ": o bloco cobre os 3 minutos do arquivo ("_t + juce::String (seconds, 1) + " s logo ao abrir)");
        }
    }

    // 4) (revisão independente, 24/12) o que o trabalho de fundo não pode fazer
    {
        juce::String lastNotice;
        const auto keepNotice = app.onNotice;
        app.onNotice = [&lastNotice] (const juce::String& text, bool) { lastNotice = text; };
        int copies = 0;

        // um arquivo que ninguém analisou ainda (o andamento de cada arquivo fica guardado)
        auto freshBeat = [&]
        {
            const auto f = folder.getChildFile ("revisao " + juce::String (++copies) + ".wav");
            wav.copyFileTo (f);
            return f;
        };

        auto threePieces = [&]
        {
            juce::Array<juce::var> pieces;

            for (int k = 0; k < 3; ++k)
                pieces.add (app.run ("playlist.addItem", args ({ { "path", wav.getFullPathName() }, { "track", 1 },
                                                                 { "start", k * 16 * ticksPerBeat }, { "length", 16 * ticksPerBeat },
                                                                 { "offsetSeconds", k * 10.0 } })).value["item"]);
            return pieces;
        };

        auto consolidated = [&]
        {
            return std::any_of (model.get().playlistItems.begin(), model.get().playlistItems.end(),
                                [] (const PlaylistItem& i) { return i.file.contains ("_consolidado"); });
        };

        // 4.1) recuperar o autosave (com o mesmo bloco) durante a análise do beat: o andamento achado não cai no recuperado
        {
            app.run ("project.new");
            double addMs = 0.0;
            dropBeat (app, freshBeat(), addMs);
            const auto autosave = folder.getChildFile ("autosave-revisao.wnl");
            Project copy = model.get();
            const bool saved = wnl::save (copy, autosave, false).wasOk();
            Session::Recovery r;
            r.autosave = autosave;
            const bool recovered = app.recoverProject (r).wasOk();
            waitFor ([&] { return tempoFound (model.get().bpm); }, 20000);
            rep.check (saved && recovered && model.get().playlistItems.size() == 1 && std::abs (model.get().bpm - 140.0) < 0.01,
                       "recuperar um autosave durante a análise do beat: o projeto recuperado fica como foi salvo ("_t
                           + juce::String (model.get().bpm, 2) + " BPM)");
        }

        // 4.2) a análise atrasada não passa por cima do BPM que a pessoa digitou depois de soltar
        {
            app.run ("project.new");
            double addMs = 0.0;
            lastNotice.clear();
            dropBeat (app, freshBeat(), addMs);
            app.run ("transport.setBpm", args ({ { "bpm", 100.0 } }));
            waitFor ([&] { return lastNotice.contains ("pela análise"_t); }, 30000);
            rep.check (std::abs (model.get().bpm - 100.0) < 0.01 && lastNotice.contains ("parece estar"),
                       "digitar o BPM antes de a análise acabar: fica o digitado ("_t + juce::String (model.get().bpm, 2)
                           + "), e a barra só diz o achado: \"" + lastNotice + "\"");
        }

        // 4.3) soltar, Ctrl+Z e soltar o mesmo arquivo durante a análise: o segundo bloco recebe o andamento
        {
            app.run ("project.new");
            const auto again = freshBeat();
            double addMs = 0.0;
            dropBeat (app, again, addMs);
            app.run ("edit.undo");
            dropBeat (app, again, addMs);
            rep.check (waitFor ([&] { return tempoFound (model.get().bpm); }, 30000) && model.get().playlistItems.size() == 1,
                       "soltar, desfazer e soltar o mesmo beat durante a análise: o projeto vai para o andamento dele ("_t
                           + juce::String (model.get().bpm, 2) + " BPM)");
        }

        // 4.4) quem chama o matchBpm esperando a resposta (a IA, o MCP) recebe o andamento na hora, sem pending
        {
            app.run ("project.new");
            const auto added = app.run ("playlist.addItem", args ({ { "path", freshBeat().getFullPathName() }, { "track", 1 }, { "start", 0 } }));
            const auto matched = app.run ("audio.matchBpm", args ({ { "item", added.value["item"] }, { "auto", true } }));
            rep.check (matched.ok && ! (bool) matched.value["pending"] && (bool) matched.value["applied"] && tempoFound (model.get().bpm),
                       "audio.matchBpm com auto e sem background responde com o andamento ("_t + juce::String (model.get().bpm, 2) + " BPM), sem pending");
        }

        // 4.5) mudar o BPM durante o render do consolidar: o WAV (feito no andamento velho) não entra
        {
            app.run ("project.new");
            lastNotice.clear();
            const auto pending = app.run ("audio.consolidate", args ({ { "items", threePieces() }, { "background", true } }));
            app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
            waitFor ([&] { return lastNotice.contains ("mudaram") || consolidated(); }, 60000);
            rep.check (pending.ok && ! consolidated() && model.get().playlistItems.size() == 3
                           && ! juce::File (pending.value["path"].toString()).existsAsFile(),
                       "mudar o BPM durante o consolidar: os blocos ficam, o WAV não entra nem fica no disco"_t);
        }

        // 4.6) (segunda revisão, 25/12) o consolidar acaba enquanto outro projeto é lido: o abrir não é recusado por
        // "mexeu", e o consolidado do projeto de antes é descartado com aviso
        {
            app.run ("project.new");
            const auto other = folder.getChildFile ("outro-revisao.wnl");
            Project empty = model.get();
            const bool saved = wnl::save (empty, other, false).wasOk();
            lastNotice.clear();
            const auto pending = app.run ("audio.consolidate", args ({ { "items", threePieces() }, { "background", true } }));
            app.delaySavesForTest (5000);   // a leitura fica na fila até o render acabar
            bool called = false, renderedFirst = false;
            juce::Result opened = juce::Result::ok();
            app.openProjectInBackground (other, [&] (const juce::Result& r) { opened = r; called = true; renderedFirst = ! app.isRenderingRange(); });
            waitFor ([&] { return called; }, 60000);
            waitFor ([&] { return lastNotice.contains ("descartado"); }, 5000);
            rep.check (saved && pending.ok && called && renderedFirst && opened.wasOk() && model.get().playlistItems.empty()
                           && lastNotice.contains ("descartado") && ! juce::File (pending.value["path"].toString()).existsAsFile(),
                       "o consolidar acaba durante a leitura de outro projeto: abre ("_t + (opened.wasOk() ? "ok" : opened.getErrorMessage())
                           + "), o consolidado cai com aviso: \"" + lastNotice + "\"");
        }

        // 4.7) a leitura falha (arquivo que não existe): o consolidado entra depois dela
        {
            app.run ("project.new");
            const auto pending = app.run ("audio.consolidate", args ({ { "items", threePieces() }, { "background", true } }));
            app.delaySavesForTest (3000);
            bool called = false;
            juce::Result opened = juce::Result::ok();
            app.openProjectInBackground (folder.getChildFile ("nao existe.wnl"), [&] (const juce::Result& r) { opened = r; called = true; });
            waitFor ([&] { return called; }, 60000);
            rep.check (pending.ok && called && opened.failed() && waitFor ([&] { return consolidated(); }, 60000)
                           && model.get().playlistItems.size() == 1,
                       "a leitura de outro projeto falha: o consolidado entra depois dela ("_t
                           + juce::String ((int) model.get().playlistItems.size()) + " bloco)");
        }

        // 4.8) o render cancelado não apaga o WAV com som que outro app pôs no mesmo nome; os renders de esperar a
        // resposta (exportar pela IA, medir a mix) não rodam junto com o de fundo
        {
            app.run ("project.new");
            const auto pending = app.run ("audio.consolidate", args ({ { "items", threePieces() }, { "background", true } }));
            const juce::File target (pending.value["path"].toString());
            const bool reserved = target.existsAsFile();
            const auto exportTo = folder.getChildFile ("junto.wav");
            const bool exportRefused = app.exportWav (exportTo, 1, true).failed() && ! exportTo.existsAsFile();
            juce::AudioBuffer<float> mix;
            double rate = 0.0;
            const bool mixRefused = ! app.renderMix (model.get(), true, mix, rate);
            wav.copyFileTo (target);   // a outra janela terminou o dela neste nome
            app.run ("audio.cancelBackground");
            waitFor ([&] { return ! app.isRenderingRange(); }, 30000);
            pump (300);
            rep.check (pending.ok && reserved && exportRefused && mixRefused && target.existsAsFile() && target.getSize() > 0 && ! consolidated(),
                       "cancelar o consolidar: o WAV de outro app no mesmo nome fica; exportar e medir a mix esperam o de fundo"_t);
            target.deleteFile();
        }

        // 4.9) soltar, cancelar durante a análise e soltar o mesmo arquivo: o bloco novo recebe a análise dele. Com o
        // primeiro bloco ainda na playlist o projeto não muda de BPM (o matchBpm só diz): o sinal é o aviso do achado
        {
            app.run ("project.new");
            const auto again = freshBeat();
            double addMs = 0.0;
            dropBeat (app, again, addMs);
            app.run ("audio.cancelBackground");
            lastNotice.clear();
            dropBeat (app, again, addMs);
            rep.check (waitFor ([&] { return lastNotice.contains ("pela análise"_t); }, 30000) && model.get().playlistItems.size() == 2,
                       "soltar, cancelar e soltar o mesmo beat: o segundo bloco recebe a análise: \""_t + lastNotice + "\"");
        }

        // 4.10) (leitura final da #253) o consolidar de esperar a resposta (IA, MCP) também reserva o nome, e a reserva
        // vazia sai se ele não renderiza (aqui: recusado porque o de fundo está rodando)
        {
            app.run ("project.new");
            const auto pieces = threePieces();
            const auto pending = app.run ("audio.consolidate", args ({ { "items", pieces }, { "background", true } }));
            const auto where = juce::File (pending.value["path"].toString()).getParentDirectory();
            const auto wavsBefore = where.findChildFiles (juce::File::findFiles, false, "*_consolidado*.wav").size();
            const auto refused = app.run ("audio.consolidate", args ({ { "items", pieces } }));
            const auto wavsAfter = where.findChildFiles (juce::File::findFiles, false, "*_consolidado*.wav").size();
            app.run ("audio.cancelBackground");
            waitFor ([&] { return ! app.isRenderingRange(); }, 30000);
            pump (300);
            rep.check (pending.ok && ! refused.ok && wavsAfter == wavsBefore,
                       "consolidar na hora com o de fundo rodando: recusado, e a reserva do nome não fica ("_t
                           + juce::String (wavsBefore) + " e " + juce::String (wavsAfter) + " WAVs)");
        }

        app.onNotice = keepNotice;
    }

    app.run ("project.new");
    app.getProjector().setAsyncSampleLoads (false);
}

} // namespace whynot::selftest
