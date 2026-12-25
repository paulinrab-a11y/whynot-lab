// Autoteste (24/12, noite rumo à 1.0): o VST3 que se comporta mal não pode derrubar o app, travar a tela por mais
// de 50 ms nem perder o projeto. O WHYNOT Teste Ganho faz o papel do plugin ruim por variáveis de ambiente lidas
// ao abrir (GainPlugin.cpp): WNL_TESTE_NAN=1 devolve NaN e ±infinito, WNL_TESTE_ABRIR_MS demora para abrir. Queda e trava
// estão em Isolated.cpp; a latência que muda, em IsolatedLatencyChange.cpp (no próprio app o Tracktion já ouve).

#include "SelfTestKit.h"
#include "../../plugins/IsolatedPlugin.h"

#include <cstdlib>
#include <optional>

namespace whynot::selftest
{

namespace
{
    void setTestEnv (const char* name, const char* value)   // value nullptr: apaga
    {
       #if JUCE_WINDOWS
        _putenv_s (name, value != nullptr ? value : "");   // o JUCE lê pelo Win32, que o _putenv_s também muda
       #else
        if (value != nullptr) setenv (name, value, 1); else unsetenv (name);
       #endif
    }

    bool finite (const Audio& a)
    {
        for (int c = 0; c < a.buffer.getNumChannels(); ++c)
            for (int i = 0; i < a.buffer.getNumSamples(); ++i)
                if (! std::isfinite (a.buffer.getSample (c, i)))
                    return false;

        return true;
    }

    /** O pico da diferença entre dois WAV, em dB (-200: iguais). */
    float diffDb (const Audio& a, const Audio& b)
    {
        float worst = 0.0f;
        const int chans = juce::jmin (a.buffer.getNumChannels(), b.buffer.getNumChannels());
        const int n = juce::jmin (a.buffer.getNumSamples(), b.buffer.getNumSamples());

        for (int c = 0; c < chans; ++c)
            for (int i = 0; i < n; ++i)
                worst = juce::jmax (worst, std::abs (a.buffer.getSample (c, i) - b.buffer.getSample (c, i)));

        return worst > 0.0f ? juce::Decibels::gainToDecibels (worst, -200.0f) : -200.0f;
    }

    void pumpUntil (std::function<bool()> done, double maxMs)
    {
        const double t0 = juce::Time::getMillisecondCounterHiRes();

        while (! done() && juce::Time::getMillisecondCounterHiRes() - t0 < maxMs)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    }
}

void runPluginStressSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Plugin VST3 que se comporta mal (24/12)"_t);

    juce::String gainId;
    std::optional<juce::PluginDescription> gain;

    for (auto& d : app.knownPlugins())
        if (d.name == "WHYNOT Teste Ganho")
        {
            gain = d;
            gainId = d.createIdentifierString();
        }

    rep.check (gain.has_value(), "o WHYNOT Teste Ganho está na lista de plugins"_t);

    if (! gain.has_value() || ! ctx.demoProject.existsAsFile())
        return;

    //--------------------------------------------------------------------------
    // 1. NaN e infinito no próprio app: um efeito numa trilha devolve os dois. O Tracktion zera o NaN depois de cada
    //    plugin, o infinito não: ele somava no master e a mixagem inteira ficava muda (o master limpa virando zero).
    //    Agora a trilha dele fica muda e o resto toca.
    app.run ("project.open", args ({ { "path", ctx.demoProject.getFullPathName() } }));

    juce::String bell;

    for (auto& m : model.get().mixer)
        if (m.name == "Bell")
            bell = m.id;

    auto render = [&] (const juce::String& name)
    {
        const auto f = ctx.work.getChildFile ("estresse_" + name + ".wav");
        app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
        return readWav (f);
    };

    app.run ("mixer.setMute", args ({ { "track", bell }, { "on", true } }));
    const auto without = render ("sem_bell");
    app.run ("mixer.setMute", args ({ { "track", bell }, { "on", false } }));

    setTestEnv ("WNL_TESTE_NAN", "1");
    const auto added = app.run ("mixer.addPluginInsert", args ({ { "track", bell }, { "plugin", gainId } }));

