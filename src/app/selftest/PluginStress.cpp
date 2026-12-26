// Autoteste (24/12, noite rumo à 1.0): o VST3 que se comporta mal não pode derrubar o app, travar a tela por mais
// de 50 ms nem perder o projeto. O WHYNOT Teste Ganho faz o papel do plugin ruim por variáveis de ambiente lidas
// ao abrir (GainPlugin.cpp): WNL_TESTE_NAN=1 devolve NaN e ±infinito, WNL_TESTE_ABRIR_MS demora para abrir. Queda e trava
// estão em Isolated.cpp; a latência que muda, em IsolatedLatencyChange.cpp (no próprio app o Tracktion já ouve).

#include "SelfTestKit.h"
#include "../../plugins/IsolatedPlugin.h"
#include "../../engine/PluginHost.h"
#include "../../model/WnlFormat.h"
#include "../../plugins/PluginCatalog.h"
#include "../../app/CrashReport.h"

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <thread>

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

    /** Roda a fila de mensagens até done() ou maxMs; devolve a volta mais longa (a tela parada por quem ocupou a fila). */
    double pumpUntil (std::function<bool()> done, double maxMs)
    {
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        double longest = 0;

        while (! done() && juce::Time::getMillisecondCounterHiRes() - t0 < maxMs)
        {
            const double t1 = juce::Time::getMillisecondCounterHiRes();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            longest = juce::jmax (longest, juce::Time::getMillisecondCounterHiRes() - t1);
        }

        return longest;
    }

    /** O congelado da trilha (o .freeze do Tracktion é FloatAudioFormat, não WAV). */
    Audio readFrozen (AppController& app, const juce::String& track)
    {
        Audio frozen;
        auto stream = app.getProjector().freezeFileFor (track).createInputStream();   // nullptr se não congelou

        if (auto* fmt = app.getEngine().getAudioFileFormatManager().getFrozenFileFormat(); fmt != nullptr && stream != nullptr)
            if (std::unique_ptr<juce::AudioFormatReader> r (fmt->createReaderFor (stream.release(), true)); r != nullptr)
            {
                frozen.buffer.setSize ((int) r->numChannels, (int) r->lengthInSamples);
                r->read (&frozen.buffer, 0, (int) r->lengthInSamples, 0, true, true);
                frozen.sampleRate = r->sampleRate;
                frozen.valid = true;
            }

        return frozen;
    }
}

void runPluginStressSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Plugin VST3 que se comporta mal (24/12)"_t);
    const double sectionStart = juce::Time::getMillisecondCounterHiRes();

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

    //--------------------------------------------------------------------------
    // 1m. (25/12, segunda revisão) Plugin marcado "Rodar isolado" exporta, também fora do Windows: lá o isolado não
    //     existe e o plugin abre no próprio app; a conferência do export cancelava dizendo que ele não abriu isolado.
    {
        app.run ("plugins.setIsolated", args ({ { "plugin", gainId }, { "isolated", true } }));
        const auto marked = app.run ("mixer.addPluginInsert", args ({ { "track", bell }, { "plugin", gainId } }));
        const auto markedFile = ctx.work.getChildFile ("estresse_marcado_isolado.wav");
        const auto markedOut = app.run ("project.exportWav", args ({ { "path", markedFile.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
        const auto markedWav = readWav (markedFile);
        rep.check (marked.ok && markedOut.ok && markedWav.valid && peakDb (markedWav) > -60.0f,
                   "um plugin marcado \"Rodar isolado\" exporta com som (no Mac ele abre no próprio app)"_t
                       + (markedOut.ok ? juce::String() : ": " + markedOut.error));

        if (marked.ok)
            app.run ("mixer.removeInsert", args ({ { "track", bell }, { "insert", marked.value["insert"].toString() } }));

        app.run ("plugins.setIsolated", args ({ { "plugin", gainId }, { "isolated", false } }));
    }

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
    //      de ele abrir saía mudo, com "exportado com sucesso". Projeto aberto agora, plugin que leva 1 s para abrir.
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

        setTestEnv ("WNL_TESTE_ABRIR_MS", "1000");
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        const auto opened = app.run ("project.open", args ({ { "path", reopened.getFullPathName() } }));
        const double openMs = juce::Time::getMillisecondCounterHiRes() - t0;
        const auto [exported, right] = exportPattern ("logo_apos_abrir");
        const float rightDb = right.valid ? peakDb (right) : -200.0f;
        rep.check (addedSlow.ok && opened.ok && exported.ok && soloDb > -60.0f && rightDb > soloDb - 1.0f,
                   "exportar logo depois de abrir o projeto, com o plugin isolado ainda abrindo (1 s): a trilha sai com som (pico "_t
                       + juce::String (rightDb, 1) + " dB; antes " + juce::String (soloDb, 1) + " dB)" + (exported.ok ? juce::String() : ": " + exported.error));

        // 5. O congelamento da trilha (congelada no projeto) espera o plugin abrir, sem a tela esperar junto
        auto& projector = app.getProjector();
        pumpUntil ([&] { return projector.isFrozen (bellTrack) && projector.pendingRefreezes() == 0 && ! projector.freezeFileFor (bellTrack).getFileName().isEmpty()
                                && projector.freezeFileFor (bellTrack).existsAsFile(); }, 30000);
        setTestEnv ("WNL_TESTE_ABRIR_MS", nullptr);
        auto* liveIso = addedSlow.ok ? dynamic_cast<IsolatedPluginInstance*> (app.insertPluginInstance (bellTrack, addedSlow.value["insert"].toString())) : nullptr;
        const auto frozen = readFrozen (app, bellTrack);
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

        // 6b. (25/12, revisão) O mesmo plugin em bypass não toca: não há por que cancelar o export
        app.run ("mixer.setFrozen", args ({ { "track", bellTrack }, { "on", false } }));
        app.run ("mixer.setInsertBypass", args ({ { "track", bellTrack }, { "insert", addedSlow.value["insert"].toString() }, { "on", true } }));
        setTestEnv ("WNL_TESTE_FALHAR_ABRIR", "1");
        const auto [bypassed, bypassedWav] = exportPattern ("plugin_nao_abre_bypass");
        setTestEnv ("WNL_TESTE_FALHAR_ABRIR", nullptr);
        rep.check (bypassed.ok && bypassedWav.valid,
                   "o mesmo plugin isolado em bypass não cancela o export"_t + (bypassed.ok ? juce::String() : ": " + bypassed.error));

        // 6c. (25/12, segunda revisão) Nem numa trilha muda: ela não entra no arquivo
        app.run ("mixer.setInsertBypass", args ({ { "track", bellTrack }, { "insert", addedSlow.value["insert"].toString() }, { "on", false } }));
        app.run ("mixer.setMute", args ({ { "track", bellTrack }, { "on", true } }));
        setTestEnv ("WNL_TESTE_FALHAR_ABRIR", "1");
        const auto [mutedExport, mutedWav] = exportPattern ("plugin_nao_abre_mudo");
        setTestEnv ("WNL_TESTE_FALHAR_ABRIR", nullptr);
        app.run ("mixer.setMute", args ({ { "track", bellTrack }, { "on", false } }));
        rep.check (mutedExport.ok && mutedWav.valid,
                   "o mesmo plugin isolado numa trilha muda não cancela o export"_t + (mutedExport.ok ? juce::String() : ": " + mutedExport.error));

        // 6d. (25/12, leitura final) Mas a trilha muda que dispara um sidechain o Tracktion processa: o plugin dela muda o
        //     ducking do arquivo, então o export é cancelado como numa trilha que soa
        {
            const auto other = app.run ("channel.addSynth").value["mixerTrack"].toString();   // trilha nova: fora do caminho do Bell
            const auto duck = app.run ("mixer.addInsert", args ({ { "track", other }, { "type", "envfilter" }, { "preset", "kick-fecha-808" } }));
            const auto linked = app.run ("mixer.setInsertSidechain", args ({ { "track", other }, { "insert", duck.value["insert"].toString() },
                                                                             { "source", bellTrack } }));
            app.run ("mixer.setMute", args ({ { "track", bellTrack }, { "on", true } }));
            setTestEnv ("WNL_TESTE_FALHAR_ABRIR", "1");
            const auto [triggerExport, triggerWav] = exportPattern ("plugin_nao_abre_mudo_gatilho");
            setTestEnv ("WNL_TESTE_FALHAR_ABRIR", nullptr);
            app.run ("mixer.setMute", args ({ { "track", bellTrack }, { "on", false } }));
            juce::ignoreUnused (triggerWav);
            rep.check (duck.ok && linked.ok && ! triggerExport.ok && triggerExport.error.contains ("WHYNOT Teste Ganho"),
                       "numa trilha muda que dispara sidechain, o plugin isolado que não abre cancela o export: "_t
                           + (triggerExport.ok ? juce::String ("exportou") : triggerExport.error)
                           + (duck.ok && linked.ok ? juce::String() : " [sidechain não ligou]"));
        }

        // 11. (25/12, revisão) Congelar com um plugin isolado parado (não abriu): o render gravava o silêncio dele e a
        //     assinatura prendia esse silêncio depois do Recarregar. Agora a trilha segue ao vivo, diz por quê, e
        //     congela quando o plugin volta.
        app.run ("project.open", args ({ { "path", ctx.demoProject.getFullPathName() } }));

        for (auto& m : model.get().mixer)
            if (m.name == "Bell")
                bellTrack = m.id;

        setTestEnv ("WNL_TESTE_FALHAR_ABRIR", "1");
        const auto addedStopped = app.run ("mixer.addPluginInsert", args ({ { "track", bellTrack }, { "plugin", gainId } }));
        auto stoppedIso = [&] { return dynamic_cast<IsolatedPluginInstance*> (app.insertPluginInstance (bellTrack, addedStopped.value["insert"].toString())); };
        pumpUntil ([&] { return stoppedIso() == nullptr || stoppedIso()->health() != IsolatedPluginInstance::Health::loading; }, 30000);
        setTestEnv ("WNL_TESTE_FALHAR_ABRIR", nullptr);

        app.run ("mixer.setFrozen", args ({ { "track", bellTrack }, { "on", true } }));
        const auto stoppedIssue = app.getProjector().freezeProblems()[bellTrack];
        const bool liveWhileStopped = ! app.getProjector().isFrozen (bellTrack);

        if (stoppedIso() != nullptr)
            stoppedIso()->reloadInBackground();   // o Recarregar da barra

        pumpUntil ([&] { return app.getProjector().isFrozen (bellTrack) && app.getProjector().freezeFileFor (bellTrack).existsAsFile(); }, 30000);
        const auto refrozen = readFrozen (app, bellTrack);
        const float refrozenDb = refrozen.valid ? peakDb (refrozen) : -200.0f;
        rep.check (addedStopped.ok && liveWhileStopped && stoppedIssue.contains ("WHYNOT Teste Ganho") && app.getProjector().isFrozen (bellTrack)
                       && refrozenDb > -60.0f,
                   "congelar com o plugin isolado parado: a trilha segue ao vivo e diz por quê; depois do Recarregar ela congela com som (pico "_t
                       + juce::String (refrozenDb, 1) + " dB)" + (liveWhileStopped ? juce::String() : " [congelou com ele parado]")
                       + (stoppedIssue.isNotEmpty() ? " (" + stoppedIssue + ")" : juce::String()));

        // 12. (25/12, revisão) Plugin isolado que cai no meio do export: o export falha com o nome dele, sem deixar
        //     arquivo pela metade e sem apagar o de antes
        app.run ("mixer.setFrozen", args ({ { "track", bellTrack }, { "on", false } }));
        const auto target = ctx.work.getChildFile ("estresse_cai_no_meio.wav");
        target.replaceWithText ("o arquivo de antes");
        setTestEnv ("WNL_TESTE_CAIR_BLOCOS", "40");   // só o render abre outro processo agora: o do projeto já abriu
        const auto midway = app.run ("project.exportWav", args ({ { "path", target.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
        setTestEnv ("WNL_TESTE_CAIR_BLOCOS", nullptr);
        int leftovers = 0;

        for (auto& f : ctx.work.findChildFiles (juce::File::findFiles, false, "estresse_cai_no_meio*"))
            leftovers += f != target ? 1 : 0;

        rep.check (! midway.ok && midway.error.contains ("WHYNOT Teste Ganho") && target.loadFileAsString() == "o arquivo de antes" && leftovers == 0,
                   "um plugin isolado que cai no meio do export: o export falha com o nome dele e o arquivo de antes fica ("_t
                       + (midway.ok ? juce::String ("exportou") : midway.error) + "; " + juce::String (leftovers) + " arquivo(s) a mais)");

        // 17. (25/12, segunda revisão) O plugin cai durante o render do congelamento: o arquivo tinha o silêncio (ou o
        //     som seco) dele, a assinatura ficava e a trilha seguia assim depois do Recarregar. Agora ela segue ao vivo.
        setTestEnv ("WNL_TESTE_CAIR_BLOCOS", "40");   // o processo novo do Recarregar cai no bloco 40: dentro do render

        if (stoppedIso() != nullptr)
            stoppedIso()->reloadInBackground();

        pumpUntil ([&] { return stoppedIso() != nullptr && stoppedIso()->health() == IsolatedPluginInstance::Health::running; }, 30000);
        setTestEnv ("WNL_TESTE_CAIR_BLOCOS", nullptr);
        const bool armed = stoppedIso() != nullptr && stoppedIso()->health() == IsolatedPluginInstance::Health::running;
        app.run ("mixer.setFrozen", args ({ { "track", bellTrack }, { "on", true } }));
        const auto fellIssue = app.getProjector().freezeProblems()[bellTrack];
        const bool liveAfterFall = ! app.getProjector().isFrozen (bellTrack);

        if (stoppedIso() != nullptr)
            stoppedIso()->reloadInBackground();

        pumpUntil ([&] { return app.getProjector().isFrozen (bellTrack) && app.getProjector().freezeFileFor (bellTrack).existsAsFile(); }, 30000);
        const auto backFrozen = readFrozen (app, bellTrack);
        const float backDb = backFrozen.valid ? peakDb (backFrozen) : -200.0f;
        rep.check (armed && liveAfterFall && fellIssue.contains ("WHYNOT Teste Ganho") && app.getProjector().isFrozen (bellTrack) && backDb > -60.0f,
                   "o plugin isolado cai durante o congelamento: a trilha segue ao vivo e diz por quê; depois do Recarregar congela com som (pico "_t
                       + juce::String (backDb, 1) + " dB)" + (armed ? juce::String() : " [o plugin não abriu]")
                       + (liveAfterFall ? juce::String() : " [congelou com ele caído]"));
        app.run ("mixer.setFrozen", args ({ { "track", bellTrack }, { "on", false } }));
    }

    //--------------------------------------------------------------------------
    // 7 e 7b. Plugin isolado que não abriu tenta de novo depois de um scan (a instância existia e o Projector não
    //         refazia): um efeito e, (25/12, revisão) um instrumento, cujo canal ficava mudo até Recarregar. Um scan só.
    {
        std::optional<juce::PluginDescription> synth;

        for (auto& d : app.knownPlugins())
            if (d.name == "WHYNOT Teste Synth")
                synth = d;

        rep.check (synth.has_value(), "o WHYNOT Teste Synth está na lista de plugins"_t);
        const auto synthId = synth.has_value() ? synth->createIdentifierString() : juce::String();

        app.run ("project.new");

        if (synthId.isNotEmpty())
            app.run ("plugins.setIsolated", args ({ { "plugin", synthId }, { "isolated", true } }));

        const auto track = app.run ("mixer.addTrack", args ({ { "name", "Falha" } })).value["track"].toString();
        setTestEnv ("WNL_TESTE_FALHAR_ABRIR", "1");
        const auto addedFail = app.run ("mixer.addPluginInsert", args ({ { "track", track }, { "plugin", gainId } }));
        const auto addedSynth = synthId.isNotEmpty() ? app.run ("channel.addPlugin", args ({ { "plugin", synthId }, { "name", "Synth falha" } }))
                                                     : CommandResult::fail ("sem o WHYNOT Teste Synth");
        const auto insert = addedFail.value["insert"].toString();
        juce::String channel;

        for (auto& c : model.get().channels)
            if (c.name == "Synth falha")
                channel = c.id;

        auto instance = [&] { return dynamic_cast<IsolatedPluginInstance*> (app.insertPluginInstance (track, insert)); };
        auto synthIso = [&] { return dynamic_cast<IsolatedPluginInstance*> (plugin_host::instanceOf (app.getProjector().instrumentFor (channel))); };
        auto opening = [] (IsolatedPluginInstance* i) { return i != nullptr && i->health() == IsolatedPluginInstance::Health::loading; };
        // o caminho do instrumento, para a falha dizer onde parou: sem instrumento, instrumento não isolado, e a saúde de cada instância
        juce::String trace, lastStep;
        const void* lastInstance = nullptr;
        auto note = [&]
        {
            auto* raw = app.getProjector().instrumentFor (channel);
            auto* iso = synthIso();
            const juce::String step = raw == nullptr ? juce::String ("sem") : iso == nullptr ? "não isolado"_t
                                    : "saúde "_t + juce::String ((int) iso->health()) + (iso->failedToOpen() ? " não abriu"_t : juce::String());

            if (step != lastStep || iso != lastInstance)
                trace << (trace.isEmpty() ? "" : " > ") << step << (iso != lastInstance && lastInstance != nullptr ? " (outra)" : "");

            lastStep = step;
            lastInstance = iso;
        };
        // o canal pode chegar ao motor um pouco depois do comando: espera a instância dele existir e terminar de abrir
        // cada um tem de existir e ter assentado (não abriu, ou abriu): "não está abrindo" valia também para a instância que
        // ainda não existia, e a queda do filho pode levar segundos para chegar
        auto settled = [&] (IsolatedPluginInstance* i) { return i != nullptr && ! opening (i); };
        pumpUntil ([&] { note(); return settled (instance()) && (! addedSynth.ok || settled (synthIso())); }, 60000);
        const auto fxBefore = instance() == nullptr ? juce::String ("sem") : "saúde "_t + juce::String ((int) instance()->health());
        setTestEnv ("WNL_TESTE_FALHAR_ABRIR", nullptr);
        const bool failedFirst = instance() != nullptr && instance()->failedToOpen();
        const bool synthFailedFirst = synthIso() != nullptr && synthIso()->failedToOpen();
        auto* synthBefore = synthIso();

        app.run ("plugins.scan", args ({ { "wait", true }, { "timeoutSeconds", 6 } }));
        auto runningNow = [] (IsolatedPluginInstance* i) { return i != nullptr && i->health() == IsolatedPluginInstance::Health::running; };
        trace << " | scan";
        pumpUntil ([&] { note(); return runningNow (instance()) && (! addedSynth.ok || runningNow (synthIso())); }, 30000);
        rep.check (addedFail.ok && failedFirst && runningNow (instance()), "um plugin isolado que não abriu abre de novo depois de um scan"_t
                       + " [antes do scan: " + fxBefore + (failedFirst ? " não abriu" : "") + "; depois: "
                       + (instance() == nullptr ? juce::String ("sem") : "saúde "_t + juce::String ((int) instance()->health())) + "]");
        auto* synthAfter = synthIso();
        rep.check (addedSynth.ok && synthFailedFirst && runningNow (synthAfter),
                   "um instrumento isolado que não abriu abre de novo depois de um scan"_t + (addedSynth.ok ? juce::String() : ": " + addedSynth.error)
                       + " [falhou antes: " + (synthFailedFirst ? "sim" : "não") + "; trocado: " + (synthAfter != synthBefore ? "sim" : "não")
                       + "; saúde " + juce::String (synthAfter != nullptr ? (int) synthAfter->health() : -1)
                       + (synthAfter != nullptr ? "; " + synthAfter->problem() : juce::String ("; sem instância"))
                       + "; " + app.getProjector().sampleProblems()[channel] + "; caminho: " + trace + "]");

        if (synthId.isNotEmpty())
            app.run ("plugins.setIsolated", args ({ { "plugin", synthId }, { "isolated", false } }));
    }

    //--------------------------------------------------------------------------
    // 16. (25/12, revisão) Salvar enquanto o plugin isolado abre: o estado que sai no arquivo é o dele, não o padrão
    {
        juce::String err;
        juce::VST3PluginFormat vst3;
        juce::MemoryBlock quiet;

        if (std::unique_ptr<juce::AudioPluginInstance> local (vst3.createInstanceFromDescription (*gain, 48000.0, 512, err)); local != nullptr)
        {
            if (! local->getParameters().isEmpty())
                local->getParameters()[0]->setValueNotifyingHost (0.25f);   // -15 dB

            local->getStateInformation (quiet);
        }

        app.run ("project.new");
        const auto stateTrack = app.run ("mixer.addTrack", args ({ { "name", "Estado" } })).value["track"].toString();
        const auto addedState = app.run ("mixer.addPluginInsert", args ({ { "track", stateTrack }, { "plugin", gainId } }));
        const auto stateInsert = addedState.value["insert"].toString();
        auto stateIso = [&] (const juce::String& onTrack, const juce::String& insertId)
        { return dynamic_cast<IsolatedPluginInstance*> (app.insertPluginInstance (onTrack, insertId)); };
        pumpUntil ([&] { return stateIso (stateTrack, stateInsert) == nullptr || stateIso (stateTrack, stateInsert)->health() == IsolatedPluginInstance::Health::running; }, 30000);
        juce::MemoryBlock stateA;

        if (auto* a = stateIso (stateTrack, stateInsert); a != nullptr && ! quiet.isEmpty())
        {
            a->setStateInformation (quiet.getData(), (int) quiet.getSize());
            a->getStateInformation (stateA);   // o que o filho devolve com -15 dB
        }

        const auto fileA = ctx.work.getChildFile ("estresse_estado_a.wnl"), fileB = ctx.work.getChildFile ("estresse_estado_b.wnl");
        app.run ("project.save", args ({ { "path", fileA.getFullPathName() } }));

        setTestEnv ("WNL_TESTE_ABRIR_MS", "1000");
        app.run ("project.open", args ({ { "path", fileA.getFullPathName() } }));
        const auto savedWhileOpening = app.run ("project.save", args ({ { "path", fileB.getFullPathName() } }));   // ainda abrindo
        auto firstInsert = [&] { auto* t = model.get().findMixer (stateTrack); return t != nullptr && ! t->inserts.empty() ? t->inserts.front().id : juce::String(); };
        pumpUntil ([&] { return stateIso (stateTrack, firstInsert()) == nullptr || stateIso (stateTrack, firstInsert())->health() != IsolatedPluginInstance::Health::loading; }, 30000);
        setTestEnv ("WNL_TESTE_ABRIR_MS", nullptr);

        app.run ("project.open", args ({ { "path", fileB.getFullPathName() } }));
        pumpUntil ([&] { return stateIso (stateTrack, firstInsert()) == nullptr || stateIso (stateTrack, firstInsert())->health() != IsolatedPluginInstance::Health::loading; }, 30000);
        juce::MemoryBlock stateB;

        if (auto* b = stateIso (stateTrack, firstInsert()))
            b->getStateInformation (stateB);

        rep.check (addedState.ok && savedWhileOpening.ok && ! quiet.isEmpty() && ! stateA.isEmpty() && stateB == stateA,
                   "salvar enquanto o plugin isolado abre: o estado dele sai certo no arquivo (o mesmo ao reabrir, "_t
                       + juce::String ((int) stateB.getSize()) + " bytes)" + (err.isNotEmpty() ? ": " + err : juce::String()));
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
        setTestEnv ("WNL_TESTE_ABRIR_MS", "1000");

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

        // 13. (25/12, revisão) Efeito isolado parado deixa passar o som seco, sem latência; a troca não estala
        {
            setTestEnv ("WNL_TESTE_FALHAR_ABRIR", "1");
            auto failedFx = IsolatedPluginInstance::createLoading (*gain, 48000.0, 512, error);
            pumpUntil ([&] { return failedFx == nullptr || failedFx->health() != IsolatedPluginInstance::Health::loading; }, 30000);
            setTestEnv ("WNL_TESTE_FALHAR_ABRIR", nullptr);
            float dryDiff = 1.0f;

            if (failedFx != nullptr)
            {
                failedFx->prepareToPlay (48000.0, 512);
                juce::AudioBuffer<float> b (2, 512);
                juce::MidiBuffer midi;

                for (int k = 0; k < 2; ++k)   // o primeiro bloco entra em rampa
                {
                    for (int i = 0; i < 512; ++i)
                        b.setSample (0, i, 0.3f), b.setSample (1, i, 0.3f);

                    failedFx->processBlock (b, midi);
                }

                dryDiff = 0.0f;

                for (int i = 0; i < 512; ++i)
                    dryDiff = juce::jmax (dryDiff, std::abs (b.getSample (0, i) - 0.3f));
            }

            rep.check (failedFx != nullptr && failedFx->failedToOpen() && dryDiff < 1.0e-6f && failedFx->getLatencySamples() == 0,
                       "um efeito isolado que não abriu deixa passar o som seco, sem latência (diferença "_t + juce::String (dryDiff, 6)
                           + ", latência " + juce::String (failedFx != nullptr ? failedFx->getLatencySamples() : -1) + ")");

            setTestEnv ("WNL_TESTE_ABRIR_MS", "600");
            auto slowFx = IsolatedPluginInstance::createLoading (*gain, 48000.0, 512, error);
            std::vector<float> out;
            bool sawDry = false;
            int afterRunning = 0;

            if (slowFx != nullptr)
            {
                slowFx->prepareToPlay (48000.0, 512);
                slowFx->setNonRealtime (true);   // espera o filho a cada bloco: o que sai é dele, não um atraso do CI
                juce::AudioBuffer<float> b (2, 512);
                juce::MidiBuffer midi;
                double phase = 0;
                const double t0 = juce::Time::getMillisecondCounterHiRes();

                while (afterRunning < 20 && juce::Time::getMillisecondCounterHiRes() - t0 < 30000.0)
                {
                    for (int i = 0; i < 512; ++i, phase += juce::MathConstants<double>::twoPi * 220.0 / 48000.0)
                        b.setSample (0, i, (float) (0.5 * std::sin (phase))), b.setSample (1, i, b.getSample (0, i));

                    const bool openNow = slowFx->health() == IsolatedPluginInstance::Health::running;
                    slowFx->processBlock (b, midi);
                    out.insert (out.end(), b.getReadPointer (0), b.getReadPointer (0) + 512);
                    sawDry = sawDry || (! openNow && b.getMagnitude (0, 0, 512) > 0.4f);
                    afterRunning += openNow ? 1 : 0;
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
                }
            }

            setTestEnv ("WNL_TESTE_ABRIR_MS", nullptr);
            float jump = 0.0f;

            for (size_t i = 1; i < out.size(); ++i)
                jump = juce::jmax (jump, std::abs (out[i] - out[i - 1]));

            // o seno de 220 Hz em 0,5 anda até 0,0144 por amostra; um corte seco salta até 0,5
            rep.check (slowFx != nullptr && afterRunning >= 20 && sawDry && jump < 0.05f,
                       "efeito isolado abrindo com o som tocando: passa o som seco, e a troca para o do plugin não estala (maior salto "_t
                           + juce::String (jump, 4) + ")");

            // 13b. (25/12, segunda revisão) E o processo cai com o som tocando: a saída pulava da última amostra para zero
            //      antes da rampa do seco; agora desce em rampa
            std::vector<float> fall;
            bool fellDry = false;

            if (slowFx != nullptr && slowFx->health() == IsolatedPluginInstance::Health::running)
            {
                juce::AudioBuffer<float> b (2, 512);
                juce::MidiBuffer midi;
                double phase = 0;
                auto block = [&]
                {
                    for (int i = 0; i < 512; ++i, phase += juce::MathConstants<double>::twoPi * 220.0 / 48000.0)
                        b.setSample (0, i, (float) (0.5 * std::sin (phase))), b.setSample (1, i, b.getSample (0, i));

                    slowFx->processBlock (b, midi);
                    fall.insert (fall.end(), b.getReadPointer (0), b.getReadPointer (0) + 512);
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
                };

                for (int k = 0; k < 4; ++k)
                    block();

                slowFx->killChildForTest();

                for (int k = 0; k < 8; ++k)
                    block();

                fellDry = slowFx->health() != IsolatedPluginInstance::Health::running && b.getMagnitude (0, 0, 512) > 0.4f;
            }

            float fallJump = 0.0f;

            // a partir do terceiro bloco: os dois primeiros ainda emendam o seno do teste anterior (a fila do plugin), com outra fase
            for (size_t i = 2 * 512 + 1; i < fall.size(); ++i)
                fallJump = juce::jmax (fallJump, std::abs (fall[i] - fall[i - 1]));

            rep.check (fellDry && fallJump < 0.05f,
                       "o processo do efeito isolado cai com o som tocando: o som do plugin desce em rampa e o seco sobe (maior salto "_t
                           + juce::String (fallJump, 4) + ")" + (fellDry ? juce::String() : " [não chegou ao som seco]"));

            // 13c. (25/12, leitura final) Cai sem bloco atrasado (a queda vista entre dois blocos), recarrega, e o primeiro
            //      bloco do processo novo atrasa: a rampa partia da última amostra do processo que caiu e estalava
            float staleMax = -1.0f;
            float before = 0.0f;

            if (slowFx != nullptr)
            {
                juce::AudioBuffer<float> b (2, 512);
                juce::MidiBuffer midi;
                auto feed = [&] (float level)
                {
                    for (int ch = 0; ch < 2; ++ch)
                        juce::FloatVectorOperations::fill (b.getWritePointer (ch), level, 512);

                    slowFx->processBlock (b, midi);
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
                };

                slowFx->reloadInBackground();
                pumpUntil ([&] { return slowFx->health() == IsolatedPluginInstance::Health::running; }, 30000);

                for (int k = 0; k < 6; ++k)   // nível constante: a última amostra que o plugin devolve fica longe de zero
                    feed (0.5f);

                before = b.getMagnitude (0, 0, 512);
                slowFx->killChildForTest();
                pumpUntil ([&] { return slowFx->health() != IsolatedPluginInstance::Health::running; }, 10000);   // sem bloco no meio
                feed (0.0f);
                slowFx->setNonRealtime (false);   // ao vivo: o bloco que não vem a tempo vira a rampa
                slowFx->reloadInBackground();
                pumpUntil ([&] { return slowFx->health() == IsolatedPluginInstance::Health::running; }, 30000);

                if (slowFx->health() == IsolatedPluginInstance::Health::running)
                {
                    // o filho parado enquanto os blocos passam (o stall espera o tempo todo, então vai noutra thread)
                    std::thread stall ([&] { slowFx->stallChildForTest (300); });
                    juce::Thread::sleep (30);
                    staleMax = 0.0f;

                    for (int k = 0; k < 8; ++k)
                    {
                        feed (0.0f);
                        staleMax = juce::jmax (staleMax, b.getMagnitude (0, 0, 512));
                    }

                    stall.join();
                }
            }

            rep.check (staleMax >= 0.0f && staleMax < 0.01f && before > 0.1f,
                       "recarregado depois da queda, com o primeiro bloco atrasado e a entrada em silêncio: sai silêncio (pico "_t
                           + juce::String (staleMax, 4) + ", antes da queda " + juce::String (before, 3) + ")");
        }

        // 14. (25/12, revisão) Tirar do projeto (ou desfazer) um plugin isolado que ainda abre: o processo dele morre
        {
            const int beforeRemove = IsolatedPluginInstance::childProcessesForTest();
            setTestEnv ("WNL_TESTE_ABRIR_MS", "1000");
            auto removed = IsolatedPluginInstance::createLoading (*gain, 48000.0, 512, error);
            pumpUntil ([&] { return IsolatedPluginInstance::childProcessesForTest() > beforeRemove; }, 10000);
            const bool spawnedRemove = IsolatedPluginInstance::childProcessesForTest() > beforeRemove;
            removed.reset();
            pumpUntil ([&] { return IsolatedPluginInstance::loadingThreadsForTest() == 0 && IsolatedPluginInstance::childProcessesForTest() <= beforeRemove; }, 10000);
            setTestEnv ("WNL_TESTE_ABRIR_MS", nullptr);
            rep.check (spawnedRemove && IsolatedPluginInstance::childProcessesForTest() <= beforeRemove,
                       "tirar do projeto um plugin isolado que ainda abre: o processo dele morre ("_t
                           + juce::String (IsolatedPluginInstance::childProcessesForTest() - beforeRemove) + " a mais)");
        }

        // 15. (25/12, revisão) O estado que o projeto manda enquanto o plugin abre vai pela thread de abertura: a tela
        //     não espera um setState lento, e o plugin só toca depois de receber o estado
        {
            juce::VST3PluginFormat vst3;
            juce::MemoryBlock quiet;

            if (std::unique_ptr<juce::AudioPluginInstance> local (vst3.createInstanceFromDescription (*gain, 48000.0, 512, error)); local != nullptr)
            {
                if (! local->getParameters().isEmpty())
                    local->getParameters()[0]->setValueNotifyingHost (0.25f);   // -15 dB

                local->getStateInformation (quiet);
            }

            setTestEnv ("WNL_TESTE_ABRIR_MS", "300");
            setTestEnv ("WNL_TESTE_ESTADO_MS", "1500");   // um estado pesado
            auto withState = IsolatedPluginInstance::createLoading (*gain, 48000.0, 512, error);
            double longest = 1.0e9;
            float level = 0.0f;

            if (withState != nullptr && ! quiet.isEmpty())
            {
                withState->prepareToPlay (48000.0, 512);
                withState->setStateInformation (quiet.getData(), (int) quiet.getSize());   // o projeto restaura enquanto abre
                longest = pumpUntil ([&] { return withState->health() != IsolatedPluginInstance::Health::loading; }, 30000);

                withState->setNonRealtime (true);
                juce::AudioBuffer<float> b (2, 512);
                juce::MidiBuffer midi;

                for (int k = 0; k < 8; ++k)
                {
                    for (int i = 0; i < 512; ++i)
                        b.setSample (0, i, 0.5f), b.setSample (1, i, 0.5f);

                    withState->processBlock (b, midi);
                }

                level = b.getMagnitude (0, 0, 512);
            }

            setTestEnv ("WNL_TESTE_ABRIR_MS", nullptr);
            setTestEnv ("WNL_TESTE_ESTADO_MS", nullptr);
            const float levelDb = juce::Decibels::gainToDecibels (level / 0.5f, -200.0f);
            rep.check (withState != nullptr && withState->health() == IsolatedPluginInstance::Health::running && longest < 300.0
                           && std::abs (levelDb + 15.0f) < 1.0f,
                       "o estado mandado enquanto o plugin isolado abre (setState de 1,5 s) não para a tela (volta mais longa "_t
                           + juce::String (longest, 0) + " ms) e o som sai com ele (" + juce::String (levelDb, 1) + " dB, esperado -15)");
        }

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

    // 18. (25/12) Plugin (não isolado) que cai ao receber o estado salvo do projeto: o marcador "abrindo plugin" saía antes
    //     do setState (o Tracktion aplica o estado depois que a abertura volta), e o projeto derrubava o app a cada
    //     abertura. Agora a segunda abertura acusa o plugin, abre o projeto sem ele, e o estado dele fica no arquivo.
    {
        const auto folder = ctx.work.getChildFile ("estado_que_cai");
        const auto data = folder.getChildFile ("dados");
        data.createDirectory();
        app.getPluginCatalog().save();
        ctx.data.getChildFile ("plugins.xml").copyFileTo (data.getChildFile ("plugins.xml"));

        app.run ("project.new");
        const auto track = app.run ("channel.addSynth").value["mixerTrack"].toString();
        const auto insert = app.run ("mixer.addPluginInsert", args ({ { "track", track }, { "plugin", gainId } })).value["insert"].toString();
        const auto project = folder.getChildFile ("Estado que cai.wnl");
        app.run ("project.save", args ({ { "path", project.getFullPathName() } }));
        app.run ("project.new");

        auto savedState = [&] (const juce::File& f)
        {
            Project p;

            if (wnl::load (f, p).wasOk())
                if (const auto* m = p.findMixer (track))
                    for (auto& ins : m->inserts)
                        if (ins.id == insert)
                            return ins.plugin.state;

            return juce::String();
        };

        const auto stateBefore = savedState (project);
        const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);

        // o app inteiro noutro processo (--render), com a pasta de dados da cópia: a queda é de verdade
        auto launch = [&] (int n)
        {
            const auto wav = folder.getChildFile ("abertura" + juce::String (n) + ".wav");
            juce::ChildProcess p;
            setTestEnv ("WNL_TESTE_CAIR_ESTADO", "1");   // só o filho: ele copia o ambiente ao nascer
            const bool started = p.start (juce::StringArray { exe.getFullPathName(), "--render", project.getFullPathName(), wav.getFullPathName(),
                                                              "1", "--data", data.getFullPathName() }, 0);
            setTestEnv ("WNL_TESTE_CAIR_ESTADO", nullptr);
            const bool finished = started && p.waitForProcessToFinish (90000);

            if (started && ! finished)
                p.kill();

            return std::pair<juce::String, bool> { finished ? juce::String ((juce::int64) p.getExitCode()) : juce::String ("não terminou"),
                                                   finished && p.getExitCode() == 0 && wav.existsAsFile() };
        };

        const auto [firstCode, firstOk] = launch (1);
        const auto [secondCode, secondOk] = launch (2);

        PluginCatalog copied (data.getChildFile ("plugins.xml"));
        copied.load();
        const bool blocked = copied.isBlocked (gain->fileOrIdentifier);

        // salvar com o plugin bloqueado não apaga os ajustes dele
        const auto resaved = folder.getChildFile ("Estado que cai, salvo de novo.wnl");
        {
            AppController after (true, data);
            after.run ("project.open", args ({ { "path", project.getFullPathName() } }));
            after.run ("project.save", args ({ { "path", resaved.getFullPathName() } }));
        }

        rep.check (stateBefore.isNotEmpty() && ! firstOk && secondOk && blocked,
                   "plugin que cai ao receber o estado do projeto: a 1ª abertura cai (saída "_t + firstCode + "), a 2ª acusa o plugin e abre sem ele (saída "
                       + secondCode + (blocked ? ", bloqueado" : ", não bloqueado") + ")");
        rep.check (stateBefore.isNotEmpty() && savedState (resaved) == stateBefore,
                   "e salvar o projeto com ele bloqueado guarda o estado dele intacto ("_t + juce::String (stateBefore.length()) + " caracteres)");

        // 18b. (25/12, revisão da #307) O marcador sai assim que o plugin montou: o app morto à força no meio do render
        //      (sem fila de mensagens no --render, ele ficava o render inteiro) não acusa o último plugin aberto.
        const auto killedData = folder.getChildFile ("dados-render-morto");
        killedData.createDirectory();
        ctx.data.getChildFile ("plugins.xml").copyFileTo (killedData.getChildFile ("plugins.xml"));
        const auto longWav = folder.getChildFile ("render longo.wav");
        const auto partial = folder.getChildFile ("render longo.parcial.wav");
        juce::ChildProcess slow;
        bool rendering = false;

        if (slow.start (juce::StringArray { exe.getFullPathName(), "--render", project.getFullPathName(), longWav.getFullPathName(),
                                            "5000", "--data", killedData.getFullPathName() }, 0))
        {
            // espera o render começar (o parcial aparece depois que os plugins montaram) e mata o processo ali
            for (int i = 0; i < 600 && slow.isRunning() && ! rendering; ++i)
            {
                rendering = partial.existsAsFile();
                juce::Thread::sleep (100);
            }

            slow.kill();
            slow.waitForProcessToFinish (10000);
        }

        bool killedBlocked = true;
        {
            AppController after (true, killedData);
            killedBlocked = after.getPluginCatalog().isBlocked (gain->fileOrIdentifier);
        }
        partial.deleteFile();
        rep.check (rendering && ! killedBlocked,
                   "app morto à força no meio do render: ninguém é bloqueado ("_t + (rendering ? "morto renderizando" : "o render não começou")
                       + (killedBlocked ? ", o plugin foi bloqueado" : "") + ")");
    }
   #if JUCE_WINDOWS
    // 19. (25/12) Plugin (não isolado) que cai no meio do som, sem janela aberta: não havia suspeito anotado e a abertura
    //     seguinte não dizia nada. Agora o registro da queda aponta o .vst3 e, se ele é um plugin do catálogo, a caixa
    //     oferece rodar isolado ou bloquear. Nada muda sem o clique. Um módulo que não é plugin não acusa ninguém.
    {
        const auto folder = ctx.work.getChildFile ("queda_sem_suspeito");
        const auto data = folder.getChildFile ("dados");
        const auto quiet = folder.getChildFile ("dados-sem-plugin");
        data.createDirectory();
        quiet.createDirectory();
        app.getPluginCatalog().save();
        ctx.data.getChildFile ("plugins.xml").copyFileTo (data.getChildFile ("plugins.xml"));
        ctx.data.getChildFile ("plugins.xml").copyFileTo (quiet.getChildFile ("plugins.xml"));

        // o projeto de demonstração, com o plugin no Bell, que toca: num canal sem notas o render não chegava ao processBlock
        app.run ("project.open", args ({ { "path", ctx.demoProject.getFullPathName() } }));
        juce::String track;

        for (auto& m : model.get().mixer)
            if (m.name == "Bell")
                track = m.id;

        app.run ("mixer.addPluginInsert", args ({ { "track", track }, { "plugin", gainId } }));
        app.run ("transport.setSongMode", args ({ { "on", false } }));   // o --render toca o padrão, onde o Bell toca (teste 4)
        const auto project = folder.getChildFile ("Cai no som.wnl");
        app.run ("project.save", args ({ { "path", project.getFullPathName() } }));
        app.run ("project.new");

        // o app inteiro noutro processo (--render), com a pasta de dados da cópia: a queda e o registro são de verdade
        const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
        juce::ChildProcess child;
        setTestEnv ("WNL_TESTE_CAIR_AUDIO", "1");   // só o filho: ele copia o ambiente ao nascer
        const bool started = child.start (juce::StringArray { exe.getFullPathName(), "--render", project.getFullPathName(),
                                                              folder.getChildFile ("render.wav").getFullPathName(), "1", "--data", data.getFullPathName() }, 0);
        setTestEnv ("WNL_TESTE_CAIR_AUDIO", nullptr);
        const bool finished = started && child.waitForProcessToFinish (90000);

        if (started && ! finished)
            child.kill();

        const auto code = finished ? child.getExitCode() : 0u;
        AppController::CrashNotice notice;
        bool changed = true;
        {
            AppController after (true, data);
            notice = after.takeCrashNotice();
            changed = after.getPluginCatalog().isBlocked (gain->fileOrIdentifier) || after.isPluginIsolated (gain->fileOrIdentifier);
        }

        rep.check (finished && code != 0 && notice.file == gain->fileOrIdentifier && notice.offerIsolate
                       && notice.question.contains ("Rodar isolado") && notice.question.contains ("WHYNOT Teste Ganho") && ! changed,
                   "plugin que cai no meio do som, sem janela aberta: a abertura seguinte oferece rodar isolado ou bloquear, sem mudar nada (saída "_t
                       + juce::String::toHexString ((juce::int64) code) + ", acusado: " + (notice.name.isEmpty() ? "ninguém"_t : notice.name)
                       + ", registros de queda " + juce::String (data.getChildFile ("quedas").getNumberOfChildFiles (juce::File::findFiles, "*.txt"))
                       + (folder.getChildFile ("render.wav").existsAsFile() ? ", o WAV saiu" : ", sem WAV")
                       + (folder.getChildFile ("render.erro.txt").existsAsFile() ? ", erro: " + folder.getChildFile ("render.erro.txt").loadFileAsString().trim() : juce::String())
                       + ")");

        // uma queda fora de plugin (o registro de teste aponta o próprio app): ninguém é acusado
        CrashReport::writeTestReport (std::filesystem::path (quiet.getChildFile ("quedas").getFullPathName().toWideCharPointer()));
        AppController::CrashNotice none;
        {
            AppController after (true, quiet);
            none = after.takeCrashNotice();
        }
        rep.check (none.file.isEmpty(), "queda cujo registro não aponta plugin do catálogo: ninguém é acusado"_t
                                           + (none.name.isEmpty() ? juce::String() : " (acusou " + none.name + ")"));

        // 19b. (25/12, revisão da #311) O registro aponta o caminho inteiro (\Device\HarddiskVolumeN\...), não só o nome:
        //      - duas cópias do plugin com o mesmo nome, em pastas diferentes (uma com acento): acusa a certa;
        //      - a queda no nosso exe, com o plugin na pilha (um retorno nosso que ele chamou): não acusa ninguém.
        //      Os registros são escritos aqui, com o volume que a queda de verdade acima gravou.
        const auto real = CrashReport::lastCrash (std::filesystem::path (data.getChildFile ("quedas").getFullPathName().toWideCharPointer()), false);
        const auto realDevice = juce::String::fromUTF8 (real.suspectPath.c_str());
        const juce::File realBinary (juce::String (CrashReport::localPath (real.suspectPath).wstring().c_str()));
        const auto volume = realDevice.dropLastCharacters (juce::jmax (0, realBinary.getFullPathName().length() - 2));
        auto device = [&] (const juce::File& f) { return volume + f.getFullPathName().substring (2); };

        const juce::File gainFile (gain->fileOrIdentifier);
        const auto twoCopies = folder.getChildFile ("dados-duas-copias");
        const auto copy = folder.getChildFile ("cópia ação"_t).getChildFile (gainFile.getFileName());
        const auto copyBinary = realBinary.isAChildOf (gainFile) ? copy.getChildFile (realBinary.getRelativePathFrom (gainFile)) : copy;
        twoCopies.createDirectory();
        copy.getParentDirectory().createDirectory();
        const bool copied = gainFile.isDirectory() ? gainFile.copyDirectoryTo (copy) : gainFile.copyFileTo (copy);

        // o catálogo com as duas: a cópia é outro FILE com o mesmo plugin
        if (auto xml = juce::parseXML (ctx.data.getChildFile ("plugins.xml")))
        {
            juce::XmlElement* original = nullptr;

            for (auto* e : xml->getChildWithTagNameIterator ("FILE"))
                if (juce::File (e->getStringAttribute ("path")) == gainFile)
                    original = e;

            if (original != nullptr)
            {
                auto* clone = new juce::XmlElement (*original);
                clone->setAttribute ("path", copy.getFullPathName());

                for (auto* d : clone->getChildWithTagNameIterator ("PLUGIN"))
                    d->setAttribute ("file", copy.getFullPathName());

                xml->addChildElement (clone);
            }

            xml->writeTo (twoCopies.getChildFile ("plugins.xml"));
        }

        int fakes = 0;
        auto accused = [&] (const juce::File& fault, const juce::File& suspect)
        {
            const auto quedas = twoCopies.getChildFile ("quedas");
            quedas.createDirectory();
            quedas.getChildFile ("20991231-2359" + juce::String (++fakes).paddedLeft ('0', 2) + "-4242.txt")
                .replaceWithText ("versao: teste\ncodigo: 0xC0000005\ndescricao: acesso inválido à memória\nmodulo: "_t + fault.getFileName()
                                  + "+0x10\ncaminho: " + device (fault) + "\nsuspeito: " + suspect.getFileName() + "\ncaminho_suspeito: "
                                  + device (suspect) + "\ndump: nenhum.dmp\npilha:\n");
            AppController after (true, twoCopies);
            return after.takeCrashNotice().file;
        };

        const bool ready = real.found && volume.startsWith ("\\Device\\") && copied;
        const auto onCopy = ready ? accused (copyBinary, copyBinary) : juce::String();
        const auto onOriginal = ready ? accused (realBinary, realBinary) : juce::String();
        const auto onUs = ready ? accused (exe, realBinary) : juce::String ("?");

        rep.check (ready && juce::File (onCopy) == copy && juce::File (onOriginal) == gainFile,
                   "duas cópias do plugin com o mesmo nome: a queda acusa a da pasta certa, com acento no caminho (volume "_t + volume
                       + ", na cópia: " + onCopy + ", no original: " + onOriginal + ")");
        rep.check (ready && onUs.isEmpty(), "queda no nosso exe com o plugin na pilha: ninguém é acusado"_t
                                               + (onUs.isEmpty() ? juce::String() : " (acusou " + onUs + ")"));

        // 19c. (25/12, segunda revisão da #311)
        //      - maiúsculas diferentes no caminho do registro: ainda é a mesma cópia;
        //      - pasta em junção, link ou rede (\Device\Mup): nenhum caminho casa, e o nome vale se um só plugin o tem;
        //      - o suspeito "adicionado há pouco" (anotado com "/"): o clique em Bloquear e em Rodar isolado vale de fato.
        const auto upper = juce::File (copyBinary.getFullPathName().toUpperCase());
        const auto onUpper = ready ? accused (upper, upper) : juce::String();
        rep.check (ready && juce::File (onUpper) == copy, "o caminho do registro com outras maiúsculas acusa a mesma cópia (acusou "_t + onUpper + ")");

        auto noticeFor = [&] (const juce::File& dir, const juce::String& suspectDevice, const juce::String& suspectName)
        {
            const auto quedas = dir.getChildFile ("quedas");
            quedas.createDirectory();
            quedas.getChildFile ("20991231-2359" + juce::String (++fakes).paddedLeft ('0', 2) + "-4242.txt")
                .replaceWithText ("versao: teste\ncodigo: 0xC0000005\ndescricao: acesso inválido à memória\nmodulo: "_t + suspectName
                                  + "+0x10\ncaminho: " + suspectDevice + "\nsuspeito: " + suspectName + "\ncaminho_suspeito: " + suspectDevice
                                  + "\ndump: nenhum.dmp\npilha:\n");
            AppController after (true, dir);
            return after.takeCrashNotice().file;
        };

        const auto byName = folder.getChildFile ("dados-so-o-nome");
        byName.createDirectory();
        ctx.data.getChildFile ("plugins.xml").copyFileTo (byName.getChildFile ("plugins.xml"));
        const auto elsewhere = folder.getChildFile ("junção"_t).getChildFile (realBinary.getRelativePathFrom (gainFile.getParentDirectory()));
        const auto onJunction = ready ? noticeFor (byName, device (elsewhere), realBinary.getFileName()) : juce::String();
        const auto onNetwork = ready ? noticeFor (byName, "\\Device\\Mup\\servidor\\VST3\\" + realBinary.getFileName(), realBinary.getFileName())
                                     : juce::String();
        const auto onTwoNames = ready ? noticeFor (twoCopies, device (elsewhere), realBinary.getFileName()) : juce::String ("?");
        rep.check (ready && onJunction == gain->fileOrIdentifier && onNetwork == gain->fileOrIdentifier && onTwoNames.isEmpty(),
                   "caminho que não casa (junção, rede): o nome acusa o único plugin com ele, e com duas cópias ninguém (junção: "_t
                       + onJunction + ", rede: " + onNetwork + ", duas cópias: " + onTwoNames + ")");

        // a anotação da sessão que caiu, como o noteInsertedPlugins grava (o caminho do projeto, com "/"); pid 4 é o do
        // sistema, nunca uma WHYNOT LAB
        auto clickOnNoted = [&] (const juce::String& dirName, bool isolate)
        {
            const auto dir = folder.getChildFile (dirName);
            dir.getChildFile ("sessoes").createDirectory();
            ctx.data.getChildFile ("plugins.xml").copyFileTo (dir.getChildFile ("plugins.xml"));
            dir.getChildFile ("sessoes").getChildFile ("suspeitos-4.txt")
                .replaceWithText ("inserido\t10:00\t" + gain->fileOrIdentifier.replaceCharacter ('\\', '/') + "\t" + gain->name + "\n");
            AppController after (true, dir);
            const auto n = after.takeCrashNotice();

            if (isolate)
                after.isolateSuspect (n);
            else
                after.blockSuspect (n);

            return isolate ? after.isPluginIsolated (gain->fileOrIdentifier) : after.getPluginCatalog().isBlocked (gain->fileOrIdentifier);
        };

        const bool blockedNow = clickOnNoted ("dados-anotado-bloquear", false);
        const bool isolatedNow = clickOnNoted ("dados-anotado-isolar", true);
        rep.check (blockedNow && isolatedNow, "o suspeito adicionado há pouco (anotado com \"/\"): Bloquear bloqueia e Rodar isolado isola de fato ("_t
                                                  + (blockedNow ? "bloqueou" : "não bloqueou") + ", " + (isolatedNow ? "isolou" : "não isolou") + ")");
    }
   #endif

    // 22. (26/12) O aviso "Abrindo Nome (2 de 5)": antes de cada VST3 abrir na thread da tela, no sync, sai o texto;
    //     no fim do sync, o vazio (esconder), também quando um plugin falha ao abrir. A janelinha que pinta o texto é do
    //     MainComponent (a prova com janela é o mcp/test/abrindo-plugin.test.ts); aqui, o que o app manda e quando.
    {
        struct Seen { juce::String text; double at; };
        std::vector<Seen> seen;
        app.onPluginOpening = [&seen] (const juce::String& text) { seen.push_back ({ text, juce::Time::getMillisecondCounterHiRes() }); };
        auto texts = [&seen]
        {
            juce::StringArray all;
            for (auto& e : seen)
                all.add (e.text.isEmpty() ? "(fim)" : e.text);
            return all.joinIntoString (" | ");
        };

        // um plugin lento: aviso sem contagem, antes dos 400 ms dele, e o fim depois
        app.run ("project.new");
        const auto track = app.run ("channel.addSynth").value["mixerTrack"].toString();
        setTestEnv ("WNL_TESTE_ABRIR_MS", "400");
        seen.clear();
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        app.run ("mixer.addPluginInsert", args ({ { "track", track }, { "plugin", gainId } }));
        app.flushDeferredSyncForTest();   // se o sync ficou para depois (na tela, o timer)
        const double t1 = juce::Time::getMillisecondCounterHiRes();
        setTestEnv ("WNL_TESTE_ABRIR_MS", nullptr);
        const bool one = seen.size() == 2 && seen[0].text == "Abrindo WHYNOT Teste Ganho" && seen[1].text.isEmpty()
                         && t1 - seen[0].at >= 380.0 && seen[0].at - t0 < t1 - t0 - 380.0;
        rep.check (one, "um plugin lento: \"Abrindo Nome\", sem contagem, antes de ele abrir, e o fim depois ("_t + texts() + ")");

        // seis plugins, e os dois últimos falham ao abrir (o binário sumiu do pacote): avisos k de 6 em ordem, os outros abrem e o
        // aviso some uma vez no fim. O projeto é feito com o Ganho de sempre; depois o catálogo passa a ter só
        // cópias, que este processo nunca carregou (a varredura roda noutro processo), e a do Ganho perde o binário.
        const auto folder = ctx.work.getChildFile ("abrindo_aviso");
        folder.deleteRecursively();
        const auto copyFolder = folder.getChildFile ("copia");
        copyFolder.createDirectory();
        const juce::File gainFile (gain->fileOrIdentifier);
        const auto gainCopy = copyFolder.getChildFile (gainFile.getFileName());
        const auto synthFile = gainFile.getSiblingFile ("WHYNOT Teste Synth.vst3");
        const bool copied = gainFile.copyDirectoryTo (gainCopy) && synthFile.copyDirectoryTo (copyFolder.getChildFile (synthFile.getFileName()));
        const auto foldersBefore = app.getPluginCatalog().getFolders();

        app.run ("project.new");
        juce::StringArray synths;

        for (int i = 0; i < 4; ++i)
            synths.add (app.run ("channel.addPlugin", args ({ { "plugin", "WHYNOT Teste Synth" } })).value["channel"].toString());

        const auto five = app.run ("channel.addSynth").value["mixerTrack"].toString();
        app.run ("mixer.addPluginInsert", args ({ { "track", five }, { "plugin", gainId } }));
        app.run ("mixer.addPluginInsert", args ({ { "track", five }, { "plugin", gainId } }));
        const auto project = folder.getChildFile ("cinco.wnl");
        app.run ("project.save", args ({ { "path", project.getFullPathName() } }));
        app.run ("project.new");

        // o catálogo passa a ter só as cópias: o caminho salvo (o Ganho de sempre) não está nele, e o Tracktion, que então
        // acha o plugin pelo nome, só tem a cópia sem binário
        app.run ("plugins.setFolders", args ({ { "folders", juce::Array<juce::var> { copyFolder.getFullPathName() } } }));
        app.run ("plugins.scan", args ({ { "wait", true }, { "timeoutSeconds", 6 } }));

        // o binário de dentro do pacote some: o LoadLibrary falha na hora. Um binário estragado não serve: o Windows abre a
        // caixa de "imagem inválida" e o autoteste fica parado nela (travou assim no CI)
        bool spoiled = false;

        for (auto& f : gainCopy.findChildFiles (juce::File::findFiles, true, "*.vst3"))
            spoiled = f.deleteFile() || spoiled;

        seen.clear();
        app.run ("project.open", args ({ { "path", project.getFullPathName() } }));
        app.flushDeferredSyncForTest();

        int live = 0;

        for (auto& id : synths)
            live += plugin_host::isOpen (app.getProjector().instrumentFor (id)) ? 1 : 0;

        int insertsLive = 0;
        juce::String openedFile;

        for (auto& m : model.get().mixer)
            if (m.id == five)
                for (auto& ins : m.inserts)
                    if (auto* p = app.getProjector().insertPlugin (m.id, ins.id); plugin_host::isOpen (p))   // o te::Plugin fica, sem instância
                    {
                        ++insertsLive;
                        openedFile = plugin_host::instanceOf (p)->getPluginDescription().fileOrIdentifier;
                    }

        bool ordered = ! seen.empty() && seen.back().text.isEmpty();
        int shown = 0;

        for (auto& e : seen)
            if (e.text.isNotEmpty())
                ordered = ordered && e.text.startsWith ("Abrindo WHYNOT Teste ") && e.text.endsWith (" (" + juce::String (++shown) + " de 6)");

        rep.check (copied && spoiled && live == 4 && insertsLive == 0 && ordered && shown == 6
                       && std::count_if (seen.begin(), seen.end(), [] (const Seen& e) { return e.text.isEmpty(); }) == 1,
                   "seis plugins, os dois últimos falham ao abrir: \"Abrindo Nome (k de 6)\" em ordem, os outros 4 abrem e o aviso some uma vez no fim ("_t
                       + juce::String (live) + " abertos, os que falham " + (insertsLive == 0 ? juce::String ("não abriram") : "abriu: " + openedFile) + "; " + texts() + ")");

        // a exportação monta o próprio motor: não avisa (a tela de exportar mostra o progresso dela)
        seen.clear();
        app.run ("project.exportWav", args ({ { "path", folder.getChildFile ("cinco.wav").getFullPathName() } }));
        rep.check (seen.empty(), "exportar não mostra o aviso de abrir plugin ("_t + texts() + ")");

        // o binário volta e a varredura abre os dois que falharam: eles contam (te::Plugin sem instância não é aberto)
        gainCopy.deleteRecursively();
        const bool restored = gainFile.copyDirectoryTo (gainCopy);
        seen.clear();
        app.run ("plugins.scan", args ({ { "wait", true }, { "timeoutSeconds", 6 } }));
        app.flushDeferredSyncForTest();
        int reopened = 0;

        for (auto& m : model.get().mixer)
            if (m.id == five)
                for (auto& ins : m.inserts)
                    reopened += plugin_host::isOpen (app.getProjector().insertPlugin (m.id, ins.id)) ? 1 : 0;

        rep.check (restored && reopened == 2 && texts() == "Abrindo WHYNOT Teste Ganho (1 de 2) | Abrindo WHYNOT Teste Ganho (2 de 2) | (fim)",
                   "depois da varredura, os dois que falharam abrem com a contagem \"(k de 2)\" ("_t + juce::String (reopened) + " abertos; " + texts() + ")");

        // trilha congelada: o aviso some antes do congelamento renderizar (um "Abrindo X" parado nele culparia o plugin)
        app.run ("project.new");
        const auto frozenTrack = app.run ("channel.addSynth").value["mixerTrack"].toString();
        app.run ("mixer.addPluginInsert", args ({ { "track", frozenTrack }, { "plugin", gainId } }));
        app.run ("mixer.setFrozen", args ({ { "track", frozenTrack }, { "on", true } }));
        const auto frozenProject = folder.getChildFile ("congelada.wnl");
        app.run ("project.save", args ({ { "path", frozenProject.getFullPathName() } }));
        app.run ("project.new");
        int hides = 0;
        bool frozenAtHide = true;
        app.onPluginOpening = [&] (const juce::String& text)
        {
            seen.push_back ({ text, juce::Time::getMillisecondCounterHiRes() });

            if (text.isEmpty() && hides++ == 0)
                frozenAtHide = app.getProjector().isFrozen (frozenTrack);
        };
        seen.clear();
        app.run ("project.open", args ({ { "path", frozenProject.getFullPathName() } }));
        app.flushDeferredSyncForTest();
        const bool frozenAfter = app.getProjector().isFrozen (frozenTrack);
        rep.check (texts() == "Abrindo WHYNOT Teste Ganho | (fim)" && ! frozenAtHide && frozenAfter,
                   "trilha congelada: o aviso some antes de o congelamento renderizar ("_t + (frozenAtHide ? "sumiu depois" : "sumiu antes")
                       + ", " + (frozenAfter ? "congelou" : "não congelou") + "; " + texts() + ")");

        app.onPluginOpening = nullptr;
        juce::Array<juce::var> back;

        for (auto& f : foldersBefore)
            back.add (f);

        app.run ("project.new");
        app.run ("plugins.setFolders", args ({ { "folders", back } }));
        app.run ("plugins.scan", args ({ { "wait", true }, { "timeoutSeconds", 6 } }));
    }

    app.run ("project.new");
    rep.check (true, "a seção levou "_t + juce::String ((juce::Time::getMillisecondCounterHiRes() - sectionStart) / 1000.0, 1) + " s");
}

} // namespace whynot::selftest