    // o export monta outra instância do plugin: o ambiente fica até ele terminar (25/12: antes saía o plugin normal)
    const auto withNan = render ("nan");
    setTestEnv ("WNL_TESTE_NAN", nullptr);
    const float refDb = without.valid ? peakDb (without) : -200.0f, nanDb = withNan.valid ? peakDb (withNan) : -200.0f;
    // (25/12) o pico não basta: o master zera cada amostra infinita e a mixagem sai picotada com o mesmo pico
    const float offDb = withNan.valid && without.valid ? diffDb (withNan, without) : 0.0f;
    rep.check (added.ok && withNan.valid && finite (withNan) && refDb > -60.0f && nanDb > refDb - 3.0f && offDb < refDb - 40.0f,
               "um VST3 que devolve NaN e infinito na trilha Bell: o export sai igual ao do Bell mudo (diferença "_t
                   + juce::String (offDb, 1) + " dB; pico " + juce::String (nanDb, 1) + " dB, sem o Bell " + juce::String (refDb, 1) + " dB)"
                   + (added.ok ? juce::String() : ": " + added.error));

    const auto file = ctx.work.getChildFile ("estresse_nan.wnl");
    const auto saved = app.run ("project.save", args ({ { "path", file.getFullPathName() } }));
    rep.check (saved.ok && file.existsAsFile(), "com o plugin devolvendo NaN o projeto salva"_t);

    if (added.ok)
        app.run ("mixer.removeInsert", args ({ { "track", bell }, { "insert", added.value["insert"].toString() } }));

   #if JUCE_WINDOWS
    //--------------------------------------------------------------------------
    // 2. NaN no plugin isolado: a procuradora não repassa o NaN do processo filho.
    {
        setTestEnv ("WNL_TESTE_NAN", "1");   // o filho herda o ambiente ao abrir
        juce::String error;
        auto iso = IsolatedPluginInstance::create (*gain, 48000.0, 512, error);
        setTestEnv ("WNL_TESTE_NAN", nullptr);
        rep.check (iso != nullptr, "o Ganho com NaN abre isolado"_t + (error.isNotEmpty() ? ": " + error : juce::String()));

        if (iso != nullptr)
        {
            iso->prepareToPlay (48000.0, 512);
            iso->setNonRealtime (true);   // espera o filho a cada bloco: a saída é a dele
            juce::AudioBuffer<float> b (2, 512);
            juce::MidiBuffer midi;
            bool clean = true;

            for (int k = 0; k < 8; ++k)
            {
                for (int i = 0; i < 512; ++i)
                    b.setSample (0, i, 0.5f), b.setSample (1, i, 0.5f);

                iso->processBlock (b, midi);

                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < 512; ++i)
                        clean = clean && std::isfinite (b.getSample (ch, i));
            }

            rep.check (clean && iso->health() == IsolatedPluginInstance::Health::running,
                       "o plugin isolado devolve NaN e infinito: a procuradora entrega silêncio no lugar, e o plugin segue rodando"_t);
        }
    }

    //--------------------------------------------------------------------------
    // 3. Abrir devagar (3 s) isolado, pelo projeto: a tela não pode esperar o plugin. Referência: o mesmo efeito
    //    no próprio app, que abre na hora; a diferença tem de ficar abaixo de 50 ms.
    {
        app.run ("project.new");
        const auto track = app.run ("mixer.addTrack", args ({ { "name", "Lento" } })).value["track"].toString();

        // (25/12) o menor de 3 de cada lado: uma pausa do CI num só comando não reprova; travar 3 s reprova os 3
        double fastMs = 1.0e9, slowMs = 1.0e9;
        CommandResult fast, slow;

        for (int i = 0; i < 3; ++i)
        {
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            fast = app.run ("mixer.addPluginInsert", args ({ { "track", track }, { "plugin", gainId } }));
            fastMs = juce::jmin (fastMs, juce::Time::getMillisecondCounterHiRes() - t0);
        }

        app.run ("plugins.setIsolated", args ({ { "plugin", gainId }, { "isolated", true } }));
        setTestEnv ("WNL_TESTE_ABRIR_MS", "3000");

        for (int i = 0; i < 3; ++i)
        {
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            slow = app.run ("mixer.addPluginInsert", args ({ { "track", track }, { "plugin", gainId } }));
            slowMs = juce::jmin (slowMs, juce::Time::getMillisecondCounterHiRes() - t0);
        }

        rep.check (fast.ok && slow.ok && slowMs - fastMs < 50.0,
                   "um plugin isolado que leva 3 s para abrir não trava a tela: "_t + juce::String (slowMs, 0) + " ms no comando (o mesmo efeito no app: "
                       + juce::String (fastMs, 0) + " ms; o menor de 3)" + (slow.ok ? juce::String() : ": " + slow.error));

        const auto file2 = ctx.work.getChildFile ("estresse_lento.wnl");
        const auto saved2 = app.run ("project.save", args ({ { "path", file2.getFullPathName() } }));
        rep.check (saved2.ok && file2.existsAsFile(), "com o plugin isolado ainda abrindo o projeto salva"_t);

        auto* iso = slow.ok ? dynamic_cast<IsolatedPluginInstance*> (app.insertPluginInstance (track, slow.value["insert"].toString())) : nullptr;
        pumpUntil ([&] { return iso == nullptr || iso->health() == IsolatedPluginInstance::Health::running; }, 30000);
        setTestEnv ("WNL_TESTE_ABRIR_MS", nullptr);   // só agora: o processo filho lê o ambiente quando a thread o abre
        rep.check (iso != nullptr && iso->health() == IsolatedPluginInstance::Health::running && iso->problem().isEmpty(),
                   "e o plugin lento termina de abrir sozinho e toca"_t + (iso != nullptr ? " " + iso->problem() : juce::String()));

    }

    //--------------------------------------------------------------------------
    // 4-6. (25/12, revisão da #246) O export e o congelamento montam o próprio plugin isolado: tocar o som dele antes
    //      de ele abrir saía mudo, com "exportado com sucesso". Projeto aberto agora, plugin que leva 3 s para abrir.
    if (ctx.demoProject.existsAsFile())
    {
        app.run ("project.open", args ({ { "path", ctx.demoProject.getFullPathName() } }));

        juce::String bellTrack;

        for (auto& m : model.get().mixer)
            if (m.name == "Bell")
                bellTrack = m.id;

        auto exportPattern = [&] (const juce::String& name)
        {
            const auto f = ctx.work.getChildFile ("estresse_" + name + ".wav");
            f.deleteFile();
            const auto r = app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
            return std::make_pair (r, readWav (f));
        };

        app.run ("mixer.setSolo", args ({ { "track", bellTrack }, { "on", true } }));
        const auto reference = exportPattern ("so_bell").second;
        const float soloDb = reference.valid ? peakDb (reference) : -200.0f;

        const auto addedSlow = app.run ("mixer.addPluginInsert", args ({ { "track", bellTrack }, { "plugin", gainId } }));   // isolado (3.)
        app.run ("mixer.setFrozen", args ({ { "track", bellTrack }, { "on", true } }));
        const auto reopened = ctx.work.getChildFile ("estresse_abrir_e_exportar.wnl");
        app.run ("project.save", args ({ { "path", reopened.getFullPathName() } }));

        setTestEnv ("WNL_TESTE_ABRIR_MS", "3000");
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        const auto opened = app.run ("project.open", args ({ { "path", reopened.getFullPathName() } }));
        const double openMs = juce::Time::getMillisecondCounterHiRes() - t0;
        const auto [exported, right] = exportPattern ("logo_apos_abrir");
        const float rightDb = right.valid ? peakDb (right) : -200.0f;
        rep.check (addedSlow.ok && opened.ok && exported.ok && soloDb > -60.0f && rightDb > soloDb - 1.0f,
                   "exportar logo depois de abrir o projeto, com o plugin isolado ainda abrindo (3 s): a trilha sai com som (pico "_t
                       + juce::String (rightDb, 1) + " dB; antes " + juce::String (soloDb, 1) + " dB)" + (exported.ok ? juce::String() : ": " + exported.error));

        // 5. O congelamento da trilha (congelada no projeto) espera o plugin abrir, sem a tela esperar junto
        auto& projector = app.getProjector();
        pumpUntil ([&] { return projector.isFrozen (bellTrack) && projector.pendingRefreezes() == 0 && ! projector.freezeFileFor (bellTrack).getFileName().isEmpty()
                                && projector.freezeFileFor (bellTrack).existsAsFile(); }, 30000);
        setTestEnv ("WNL_TESTE_ABRIR_MS", nullptr);
        auto* liveIso = addedSlow.ok ? dynamic_cast<IsolatedPluginInstance*> (app.insertPluginInstance (bellTrack, addedSlow.value["insert"].toString())) : nullptr;
        // o congelado é o .freeze do Tracktion (FloatAudioFormat), não WAV
        Audio frozen;

        auto frozenStream = projector.freezeFileFor (bellTrack).createInputStream();   // nullptr se não congelou

        if (auto* fmt = app.getEngine().getAudioFileFormatManager().getFrozenFileFormat(); fmt != nullptr && frozenStream != nullptr)
            if (std::unique_ptr<juce::AudioFormatReader> r (fmt->createReaderFor (frozenStream.release(), true)); r != nullptr)
            {
                frozen.buffer.setSize ((int) r->numChannels, (int) r->lengthInSamples);
                r->read (&frozen.buffer, 0, (int) r->lengthInSamples, 0, true, true);
                frozen.sampleRate = r->sampleRate;
                frozen.valid = true;
            }

        const float frozenDb = frozen.valid ? peakDb (frozen) : -200.0f;
        rep.check (projector.isFrozen (bellTrack) && frozenDb > -60.0f && openMs < 2000.0,
                   "congelar ao abrir o projeto, com o plugin isolado ainda abrindo: o congelado tem som (pico "_t + juce::String (frozenDb, 1)
                       + " dB) e abrir levou " + juce::String (openMs, 0) + " ms"
                       + (projector.isFrozen (bellTrack) ? juce::String() : " [não congelou: " + projector.freezeProblems()[bellTrack]
                              + "; plugin " + juce::String (liveIso != nullptr ? (int) liveIso->health() : -1) + ", fila " + juce::String (projector.pendingRefreezes()) + "]"));

        // 6. Plugin que nunca abre no export: o export é cancelado com o nome dele, em vez de sair mudo
        setTestEnv ("WNL_TESTE_FALHAR_ABRIR", "1");
        const auto [failed, none] = exportPattern ("plugin_nao_abre");
        setTestEnv ("WNL_TESTE_FALHAR_ABRIR", nullptr);
        rep.check (! failed.ok && failed.error.contains ("WHYNOT Teste Ganho") && failed.error.contains ("cancelado"),
                   "um plugin isolado que não abre no export cancela o export e diz qual: "_t + (failed.ok ? juce::String ("exportou") : failed.error));
        juce::ignoreUnused (none);
    }

    //--------------------------------------------------------------------------
    // 7. Plugin isolado que não abriu tenta de novo depois de um scan (a instância existia e o Projector não refazia)
    {
        app.run ("project.new");
        const auto track = app.run ("mixer.addTrack", args ({ { "name", "Falha" } })).value["track"].toString();
        setTestEnv ("WNL_TESTE_FALHAR_ABRIR", "1");
        const auto addedFail = app.run ("mixer.addPluginInsert", args ({ { "track", track }, { "plugin", gainId } }));
        const auto insert = addedFail.value["insert"].toString();
        auto instance = [&] { return dynamic_cast<IsolatedPluginInstance*> (app.insertPluginInstance (track, insert)); };
        pumpUntil ([&] { return instance() == nullptr || instance()->health() != IsolatedPluginInstance::Health::loading; }, 30000);
        setTestEnv ("WNL_TESTE_FALHAR_ABRIR", nullptr);
        const bool failedFirst = instance() != nullptr && instance()->failedToOpen();

        app.run ("plugins.scan", args ({ { "wait", true }, { "timeoutSeconds", 6 } }));
        pumpUntil ([&] { return instance() != nullptr && instance()->health() == IsolatedPluginInstance::Health::running; }, 30000);
        rep.check (addedFail.ok && failedFirst && instance() != nullptr && instance()->health() == IsolatedPluginInstance::Health::running,
                   "um plugin isolado que não abriu abre de novo depois de um scan"_t);
    }

    //--------------------------------------------------------------------------
    // 8-10. A instância isolada direto (sem projeto): Recarregar, janela pedida durante a abertura, fechar abrindo
    if (gain.has_value())
    {
        juce::String error;

        // 8. Recarregar um plugin que leva 3 s para abrir não trava a tela
        if (auto iso = IsolatedPluginInstance::create (*gain, 48000.0, 512, error))
        {
            iso->prepareToPlay (48000.0, 512);
            iso->killChildForTest();
            pumpUntil ([&] { return iso->health() == IsolatedPluginInstance::Health::crashed; }, 10000);

            setTestEnv ("WNL_TESTE_ABRIR_MS", "3000");
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            iso->reloadInBackground();
            const double reloadMs = juce::Time::getMillisecondCounterHiRes() - t0;
            pumpUntil ([&] { return iso->health() != IsolatedPluginInstance::Health::loading; }, 30000);
            setTestEnv ("WNL_TESTE_ABRIR_MS", nullptr);
            rep.check (reloadMs < 50.0 && iso->health() == IsolatedPluginInstance::Health::running,
                       "Recarregar um plugin isolado que leva 3 s para abrir não trava a tela ("_t + juce::String (reloadMs, 1) + " ms) e ele volta");
        }

        // 9. A janela pedida enquanto o plugin abre aparece quando ele abrir
        IsolatedPluginInstance::offscreenEditorForTest = true;
        setTestEnv ("WNL_TESTE_ABRIR_MS", "1500");

        if (auto iso = IsolatedPluginInstance::createLoading (*gain, 48000.0, 512, error))
        {
            iso->prepareToPlay (48000.0, 512);
            iso->showChildEditor();   // ainda abrindo
            pumpUntil ([&] { return iso->health() != IsolatedPluginInstance::Health::loading; }, 30000);
            setTestEnv ("WNL_TESTE_ABRIR_MS", nullptr);
            pumpUntil ([&] { return iso->childEditorVisibleForTest(); }, 5000);
            rep.check (iso->health() == IsolatedPluginInstance::Health::running && iso->childEditorVisibleForTest(),
                       "a janela de um plugin isolado pedida enquanto ele abria aparece quando ele abre"_t);
            iso->hideChildEditor();
        }

        setTestEnv ("WNL_TESTE_ABRIR_MS", nullptr);
        IsolatedPluginInstance::offscreenEditorForTest = false;

        // 10. Fechar o app com um plugin isolado abrindo: a thread sai e o processo filho morre junto
        const int before = IsolatedPluginInstance::childProcessesForTest();
        setTestEnv ("WNL_TESTE_ABRIR_MS", "10000");
        auto opening = IsolatedPluginInstance::createLoading (*gain, 48000.0, 512, error);
        pumpUntil ([&] { return IsolatedPluginInstance::childProcessesForTest() > before; }, 10000);
        const bool spawned = IsolatedPluginInstance::childProcessesForTest() > before;
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        IsolatedPluginInstance::stopAllLoading();   // o que o ~AppController chama
        const double stopMs = juce::Time::getMillisecondCounterHiRes() - t0;
        setTestEnv ("WNL_TESTE_ABRIR_MS", nullptr);
        pumpUntil ([&] { return IsolatedPluginInstance::childProcessesForTest() <= before; }, 5000);
        rep.check (opening != nullptr && spawned && stopMs < 3000.0 && IsolatedPluginInstance::loadingThreadsForTest() == 0
                       && IsolatedPluginInstance::childProcessesForTest() <= before,
                   "fechar o app com um plugin isolado abrindo: a abertura para em "_t + juce::String (stopMs, 0) + " ms e o processo dele morre ("
                       + juce::String (IsolatedPluginInstance::childProcessesForTest() - before) + " a mais)");
        opening.reset();
    }

    app.run ("plugins.setIsolated", args ({ { "plugin", gainId }, { "isolated", false } }));
   #endif

    app.run ("project.new");
}

} // namespace whynot::selftest
