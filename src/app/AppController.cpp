#include <stdexcept>
#include "AppController.h"
#include <stdexcept>
#include "../ideas/Analysis.h"
#include <stdexcept>
#include "AutomationRecording.h"
#include <stdexcept>
#include "../automation/Macros.h"
#include <stdexcept>
#include "../common/FileWrite.h"
#include <stdexcept>
#include "../common/SettingsFolder.h"
#include <stdexcept>
#include "../common/Log.h"
#include <stdexcept>
#include "../dsp/FxCatalog.h"
#include <stdexcept>
#include "../dsp/Master.h"
#include <stdexcept>
#include "../engine/Exporter.h"
#include <stdexcept>
#include "../engine/KitGenerator.h"
#include <stdexcept>
#include "../engine/MidiPreview.h"
#include <stdexcept>
#include "../engine/Mp3Encoder.h"
#include <stdexcept>
#include "../engine/FlacExport.h"
#include <stdexcept>
#include "../engine/PianoLibrary.h"
#include <stdexcept>
#include "../engine/PluginHost.h"
#include <stdexcept>
#include "../model/NoteTools.h"
#include <stdexcept>
#include "../plugins/IsolatedPlugin.h"
#include <stdexcept>
#include "../engine/SoundInfo.h"
#include <stdexcept>
#include "../engine/WhynotFx.h"
#include <stdexcept>
#include "../engine/WhynotPiano.h"
#include <stdexcept>
#include "../engine/WhynotSampler.h"
#include <stdexcept>
#include "Favorites.h"
#include <stdexcept>
#include "../engine/UserMix.h"
#include <stdexcept>
#include "../engine/WhynotSynth.h"
#include <stdexcept>
#include "../library/ProjectLibrary.h"
#include <stdexcept>
#include "../library/Templates.h"
#include <stdexcept>
#include "../library/SoundTags.h"
#include <stdexcept>
#include "../model/WnlFormat.h"
#include <stdexcept>
#include "../record/RecordEngine.h"
#include <stdexcept>
#include "../common/StopThread.h"
#include <stdexcept>

#include <stdexcept>
namespace whynot
#include <stdexcept>
{
#include <stdexcept>

#include <stdexcept>
namespace
#include <stdexcept>
{
#include <stdexcept>
    const char* const stillSavingError = "Ainda salvando o projeto anterior no disco. Tente de novo quando terminar.";   // novo/abrir/recuperar com o Ctrl+S preso no disco
#include <stdexcept>

#include <stdexcept>
    struct WhynotEngineBehaviour : te::EngineBehaviour
#include <stdexcept>
    {
#include <stdexcept>
        WhynotEngineBehaviour (bool h, const PluginCatalog& c) : headless (h), catalog (c) {}
#include <stdexcept>

#include <stdexcept>
        bool autoInitialiseDeviceManager() override     { return ! headless; }
#include <stdexcept>
        bool shouldOpenAudioInputByDefault() override   { return false; }   // gravação chega na 3.4
#include <stdexcept>

#include <stdexcept>
        // Plugin bloqueado (travou no scan ou derrubou o app) não é aberto, nem dentro de um projeto.
#include <stdexcept>
        bool shouldLoadPlugin (te::ExternalPlugin& p) override   { return ! catalog.isBlocked (p.desc.fileOrIdentifier); }
#include <stdexcept>

#include <stdexcept>
        // Trilha muda não envia para os buses. O Tracktion continua processando uma trilha muda que dispara
#include <stdexcept>
        // um sidechain (o kick mudo ainda abaixa o 808); sem isto, o reverb dela continuaria saindo.
#include <stdexcept>
        // (29/12) De propósito: o mute de um grupo também cala os envios das trilhas de dentro (o motor dá a trilha
#include <stdexcept>
        // como muda quando o destino dela está mudo). É o que as outras DAWs fazem: mutar o grupo cala tudo o que
#include <stdexcept>
        // vem dele, reverb incluído. Não "consertar" isso.
#include <stdexcept>
        bool shouldProcessAuxSendWhenTrackIsMuted (te::AuxSendPlugin&) override   { return false; }
#include <stdexcept>

#include <stdexcept>
        // O padrão do Tracktion (4 no master, 16 por trilha) não cabe 8 inserts, envios e medidores.
#include <stdexcept>
        te::EditLimits getEditLimits() override
#include <stdexcept>
        {
#include <stdexcept>
            te::EditLimits limits;
#include <stdexcept>
            limits.maxPluginsOnTrack = 64;      // volume, medidor, retorno, 10 inserts e muitos envios
#include <stdexcept>
            limits.maxNumMasterPlugins = 16;    // o fader, 10 inserts, o medidor e o LUFS do master
#include <stdexcept>
            return limits;
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        // Baixa latência ao gravar (gravar voz, 21/10): enquanto dura, os plugins desligados saem do grafo, e o
#include <stdexcept>
        // atraso deles some da escuta. Fora disso ficam no grafo (desligar e religar não remonta nada).
#include <stdexcept>
        bool shouldBypassedPluginsBeRemovedFromPlaybackGraph() override   { return removeBypassed; }
#include <stdexcept>

#include <stdexcept>
        const bool headless;
#include <stdexcept>
        const PluginCatalog& catalog;
#include <stdexcept>
        bool removeBypassed = false;
#include <stdexcept>
    };
#include <stdexcept>

#include <stdexcept>
    struct WhynotUIBehaviour : te::UIBehaviour
#include <stdexcept>
    {
#include <stdexcept>
        std::unique_ptr<juce::Component> createPluginWindow (te::PluginWindowState& state) override
#include <stdexcept>
        {
#include <stdexcept>
            if (auto* ws = dynamic_cast<te::Plugin::WindowState*> (&state); ws != nullptr && createWindow)
#include <stdexcept>
                return createWindow (ws->plugin);
#include <stdexcept>

#include <stdexcept>
            return {};
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        std::function<std::unique_ptr<juce::Component> (te::Plugin&)> createWindow;
#include <stdexcept>

#include <stdexcept>
        // O padrão do Tracktion não executa a tarefa; aqui ela roda até o fim.
#include <stdexcept>
        void runTaskWithProgressBar (te::ThreadPoolJobWithProgress& job) override
#include <stdexcept>
        {
#include <stdexcept>
            while (job.runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain)
#include <stdexcept>
            {}
#include <stdexcept>
        }
#include <stdexcept>
    };
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
namespace
#include <stdexcept>
{
#include <stdexcept>
    /** O Settings.xml do Tracktion (placa de som, plugins) na pasta de dados: no app é a mesma de sempre
#include <stdexcept>
        (%APPDATA%\\WHYNOT LAB); no autoteste é a pasta dele, e as preferências reais ficam intactas. */
#include <stdexcept>
    struct WhynotPropertyStorage : te::PropertyStorage
#include <stdexcept>
    {
#include <stdexcept>
        explicit WhynotPropertyStorage (const juce::File& folder) : te::PropertyStorage ("WHYNOT LAB"), prefs (folder) {}
#include <stdexcept>

#include <stdexcept>
        juce::File getAppPrefsFolder() override
#include <stdexcept>
        {
#include <stdexcept>
            prefs.createDirectory();
#include <stdexcept>
            return prefs;
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        const juce::File prefs;
#include <stdexcept>
    };
#include <stdexcept>

#include <stdexcept>
    juce::File chooseDataFolder (const juce::File& requested)
#include <stdexcept>
    {
#include <stdexcept>
        return requested != juce::File() ? requested
#include <stdexcept>
                                         : juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("WHYNOT LAB");
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    std::unique_ptr<PluginCatalog> openCatalog (const juce::File& folder)
#include <stdexcept>
    {
#include <stdexcept>
        auto c = std::make_unique<PluginCatalog> (folder.getChildFile ("plugins.xml"));
#include <stdexcept>
        c->load();
#include <stdexcept>
        return c;
#include <stdexcept>
    }
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
/** Scan numa thread de trabalho: cada plugin abre num processo filho; o resultado volta pela thread de mensagem. */
#include <stdexcept>
struct AppController::ScanThread : juce::Thread
#include <stdexcept>
{
#include <stdexcept>
    ScanThread (AppController& o, int timeout) : juce::Thread ("WHYNOT scan de plugins"), owner (o), timeoutMs (timeout), alive (o.alive) {}
#include <stdexcept>

#include <stdexcept>
    void run() override
#include <stdexcept>
    {
#include <stdexcept>
        auto progress = [this] (int done, int total, const juce::String& name)
#include <stdexcept>
        {
#include <stdexcept>
            const auto text = name.isEmpty() ? juce::String() : "Escaneando "_t + juce::String (done + 1) + " de " + juce::String (total) + ": " + name;
#include <stdexcept>
            const double fraction = total > 0 ? done / (double) total : 0.0;
#include <stdexcept>
            juce::MessageManager::callAsync ([a = alive, &o = owner, text, fraction]
#include <stdexcept>
            {
#include <stdexcept>
                if (*a && o.onScanProgress && text.isNotEmpty())
#include <stdexcept>
                    o.onScanProgress (text, fraction);
#include <stdexcept>
            });
#include <stdexcept>
        };
#include <stdexcept>

#include <stdexcept>
        const auto report = owner.catalog->scan (timeoutMs, progress, [this] { return threadShouldExit(); });
#include <stdexcept>

#include <stdexcept>
        juce::MessageManager::callAsync ([a = alive, &o = owner, report]
#include <stdexcept>
        {
#include <stdexcept>
            if (*a)
#include <stdexcept>
                o.finishScan (report);
#include <stdexcept>
        });
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    AppController& owner;
#include <stdexcept>
    const int timeoutMs;
#include <stdexcept>
    std::shared_ptr<bool> alive;
#include <stdexcept>
};
#include <stdexcept>

#include <stdexcept>
/** Tarefas de fundo na thread de mensagem: a prévia, as entradas MIDI ao vivo e o autosave. */
#include <stdexcept>
struct AppController::Housekeeping : juce::Timer
#include <stdexcept>
{
#include <stdexcept>
    explicit Housekeeping (AppController& o) : owner (o)   { startTimer (100); }
#include <stdexcept>

#include <stdexcept>
    void timerCallback() override
#include <stdexcept>
    {
#include <stdexcept>
        owner.preview.service();
#include <stdexcept>
        owner.routeLiveInputs();
#include <stdexcept>

#include <stdexcept>
        if (owner.recording != nullptr)
#include <stdexcept>
            owner.recording->service (owner.liveChannelId);   // relógio da placa x linha do tempo; notas do controlador
#include <stdexcept>

#include <stdexcept>
        owner.serviceTransport();   // a contagem passou do começo do loop: o loop liga
#include <stdexcept>
        owner.serviceMidiLearn();   // o gesto do controlador fecha 400 ms depois do último CC; o aprender para em 20 s
#include <stdexcept>
        owner.syncMonitoring();     // a monitoração pelo app: a placa pode ter mudado
#include <stdexcept>

#include <stdexcept>
        // desempenho (3.5): a carga da thread de áudio e as falhas de buffer que a placa e o JUCE contam
#include <stdexcept>
        auto& devices = owner.engine.getDeviceManager();
#include <stdexcept>
        owner.performanceMonitor.update (juce::Time::getMillisecondCounterHiRes() * 0.001, devices.getCpuUsage(),
#include <stdexcept>
                                         devices.deviceManager.getCurrentAudioDevice() != nullptr ? devices.deviceManager.getXRunCount() : -1);
#include <stdexcept>

#include <stdexcept>
        // congelar de novo: a trilha que mudou toca ao vivo e o render sai 1 s depois da última mudança
#include <stdexcept>
        // (fluidez, 22/10); fora de um gesto, para não renderizar no meio de um arraste
#include <stdexcept>
        if (! owner.registry.isInGesture() && owner.projector->isRefreezeDue())
#include <stdexcept>
            owner.syncProjector();
#include <stdexcept>

#include <stdexcept>
        // autosave: a cada 2 minutos, fora de gesto, gravação e export (autosave::Schedule)
#include <stdexcept>
        owner.serviceAutosave (true);   // o disco fica na fila de salvar, fora da tela (fluidez N4, 23/12)
#include <stdexcept>

#include <stdexcept>
        // a cada 1 s: as janelas de plugin que fecharam saem da anotação de suspeitos
#include <stdexcept>
        if (++windowTicks >= 10)
#include <stdexcept>
        {
#include <stdexcept>
            windowTicks = 0;
#include <stdexcept>
            owner.refreshPluginWindowMarker();
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        // a cada 10 s: os samples que saíram do projeto (canal apagado, sample trocado) saem da memória
#include <stdexcept>
        if (++pruneTicks >= 100)
#include <stdexcept>
        {
#include <stdexcept>
            pruneTicks = 0;
#include <stdexcept>
            owner.cache.prune();
#include <stdexcept>
        }
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    AppController& owner;
#include <stdexcept>
    int windowTicks = 0, pruneTicks = 0;
#include <stdexcept>
};
#include <stdexcept>

#include <stdexcept>
//==============================================================================
#include <stdexcept>
/** Durante um gesto da tela (arrastar nota, bloco ou fader), cada passo do mouse é um comando, e
#include <stdexcept>
    remontar o motor a cada um deixava o arraste aos trancos (pedido do usuário, 21/10). No gesto,
#include <stdexcept>
    a remontagem fica para no máximo a cada 30 ms; fora dele, e logo depois dele, é na hora. */
#include <stdexcept>
struct AppController::DeferredSync : juce::Timer
#include <stdexcept>
{
#include <stdexcept>
    explicit DeferredSync (AppController& o) : owner (o) {}
#include <stdexcept>

#include <stdexcept>
    void timerCallback() override
#include <stdexcept>
    {
#include <stdexcept>
        if (owner.syncPending)
#include <stdexcept>
            owner.syncProjector();
#include <stdexcept>

#include <stdexcept>
        if (! owner.registry.isInGesture())
#include <stdexcept>
            stopTimer();
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    AppController& owner;
#include <stdexcept>
};
#include <stdexcept>

#include <stdexcept>
//==============================================================================
#include <stdexcept>
/** Exportação em segundo plano: uma fila de etapas, uma por arquivo. Cada render é preparado aqui,
#include <stdexcept>
    na thread de mensagem (o Edit do render nasce e morre aqui), e o laço do render roda numa thread
#include <stdexcept>
    de trabalho, junto com o que vem depois dele (o limitador e o LAME do MP3). Um Timer acompanha. */
#include <stdexcept>
class AppController::ExportRunner : private juce::Timer
#include <stdexcept>
{
#include <stdexcept>
public:
#include <stdexcept>
    struct Step
#include <stdexcept>
    {
#include <stdexcept>
        juce::String label;
#include <stdexcept>
        std::function<std::unique_ptr<RenderJob> (juce::Result&)> prepare;   // thread de mensagem
#include <stdexcept>
        std::function<juce::Result (const std::function<bool()>& shouldStop)> after;   // thread de trabalho, depois do render
#include <stdexcept>
        juce::String file;                                                   // o que a etapa grava
#include <stdexcept>
    };
#include <stdexcept>

#include <stdexcept>
    ExportRunner (juce::String k, std::vector<Step> s, std::function<void()> cleanupFn)
#include <stdexcept>
        : kind (std::move (k)), steps (std::move (s)), cleanup (std::move (cleanupFn)) {}
#include <stdexcept>

#include <stdexcept>
    ~ExportRunner() override
#include <stdexcept>
    {
#include <stdexcept>
        // Fechar o app no meio: a thread do render pode estar esperando a thread de mensagem (o
#include <stdexcept>
        // Tracktion monta e desmonta o grafo nela), e esta aqui vai esperar a outra no join. O aviso de
#include <stdexcept>
        // saída faz essa espera desistir; o grafo que sobrou sai no job = nullptr, já aqui.
#include <stdexcept>
        stopTimer();
#include <stdexcept>
        cancel();
#include <stdexcept>
        worker.join (true);
#include <stdexcept>
        job = nullptr;
#include <stdexcept>

#include <stdexcept>
        if (cleanup)
#include <stdexcept>
            cleanup();
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    void start()
#include <stdexcept>
    {
#include <stdexcept>
        startTimerHz (20);
#include <stdexcept>
        next();
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    void cancel()
#include <stdexcept>
    {
#include <stdexcept>
        cancelled = true;
#include <stdexcept>

#include <stdexcept>
        if (job != nullptr)
#include <stdexcept>
            job->cancel();
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    bool isRunning() const noexcept   { return ! finished; }
#include <stdexcept>

#include <stdexcept>
    juce::var status() const
#include <stdexcept>
    {
#include <stdexcept>
        auto o = new juce::DynamicObject();
#include <stdexcept>
        const int n = juce::jmax (1, (int) steps.size());
#include <stdexcept>
        const float inStep = job != nullptr ? job->getProgress() : 0.0f;
#include <stdexcept>
        const float done = finished ? (ok ? 1.0f : progressAtEnd) : ((float) index + juce::jlimit (0.0f, 1.0f, inStep)) / (float) n;
#include <stdexcept>

#include <stdexcept>
        o->setProperty ("kind", kind);
#include <stdexcept>
        o->setProperty ("running", ! finished);
#include <stdexcept>
        o->setProperty ("progress", juce::jlimit (0.0, 1.0, (double) done));
#include <stdexcept>
        o->setProperty ("step", juce::jmin ((int) index + 1, n));
#include <stdexcept>
        o->setProperty ("steps", n);
#include <stdexcept>
        o->setProperty ("stage", index < steps.size() ? steps[index].label : juce::String());
#include <stdexcept>
        o->setProperty ("finished", finished);
#include <stdexcept>
        o->setProperty ("ok", finished && ok);
#include <stdexcept>
        o->setProperty ("cancelled", finished && cancelled.load());
#include <stdexcept>
        o->setProperty ("message", message);
#include <stdexcept>
        o->setProperty ("warning", warnings.joinIntoString (" "));   // deu certo, mas com algo a avisar (o WAV clipou)
#include <stdexcept>

#include <stdexcept>
        juce::Array<juce::var> files;
#include <stdexcept>
        for (size_t i = 0; i < steps.size() && i < index; ++i)
#include <stdexcept>
            if (steps[i].file.isNotEmpty())
#include <stdexcept>
                files.add (steps[i].file);
#include <stdexcept>
        o->setProperty ("files", files);
#include <stdexcept>
        return juce::var (o);
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
private:
#include <stdexcept>
    void next()
#include <stdexcept>
    {
#include <stdexcept>
        if (cancelled)
#include <stdexcept>
            return finish (juce::Result::fail ("Exportação cancelada."_t));
#include <stdexcept>

#include <stdexcept>
        if (index >= steps.size())
#include <stdexcept>
            return finish (juce::Result::ok());
#include <stdexcept>

#include <stdexcept>
        auto error = juce::Result::ok();
#include <stdexcept>
        job = steps[index].prepare (error);
#include <stdexcept>

#include <stdexcept>
        if (job == nullptr)
#include <stdexcept>
            return finish (error.failed() ? error : juce::Result::fail ("Não consegui preparar o render."_t));
#include <stdexcept>

#include <stdexcept>
        workerDone = false;
#include <stdexcept>
        worker.start ([this]
#include <stdexcept>
        {
#include <stdexcept>
            auto r = job->run();
#include <stdexcept>

#include <stdexcept>
            if (r.wasOk())
#include <stdexcept>
                stepWarning = job->getWarning();   // lido pela thread de mensagem só depois do workerDone
#include <stdexcept>

#include <stdexcept>
            if (r.wasOk() && ! cancelled && steps[index].after)
#include <stdexcept>
                r = steps[index].after ([this] { return cancelled.load(); });
#include <stdexcept>

#include <stdexcept>
            workerResult = r;
#include <stdexcept>
            workerDone = true;
#include <stdexcept>
        });
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    void timerCallback() override
#include <stdexcept>
    {
#include <stdexcept>
        if (finished || ! workerDone)
#include <stdexcept>
            return;
#include <stdexcept>

#include <stdexcept>
        worker.join (false);
#include <stdexcept>
        job = nullptr;   // o Edit do render sai na thread de mensagem
#include <stdexcept>

#include <stdexcept>
        if (stepWarning.isNotEmpty())
#include <stdexcept>
            warnings.addIfNotAlreadyThere (stepWarning);
#include <stdexcept>

#include <stdexcept>
        stepWarning = {};
#include <stdexcept>

#include <stdexcept>
        if (cancelled)
#include <stdexcept>
            return finish (juce::Result::fail ("Exportação cancelada."_t));
#include <stdexcept>

#include <stdexcept>
        if (workerResult.failed())
#include <stdexcept>
            return finish (workerResult);
#include <stdexcept>

#include <stdexcept>
        ++index;
#include <stdexcept>
        next();
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    void finish (const juce::Result& r)
#include <stdexcept>
    {
#include <stdexcept>
        stopTimer();
#include <stdexcept>
        progressAtEnd = ((float) index) / (float) juce::jmax (1, (int) steps.size());
#include <stdexcept>
        finished = true;
#include <stdexcept>
        ok = r.wasOk();
#include <stdexcept>
        message = r.wasOk() ? juce::String() : r.getErrorMessage();
#include <stdexcept>

#include <stdexcept>
        if (cleanup)
#include <stdexcept>
            cleanup();
#include <stdexcept>

#include <stdexcept>
        cleanup = nullptr;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    const juce::String kind;
#include <stdexcept>
    std::vector<Step> steps;
#include <stdexcept>
    std::function<void()> cleanup;
#include <stdexcept>
    size_t index = 0;
#include <stdexcept>
    std::unique_ptr<RenderJob> job;
#include <stdexcept>
    RenderThread worker;   // o join (true) interrompe as esperas do Tracktion pela thread de mensagem
#include <stdexcept>
    std::atomic<bool> workerDone { false }, cancelled { false };
#include <stdexcept>
    juce::Result workerResult = juce::Result::ok();
#include <stdexcept>
    bool finished = false, ok = false;
#include <stdexcept>
    float progressAtEnd = 0.0f;
#include <stdexcept>
    juce::String message;
#include <stdexcept>
    juce::String stepWarning;    // escrito pela thread do render antes do workerDone
#include <stdexcept>
    juce::StringArray warnings;  // thread de mensagem
#include <stdexcept>
};
#include <stdexcept>

#include <stdexcept>
AppController::AppController (bool isHeadless, const juce::File& requestedDataFolder)
#include <stdexcept>
    : dataFolder (chooseDataFolder (requestedDataFolder)),
#include <stdexcept>
      catalog (openCatalog (dataFolder)),
#include <stdexcept>
      engine (std::make_unique<WhynotPropertyStorage> (dataFolder),
#include <stdexcept>
              std::make_unique<WhynotUIBehaviour>(),
#include <stdexcept>
              std::make_unique<WhynotEngineBehaviour> (isHeadless, *catalog)),
#include <stdexcept>
      cache (engine.getAudioFileFormatManager().readFormatManager),
#include <stdexcept>
      registry (model, *this),
#include <stdexcept>
      headless (isHeadless),
#include <stdexcept>
      keys (dataFolder.getChildFile ("atalhos.json"))
#include <stdexcept>
{
#include <stdexcept>
    if (requestedDataFolder != juce::File())
#include <stdexcept>
        settingsFolderOverride() = dataFolder.getFullPathName();
#include <stdexcept>

#include <stdexcept>
    keys.load();
#include <stdexcept>

#include <stdexcept>
    engine.getPluginManager().createBuiltInType<WhynotSamplerPlugin>();
#include <stdexcept>
    engine.getPluginManager().createBuiltInType<WhynotSynthPlugin>();
#include <stdexcept>
    engine.getPluginManager().createBuiltInType<WhynotPianoPlugin>();
#include <stdexcept>
    WhynotFxPlugin::registerAll (engine);
#include <stdexcept>
    Favorites::get().setFolder (dataFolder);   // favoritos.json; migra o synth-favoritos.txt antigo
#include <stdexcept>
    piano::setDataFolder (dataFolder);
#include <stdexcept>
    usermix::setDataFolder (dataFolder);   // cadeias e presets do artista (Mixagem, 21/10)
#include <stdexcept>
    templates::setDataFolder (dataFolder);   // <dados>/Templates (16/11)
#include <stdexcept>
    soundtags::Store::get().setFolder (dataFolder);   // <dados>/tags-sons.json (16/11)
#include <stdexcept>

#include <stdexcept>
    if (! headless)
#include <stdexcept>
        pianoPrefetch = std::make_unique<piano::Prefetch>();
#include <stdexcept>

#include <stdexcept>
    trackSuspects = ! headless;
#include <stdexcept>
    recoverFromPluginCrash();
#include <stdexcept>
    collectCrashSuspects();
#include <stdexcept>
    catalog->fillKnownList (engine.getPluginManager().knownPluginList);
#include <stdexcept>
    installPluginLoader();
#include <stdexcept>

#include <stdexcept>
    edit = te::Edit::createSingleTrackEdit (engine);
#include <stdexcept>
    projector = std::make_unique<Projector> (*edit, cache, Projector::Mode::followProject, 1, catalog.get());
#include <stdexcept>
    projector->setTransportLoopManaged (true);
#include <stdexcept>
    masterLogger.start();   // os últimos 60 s do master, sempre (23/12)
#include <stdexcept>
    projector->setMasterSink (&masterLogger);   // o loop do transporte é o applyTransportLoop (seleção de tempo e contagem)
#include <stdexcept>

#include <stdexcept>
    // A contagem toca a partir de um tempo negativo quando a agulha está no começo: o transporte do
#include <stdexcept>
    // Tracktion só aceita posições até "- contagem - 0,5 s" com o modo de contagem dele ligado.
#include <stdexcept>
    edit->setCountInMode (te::Edit::CountIn::twoBar);
#include <stdexcept>

#include <stdexcept>
    // Com janela, congelar de novo espera 1 s sem mudança (o render roda na thread da tela). Sem janela (autoteste,
#include <stdexcept>
    // modo da IA) continua na hora, no próprio comando.
#include <stdexcept>
    if (! headless)
#include <stdexcept>
        projector->setRefreezeDelay (1.0);
#include <stdexcept>

#include <stdexcept>
    // Com janela, o sample que não está no cache carrega numa thread de trabalho (samples-async, 10/11): abrir um
#include <stdexcept>
    // projeto ou soltar um arquivo longo não trava a tela. Sem janela (autoteste, --render, IA) decodifica na hora.
#include <stdexcept>
    if (! headless)
#include <stdexcept>
        projector->setAsyncSampleLoads (true);
#include <stdexcept>

#include <stdexcept>
    if (! headless)
#include <stdexcept>
        edit->getTransport().ensureContextAllocated();
#include <stdexcept>

#include <stdexcept>
    recording = std::make_unique<RecordEngine> (engine, *edit, dataFolder, headless);
#include <stdexcept>

#include <stdexcept>
    // Capture MIDI (bloco 3): as notas do controlador também ficam guardadas, com a hora em que chegaram
#include <stdexcept>
    recording->onLiveNote = [this] (int key, int velocity, bool on, double ageMs)
#include <stdexcept>
    {
#include <stdexcept>
        rememberLiveNote (key, velocity, on, juce::Time::getMillisecondCounterHiRes() - juce::jmax (0.0, ageMs));
#include <stdexcept>
    };
#include <stdexcept>

#include <stdexcept>
    // MIDI learn (bloco 4d): os knobs e faders do controlador
#include <stdexcept>
    recording->onLiveControl = [this] (int channel, int cc, int value) { handleMidiControl (channel, cc, value); };
#include <stdexcept>

#include <stdexcept>
    // encaixe na escala com o teclado MIDI físico (12/12): a nota do controlador passa pelo liveNote, que encaixa
#include <stdexcept>
    recording->onDirectNote = [this] (int key, int velocity, bool on) { liveNote ({}, key, velocity, on); };
#include <stdexcept>

#include <stdexcept>
    // tom do beat: uma thread de trabalho só para isso, também sem janela (o audio.detectKey da IA)
#include <stdexcept>
    beatKeys = std::make_unique<BeatKeyAnalyzer>();
#include <stdexcept>
    beatKeys->onAnalysed = [this] (const juce::File& f) { if (onBeatKey) onBeatKey (f); };
#include <stdexcept>

#include <stdexcept>
    // o BPM e o tom dos sons do navegador (bloco 4b): uma thread de leitura e o cache na pasta de dados
#include <stdexcept>
    soundInfos = std::make_unique<SoundInfoCache> (dataFolder.getChildFile ("sons-analise.json"));
#include <stdexcept>

#include <stdexcept>
    // separação de stems (06/12): o modelo fica na pasta de dados, baixado na primeira vez
#include <stdexcept>
    stemSeparator = std::make_unique<StemSeparator> (dataFolder.getChildFile ("Modelos").getChildFile ("ggml-model-htdemucs-4s-f16.bin"));
#include <stdexcept>
    stemSeparator->onFinished = [this] (const StemSeparator::Status& s) { deliverStems (s); };
#include <stdexcept>

#include <stdexcept>
    registerCoreCommands (registry);
#include <stdexcept>
    registerCompositionCommands (registry);
#include <stdexcept>
    registerPluginCommands (registry);
#include <stdexcept>
    registerMixCommands (registry);
#include <stdexcept>
    registerExportCommands (registry);
#include <stdexcept>
    registerDeviceCommands (registry);
#include <stdexcept>
    registerIdeasCommands (registry);
#include <stdexcept>
    registerSynthCommands (registry);
#include <stdexcept>
    registerPianoCommands (registry);
#include <stdexcept>
    registerRecordCommands (registry);
#include <stdexcept>
    registerAutomationCommands (registry);
#include <stdexcept>
    registerPerformanceCommands (registry);
#include <stdexcept>
    registerSliceCommands (registry);
#include <stdexcept>
    registerBeatCommands (registry);
#include <stdexcept>
    registerLibraryCommands (registry);
#include <stdexcept>
    registerFavoritesCommands (registry);
#include <stdexcept>
    registerBrowserCommands (registry);
#include <stdexcept>
    registerMidiLearnCommands (registry);
#include <stdexcept>

#include <stdexcept>
    // o gesto dos knobs do controlador (bloco 4d) fecha antes de qualquer outro comando, gesto ou desfazer
#include <stdexcept>
    registry.beforeAnything = [this] { if (! inMidiControl) finishMidiControlGesture(); };
#include <stdexcept>
    registerAudioMidiCommands (registry);
#include <stdexcept>
    registerLayerCommands (registry);
#include <stdexcept>
    registerPitchBendCommands (registry);
#include <stdexcept>
    registerPlaylistEditCommands (registry);
#include <stdexcept>
    registerNoteTuneCommands (registry);   // afinação nota a nota (27/10)
#include <stdexcept>
    registerGrooveCommands (registry);     // swing e começo do play no PAT (29/10)
#include <stdexcept>
    registerTemplateCommands (registry);   // templates de projeto (16/11)
#include <stdexcept>
    registerGroupCommands (registry);      // grupos no mixer e pastas na playlist (04/12)
#include <stdexcept>
    registerStemCommands (registry);       // separação de stems por IA (06/12)
#include <stdexcept>

#include <stdexcept>
    // Prévia do navegador de sons: depende do player daqui, então o comando mora aqui.
#include <stdexcept>
    registry.add ({ "browser.preview", "Ouvir prévia"_t,
#include <stdexcept>
                    params::schema ({ { "path", "string", true, "Arquivo de áudio (WAV, AIFF, FLAC, OGG, MP3); toca até 30 s"_t } }), false,
#include <stdexcept>
                    [this] (CommandContext&, const juce::var& a)
#include <stdexcept>
                    {
#include <stdexcept>
                        const juce::File file (params::string (a, "path"));
#include <stdexcept>

#include <stdexcept>
                        if (! file.existsAsFile())
#include <stdexcept>
                            return CommandResult::fail ("Arquivo não encontrado: "_t + file.getFullPathName());
#include <stdexcept>

#include <stdexcept>
                        if (previewFile (file))
#include <stdexcept>
                            return CommandResult::success();
#include <stdexcept>

#include <stdexcept>
                        return CommandResult::fail (headless ? "Sem placa de som no modo sem janela."_t
#include <stdexcept>
                                                             : "Não consegui abrir esse arquivo de áudio (ou a placa de som está fechada)."_t);
#include <stdexcept>
                    } });
#include <stdexcept>

#include <stdexcept>
    registry.add ({ "browser.stopPreview", "Parar prévia"_t, params::schema ({}), false,
#include <stdexcept>
                    [this] (CommandContext&, const juce::var&) { stopPreview(); return CommandResult::success(); } });
#include <stdexcept>

#include <stdexcept>
    model.addListener (this);
#include <stdexcept>
    newProject();
#include <stdexcept>

#include <stdexcept>
    // (avisos-tela) o projeto que nunca foi salvo grava em <dados>/Gravacoes: o take que uma queda deixou lá sem
#include <stdexcept>
    // fechar só é achado aqui, na partida (o openProject varre a gravacoes/ do projeto aberto).
#include <stdexcept>
    collectOrphanTakes (dataFolder.getChildFile ("Gravacoes"));
#include <stdexcept>

#include <stdexcept>
    if (! headless)
#include <stdexcept>
    {
#include <stdexcept>
        session = std::make_unique<Session> (dataFolder);
#include <stdexcept>
        engine.getDeviceManager().deviceManager.addAudioCallback (&preview);
#include <stdexcept>
        housekeeping = std::make_unique<Housekeeping> (*this);
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    // Tela Projetos (21/10, 3.3): as prévias renderizam num Edit próprio e o deck toca por fora do Edit,
#include <stdexcept>
    // como a prévia do navegador. Sem janela não há placa nem render a cada salvar.
#include <stdexcept>
    projectLibrary = std::make_unique<library::ProjectLibrary> (library::ProjectLibrary::Host {
#include <stdexcept>
        engine, cache, catalog.get(), dataFolder,
#include <stdexcept>
        [this] { return isPlaying(); },
#include <stdexcept>
        [this] { return isExportingInBackground(); },
#include <stdexcept>
        [this] { stop(); },
#include <stdexcept>
        headless ? nullptr : &engine.getDeviceManager().deviceManager });
#include <stdexcept>
    projectLibrary->renderOnSave = ! headless;
#include <stdexcept>

#include <stdexcept>
    if (! headless)
#include <stdexcept>
        projectLibrary->setRoots ({ getDefaultProjectsFolder() });
#include <stdexcept>

#include <stdexcept>
    // Gravar automação (26/10): abre a volta antes do primeiro knob e fecha antes de outra edição
#include <stdexcept>
    automationRecording = std::make_unique<AutomationRecording> (*this);
#include <stdexcept>
    registry.beforeCommand = [this] (const juce::String& id) { if (automationRecording != nullptr) automationRecording->beforeCommand (id); };
#include <stdexcept>
    registry.beforeGestureBegins = [this] { if (automationRecording != nullptr) automationRecording->beforeGesture(); };
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::setAutomationRecording (bool on)
#include <stdexcept>
{
#include <stdexcept>
    if (automationRecording != nullptr)
#include <stdexcept>
        automationRecording->setArmed (on);
#include <stdexcept>

#include <stdexcept>
    if (on)
#include <stdexcept>
        dirtyPlugins.markAll();   // a automação gravada pode mexer em parâmetro de VST3 sem janela aberta
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
bool AppController::isAutomationRecording() const
#include <stdexcept>
{
#include <stdexcept>
    return automationRecording != nullptr && automationRecording->isArmed();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Array<juce::var> AppController::capturedAutomation() const
#include <stdexcept>
{
#include <stdexcept>
    return automationRecording != nullptr ? automationRecording->capturedPasses() : juce::Array<juce::var>();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::clearCapturedAutomation()
#include <stdexcept>
{
#include <stdexcept>
    if (automationRecording != nullptr)
#include <stdexcept>
        automationRecording->clearCaptured();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::rememberCapturedPluginBases()
#include <stdexcept>
{
#include <stdexcept>
    if (automationRecording != nullptr)
#include <stdexcept>
        automationRecording->rememberCapturedBases();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::forgetCapturedPluginBases()
#include <stdexcept>
{
#include <stdexcept>
    if (automationRecording != nullptr)
#include <stdexcept>
        automationRecording->forgetCapturedBases();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
AppController::~AppController()
#include <stdexcept>
{
#include <stdexcept>
    ++openRequest;    // um abrir pela tela ainda na fila não troca o projeto no meio do fechar
#include <stdexcept>
    waitForSaves();   // o Ctrl+S de logo antes de fechar vai inteiro para o disco, e a volta roda com tudo vivo
#include <stdexcept>
    registry.beforeCommand = nullptr;
#include <stdexcept>
    registry.beforeGestureBegins = nullptr;
#include <stdexcept>
    automationRecording = nullptr;   // sai do Edit antes do motor (uma volta aberta ao fechar o app se perde)
#include <stdexcept>
    beatKeys = nullptr;       // cancela a análise de tom em andamento e espera a thread sair
#include <stdexcept>
    stemSeparator = nullptr;  // cancela a separação em andamento (o trecho do modelo termina) e espera a thread
#include <stdexcept>
    soundInfos = nullptr;     // a leitura dos sons do navegador para, e o cache vai para o disco
#include <stdexcept>
    projectLibrary = nullptr;   // cancela a prévia renderizando e tira o deck da placa, antes do motor
#include <stdexcept>
    exportRunner = nullptr;   // cancela e espera o render em andamento, antes de o motor sair
#include <stdexcept>
    deferredSync = nullptr;
#include <stdexcept>
    *alive = false;
#include <stdexcept>
    housekeeping = nullptr;
#include <stdexcept>

#include <stdexcept>
    if (wroteSuspects)
#include <stdexcept>
        crashSuspectsFile().deleteFile();   // fechou direito: ninguém a culpar
#include <stdexcept>

#include <stdexcept>
    if (! headless)
#include <stdexcept>
        engine.getDeviceManager().deviceManager.removeAudioCallback (&preview);
#include <stdexcept>

#include <stdexcept>
    if (scanThread != nullptr)
#include <stdexcept>
        whynot::stopThreadWithoutKilling (*scanThread, 5000);   // o scan mata o processo filho ao ser cancelado
#include <stdexcept>

#include <stdexcept>
    model.removeListener (this);
#include <stdexcept>
    recording = nullptr;   // descarta uma gravação em andamento e sai da placa antes do Edit
#include <stdexcept>
    edit->getTransport().stop (false, true);
#include <stdexcept>
    projector = nullptr;
#include <stdexcept>
    edit = nullptr;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Array<juce::File> AppController::soundFolders() const
#include <stdexcept>
{
#include <stdexcept>
    // as mesmas do navegador de sons: o kit, a Biblioteca e as pastas extras (a configuração que o SampleBrowser grava)
#include <stdexcept>
    juce::Array<juce::File> folders;
#include <stdexcept>

#include <stdexcept>
    if (const auto kit = getKitFolder(); kit.isDirectory())
#include <stdexcept>
        folders.add (kit);
#include <stdexcept>

#include <stdexcept>
    folders.add (getDefaultProjectsFolder().getChildFile ("Biblioteca"));
#include <stdexcept>

#include <stdexcept>
    juce::PropertiesFile::Options options;
#include <stdexcept>
    options.applicationName = "Navegador";
#include <stdexcept>
    options.filenameSuffix = ".settings";
#include <stdexcept>
    options.folderName = settingsFolderName();
#include <stdexcept>
    options.osxLibrarySubFolder = "Application Support";
#include <stdexcept>

#include <stdexcept>
    if (const auto file = options.getDefaultFile(); file.existsAsFile())
#include <stdexcept>
    {
#include <stdexcept>
        juce::PropertiesFile settings (file, options);
#include <stdexcept>

#include <stdexcept>
        for (auto& path : juce::StringArray::fromLines (settings.getValue ("extraFolders")))
#include <stdexcept>
            if (const juce::File folder (path); path.isNotEmpty() && folder.isDirectory())
#include <stdexcept>
                folders.addIfNotAlreadyThere (folder);
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    return folders;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::File AppController::getKitFolder() const
#include <stdexcept>
{
#include <stdexcept>
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
#include <stdexcept>
             .getChildFile ("WHYNOT LAB").getChildFile ("Kit");
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::File AppController::getDefaultProjectsFolder() const
#include <stdexcept>
{
#include <stdexcept>
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("WHYNOT LAB");
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::projectChanged (const ProjectModel&)
#include <stdexcept>
{
#include <stdexcept>
    // A comparação A/B vale para o mixer de quando ligou: qualquer mudança nele a desliga.
#include <stdexcept>
    if (auditionOn && model.get().mixer != auditionMixer)
#include <stdexcept>
    {
#include <stdexcept>
        auditionOn = false;
#include <stdexcept>
        projector->setAudition (false, 0.0f);
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    // solo de um insert: o insert (ou a trilha) sumiu, o solo some junto
#include <stdexcept>
    if (soloInsertId.isNotEmpty())
#include <stdexcept>
    {
#include <stdexcept>
        auto* m = model.get().findMixer (soloInsertTrack);
#include <stdexcept>

#include <stdexcept>
        if (m == nullptr || m->findInsert (soloInsertId) == nullptr)
#include <stdexcept>
        {
#include <stdexcept>
            soloInsertTrack = soloInsertId = {};
#include <stdexcept>
            projector->setInsertSolo ({}, {});
#include <stdexcept>
        }
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    ++editsSinceAutosave;
#include <stdexcept>
    noteInsertedPlugins();
#include <stdexcept>

#include <stdexcept>
    if (registry.isInGesture())
#include <stdexcept>
    {
#include <stdexcept>
        syncPending = true;
#include <stdexcept>

#include <stdexcept>
        if (deferredSync == nullptr)
#include <stdexcept>
            deferredSync = std::make_unique<DeferredSync> (*this);
#include <stdexcept>

#include <stdexcept>
        if (! deferredSync->isTimerRunning())
#include <stdexcept>
            deferredSync->startTimer (30);
#include <stdexcept>

#include <stdexcept>
        return;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    syncProjector();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::syncProjector()
#include <stdexcept>
{
#include <stdexcept>
    syncPending = false;
#include <stdexcept>
    projector->sync (model.get(), model.projectFolder(), std::exchange (pendingSync, change::Mask (0)));
#include <stdexcept>
    applyTransportLoop();
#include <stdexcept>
    syncMonitoring();
#include <stdexcept>
    requestBeatKeys();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::syncMonitoring()
#include <stdexcept>
{
#include <stdexcept>
    if (recording != nullptr)
#include <stdexcept>
        recording->syncMonitoring (model.get(), [this] (const juce::String& id) { return projector->mixerTrackFor (id); });
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::applyLowLatency()
#include <stdexcept>
{
#include <stdexcept>
    // Baixa latência ao gravar: gravando com a monitoração, os efeitos com atraso das trilhas que
#include <stdexcept>
    // monitoram e do master saem do que se ouve. O take é seco de qualquer jeito. Voltam ao parar.
#include <stdexcept>
    std::set<juce::String> cut;
#include <stdexcept>
    juce::StringArray names;
#include <stdexcept>

#include <stdexcept>
    if (recording != nullptr && recording->isRecording() && recording->settings().lowLatency && ! recording->monitoredTracks().isEmpty())
#include <stdexcept>
    {
#include <stdexcept>
        auto addTrack = [&] (const juce::String& id)
#include <stdexcept>
        {
#include <stdexcept>
            if (const auto* m = model.get().findMixer (id))
#include <stdexcept>
            {
#include <stdexcept>
                for (auto& ins : m->inserts)
#include <stdexcept>
                {
#include <stdexcept>
                    if (auto* plugin = projector->insertPlugin (id, ins.id); plugin != nullptr && plugin->getLatencySeconds() > 0.0)
#include <stdexcept>
                    {
#include <stdexcept>
                        cut.insert (ins.id);
#include <stdexcept>
                        names.add (plugin->getName());
#include <stdexcept>
                    }
#include <stdexcept>
                }
#include <stdexcept>
            }
#include <stdexcept>
        };
#include <stdexcept>

#include <stdexcept>
        for (auto& id : recording->monitoredTracks())
#include <stdexcept>
            addTrack (id);
#include <stdexcept>

#include <stdexcept>
        addTrack (masterTrackId);
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    if (cut == projector->getLowLatencyOff())
#include <stdexcept>
        return;
#include <stdexcept>

#include <stdexcept>
    if (auto* behaviour = dynamic_cast<WhynotEngineBehaviour*> (&engine.getEngineBehaviour()))
#include <stdexcept>
        behaviour->removeBypassed = ! cut.empty();
#include <stdexcept>

#include <stdexcept>
    projector->setLowLatencyOff (cut);
#include <stdexcept>
    syncProjector();
#include <stdexcept>
    edit->restartPlayback();
#include <stdexcept>

#include <stdexcept>
    if (! cut.empty())
#include <stdexcept>
        recording->setMessage ("Baixa latência: fora da escuta enquanto grava: "_t + names.joinIntoString (", ") + ".");
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::requestBeatKeys()
#include <stdexcept>
{
#include <stdexcept>
    // beat novo no projeto (canal de áudio, bloco na playlist ou sample longo): analisa sozinho, em segundo plano
#include <stdexcept>
    if (beatKeys == nullptr)
#include <stdexcept>
        return;
#include <stdexcept>

#include <stdexcept>
    for (auto& beat : beatKeys->beatsOf (model))
#include <stdexcept>
    {
#include <stdexcept>
        const auto path = beat.file.getFullPathName();
#include <stdexcept>

#include <stdexcept>
        if (! requestedBeats.contains (path))
#include <stdexcept>
        {
#include <stdexcept>
            requestedBeats.add (path);
#include <stdexcept>
            beatKeys->request (beat.file);
#include <stdexcept>
        }
#include <stdexcept>
    }
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::finishBeatAnalysis (int timeoutMs)
#include <stdexcept>
{
#include <stdexcept>
    if (beatKeys != nullptr)
#include <stdexcept>
        beatKeys->finishAll (timeoutMs);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
//==============================================================================
#include <stdexcept>
// Separação de stems por IA (06/12)
#include <stdexcept>

#include <stdexcept>
void AppController::finishStems (int timeoutMs)
#include <stdexcept>
{
#include <stdexcept>
    if (stemSeparator != nullptr && stemSeparator->waitUntilIdle (timeoutMs))
#include <stdexcept>
        if (auto f = stemSeparator->takeFinished())
#include <stdexcept>
            deliverStems (*f);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::deliverStems (const StemSeparator::Status& s)
#include <stdexcept>
{
#include <stdexcept>
    const auto placed = s.state == StemSeparator::State::done && ! s.download ? placeStems (s) : CommandResult::success();
#include <stdexcept>

#include <stdexcept>
    if (onStems)
#include <stdexcept>
        onStems (s, placed);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
CommandResult AppController::placeStems (const StemSeparator::Status& s)
#include <stdexcept>
{
#include <stdexcept>
    const auto& p = model.get();
#include <stdexcept>
    const auto* item = s.item.isNotEmpty() ? p.findItem (s.item) : nullptr;   // pode ter sido apagado no meio
#include <stdexcept>
    int at = (int) p.playlistTracks.size();   // a posição (de 0) da primeira raia nova
#include <stdexcept>
    int start = needleTicks;
#include <stdexcept>

#include <stdexcept>
    if (item != nullptr && item->kind == "audio")
#include <stdexcept>
    {
#include <stdexcept>
        for (int i = 0; i < (int) p.playlistTracks.size(); ++i)
#include <stdexcept>
            if (p.playlistTracks[(size_t) i].id == item->track)
#include <stdexcept>
                at = i + 1;
#include <stdexcept>

#include <stdexcept>
        start = item->start;
#include <stdexcept>
    }
#include <stdexcept>
    else
#include <stdexcept>
    {
#include <stdexcept>
        item = nullptr;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    juce::Array<juce::var> steps;
#include <stdexcept>
    auto step = [&steps] (const char* id, juce::DynamicObject* params)
#include <stdexcept>
    {
#include <stdexcept>
        auto o = new juce::DynamicObject();
#include <stdexcept>
        o->setProperty ("id", id);
#include <stdexcept>
        o->setProperty ("params", juce::var (params));
#include <stdexcept>
        steps.add (juce::var (o));
#include <stdexcept>
    };
#include <stdexcept>

#include <stdexcept>
    const auto names = StemSeparator::stemNames();
#include <stdexcept>

#include <stdexcept>
    for (int k = 0; k < s.stems.size(); ++k)
#include <stdexcept>
    {
#include <stdexcept>
        auto t = new juce::DynamicObject();
#include <stdexcept>
        t->setProperty ("at", at + k + 1);
#include <stdexcept>
        t->setProperty ("name", names[k].substring (0, 1).toUpperCase() + names[k].substring (1) + " (stem)");
#include <stdexcept>
        step ("playlist.addTrack", t);
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    for (int k = 0; k < s.stems.size(); ++k)
#include <stdexcept>
    {
#include <stdexcept>
        auto a = new juce::DynamicObject();
#include <stdexcept>
        a->setProperty ("path", s.stems[k].getFullPathName());
#include <stdexcept>
        a->setProperty ("track", at + k + 1);
#include <stdexcept>
        a->setProperty ("start", start);
#include <stdexcept>

#include <stdexcept>
        if (item != nullptr)
#include <stdexcept>
        {
#include <stdexcept>
            // o mesmo trecho do bloco, no mesmo tempo: os WAVs têm a duração do original
#include <stdexcept>
            a->setProperty ("length", item->length);
#include <stdexcept>
            a->setProperty ("offsetSeconds", item->offsetSeconds);
#include <stdexcept>
            a->setProperty ("stretch", item->stretch);
#include <stdexcept>
            a->setProperty ("tape", item->tape);
#include <stdexcept>
            a->setProperty ("pan", item->pan);
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        step ("playlist.addItem", a);
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    if (item != nullptr)
#include <stdexcept>
    {
#include <stdexcept>
        auto m = new juce::DynamicObject();
#include <stdexcept>
        m->setProperty ("item", item->id);
#include <stdexcept>
        m->setProperty ("muted", true);   // os stems somados já tocam a música; o original fica mudo, para comparar
#include <stdexcept>
        step ("playlist.updateItem", m);
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    return registry.runBatch (steps, "Separar stems"_t);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
//==============================================================================
#include <stdexcept>
void AppController::play()
#include <stdexcept>
{
#include <stdexcept>
    auto& transport = edit->getTransport();
#include <stdexcept>
    const bool willRecord = recording != nullptr && recording->isRecordMode() && ! recording->isRecording();
#include <stdexcept>

#include <stdexcept>
    // Gravar áudio no PAT: o take é um clipe da playlist, que só toca no SONG. Com algo na playlist, o
#include <stdexcept>
    // app passa para o SONG antes (é um passo de desfazer à parte). Com a playlist vazia não há o que
#include <stdexcept>
    // tocar no SONG: grava o padrão como ele toca, e o padrão vai junto para a playlist ao guardar.
#include <stdexcept>
    const bool toSong = willRecord && ! model.get().songMode && ! model.get().playlistItems.empty()
#include <stdexcept>
                        && std::any_of (model.get().mixer.begin(), model.get().mixer.end(), [] (const MixerTrack& m) { return m.armed; });
#include <stdexcept>

#include <stdexcept>
    if (toSong)
#include <stdexcept>
    {
#include <stdexcept>
        auto on = new juce::DynamicObject();
#include <stdexcept>
        on->setProperty ("on", true);
#include <stdexcept>
        registry.run ("transport.setSongMode", juce::var (on));
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    // A agulha (ou a seleção de tempo) no SONG; o começo do padrão no PAT. Gravando com contagem, o
#include <stdexcept>
    // transporte começa N compassos antes, mais meio tempo: o clique sai só no primeiro tempo cheio.
#include <stdexcept>
    auto plan = startPlan (willRecord ? recording->settings().countInBars : 0, willRecord);
#include <stdexcept>
    double halfBeat = plan.countIn > 0.0 ? 30.0 / bpmAt (plan.recordFrom) : 0.0;
#include <stdexcept>
    double transportStart = plan.playFrom - halfBeat;
#include <stdexcept>

#include <stdexcept>
    // REC ligado: grava junto. Se não der (nada armado, placa sem entrada), toca assim mesmo, sem a
#include <stdexcept>
    // contagem; o motivo fica em record.state e na barra de status.
#include <stdexcept>
    if (willRecord && beginRecording ({ plan.recordFrom, transportStart, plan.passEnd, transportLoopRange().getStart().inSeconds(), false }).failed())
#include <stdexcept>
    {
#include <stdexcept>
        plan = startPlan (0);
#include <stdexcept>
        halfBeat = 0.0;
#include <stdexcept>
        transportStart = plan.playFrom;
#include <stdexcept>
    }
#include <stdexcept>
    else if (toSong)
#include <stdexcept>
    {
#include <stdexcept>
        recording->setMessage ("Passei para o SONG: o take de áudio é um clipe da playlist."_t);   // depois do begin, que limpa
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    applyLowLatency();
#include <stdexcept>

#include <stdexcept>
    loopHoldUntil.reset();
#include <stdexcept>

#include <stdexcept>
    if (transportStart < transportLoopRange().getStart().inSeconds() - 1.0e-9)
#include <stdexcept>
        loopHoldUntil = transportLoopRange().getStart().inSeconds();
#include <stdexcept>

#include <stdexcept>
    applyTransportLoop (true);
#include <stdexcept>
    transport.setPosition (te::TimePosition::fromSeconds (transportStart));
#include <stdexcept>

#include <stdexcept>
    // Sem janela não há placa: o play do Tracktion montaria um contexto de reprodução (threads e grafo)
#include <stdexcept>
    // que nada consome, como o construtor já evita. A gravação simulada do autoteste começa igual.
#include <stdexcept>
    if (headless)
#include <stdexcept>
        return;
#include <stdexcept>

#include <stdexcept>
    transport.play (false);
#include <stdexcept>

#include <stdexcept>
    // O play do Tracktion limpa a faixa do clique: ela vale a partir daqui. Com o metrônomo desligado,
#include <stdexcept>
    // o clique toca só na contagem; o último tempo dela fica meio tempo antes do take.
#include <stdexcept>
    if (plan.countIn > 0.0 && recording != nullptr && recording->isRecording())
#include <stdexcept>
        edit->setClickTrackRange ({ te::TimePosition::fromSeconds (plan.playFrom - 0.001),
#include <stdexcept>
                                    te::TimePosition::fromSeconds (plan.recordFrom - halfBeat) });
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::playFrom (int ticks)
#include <stdexcept>
{
#include <stdexcept>
    // a ferramenta Tocar da playlist: começa onde a pessoa clicou (a agulha fica onde estava)
#include <stdexcept>
    auto& transport = edit->getTransport();
#include <stdexcept>
    loopHoldUntil.reset();
#include <stdexcept>
    applyTransportLoop();
#include <stdexcept>
    transport.setPosition (te::TimePosition::fromSeconds (secondsAt (ticks)));
#include <stdexcept>

#include <stdexcept>
    if (! headless)
#include <stdexcept>
        transport.play (false);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::stop()
#include <stdexcept>
{
#include <stdexcept>
    finishRecording();   // antes de parar: com o transporte ainda tocando dá para medir o relógio, se faltava
#include <stdexcept>

#include <stdexcept>
    auto& transport = edit->getTransport();
#include <stdexcept>
    transport.stop (false, false);
#include <stdexcept>
    loopHoldUntil.reset();
#include <stdexcept>
    applyTransportLoop();
#include <stdexcept>

#include <stdexcept>
    // volta para onde o play começa: a seleção de tempo ou a agulha (no PAT, o começo do padrão), como o
#include <stdexcept>
    // FL volta para a marca de posição
#include <stdexcept>
    transport.setPosition (te::TimePosition::fromSeconds (startPlan (0).recordFrom));
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::setPlayStart (int ticks)
#include <stdexcept>
{
#include <stdexcept>
    needleTicks = juce::jlimit (0, maxTimelineTicks, ticks);
#include <stdexcept>

#include <stdexcept>
    // parado, o transporte já fica na agulha (a posição na barra e o playhead mostram); tocando, pula para ela
#include <stdexcept>
    auto& transport = edit->getTransport();
#include <stdexcept>

#include <stdexcept>
    if (model.get().songMode || transport.isPlaying())
#include <stdexcept>
        transport.setPosition (te::TimePosition::fromSeconds (secondsAt (needleTicks)));
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::setPatternStart (int ticks)
#include <stdexcept>
{
#include <stdexcept>
    const auto* pat = model.get().currentPatternPtr();
#include <stdexcept>
    patternStartFor = pat != nullptr ? pat->id : juce::String();
#include <stdexcept>
    patternStartTicks = pat != nullptr ? juce::jlimit (0, juce::jmax (ticksPerStep, pat->lengthTicks()) - 1, ticks) : 0;
#include <stdexcept>

#include <stdexcept>
    // como a agulha do SONG: parado, o transporte já fica no ponto; tocando o padrão, pula para ele
#include <stdexcept>
    if (! model.get().songMode)
#include <stdexcept>
        edit->getTransport().setPosition (te::TimePosition::fromSeconds (secondsAt (patternStartTicks)));
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
int AppController::patternStart() const
#include <stdexcept>
{
#include <stdexcept>
    // vale só no padrão em que foi marcado, e dentro dele (o padrão pode ter encolhido)
#include <stdexcept>
    const auto* pat = model.get().currentPatternPtr();
#include <stdexcept>
    return pat != nullptr && pat->id == patternStartFor && patternStartTicks < pat->lengthTicks() ? patternStartTicks : 0;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
int AppController::countInBeatsLeft() const
#include <stdexcept>
{
#include <stdexcept>
    if (recording == nullptr || ! recording->isRecording())
#include <stdexcept>
        return 0;
#include <stdexcept>

#include <stdexcept>
    // um número por clique: 4, 3, 2, 1 (o meio tempo antes do primeiro clique já mostra o 4)
#include <stdexcept>
    const auto& p = model.get();
#include <stdexcept>
    // (28/12) em tempos do mapa de tempo, que é o que o clique toca: com a curva de andamento o BPM do projeto erra
#include <stdexcept>
    const auto& tempo = edit->tempoSequence;
#include <stdexcept>
    const double left = tempo.toBeats (te::TimePosition::fromSeconds (recording->recordFromSeconds())).inBeats()
#include <stdexcept>
                        - tempo.toBeats (edit->getTransport().getPosition()).inBeats();
#include <stdexcept>
    const int beats = recording->settings().countInBars * juce::jmax (1, p.timeSigNum);
#include <stdexcept>
    return left > 0.0 ? juce::jlimit (1, juce::jmax (1, beats), (int) std::ceil (left - 1.0e-9)) : 0;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::setTimeSelection (juce::Range<int> r)
#include <stdexcept>
{
#include <stdexcept>
    timeSelection = r;
#include <stdexcept>
    applyTransportLoop();   // no SONG, a seleção é o loop
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
te::TimeRange AppController::transportLoopRange() const
#include <stdexcept>
{
#include <stdexcept>
    const auto selection = songSelection();
#include <stdexcept>

#include <stdexcept>
    if (selection.isEmpty())
#include <stdexcept>
        return { te::TimePosition(), te::TimePosition::fromSeconds (projector->lengthSeconds()) };
#include <stdexcept>

#include <stdexcept>
    return { te::TimePosition::fromSeconds (secondsAt (selection.getStart())), te::TimePosition::fromSeconds (secondsAt (selection.getEnd())) };
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Range<int> AppController::songSelection() const
#include <stdexcept>
{
#include <stdexcept>
    return model.get().songMode && timeSelection.getLength() > 0 ? timeSelection : juce::Range<int>();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
record::StartPlan AppController::startPlan (int countInBars, bool forTake) const
#include <stdexcept>
{
#include <stdexcept>
    const auto& p = model.get();
#include <stdexcept>
    const int barTicks = juce::jmax (1, p.timeSigNum) * ticksPerBar4 / juce::jmax (1, p.timeSigDen);
#include <stdexcept>
    const double barSeconds = ticksToSeconds (barTicks, p.bpm);
#include <stdexcept>

#include <stdexcept>
    // PAT: o padrão em loop, do começo do play que a pessoa marcou (29/10; o loop dá a volta no padrão inteiro).
#include <stdexcept>
    // Gravando, do começo do padrão: o take dura o que a pessoa gravar (o padrão vai junto para a playlist).
#include <stdexcept>
    if (! p.songMode)
#include <stdexcept>
        return record::planStart (forTake ? 0.0 : secondsAt (patternStart()), 0.0, 0.0, record::noLimit, countInBars, barSeconds);
#include <stdexcept>

#include <stdexcept>
    // Gravando no SONG sem seleção, a música passa do fim em vez de voltar (applyTransportLoop), como
#include <stdexcept>
    // no FL: o take segue. Com seleção e o loop ligado, o take vale até a volta.
#include <stdexcept>
    const auto selection = songSelection();
#include <stdexcept>
    const double selStart = secondsAt (selection.getStart()), selEnd = secondsAt (selection.getEnd());
#include <stdexcept>
    const double loopEnd = p.loop && ! selection.isEmpty() ? selEnd : record::noLimit;
#include <stdexcept>
    const double needle = secondsAt (needleTicks);
#include <stdexcept>

#include <stdexcept>
    // (28/12) a contagem no andamento de onde o take começa (o que o clique toca ali), não no BPM do projeto
#include <stdexcept>
    const double from = selection.isEmpty() ? needle : selStart;
#include <stdexcept>
    return record::planStart (needle, selStart, selEnd, loopEnd, countInBars, ticksToSeconds (barTicks, bpmAt (from)));
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::applyTransportLoop (bool starting)
#include <stdexcept>
{
#include <stdexcept>
    // O loop: a seleção de tempo no SONG, como no FL; sem ela, o padrão (PAT) ou a música inteira.
#include <stdexcept>
    auto& transport = edit->getTransport();
#include <stdexcept>
    const auto range = transportLoopRange();
#include <stdexcept>
    bool loopOn = model.get().loop;
#include <stdexcept>

#include <stdexcept>
    // gravando no SONG sem seleção de tempo: a música passa do fim, para o take seguir (como no FL)
#include <stdexcept>
    if (recording != nullptr && recording->isRecording() && model.get().songMode && songSelection().isEmpty())
#include <stdexcept>
        loopOn = false;
#include <stdexcept>

#include <stdexcept>
    // A contagem começa antes do loop: ligado, o Tracktion pularia para dentro dele. Liga quando a
#include <stdexcept>
    // agulha entrar no loop (serviceTransport, a cada 100 ms).
#include <stdexcept>
    if (loopHoldUntil.has_value())
#include <stdexcept>
    {
#include <stdexcept>
        if (starting || (transport.isPlaying() && transport.getPosition().inSeconds() < *loopHoldUntil))
#include <stdexcept>
            loopOn = false;
#include <stdexcept>
        else
#include <stdexcept>
            loopHoldUntil.reset();
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    if (transport.getLoopRange() != range)
#include <stdexcept>
        transport.setLoopRange (range);
#include <stdexcept>

#include <stdexcept>
    if (transport.looping.get() != loopOn)
#include <stdexcept>
        transport.looping = loopOn;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::serviceTransport()
#include <stdexcept>
{
#include <stdexcept>
    if (loopHoldUntil.has_value()
#include <stdexcept>
        && (! edit->getTransport().isPlaying() || edit->getTransport().getPosition().inSeconds() >= *loopHoldUntil))
#include <stdexcept>
        applyTransportLoop();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
bool AppController::isPlaying() const
#include <stdexcept>
{
#include <stdexcept>
    return edit->getTransport().isPlaying();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::togglePause()
#include <stdexcept>
{
#include <stdexcept>
    // como o Ctrl+Espaço do FL: para onde está e continua dali
#include <stdexcept>
    auto& transport = edit->getTransport();
#include <stdexcept>

#include <stdexcept>
    if (transport.isPlaying())
#include <stdexcept>
    {
#include <stdexcept>
        finishRecording();
#include <stdexcept>
        transport.stop (false, false);
#include <stdexcept>
    }
#include <stdexcept>
    else
#include <stdexcept>
    {
#include <stdexcept>
        // continua de onde parou, sem contagem: o take vale daqui até a volta do loop
#include <stdexcept>
        if (recording != nullptr && recording->isRecordMode() && ! recording->isRecording())
#include <stdexcept>
        {
#include <stdexcept>
            const double from = transport.getPosition().inSeconds();
#include <stdexcept>
            const double loopEnd = transport.looping.get() && ! songSelection().isEmpty() ? transportLoopRange().getEnd().inSeconds() : record::noLimit;
#include <stdexcept>
            beginRecording ({ from, from, model.get().songMode && loopEnd > from ? loopEnd : record::noLimit,
#include <stdexcept>
                              transportLoopRange().getStart().inSeconds(), false });
#include <stdexcept>
            applyTransportLoop();
#include <stdexcept>
            applyLowLatency();
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        if (! headless)
#include <stdexcept>
            transport.play (false);
#include <stdexcept>
    }
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
double AppController::positionInSteps() const
#include <stdexcept>
{
#include <stdexcept>
    // pelo mapa de tempo, como o Projector põe as notas (toTime): segue a curva de andamento (08/12)
#include <stdexcept>
    return edit->tempoSequence.toBeats (edit->getTransport().getPosition()).inBeats() * (ticksPerBeat / (double) ticksPerStep);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
double AppController::audibleSeconds() const
#include <stdexcept>
{
#include <stdexcept>
    auto& transport = edit->getTransport();
#include <stdexcept>

#include <stdexcept>
    if (auto* context = transport.getCurrentPlaybackContext(); context != nullptr && transport.isPlaying())
#include <stdexcept>
        return context->getAudibleTimelineTime().inSeconds();
#include <stdexcept>

#include <stdexcept>
    return transport.getPosition().inSeconds();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
double AppController::outputLatencySeconds() const
#include <stdexcept>
{
#include <stdexcept>
    if (auto* device = const_cast<te::Engine&> (engine).getDeviceManager().deviceManager.getCurrentAudioDevice())
#include <stdexcept>
        if (const double rate = device->getCurrentSampleRate(); rate > 0.0)
#include <stdexcept>
            return device->getOutputLatencyInSamples() / rate;
#include <stdexcept>

#include <stdexcept>
    return 0.0;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
double AppController::stepsAt (double seconds) const
#include <stdexcept>
{
#include <stdexcept>
    return edit->tempoSequence.toBeats (te::TimePosition::fromSeconds (juce::jmax (0.0, seconds))).inBeats() * (ticksPerBeat / (double) ticksPerStep);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
double AppController::bpmAt (double seconds) const
#include <stdexcept>
{
#include <stdexcept>
    return juce::jmax (1.0, edit->tempoSequence.getBpmAt (te::TimePosition::fromSeconds (juce::jmax (0.0, seconds))));
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
double AppController::secondsAt (int ticks) const
#include <stdexcept>
{
#include <stdexcept>
    return edit->tempoSequence.toTime (te::BeatPosition::fromBeats (juce::jmax (0, ticks) / (double) ticksPerBeat)).inSeconds();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
//==============================================================================
#include <stdexcept>
juce::Result AppController::newProject()
#include <stdexcept>
{
#include <stdexcept>
    ++openRequest;   // um abrir pela tela ainda na fila perde a vez para o novo
#include <stdexcept>
    if (! saveQueue->waitUntilIdle (switchProjectWaitMs))   // um Ctrl+S pendente termina no projeto dele, não no novo
#include <stdexcept>
        return juce::Result::fail (juce::String::fromUTF8 (stillSavingError));
#include <stdexcept>

#include <stdexcept>
    cancelMidiLearn();
#include <stdexcept>
    needleTicks = 0;
#include <stdexcept>
    patternStartTicks = 0;
#include <stdexcept>
    timeSelection = {};
#include <stdexcept>
    stop();
#include <stdexcept>
    stopAudition();
#include <stdexcept>

#include <stdexcept>
    juce::String error;
#include <stdexcept>
    const auto kit = KitGenerator::ensureKit (getKitFolder(), error);
#include <stdexcept>

#include <stdexcept>
    if (kit.isEmpty())
#include <stdexcept>
        return juce::Result::fail (error);
#include <stdexcept>

#include <stdexcept>
    // templates (16/11): o template pedido (template.new) ou o padrão do usuário pode trazer o projeto inteiro;
#include <stdexcept>
    // senão vale o de sempre, o kit, e o de fábrica com kit ajusta BPM, tom e mixagem depois (finishNewProject)
#include <stdexcept>
    Project fresh;
#include <stdexcept>
    const bool fromTemplate = templates::beginNewProject (fresh);
#include <stdexcept>
    wnl::normalise (fresh);
#include <stdexcept>
    projectNotices.clear();   // (avisos-tela) eram do projeto de antes
#include <stdexcept>
    newerAppFeatures.clear();
#include <stdexcept>
    newerAppFile = juce::File();
#include <stdexcept>
    model.file = juce::File();
#include <stdexcept>
    // (21/12, leva 43) Os plugins do projeto de antes saem primeiro: com os mesmos ids de canal e de insert (reabrir o
#include <stdexcept>
    // mesmo arquivo, ou o mesmo template), o Projector reaproveitava a instância viva, e o timbre não salvo ficava.
#include <stdexcept>
    Project none;
#include <stdexcept>
    wnl::normalise (none);
#include <stdexcept>
    projector->sync (none, model.projectFolder());
#include <stdexcept>
    pluginBaselinePending = true;
#include <stdexcept>
    model.replace (fresh);
#include <stdexcept>
    dirtyPlugins.clear();
#include <stdexcept>

#include <stdexcept>
    for (auto& sound : fromTemplate ? decltype (kit) {} : kit)
#include <stdexcept>
    {
#include <stdexcept>
        auto params = new juce::DynamicObject();
#include <stdexcept>
        params->setProperty ("path", sound.file.getFullPathName());
#include <stdexcept>
        params->setProperty ("name", sound.name);
#include <stdexcept>
        params->setProperty ("rootKey", sound.rootKey);
#include <stdexcept>
        // 808: mono com glide e respeitando a duração da nota; open hat corta a si mesmo
#include <stdexcept>
        params->setProperty ("cutItself", sound.name == "Open hat");
#include <stdexcept>
        params->setProperty ("mono", sound.name == "808");
#include <stdexcept>
        params->setProperty ("oneShot", sound.name != "808");
#include <stdexcept>
        registry.run ("channel.addSampler", juce::var (params));
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    templates::finishNewProject (registry, model);
#include <stdexcept>
    registry.clearHistory();
#include <stdexcept>
    model.dirty = false;
#include <stdexcept>
    pluginsTouched = false;
#include <stdexcept>
    cache.prune();   // os samples do projeto anterior que ninguém mais usa saem da memória
#include <stdexcept>
    return juce::Result::ok();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
namespace
#include <stdexcept>
{
#include <stdexcept>
    /** Sample que não está onde o .wnl diz (caça de bugs do produtor, 21/10): projeto vindo de outro PC,
#include <stdexcept>
        pasta movida, kit em outro usuário do Windows, autosave com caminho absoluto. Procura pelo nome
#include <stdexcept>
        do arquivo, nesta ordem: a pasta samples/ do projeto, ao lado do .wnl, o caminho de origem
#include <stdexcept>
        (originalPath) e o kit da WHYNOT deste PC. Devolve quantos achou. */
#include <stdexcept>
    int relinkMissingSamples (Project& p, const juce::File& projectFolder, const juce::File& kitFolder)
#include <stdexcept>
    {
#include <stdexcept>
        int found = 0;
#include <stdexcept>

#include <stdexcept>
        // as camadas por força (bloco 4f): pelo nome, na pasta samples/ e na pasta do projeto
#include <stdexcept>
        for (auto& c : p.channels)
#include <stdexcept>
        {
#include <stdexcept>
            for (auto& l : c.layers)
#include <stdexcept>
            {
#include <stdexcept>
                const auto current = juce::File::isAbsolutePath (l.samplePath) ? juce::File (l.samplePath) : projectFolder.getChildFile (l.samplePath);
#include <stdexcept>
                const auto name = l.samplePath.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false);
#include <stdexcept>

#include <stdexcept>
                if (current.existsAsFile() || name.isEmpty())
#include <stdexcept>
                    continue;
#include <stdexcept>

#include <stdexcept>
                for (auto& f : { projectFolder.getChildFile ("samples").getChildFile (name), projectFolder.getChildFile (name), kitFolder.getChildFile (name) })
#include <stdexcept>
                {
#include <stdexcept>
                    if (f.existsAsFile())
#include <stdexcept>
                    {
#include <stdexcept>
                        l.samplePath = (f.isAChildOf (projectFolder) ? f.getRelativePathFrom (projectFolder) : f.getFullPathName()).replaceCharacter ('\\', '/');
#include <stdexcept>
                        ++found;
#include <stdexcept>
                        break;
#include <stdexcept>
                    }
#include <stdexcept>
                }
#include <stdexcept>
            }
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        // o arquivo próprio de um bloco (o consolidado, playlist fatia 6): pelo nome, em samples/ e na pasta do projeto;
#include <stdexcept>
        // (31/12) em todos os arranjos
#include <stdexcept>
        p.forEachPlaylistItem ([&] (PlaylistItem& i)
#include <stdexcept>
        {
#include <stdexcept>
            const auto current = juce::File::isAbsolutePath (i.file) ? juce::File (i.file) : projectFolder.getChildFile (i.file);
#include <stdexcept>
            const auto name = i.file.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false);
#include <stdexcept>

#include <stdexcept>
            if (i.file.isEmpty() || current.existsAsFile() || name.isEmpty())
#include <stdexcept>
                return;
#include <stdexcept>

#include <stdexcept>
            for (auto& f : { projectFolder.getChildFile ("samples").getChildFile (name), projectFolder.getChildFile (name) })
#include <stdexcept>
            {
#include <stdexcept>
                if (f.existsAsFile())
#include <stdexcept>
                {
#include <stdexcept>
                    i.file = (f.isAChildOf (projectFolder) ? f.getRelativePathFrom (projectFolder) : f.getFullPathName()).replaceCharacter ('\\', '/');
#include <stdexcept>
                    ++found;
#include <stdexcept>
                    break;
#include <stdexcept>
                }
#include <stdexcept>
            }
#include <stdexcept>
        });
#include <stdexcept>

#include <stdexcept>
        for (auto& c : p.channels)
#include <stdexcept>
        {
#include <stdexcept>
            if (c.samplePath.isEmpty())
#include <stdexcept>
                continue;
#include <stdexcept>

#include <stdexcept>
            const auto current = juce::File::isAbsolutePath (c.samplePath) ? juce::File (c.samplePath)
#include <stdexcept>
                                                                           : projectFolder.getChildFile (c.samplePath);
#include <stdexcept>

#include <stdexcept>
            if (current.existsAsFile())
#include <stdexcept>
                continue;
#include <stdexcept>

#include <stdexcept>
            const auto name = c.samplePath.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false);
#include <stdexcept>

#include <stdexcept>
            if (name.isEmpty())
#include <stdexcept>
                continue;
#include <stdexcept>

#include <stdexcept>
            juce::Array<juce::File> candidates { projectFolder.getChildFile ("samples").getChildFile (name),
#include <stdexcept>
                                                 projectFolder.getChildFile (name) };
#include <stdexcept>

#include <stdexcept>
            if (juce::File::isAbsolutePath (c.originalPath))
#include <stdexcept>
                candidates.add (juce::File (c.originalPath));
#include <stdexcept>

#include <stdexcept>
            candidates.add (kitFolder.getChildFile (name));
#include <stdexcept>

#include <stdexcept>
            for (auto& f : candidates)
#include <stdexcept>
            {
#include <stdexcept>
                if (! f.existsAsFile())
#include <stdexcept>
                    continue;
#include <stdexcept>

#include <stdexcept>
                c.samplePath = (f.isAChildOf (projectFolder) ? f.getRelativePathFrom (projectFolder) : f.getFullPathName())
#include <stdexcept>
                                   .replaceCharacter ('\\', '/');
#include <stdexcept>
                ++found;
#include <stdexcept>
                break;
#include <stdexcept>
            }
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        return found;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    /** O pesado do abrir (N5): ler o .wnl e procurar os samples sumidos. Só disco e o Project local, sem tocar no
#include <stdexcept>
        app: roda na fila do disco (abrir pela tela) ou direto (project.open). */
#include <stdexcept>
    void readProjectFile (const juce::File& file, const juce::File& kitFolder, Project& loaded, wnl::LoadReport& report,
#include <stdexcept>
                          juce::Result& result)
#include <stdexcept>
    {
#include <stdexcept>
        result = wnl::load (file, loaded, &report);
#include <stdexcept>

#include <stdexcept>
        if (result.wasOk())
#include <stdexcept>
            relinkMissingSamples (loaded, file.getParentDirectory(), kitFolder);
#include <stdexcept>
    }
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
//==============================================================================
#include <stdexcept>
// Avisos do .wnl (avisos-tela, 16/11): os textos do que o LoadReport e o SaveReport contam.
#include <stdexcept>
namespace
#include <stdexcept>
{
#include <stdexcept>
    /** "a, b, c e mais 4": os primeiros `most` da lista. */
#include <stdexcept>
    juce::String firstOnes (const juce::StringArray& list, int most)
#include <stdexcept>
    {
#include <stdexcept>
        juce::StringArray shown;
#include <stdexcept>

#include <stdexcept>
        for (int i = 0; i < juce::jmin (most, list.size()); ++i)
#include <stdexcept>
            shown.add (list[i]);
#include <stdexcept>

#include <stdexcept>
        return shown.joinIntoString (", ") + (list.size() > most ? " e mais "_t + juce::String (list.size() - most) : juce::String());
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    juce::String newerAppOpenText (const juce::StringArray& features)
#include <stdexcept>
    {
#include <stdexcept>
        return "Este projeto foi salvo por uma versão mais nova da WHYNOT LAB, com recursos que esta versão não conhece ("_t
#include <stdexcept>
               + firstOnes (features, 3) + "). Dá para abrir e tocar, mas salvar por cima apaga o que esta versão não entende."_t;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    juce::String refusedPathsText (const wnl::LoadReport& report)
#include <stdexcept>
    {
#include <stdexcept>
        // o relatório não diz o motivo de cada um: de rede é o que começa com duas barras (WnlPaths.h)
#include <stdexcept>
        int network = 0;
#include <stdexcept>

#include <stdexcept>
        for (auto& path : report.refusedPaths)
#include <stdexcept>
        {
#include <stdexcept>
            const auto start = path.trimStart();
#include <stdexcept>
            network += (start.startsWith ("\\\\") || start.startsWith ("//")) ? 1 : 0;
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        const int listed = report.refusedPaths.size();
#include <stdexcept>
        const int n = report.refusedPathCount;
#include <stdexcept>
        const bool one = n == 1;
#include <stdexcept>
        const auto why = network == listed && listed > 0 ? (one ? "porque é de rede"_t : "porque são de rede"_t)
#include <stdexcept>
                                                               + " (o app não abre caminho de rede de um projeto)"_t
#include <stdexcept>
                       : network == 0                    ? (one ? "porque sai da pasta do projeto ou é inválido"_t
#include <stdexcept>
                                                                : "porque saem da pasta do projeto ou são inválidos"_t)
#include <stdexcept>
                                                         : "porque são de rede, saem da pasta do projeto ou são inválidos"_t;
#include <stdexcept>
        juce::String text = n == 1 ? "1 caminho de arquivo deste projeto foi recusado "_t
#include <stdexcept>
                                   : juce::String (n) + " caminhos de arquivo deste projeto foram recusados "_t;
#include <stdexcept>
        text += why + ". Ficou só o nome do arquivo: o que não estiver na pasta do projeto aparece como ausente."_t;
#include <stdexcept>

#include <stdexcept>
        if (listed > 0)
#include <stdexcept>
            text += " Exemplo: "_t + report.refusedPaths[0].substring (0, 80);
#include <stdexcept>

#include <stdexcept>
        return text;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    juce::String notCollectedText (const juce::StringArray& files)
#include <stdexcept>
    {
#include <stdexcept>
        juce::StringArray names;
#include <stdexcept>

#include <stdexcept>
        for (auto& f : files)
#include <stdexcept>
            names.add (juce::File::isAbsolutePath (f) ? juce::File (f).getFileName() : f);
#include <stdexcept>

#include <stdexcept>
        return (files.size() == 1 ? "1 arquivo não foi copiado para samples/ porque não é áudio: "_t
#include <stdexcept>
                                  : juce::String (files.size()) + " arquivos não foram copiados para samples/ porque não são áudio: "_t)
#include <stdexcept>
               + firstOnes (names, 3)
#include <stdexcept>
               + (files.size() == 1 ? ". Continua onde estava; a pasta do projeto não leva esse arquivo."_t
#include <stdexcept>
                                    : ". Continuam onde estavam; a pasta do projeto não leva esses arquivos."_t);
#include <stdexcept>
    }
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::addProjectNotice (const juce::String& text, bool warning)
#include <stdexcept>
{
#include <stdexcept>
    if (projectNotices.size() < 20)   // sem tela (IA, autoteste) ninguém esvazia: não cresce sem fim
#include <stdexcept>
        projectNotices.push_back ({ text, warning });
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::String AppController::newerAppSaveQuestion (const juce::File& target) const
#include <stdexcept>
{
#include <stdexcept>
    if (newerAppFeatures.isEmpty() || newerAppFile == juce::File())
#include <stdexcept>
        return {};
#include <stdexcept>

#include <stdexcept>
    if ((target == juce::File() ? model.file : target.withFileExtension ("wnl")) != newerAppFile)
#include <stdexcept>
        return {};   // "Salvar como" em outro lugar não toca o original
#include <stdexcept>

#include <stdexcept>
    return "\""_t + newerAppFile.getFileNameWithoutExtension()
#include <stdexcept>
           + "\" foi salvo por uma versão mais nova da WHYNOT LAB. Salvar por cima apaga o que esta versão não conhece ("_t
#include <stdexcept>
           + firstOnes (newerAppFeatures, 3) + ").\n\nO arquivo original fica guardado na pasta history, ao lado do projeto. "_t
#include <stdexcept>
           + "Para não mexer nele, cancele e use Arquivo > Salvar nova versão."_t;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::StringArray AppController::pluginsNotOpened() const
#include <stdexcept>
{
#include <stdexcept>
    // os nomes dos VST3 do projeto que o Projector não conseguiu abrir: o instrumento dos canais e os inserts do mixer
#include <stdexcept>
    juce::StringArray names;
#include <stdexcept>
    const auto& p = model.get();
#include <stdexcept>

#include <stdexcept>
    for (auto& c : p.channels)
#include <stdexcept>
        if (c.isPlugin() && projector->sampleProblems().containsKey (c.id))
#include <stdexcept>
            names.addIfNotAlreadyThere (c.plugin.name);
#include <stdexcept>

#include <stdexcept>
    for (auto& m : p.mixer)
#include <stdexcept>
        for (auto& ins : m.inserts)
#include <stdexcept>
            if (ins.kind == "vst3" && projector->insertProblems().containsKey (ins.id))
#include <stdexcept>
                names.addIfNotAlreadyThere (ins.plugin.name);
#include <stdexcept>

#include <stdexcept>
    return names;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Result AppController::openProject (const juce::File& file)
#include <stdexcept>
{
#include <stdexcept>
    ++openRequest;   // um abrir pela tela ainda na fila perde a vez para este
#include <stdexcept>

#include <stdexcept>
    if (! saveQueue->waitUntilIdle (switchProjectWaitMs))   // um Ctrl+S pendente termina no projeto dele, não no que vai abrir
#include <stdexcept>
        return juce::Result::fail (juce::String::fromUTF8 (stillSavingError));
#include <stdexcept>

#include <stdexcept>
    OpenedFile opened;
#include <stdexcept>
    readProjectFile (file, getKitFolder(), opened.loaded, opened.report, opened.result);
#include <stdexcept>
    return applyOpenedProject (file, opened);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::openProjectInBackground (const juce::File& file, std::function<void (const juce::Result&)> done)
#include <stdexcept>
{
#include <stdexcept>
    // o que o run ("project.open") faz antes do comando: a captura de automação e o gesto do MIDI fecham agora
#include <stdexcept>
    if (registry.beforeCommand)
#include <stdexcept>
        registry.beforeCommand ("project.open");
#include <stdexcept>

#include <stdexcept>
    if (registry.beforeAnything)
#include <stdexcept>
        registry.beforeAnything();
#include <stdexcept>

#include <stdexcept>
    const auto request = ++openRequest;
#include <stdexcept>
    openCancelReason.clear();
#include <stdexcept>
    const auto editsAtRequest = saveQueue->edits();
#include <stdexcept>
    auto opened = std::make_shared<OpenedFile>();
#include <stdexcept>
    const bool throwNow = std::exchange (throwInNextRead, false);
#include <stdexcept>
    const auto addsAtRequest = saveQueue->added() + 1;   // contando esta leitura: o que entrar depois volta depois da troca
#include <stdexcept>

#include <stdexcept>
    // a leitura e a caça de samples (o pesado, N5) na fila do disco; a troca volta para a tela, na ordem da fila
#include <stdexcept>
    saveQueue->add ([file, kit = getKitFolder(), opened, throwNow]
#include <stdexcept>
                    {
#include <stdexcept>
                        if (throwNow)
#include <stdexcept>
                            throw std::runtime_error ("leitura que lança (autoteste)");
#include <stdexcept>

#include <stdexcept>
                        readProjectFile (file, kit, opened->loaded, opened->report, opened->result);
#include <stdexcept>
                        return juce::Result::ok();
#include <stdexcept>
                    },
#include <stdexcept>
                    [this, file, opened, request, editsAtRequest, addsAtRequest, done] (const juce::Result& read)
#include <stdexcept>
                    {
#include <stdexcept>
                        // Regra (revisão da #250): o modelo nunca troca com volta de salvar, autosave ou gravação
#include <stdexcept>
                        // pendente. Um salvar do projeto de antes que voltasse depois da troca faria model.file = A
#include <stdexcept>
                        // com o projeto B na tela, e o Ctrl+S seguinte gravaria B por cima de A.
#include <stdexcept>
                        if (request == openRequest)
#include <stdexcept>
                            capturePluginStates();   // knob girado na janela durante a leitura conta como edição
#include <stdexcept>

#include <stdexcept>
                        const auto fail = [] (const char* text) { return juce::Result::fail (juce::String::fromUTF8 (text)); };
#include <stdexcept>
                        const auto result = request != openRequest
#include <stdexcept>
                                              ? (openCancelReason.isNotEmpty() ? juce::Result::fail (openCancelReason)
#include <stdexcept>
                                                                               : fail ("Outro projeto foi pedido antes deste terminar de abrir."))
#include <stdexcept>
                                          : saveQueue->added() != addsAtRequest
#include <stdexcept>
                                              ? fail ("Um salvar entrou enquanto o outro projeto abria: nada foi trocado, e o projeto "
#include <stdexcept>
                                                      "de antes ficou no arquivo dele. Abra de novo.")
#include <stdexcept>
                                          : recording != nullptr && recording->isRecording()
#include <stdexcept>
                                              ? fail ("Gravando: o outro projeto não abriu, para não jogar a gravação fora. "
#include <stdexcept>
                                                      "Pare e abra de novo.")
#include <stdexcept>
                                          : saveQueue->edits() != editsAtRequest
#include <stdexcept>
                                              ? fail ("Você mexeu no projeto enquanto o outro abria: nada foi trocado. "
#include <stdexcept>
                                                      "Salve se quiser e abra de novo.")
#include <stdexcept>
                                          : read.failed()   // a leitura lançou: o projeto aberto fica
#include <stdexcept>
                                              ? juce::Result::fail (juce::String::fromUTF8 ("Não consegui ler ") + file.getFileName()
#include <stdexcept>
                                                                    + juce::String::fromUTF8 (": o projeto aberto ficou como estava."))
#include <stdexcept>
                                              : applyOpenedProject (file, *opened);
#include <stdexcept>
                        if (done)
#include <stdexcept>
                            done (result);
#include <stdexcept>
                    });
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::cancelOpening (const juce::String& reason)
#include <stdexcept>
{
#include <stdexcept>
    openCancelReason = reason;
#include <stdexcept>
    ++openRequest;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Result AppController::applyOpenedProject (const juce::File& file, OpenedFile& opened)
#include <stdexcept>
{
#include <stdexcept>
    stopAudition();
#include <stdexcept>
    cancelMidiLearn();   // o alvo era do projeto de antes
#include <stdexcept>

#include <stdexcept>
    if (opened.result.failed())
#include <stdexcept>
        return opened.result;
#include <stdexcept>

#include <stdexcept>
    auto& loaded = opened.loaded;
#include <stdexcept>
    const auto& report = opened.report;
#include <stdexcept>

#include <stdexcept>
    needleTicks = 0;
#include <stdexcept>
    patternStartTicks = 0;
#include <stdexcept>
    timeSelection = {};
#include <stdexcept>

#include <stdexcept>
    stop();
#include <stdexcept>
    model.file = file;
#include <stdexcept>
    // (21/12, leva 43) Os plugins do projeto de antes saem primeiro: com os mesmos ids de canal e de insert (reabrir o
#include <stdexcept>
    // mesmo arquivo, ou o mesmo template), o Projector reaproveitava a instância viva, e o timbre não salvo ficava.
#include <stdexcept>
    Project none;
#include <stdexcept>
    wnl::normalise (none);
#include <stdexcept>
    projector->sync (none, model.projectFolder());
#include <stdexcept>
    pluginBaselinePending = true;   // os plugins que vieram com o projeto não contam como "adicionados nesta sessão"
#include <stdexcept>
    model.replace (std::move (loaded));
#include <stdexcept>
    registry.clearHistory();
#include <stdexcept>
    model.dirty = false;
#include <stdexcept>
    pluginsTouched = false;
#include <stdexcept>
    dirtyPlugins.clear();   // os plugins nasceram agora, com o estado do arquivo
#include <stdexcept>
    cache.prune();   // os samples do projeto anterior que ninguém mais usa saem da memória
#include <stdexcept>

#include <stdexcept>
    // (avisos-tela) o que a leitura teve para contar: a tela mostra no pé (takeProjectNotices)
#include <stdexcept>
    projectNotices.clear();
#include <stdexcept>
    newerAppFeatures = report.unknownFeatures;
#include <stdexcept>
    newerAppFile = report.savedByNewerApp() ? file : juce::File();
#include <stdexcept>

#include <stdexcept>
    if (report.savedByNewerApp())
#include <stdexcept>
        addProjectNotice (newerAppOpenText (report.unknownFeatures), true);
#include <stdexcept>

#include <stdexcept>
    if (report.refusedPathCount > 0)
#include <stdexcept>
        addProjectNotice (refusedPathsText (report), true);
#include <stdexcept>

#include <stdexcept>
    // (28/12) valores que esta versão não conhece viraram o padrão: salvar por cima grava o padrão
#include <stdexcept>
    if (! report.unknownValues.isEmpty())
#include <stdexcept>
        addProjectNotice ("Este arquivo tem valores que esta versão não conhece e trocou pelo padrão ("_t
#include <stdexcept>
                              + firstOnes (report.unknownValues, 3) + "). Salvar por cima grava o padrão no lugar."_t, true);
#include <stdexcept>

#include <stdexcept>
    // (31/12) plugin que não abriu (falta nesta máquina, bloqueado, com erro): o do canal só aparecia no pé como "sem
#include <stdexcept>
    // sample", e o dos inserts do mixer em lugar nenhum. O aviso diz quais e que o preset fica guardado.
#include <stdexcept>
    if (const auto missing = pluginsNotOpened(); ! missing.isEmpty())
#include <stdexcept>
        addProjectNotice ((missing.size() == 1 ? "Um plugin não abriu: "_t : juce::String (missing.size()) + " plugins não abriram: "_t)
#include <stdexcept>
                              + firstOnes (missing, 3) + ". O preset deles fica guardado no projeto, e salvar não perde: "_t
#include <stdexcept>
                              + "instale o plugin ou escaneie (F8) e ele volta como estava."_t, true);
#include <stdexcept>

#include <stdexcept>
    // Takes que ficaram sem fechar (o app caiu gravando) voltam a ser WAVs legíveis, e a pessoa é avisada.
#include <stdexcept>
    collectOrphanTakes (takeFolder());
#include <stdexcept>

#include <stdexcept>
    if (projectLibrary != nullptr)
#include <stdexcept>
        projectLibrary->noteOpened (file);
#include <stdexcept>

#include <stdexcept>
    return juce::Result::ok();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Result AppController::saveProject (const juce::File& requested)
#include <stdexcept>
{
#include <stdexcept>
    // o comando project.save (IA, autoteste): espera gravar e devolve o resultado, na ordem da fila
#include <stdexcept>
    return queueSave (requested, false);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Result AppController::saveProjectInBackground (const juce::File& requested)
#include <stdexcept>
{
#include <stdexcept>
    // o Ctrl+S da tela (fluidez N3, 23/12): volta na hora; o "Salvo" ou o erro chegam pelo notice
#include <stdexcept>
    return queueSave (requested, true);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
bool AppController::isSaving() const
#include <stdexcept>
{
#include <stdexcept>
    return saveQueue != nullptr && saveQueue->busy();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::waitForSaves()
#include <stdexcept>
{
#include <stdexcept>
    if (saveQueue != nullptr)
#include <stdexcept>
        saveQueue->waitUntilIdle();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::delaySavesForTest (int ms)
#include <stdexcept>
{
#include <stdexcept>
    saveQueue->add ([ms] { juce::Thread::sleep (ms); return juce::Result::ok(); }, {});
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Result AppController::queueSave (const juce::File& requested, bool background)
#include <stdexcept>
{
#include <stdexcept>
    stopAudition();
#include <stdexcept>

#include <stdexcept>
    const auto target = requested == juce::File() ? model.file : requested.withFileExtension ("wnl");
#include <stdexcept>

#include <stdexcept>
    if (target == juce::File())
#include <stdexcept>
        return juce::Result::fail ("Escolha onde salvar o projeto.");
#include <stdexcept>

#include <stdexcept>
    // nome reservado, caminho longo demais, pasta sem permissão ou .wnl só de leitura: o motivo, em português
#include <stdexcept>
    if (auto writable = checkWritableTarget (target, true); writable.failed())
#include <stdexcept>
        return writable;
#include <stdexcept>

#include <stdexcept>
    // a foto: o projeto e o estado dos plugins como estão agora, no Ctrl+S (os plugins só se leem na tela)
#include <stdexcept>
    capturePluginStates();
#include <stdexcept>
    auto copy = std::make_shared<Project> (model.get());
#include <stdexcept>
    const auto previousFolder = model.projectFolder();
#include <stdexcept>

#include <stdexcept>
    if (copy->name == "Sem título"_t)
#include <stdexcept>
        copy->name = target.getFileNameWithoutExtension();
#include <stdexcept>

#include <stdexcept>
    const auto before = std::make_shared<Project> (*copy);
#include <stdexcept>
    auto report = std::make_shared<wnl::SaveReport>();
#include <stdexcept>
    const auto editsAtPhoto = saveQueue->edits();
#include <stdexcept>
    pluginsTouched = false;   // mexer num plugin depois da foto volta a marcar
#include <stdexcept>
    auto outcome = std::make_shared<juce::Result> (juce::Result::ok());
#include <stdexcept>

#include <stdexcept>
    saveQueue->add ([copy, target, previousFolder, report]
#include <stdexcept>
                    {
#include <stdexcept>
                        return wnl::save (*copy, target, true, previousFolder, report.get());
#include <stdexcept>
                    },
#include <stdexcept>
                    [this, copy, before, target, report, editsAtPhoto, background, outcome] (const juce::Result& result)
#include <stdexcept>
                    {
#include <stdexcept>
                        *outcome = result;
#include <stdexcept>

#include <stdexcept>
                        if (result.failed())
#include <stdexcept>
                        {
#include <stdexcept>
                            // o projeto continua "não salvo" (o asterisco fica) e a pessoa sabe por quê
#include <stdexcept>
                            if (background)
#include <stdexcept>
                                notice (result.getErrorMessage(), true);
#include <stdexcept>

#include <stdexcept>
                            return;
#include <stdexcept>
                        }
#include <stdexcept>

#include <stdexcept>
                        finishSave (target, *before, *copy, *report, saveQueue->edits() == editsAtPhoto);
#include <stdexcept>

#include <stdexcept>
                        if (background)
#include <stdexcept>
                            notice ("Salvo"_t);
#include <stdexcept>
                    });
#include <stdexcept>

#include <stdexcept>
    if (background)
#include <stdexcept>
        return juce::Result::ok();
#include <stdexcept>

#include <stdexcept>
    saveQueue->waitUntilIdle();
#include <stdexcept>
    return *outcome;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::finishSave (const juce::File& target, const Project& before, const Project& saved,
#include <stdexcept>
                                const wnl::SaveReport& report, bool untouched)
#include <stdexcept>
{
#include <stdexcept>
    // (avisos-tela) salvou por cima do arquivo de uma versão mais nova: o formato guardou o original (keepOlderSchema)
#include <stdexcept>
    if (newerAppSaveQuestion (target).isNotEmpty())
#include <stdexcept>
        addProjectNotice ("Salvo nesta versão. O arquivo original, da versão mais nova, ficou guardado em "_t
#include <stdexcept>
                              + target.getParentDirectory().getChildFile ("history").getFullPathName() + ".", false);
#include <stdexcept>

#include <stdexcept>
    newerAppFeatures.clear();   // o arquivo agora é desta versão (ou é outro arquivo): a pergunta não volta
#include <stdexcept>
    newerAppFile = juce::File();
#include <stdexcept>

#include <stdexcept>
    if (! report.notCollected.isEmpty())
#include <stdexcept>
        addProjectNotice (notCollectedText (report.notCollected), false);
#include <stdexcept>

#include <stdexcept>
    // Os caminhos dos samples coletados mudaram para relativos: não é um passo de desfazer. Só eles e o nome mudam
#include <stdexcept>
    // no salvar; o resto do projeto aberto fica como está, com o que a pessoa fez depois do Ctrl+S.
#include <stdexcept>
    model.file = target;
#include <stdexcept>
    auto& open = model.data();
#include <stdexcept>

#include <stdexcept>
    if (open.name == "Sem título"_t)
#include <stdexcept>
        open.name = saved.name;
#include <stdexcept>

#include <stdexcept>
    saveQueue->withoutCounting ([&]
#include <stdexcept>
    {
#include <stdexcept>
        if (applySavedPaths (before, saved, open) > 0)
#include <stdexcept>
            model.changed (change::channels | change::playlist);
#include <stdexcept>
    });
#include <stdexcept>

#include <stdexcept>
    // o asterisco só sai se o que está aberto é o que foi para o disco
#include <stdexcept>
    model.dirty = ! untouched;
#include <stdexcept>

#include <stdexcept>
    if (projectLibrary != nullptr)
#include <stdexcept>
        projectLibrary->projectSaved (target);   // a prévia vai para a fila (decisão do usuário: a cada Ctrl+S)
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Result AppController::renderRange (const Project& p, int fromTicks, int toTicks, const juce::File& out, double* startLead)
#include <stdexcept>
{
#include <stdexcept>
    // consolidar (gravar voz, fatia 4): o projeto montado pelo comando, só o trecho, em 32 bits float
#include <stdexcept>
    RenderJob::Settings settings;
#include <stdexcept>
    settings.sampleRate = 48000.0;
#include <stdexcept>
    settings.bitDepth = 32;
#include <stdexcept>
    settings.fromTicks = fromTicks;
#include <stdexcept>
    settings.toTicks = toTicks;
#include <stdexcept>

#include <stdexcept>
    auto error = juce::Result::ok();
#include <stdexcept>
    auto job = RenderJob::prepare (engine, cache, p, model.projectFolder(), true, 1, out, catalog.get(), settings, error);
#include <stdexcept>

#include <stdexcept>
    if (job == nullptr)
#include <stdexcept>
        return error;
#include <stdexcept>

#include <stdexcept>
    if (startLead != nullptr)
#include <stdexcept>
        *startLead = job->getStartLead();
#include <stdexcept>

#include <stdexcept>
    return job->run();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
// (31/12) o export direto com as regras do de fundo: a música inteira vai até o som acabar (até 10 s além do último
#include <stdexcept>
// bloco); o padrão, no tamanho exato. Antes ele saía cortado no fim do bloco e sem o aviso do clipe.
#include <stdexcept>
static RenderJob::Settings directExport (bool song, double sampleRate, int bitDepth)
#include <stdexcept>
{
#include <stdexcept>
    RenderJob::Settings s;
#include <stdexcept>
    s.sampleRate = sampleRate;
#include <stdexcept>
    s.bitDepth = bitDepth;
#include <stdexcept>
    s.tailSeconds = song ? 10.0 : 0.0;
#include <stdexcept>
    return s;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Result AppController::exportWav (const juce::File& file, int loops, bool song)
#include <stdexcept>
{
#include <stdexcept>
    stopAudition();
#include <stdexcept>
    exportWarning = {};
#include <stdexcept>

#include <stdexcept>
    // o render monta um Edit próprio: os plugins de lá abrem com o estado atual dos daqui
#include <stdexcept>
    capturePluginStates();
#include <stdexcept>
    return renderToWav (engine, cache, model.get(), model.projectFolder(), song, loops, file.withFileExtension ("wav"), catalog.get(),
#include <stdexcept>
                        directExport (song, 48000.0, 24), exportWarning);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
//==============================================================================
#include <stdexcept>
void AppController::installPluginLoader()
#include <stdexcept>
{
#include <stdexcept>
    // Toda instância de plugin passa por aqui. Antes de abrir, o app anota qual plugin está abrindo;
#include <stdexcept>
    // se ele derrubar o app, a próxima abertura acha a anotação e bloqueia o plugin.
#include <stdexcept>
    auto& pm = engine.getPluginManager();
#include <stdexcept>

#include <stdexcept>
    pm.createPluginInstance = [this, &pm] (const juce::PluginDescription& d, double rate, int block, juce::String& error)
#include <stdexcept>
        -> std::unique_ptr<juce::AudioPluginInstance>
#include <stdexcept>
    {
#include <stdexcept>
        if (catalog->isBlocked (d.fileOrIdentifier))
#include <stdexcept>
        {
#include <stdexcept>
            error = "Plugin bloqueado: "_t + catalog->blockReason (d.fileOrIdentifier);
#include <stdexcept>
            return {};
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        // rodar isolado: o plugin abre noutro processo; se cair, quem cai é ele, não o app.
#include <stdexcept>
        // Só no Windows (IsolatedPlugin.h): no Mac a marca fica guardada e o plugin abre no próprio app.
#include <stdexcept>
       #if JUCE_WINDOWS
#include <stdexcept>
        if (catalog->isIsolated (d.fileOrIdentifier))
#include <stdexcept>
        {
#include <stdexcept>
            auto isolated = IsolatedPluginInstance::create (d, rate, block, error);
#include <stdexcept>

#include <stdexcept>
            if (isolated != nullptr)
#include <stdexcept>
                isolated->onFailure = [this] (IsolatedPluginInstance& p) { isolatedPluginFailed (p); };
#include <stdexcept>

#include <stdexcept>
            return isolated;
#include <stdexcept>
        }
#include <stdexcept>
       #endif
#include <stdexcept>

#include <stdexcept>
        const auto marker = loadingMarker();
#include <stdexcept>
        marker.getParentDirectory().createDirectory();
#include <stdexcept>
        marker.replaceWithText (d.fileOrIdentifier + "\n" + d.name);
#include <stdexcept>

#include <stdexcept>
        auto instance = pm.pluginFormatManager.createPluginInstance (d, rate > 0.0 ? rate : 48000.0, block > 0 ? block : 512, error);
#include <stdexcept>

#include <stdexcept>
        marker.deleteFile();
#include <stdexcept>
        return instance;
#include <stdexcept>
    };
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::isolatedPluginFailed (IsolatedPluginInstance& p)
#include <stdexcept>
{
#include <stdexcept>
    auto* which = &p;
#include <stdexcept>
    auto reload = [this, which, serial = p.serialNumber()]
#include <stdexcept>
    {
#include <stdexcept>
        juce::String error;
#include <stdexcept>

#include <stdexcept>
        if (! IsolatedPluginInstance::isAlive (which, serial))
#include <stdexcept>
            notice ("Esse plugin já saiu do projeto."_t, true);
#include <stdexcept>
        else if (which->reload (error))
#include <stdexcept>
            notice (which->getName() + " recarregado no processo isolado."_t);
#include <stdexcept>
        else
#include <stdexcept>
            notice (error, true);
#include <stdexcept>
    };
#include <stdexcept>

#include <stdexcept>
    if (onPluginFailure)
#include <stdexcept>
        onPluginFailure (p.problem(), reload);
#include <stdexcept>
    else
#include <stdexcept>
        notice (p.problem(), true);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
bool AppController::isPluginIsolated (const juce::String& file) const
#include <stdexcept>
{
#include <stdexcept>
    return catalog->isIsolated (file);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::setPluginIsolated (const juce::String& file, bool on)
#include <stdexcept>
{
#include <stdexcept>
    catalog->setIsolated (file, on);
#include <stdexcept>
    catalog->save();
#include <stdexcept>

#include <stdexcept>
    if (onPluginsChanged)
#include <stdexcept>
        onPluginsChanged();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::recoverFromPluginCrash()
#include <stdexcept>
{
#include <stdexcept>
    const auto marker = loadingMarker();
#include <stdexcept>

#include <stdexcept>
    if (! marker.existsAsFile())
#include <stdexcept>
        return;
#include <stdexcept>

#include <stdexcept>
    const auto lines = juce::StringArray::fromLines (marker.loadFileAsString());
#include <stdexcept>
    marker.deleteFile();
#include <stdexcept>

#include <stdexcept>
    if (lines[0].isEmpty())
#include <stdexcept>
        return;
#include <stdexcept>

#include <stdexcept>
    const auto name = lines[1].isNotEmpty() ? lines[1] : juce::File (lines[0]).getFileNameWithoutExtension();
#include <stdexcept>
    catalog->block (lines[0], name, "derrubou o app ao abrir ("_t + juce::Time::getCurrentTime().formatted ("%d/%m/%Y %H:%M") + ")");
#include <stdexcept>
    catalog->save();
#include <stdexcept>
    startupWarning = name + " derrubou o app na última vez que foi aberto e foi bloqueado. Para tentar de novo: Plugins (F8), Bloqueados."_t;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::setPluginWindowFactory (std::function<std::unique_ptr<juce::Component> (te::Plugin&)> factory)
#include <stdexcept>
{
#include <stdexcept>
    if (auto* ui = dynamic_cast<WhynotUIBehaviour*> (&engine.getUIBehaviour()))
#include <stdexcept>
    {
#include <stdexcept>
        ui->createWindow = [this, factory = std::move (factory)] (te::Plugin& p) -> std::unique_ptr<juce::Component>
#include <stdexcept>
        {
#include <stdexcept>
            pluginsTouched = true;   // com a janela aberta, o usuário pode mexer no plugin
#include <stdexcept>
            notePluginWindowOpening (p);   // anota antes de criar o editor: se ele derrubar o app, a anotação fica
#include <stdexcept>
            auto window = factory != nullptr ? factory (p) : nullptr;
#include <stdexcept>
            openingWindowFile.clear();
#include <stdexcept>
            return window;
#include <stdexcept>
        };
#include <stdexcept>
    }
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
namespace
#include <stdexcept>
{
#include <stdexcept>
    bool isWindowShowing (te::Plugin& p)   { return p.windowState != nullptr && p.windowState->isWindowShowing(); }
#include <stdexcept>

#include <stdexcept>
    /** Cada VST3 vivo do projeto: o instrumento dos canais de plugin e os inserts "vst3" do mixer.
#include <stdexcept>
        fn (chave do autosave::DirtyPlugins, o plugin vivo, o PluginRef dele no modelo). */
#include <stdexcept>
    template <typename Fn>
#include <stdexcept>
    void forEachLiveVst3 (Project& project, const Projector& projector, Fn&& fn)
#include <stdexcept>
    {
#include <stdexcept>
        for (auto& c : project.channels)
#include <stdexcept>
            if (c.isPlugin())
#include <stdexcept>
                if (auto* plugin = projector.instrumentFor (c.id))
#include <stdexcept>
                    fn (autosave::DirtyPlugins::channelKey (c.id.toStdString()), *plugin, c.plugin);
#include <stdexcept>

#include <stdexcept>
        for (auto& m : project.mixer)
#include <stdexcept>
            for (auto& ins : m.inserts)
#include <stdexcept>
                if (ins.kind == "vst3")
#include <stdexcept>
                    if (auto* plugin = projector.insertPlugin (m.id, ins.id))
#include <stdexcept>
                        fn (autosave::DirtyPlugins::insertKey (m.id.toStdString(), ins.id.toStdString()), *plugin, ins.plugin);
#include <stdexcept>
    }
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
bool AppController::capturePluginStates (bool onlyDirty)
#include <stdexcept>
{
#include <stdexcept>
    // onlyDirty (o autosave periódico): lê só os plugins que podem ter mudado desde a última leitura, pelo mesmo
#include <stdexcept>
    // critério do "projeto alterado" (janela aberta, parâmetro mudado por comando, automação gravando) e os que o
#include <stdexcept>
    // modelo ainda não conhece. Salvar, exportar, fechar a janela e o project.autosave leem todos.
#include <stdexcept>
    bool changed = false, windowOpen = false;
#include <stdexcept>

#include <stdexcept>
    if (! onlyDirty)
#include <stdexcept>
        dirtyPlugins.clear();
#include <stdexcept>

#include <stdexcept>
    forEachLiveVst3 (model.data(), *projector, [&] (const std::string& key, te::Plugin& plugin, PluginRef& ref)
#include <stdexcept>
    {
#include <stdexcept>
        const bool showing = isWindowShowing (plugin);
#include <stdexcept>
        windowOpen = windowOpen || showing;
#include <stdexcept>

#include <stdexcept>
        if (showing)
#include <stdexcept>
            dirtyPlugins.mark (key);   // enquanto a janela estiver aberta, continua sujo
#include <stdexcept>

#include <stdexcept>
        if (onlyDirty && ! dirtyPlugins.shouldCapture (key, showing, ref.state.isEmpty()))
#include <stdexcept>
            return;
#include <stdexcept>

#include <stdexcept>
        const auto state = plugin_host::readState (plugin);
#include <stdexcept>

#include <stdexcept>
        if (state.isNotEmpty() && state != ref.state)
#include <stdexcept>
        {
#include <stdexcept>
            ref.state = state;   // direto no modelo: estado de plugin não é passo de desfazer
#include <stdexcept>
            changed = true;
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        dirtyPlugins.captured (key, showing);
#include <stdexcept>
    });
#include <stdexcept>

#include <stdexcept>
    if (onlyDirty)
#include <stdexcept>
        dirtyPlugins.allCaptured();
#include <stdexcept>

#include <stdexcept>
    if (changed && (pluginsTouched || windowOpen))
#include <stdexcept>
    {
#include <stdexcept>
        model.dirty = true;
#include <stdexcept>
        saveQueue->touch();   // fora do model.changed(): sem isto a volta de um salvar em andamento tirava o asterisco
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    return changed;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
//==============================================================================
#include <stdexcept>
// Suspeitos de uma queda fora do carregamento: janela de plugin aberta e últimos plugins adicionados.
#include <stdexcept>

#include <stdexcept>
juce::File AppController::crashSuspectsFile() const
#include <stdexcept>
{
#include <stdexcept>
    return dataFolder.getChildFile ("sessoes").getChildFile ("suspeitos-" + juce::String (Session::currentPid()) + ".txt");
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::writeCrashSuspects()
#include <stdexcept>
{
#include <stdexcept>
    const auto file = crashSuspectsFile();
#include <stdexcept>

#include <stdexcept>
    if (suspects.isEmpty())
#include <stdexcept>
    {
#include <stdexcept>
        if (wroteSuspects)
#include <stdexcept>
            file.deleteFile();
#include <stdexcept>

#include <stdexcept>
        return;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    file.getParentDirectory().createDirectory();
#include <stdexcept>
    const auto text = suspects.toText();
#include <stdexcept>
    wroteSuspects = file.replaceWithText (juce::String::fromUTF8 (text.c_str(), (int) text.size())) || wroteSuspects;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::setCrashSuspectTracking (bool on)
#include <stdexcept>
{
#include <stdexcept>
    trackSuspects = on;
#include <stdexcept>

#include <stdexcept>
    if (! on)
#include <stdexcept>
    {
#include <stdexcept>
        suspects = {};
#include <stdexcept>
        writeCrashSuspects();
#include <stdexcept>
    }
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::notePluginWindowOpening (te::Plugin& p)
#include <stdexcept>
{
#include <stdexcept>
    // o estado deste plugin pode mudar daqui em diante: o autosave periódico volta a ler
#include <stdexcept>
    bool found = false;
#include <stdexcept>

#include <stdexcept>
    forEachLiveVst3 (model.data(), *projector, [&] (const std::string& key, te::Plugin& plugin, PluginRef&)
#include <stdexcept>
    {
#include <stdexcept>
        if (&plugin == &p)
#include <stdexcept>
        {
#include <stdexcept>
            dirtyPlugins.mark (key);
#include <stdexcept>
            found = true;
#include <stdexcept>
        }
#include <stdexcept>
    });
#include <stdexcept>

#include <stdexcept>
    if (! found)
#include <stdexcept>
        dirtyPlugins.markAll();   // plugin que não achei no projeto: na dúvida, todos
#include <stdexcept>

#include <stdexcept>
    // só os de fora: os plugins nativos da WHYNOT não entram na lista de suspeitos
#include <stdexcept>
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&p); ext != nullptr && trackSuspects)
#include <stdexcept>
    {
#include <stdexcept>
        openingWindowFile = ext->desc.fileOrIdentifier;
#include <stdexcept>
        suspects.windowOpened (ext->desc.fileOrIdentifier.toStdString(), ext->desc.name.toStdString());
#include <stdexcept>
        writeCrashSuspects();
#include <stdexcept>
    }
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::refreshPluginWindowMarker()
#include <stdexcept>
{
#include <stdexcept>
    if (suspects.windows.empty())
#include <stdexcept>
        return;
#include <stdexcept>

#include <stdexcept>
    juce::StringArray showing;
#include <stdexcept>

#include <stdexcept>
    forEachLiveVst3 (model.data(), *projector, [&] (const std::string&, te::Plugin& plugin, PluginRef&)
#include <stdexcept>
    {
#include <stdexcept>
        if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&plugin); ext != nullptr && isWindowShowing (plugin))
#include <stdexcept>
            showing.add (ext->desc.fileOrIdentifier);
#include <stdexcept>
    });
#include <stdexcept>

#include <stdexcept>
    bool changed = false;
#include <stdexcept>

#include <stdexcept>
    for (const auto& w : std::vector<autosave::Suspect> (suspects.windows))   // cópia: o laço tira itens
#include <stdexcept>
    {
#include <stdexcept>
        const auto file = juce::String::fromUTF8 (w.file.c_str(), (int) w.file.size());
#include <stdexcept>

#include <stdexcept>
        // a janela que está sendo criada agora ainda não aparece: fica (um editor pode rodar mensagens ao abrir)
#include <stdexcept>
        if (! showing.contains (file) && file != openingWindowFile)
#include <stdexcept>
            changed = suspects.windowClosed (w.file) || changed;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    if (changed)
#include <stdexcept>
        writeCrashSuspects();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::StringArray AppController::openPluginWindowNames() const
#include <stdexcept>
{
#include <stdexcept>
    juce::StringArray names;
#include <stdexcept>

#include <stdexcept>
    for (auto& w : suspects.windows)
#include <stdexcept>
        names.add (juce::String::fromUTF8 (w.name.c_str(), (int) w.name.size()));
#include <stdexcept>

#include <stdexcept>
    return names;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::noteInsertedPlugins()
#include <stdexcept>
{
#include <stdexcept>
    // Chamado a cada mudança do modelo: um plugin que o projeto não tinha foi adicionado nesta sessão. Os que
#include <stdexcept>
    // vieram com o projeto (abrir, novo, recuperar) só refazem a lista. Barato: uma passada por canais e inserts.
#include <stdexcept>
    const bool baseline = std::exchange (pluginBaselinePending, false);
#include <stdexcept>
    bool added = false;
#include <stdexcept>

#include <stdexcept>
    if (baseline)
#include <stdexcept>
        knownPluginFiles.clear();
#include <stdexcept>

#include <stdexcept>
    auto see = [&] (const PluginRef& ref)
#include <stdexcept>
    {
#include <stdexcept>
        if (ref.file.isEmpty() || knownPluginFiles.contains (ref.file))
#include <stdexcept>
            return;
#include <stdexcept>

#include <stdexcept>
        knownPluginFiles.add (ref.file);
#include <stdexcept>

#include <stdexcept>
        if (! baseline && trackSuspects)
#include <stdexcept>
        {
#include <stdexcept>
            suspects.inserted (ref.file.toStdString(), ref.name.toStdString(),
#include <stdexcept>
                               juce::Time::getCurrentTime().formatted ("%H:%M").toStdString());
#include <stdexcept>
            added = true;
#include <stdexcept>
        }
#include <stdexcept>
    };
#include <stdexcept>

#include <stdexcept>
    for (auto& c : model.get().channels)
#include <stdexcept>
        if (c.isPlugin())
#include <stdexcept>
            see (c.plugin);
#include <stdexcept>

#include <stdexcept>
    for (auto& m : model.get().mixer)
#include <stdexcept>
        for (auto& ins : m.inserts)
#include <stdexcept>
            if (ins.kind == "vst3")
#include <stdexcept>
                see (ins.plugin);
#include <stdexcept>

#include <stdexcept>
    if (added)
#include <stdexcept>
        writeCrashSuspects();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::String AppController::crashModuleFromReport() const
#include <stdexcept>
{
#include <stdexcept>
    // PONTO DE ENTRADA DA FRENTE crash-log: quando o src/app/CrashReport existir, o módulo (DLL ou .vst3) que o
#include <stdexcept>
    // minidump da última queda culpa entra aqui, por exemplo:
#include <stdexcept>
    //     return CrashReport::lastCrash().module;   // só o nome do arquivo, ou o caminho inteiro
#include <stdexcept>
    // O autosave::describeCrash compara com o arquivo de cada suspeito (sem diferenciar maiúsculas): se bater, esse
#include <stdexcept>
    // suspeito passa na frente da janela aberta e o aviso diz que o relatório aponta para ele. Vazio = sem relatório.
#include <stdexcept>
    if (session == nullptr)
#include <stdexcept>
        return {};
#include <stdexcept>

#include <stdexcept>
    const auto& crash = session->lastCrash();
#include <stdexcept>
    return juce::String::fromUTF8 ((crash.suspect.empty() ? crash.moduleName() : crash.suspect).c_str());
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::collectCrashSuspects()
#include <stdexcept>
{
#include <stdexcept>
    // As anotações de sessões que não fecharam direito (o processo não é mais uma WHYNOT), como o Session faz
#include <stdexcept>
    // com os autosaves. Lê e apaga.
#include <stdexcept>
    autosave::SuspectLog fallen;
#include <stdexcept>

#include <stdexcept>
    for (auto& f : dataFolder.getChildFile ("sessoes").findChildFiles (juce::File::findFiles, false, "suspeitos-*.txt"))
#include <stdexcept>
    {
#include <stdexcept>
        const int pid = f.getFileNameWithoutExtension().fromFirstOccurrenceOf ("suspeitos-", false, false).getIntValue();
#include <stdexcept>

#include <stdexcept>
        if (Session::isWhynotProcess (pid))
#include <stdexcept>
            continue;   // outra WHYNOT aberta agora: não é queda
#include <stdexcept>

#include <stdexcept>
        fallen.merge (autosave::SuspectLog::fromText (f.loadFileAsString().toStdString()));
#include <stdexcept>
        f.deleteFile();
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    // Se o carregando-plugin.txt já achou (e bloqueou) quem derrubou o app, o culpado é aquele: não há suspeitos.
#include <stdexcept>
    if (fallen.isEmpty() || startupWarning.isNotEmpty())
#include <stdexcept>
        return;
#include <stdexcept>

#include <stdexcept>
    const auto message = autosave::describeCrash (fallen, crashModuleFromReport().toStdString());
#include <stdexcept>
    auto text = [] (const std::string& s) { return juce::String::fromUTF8 (s.c_str(), (int) s.size()); };
#include <stdexcept>

#include <stdexcept>
    startupWarning = text (message.status);
#include <stdexcept>

#include <stdexcept>
    // Janela aberta não prova culpa (diferente do carregamento): só oferece o bloqueio, e a tela pergunta.
#include <stdexcept>
    if (const auto file = text (message.suspect.file); ! catalog->isBlocked (file))
#include <stdexcept>
        crashNotice = { text (message.question), file, text (message.suspect.name) };
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::String AppController::blockSuspect (const CrashNotice& suspect)
#include <stdexcept>
{
#include <stdexcept>
    if (suspect.file.isEmpty())
#include <stdexcept>
        return {};
#include <stdexcept>

#include <stdexcept>
    catalog->block (suspect.file, suspect.name,
#include <stdexcept>
                    "bloqueado por você depois de uma queda ("_t + juce::Time::getCurrentTime().formatted ("%d/%m/%Y %H:%M") + ")");
#include <stdexcept>
    catalog->save();
#include <stdexcept>
    catalog->fillKnownList (engine.getPluginManager().knownPluginList);
#include <stdexcept>

#include <stdexcept>
    if (onPluginsChanged)
#include <stdexcept>
        onPluginsChanged();
#include <stdexcept>

#include <stdexcept>
    return suspect.name + " bloqueado. Para liberar: Plugins (F8), Bloqueados."_t;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Array<juce::PluginDescription> AppController::knownPlugins() const
#include <stdexcept>
{
#include <stdexcept>
    return catalog->getTypes();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Array<juce::var> AppController::blockedPlugins() const
#include <stdexcept>
{
#include <stdexcept>
    juce::Array<juce::var> list;
#include <stdexcept>

#include <stdexcept>
    for (auto& b : catalog->getBlocked())
#include <stdexcept>
    {
#include <stdexcept>
        auto o = new juce::DynamicObject();
#include <stdexcept>
        o->setProperty ("file", b.file);
#include <stdexcept>
        o->setProperty ("name", b.name);
#include <stdexcept>
        o->setProperty ("reason", b.reason);
#include <stdexcept>
        o->setProperty ("when", b.when.toISO8601 (true));
#include <stdexcept>
        list.add (juce::var (o));
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    return list;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::StringArray AppController::pluginFolders() const
#include <stdexcept>
{
#include <stdexcept>
    return catalog->getFolders();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::setPluginFolders (const juce::StringArray& folders)
#include <stdexcept>
{
#include <stdexcept>
    catalog->setFolders (folders);
#include <stdexcept>
    catalog->save();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::var AppController::describeReport (const PluginCatalog::ScanReport& r) const
#include <stdexcept>
{
#include <stdexcept>
    auto o = new juce::DynamicObject();
#include <stdexcept>
    o->setProperty ("candidates", r.candidates);
#include <stdexcept>
    o->setProperty ("scanned", r.scanned);
#include <stdexcept>
    o->setProperty ("reused", r.reused);
#include <stdexcept>
    o->setProperty ("found", r.found);
#include <stdexcept>
    o->setProperty ("newlyBlocked", r.newlyBlocked);
#include <stdexcept>
    o->setProperty ("aborted", r.aborted);
#include <stdexcept>
    return juce::var (o);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::var AppController::scanPlugins (bool wait, int timeoutSeconds)
#include <stdexcept>
{
#include <stdexcept>
    scanTimeoutMs = juce::jlimit (2, 300, timeoutSeconds) * 1000;
#include <stdexcept>

#include <stdexcept>
    if (scanThread != nullptr)
#include <stdexcept>
    {
#include <stdexcept>
        auto o = new juce::DynamicObject();
#include <stdexcept>
        o->setProperty ("error", "Já tem um scan de plugins em andamento."_t);
#include <stdexcept>
        return juce::var (o);
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    if (wait)
#include <stdexcept>
    {
#include <stdexcept>
        const auto report = catalog->scan (scanTimeoutMs);
#include <stdexcept>
        finishScan (report);
#include <stdexcept>
        return describeReport (report);
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    scanThread = std::make_unique<ScanThread> (*this, scanTimeoutMs);
#include <stdexcept>
    scanThread->startThread();
#include <stdexcept>

#include <stdexcept>
    if (onScanProgress)
#include <stdexcept>
        onScanProgress ("Procurando plugins..."_t, 0.0);
#include <stdexcept>

#include <stdexcept>
    auto o = new juce::DynamicObject();
#include <stdexcept>
    o->setProperty ("started", true);
#include <stdexcept>
    return juce::var (o);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::finishScan (const PluginCatalog::ScanReport& report)
#include <stdexcept>
{
#include <stdexcept>
    if (scanThread != nullptr)
#include <stdexcept>
    {
#include <stdexcept>
        whynot::stopThreadWithoutKilling (*scanThread, 1000);
#include <stdexcept>
        scanThread = nullptr;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    catalog->save();
#include <stdexcept>
    catalog->fillKnownList (engine.getPluginManager().knownPluginList);
#include <stdexcept>
    projector->sync (model.get(), model.projectFolder());   // plugins que faltavam podem abrir agora
#include <stdexcept>

#include <stdexcept>
    auto text = juce::String (report.found) + " plugins conhecidos";
#include <stdexcept>

#include <stdexcept>
    if (report.scanned > 0)
#include <stdexcept>
        text << ", " << report.scanned << " lidos agora";
#include <stdexcept>

#include <stdexcept>
    if (! report.newlyBlocked.isEmpty())
#include <stdexcept>
        text << ", " << report.newlyBlocked.size() << " bloqueados";
#include <stdexcept>

#include <stdexcept>
    if (onScanProgress)
#include <stdexcept>
        onScanProgress (text, -1.0);
#include <stdexcept>

#include <stdexcept>
    if (onPluginsChanged)
#include <stdexcept>
        onPluginsChanged();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
bool AppController::unblockPlugin (const juce::String& file)
#include <stdexcept>
{
#include <stdexcept>
    if (! catalog->unblock (file))
#include <stdexcept>
        return false;
#include <stdexcept>

#include <stdexcept>
    catalog->save();
#include <stdexcept>
    catalog->fillKnownList (engine.getPluginManager().knownPluginList);
#include <stdexcept>

#include <stdexcept>
    if (onPluginsChanged)
#include <stdexcept>
        onPluginsChanged();
#include <stdexcept>

#include <stdexcept>
    return true;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::AudioPluginInstance* AppController::channelPlugin (const juce::String& channel)
#include <stdexcept>
{
#include <stdexcept>
    return plugin_host::instanceOf (projector->instrumentFor (channel));
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::AudioPluginInstance* AppController::insertPluginInstance (const juce::String& track, const juce::String& insert)
#include <stdexcept>
{
#include <stdexcept>
    return plugin_host::instanceOf (projector->insertPlugin (track, insert));
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
bool AppController::showChannelPluginEditor (const juce::String& channel)
#include <stdexcept>
{
#include <stdexcept>
    // WHYNOT Synth: a janela nativa dele (a mesma do Tracktion, com o editor da WHYNOT).
#include <stdexcept>
    if (auto* synthPlugin = projector->synthFor (channel))
#include <stdexcept>
    {
#include <stdexcept>
        if (headless || synthPlugin->windowState == nullptr)
#include <stdexcept>
            return false;
#include <stdexcept>

#include <stdexcept>
        synthPlugin->windowState->showWindowExplicitly();
#include <stdexcept>
        return true;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    auto* plugin = projector->instrumentFor (channel);
#include <stdexcept>

#include <stdexcept>
    if (headless || plugin_host::instanceOf (plugin) == nullptr)
#include <stdexcept>
        return false;
#include <stdexcept>

#include <stdexcept>
    plugin->windowState->showWindowExplicitly();
#include <stdexcept>
    return true;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
bool AppController::showInsertEditor (const juce::String& track, const juce::String& insert)
#include <stdexcept>
{
#include <stdexcept>
    auto* plugin = projector->insertPlugin (track, insert);
#include <stdexcept>

#include <stdexcept>
    if (headless || plugin == nullptr || plugin->windowState == nullptr)
#include <stdexcept>
        return false;
#include <stdexcept>

#include <stdexcept>
    plugin->windowState->showWindowExplicitly();
#include <stdexcept>
    return true;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::pluginStateTouched()
#include <stdexcept>
{
#include <stdexcept>
    pluginsTouched = true;
#include <stdexcept>
    model.dirty = true;
#include <stdexcept>
    saveQueue->touch();   // idem: um Ctrl+S na fila não pode apagar esta marca
#include <stdexcept>
    dirtyPlugins.markAll();   // o comando não diz qual plugin: na dúvida, todos
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::pluginWindowClosed()
#include <stdexcept>
{
#include <stdexcept>
    // a janela aberta durante o salvar continuou aceitando ajustes; o salvar zerou o pluginsTouched e, ao fechar, a
#include <stdexcept>
    // janela já não conta como aberta: sem isto a leitura do fechar mudava o estado sem asterisco e sair não perguntava
#include <stdexcept>
    pluginsTouched = true;
#include <stdexcept>
    capturePluginStates();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
double AppController::fileDurationSeconds (const juce::File& file) const
#include <stdexcept>
{
#include <stdexcept>
    std::unique_ptr<juce::AudioFormatReader> reader (const_cast<te::Engine&> (engine).getAudioFileFormatManager()
#include <stdexcept>
                                                       .readFormatManager.createReaderFor (file));
#include <stdexcept>
    return reader != nullptr && reader->sampleRate > 0.0 ? (double) reader->lengthInSamples / reader->sampleRate : 0.0;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::previewNote (const juce::String& channel, int key, int velocity)
#include <stdexcept>
{
#include <stdexcept>
    auto* track = projector->trackFor (channel);
#include <stdexcept>

#include <stdexcept>
    if (track == nullptr || headless)
#include <stdexcept>
        return;
#include <stdexcept>

#include <stdexcept>
    const auto note = juce::jlimit (0, 127, key);
#include <stdexcept>
    track->injectLiveMidiMessage (juce::MidiMessage::noteOn (1, note, (juce::uint8) juce::jlimit (1, 127, velocity)),
#include <stdexcept>
                                  te::createUniqueMPESourceID());
#include <stdexcept>

#include <stdexcept>
    // a prévia dura um quarto de segundo; a referência à trilha garante que ela ainda existe
#include <stdexcept>
    te::AudioTrack::Ptr keep (track);
#include <stdexcept>
    juce::Timer::callAfterDelay (250, [keep, note]
#include <stdexcept>
    {
#include <stdexcept>
        keep->injectLiveMidiMessage (juce::MidiMessage::noteOff (1, note), te::createUniqueMPESourceID());
#include <stdexcept>
    });
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>

#include <stdexcept>
//==============================================================================
#include <stdexcept>
// Acabamento (entrega 3.4)
#include <stdexcept>
juce::String AppController::projectTitle() const
#include <stdexcept>
{
#include <stdexcept>
    const auto& name = model.get().name;
#include <stdexcept>
    return (name.isEmpty() || name == "Sem título"_t) && model.file != juce::File() ? model.file.getFileNameWithoutExtension() : name;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
//==============================================================================
#include <stdexcept>
// Comparação A/B da mixagem
#include <stdexcept>
void AppController::setAudition (bool bypassInserts, float trimDb)
#include <stdexcept>
{
#include <stdexcept>
    auditionOn = bypassInserts || std::abs (trimDb) > 0.001f;
#include <stdexcept>
    auditionMixer = auditionOn ? model.get().mixer : std::vector<MixerTrack>();
#include <stdexcept>
    projector->setAudition (bypassInserts, trimDb);
#include <stdexcept>
    projector->sync (model.get(), model.projectFolder());
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::setInsertSolo (const juce::String& mixerId, const juce::String& insertId)
#include <stdexcept>
{
#include <stdexcept>
    soloInsertTrack = insertId.isEmpty() ? juce::String() : mixerId;
#include <stdexcept>
    soloInsertId = insertId;
#include <stdexcept>
    projector->setInsertSolo (soloInsertTrack, soloInsertId);
#include <stdexcept>
    projector->sync (model.get(), model.projectFolder());
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::stopAudition()
#include <stdexcept>
{
#include <stdexcept>
    if (auditionOn)
#include <stdexcept>
        setAudition (false, 0.0f);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
bool AppController::renderMix (const Project& p, bool song, juce::AudioBuffer<float>& out, double& sampleRate)
#include <stdexcept>
{
#include <stdexcept>
    capturePluginStates();
#include <stdexcept>
    const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("whynot-check", ".wav", false);
#include <stdexcept>
    bool ok = false;
#include <stdexcept>

#include <stdexcept>
    if (renderToWav (engine, cache, p, model.projectFolder(), song, 1, wav, catalog.get(), 48000.0, 32, RenderAudition {}).wasOk())
#include <stdexcept>
    {
#include <stdexcept>
        juce::AudioFormatManager formats;
#include <stdexcept>
        formats.registerBasicFormats();
#include <stdexcept>

#include <stdexcept>
        if (std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (wav)); reader != nullptr && reader->lengthInSamples > 0)
#include <stdexcept>
        {
#include <stdexcept>
            out.setSize (2, (int) reader->lengthInSamples);
#include <stdexcept>
            reader->read (&out, 0, out.getNumSamples(), 0, true, true);   // mono vira os dois lados
#include <stdexcept>
            sampleRate = reader->sampleRate;
#include <stdexcept>
            ok = true;
#include <stdexcept>
        }
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    wav.deleteFile();
#include <stdexcept>
    return ok;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
float AppController::renderLoudness (const Project& p, bool song, bool bypassInserts, float trimDb)
#include <stdexcept>
{
#include <stdexcept>
    capturePluginStates();
#include <stdexcept>
    const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("whynot-ab", ".wav", false);
#include <stdexcept>
    const RenderAudition audition { bypassInserts, trimDb };
#include <stdexcept>
    float lufs = dsp::LoudnessMeter::silence;
#include <stdexcept>

#include <stdexcept>
    if (renderToWav (engine, cache, p, model.projectFolder(), song, 1, wav, catalog.get(), 48000.0, 32, audition).wasOk())
#include <stdexcept>
    {
#include <stdexcept>
        juce::AudioFormatManager formats;
#include <stdexcept>
        formats.registerBasicFormats();
#include <stdexcept>

#include <stdexcept>
        if (std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (wav)); reader != nullptr && reader->lengthInSamples > 0)
#include <stdexcept>
        {
#include <stdexcept>
            juce::AudioBuffer<float> buffer ((int) reader->numChannels, (int) reader->lengthInSamples);
#include <stdexcept>
            reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
#include <stdexcept>
            dsp::LoudnessMeter meter;
#include <stdexcept>
            meter.prepare (reader->sampleRate);
#include <stdexcept>
            meter.process (buffer.getReadPointer (0), buffer.getReadPointer (buffer.getNumChannels() > 1 ? 1 : 0), buffer.getNumSamples());
#include <stdexcept>
            lufs = meter.integrated();
#include <stdexcept>
        }
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    wav.deleteFile();
#include <stdexcept>
    return lufs;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
namespace
#include <stdexcept>
{
#include <stdexcept>
    /** Relê o render (float), limita a `ceilingDb` de pico real e, se precisou, regrava em 24 bits.
#include <stdexcept>
        O MP3 cria picos entre as amostras ao decodificar: -1 dBTP deixa folga para eles. */
#include <stdexcept>
    juce::Result limitWavFile (const juce::File& wav, float ceilingDb, float& reductionDb)
#include <stdexcept>
    {
#include <stdexcept>
        reductionDb = 0.0f;
#include <stdexcept>
        juce::AudioBuffer<float> buffer;
#include <stdexcept>
        double rate = 0.0;
#include <stdexcept>

#include <stdexcept>
        {
#include <stdexcept>
            juce::AudioFormatManager formats;
#include <stdexcept>
            formats.registerBasicFormats();
#include <stdexcept>
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (wav));
#include <stdexcept>

#include <stdexcept>
            if (reader == nullptr || reader->lengthInSamples <= 0)
#include <stdexcept>
                return juce::Result::fail ("Não consegui reler o render para o MP3."_t);
#include <stdexcept>

#include <stdexcept>
            rate = reader->sampleRate;
#include <stdexcept>
            buffer.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
#include <stdexcept>
            reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        reductionDb = dsp::limitTruePeakOffline (buffer.getArrayOfWritePointers(), buffer.getNumChannels(),
#include <stdexcept>
                                                 buffer.getNumSamples(), rate, ceilingDb);
#include <stdexcept>

#include <stdexcept>
        if (reductionDb <= 0.0f)
#include <stdexcept>
            return juce::Result::ok();   // nada passou do teto: o render vai como está
#include <stdexcept>

#include <stdexcept>
        wav.deleteFile();
#include <stdexcept>
        std::unique_ptr<juce::OutputStream> stream (wav.createOutputStream().release());
#include <stdexcept>

#include <stdexcept>
        if (stream == nullptr)
#include <stdexcept>
            return juce::Result::fail ("Não consegui gravar o render limitado para o MP3."_t);
#include <stdexcept>

#include <stdexcept>
        juce::WavAudioFormat format;
#include <stdexcept>
        auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}
#include <stdexcept>
                                                          .withSampleRate (rate)
#include <stdexcept>
                                                          .withNumChannels (buffer.getNumChannels())
#include <stdexcept>
                                                          .withBitsPerSample (24));
#include <stdexcept>

#include <stdexcept>
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()))
#include <stdexcept>
            return juce::Result::fail ("Não consegui gravar o render limitado para o MP3."_t);
#include <stdexcept>

#include <stdexcept>
        return juce::Result::ok();
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    /** A tag do produtor somada ao render: a primeira em `firstSeconds` e as outras a cada `everySeconds`, sem passar
#include <stdexcept>
        do fim da música. Serve ao MP3 de divulgação do pacote (bloco 2, 23/10) e à tag do projeto (item 31, 07/12).
#include <stdexcept>
        Regrava o WAV do render em float. Thread de trabalho. */
#include <stdexcept>
    juce::Result mixProducerTag (const juce::File& wav, const juce::File& tagFile, double firstSeconds, double everySeconds, float gainDb,
#include <stdexcept>
                                 juce::AudioFormatManager& formats)
#include <stdexcept>
    {
#include <stdexcept>
        juce::AudioBuffer<float> song;
#include <stdexcept>
        double rate = 0.0;
#include <stdexcept>

#include <stdexcept>
        {
#include <stdexcept>
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (wav));
#include <stdexcept>

#include <stdexcept>
            if (reader == nullptr || reader->lengthInSamples <= 0)
#include <stdexcept>
                return juce::Result::fail ("Não consegui reler o render para pôr a tag."_t);
#include <stdexcept>

#include <stdexcept>
            rate = reader->sampleRate;
#include <stdexcept>
            song.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
#include <stdexcept>
            reader->read (&song, 0, song.getNumSamples(), 0, true, true);
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        std::unique_ptr<juce::AudioFormatReader> tagReader (formats.createReaderFor (tagFile));
#include <stdexcept>

#include <stdexcept>
        if (tagReader == nullptr || tagReader->lengthInSamples <= 0)
#include <stdexcept>
            return juce::Result::fail ("Não consegui ler a tag do produtor: "_t + tagFile.getFileName() + ". Use um WAV ou MP3."_t);
#include <stdexcept>

#include <stdexcept>
        if (tagReader->lengthInSamples > (juce::int64) (tagReader->sampleRate * 30.0))
#include <stdexcept>
            return juce::Result::fail ("A tag do produtor passa de 30 s: use só a vinheta curta."_t);
#include <stdexcept>

#include <stdexcept>
        juce::AudioBuffer<float> tag ((int) tagReader->numChannels, (int) tagReader->lengthInSamples);
#include <stdexcept>
        tagReader->read (&tag, 0, tag.getNumSamples(), 0, true, true);
#include <stdexcept>

#include <stdexcept>
        // na taxa do render (a tag pode vir a 48 kHz e o MP3 sai a 44,1)
#include <stdexcept>
        if (std::abs (tagReader->sampleRate - rate) > 0.5)
#include <stdexcept>
        {
#include <stdexcept>
            const double ratio = tagReader->sampleRate / rate;
#include <stdexcept>
            const int length = juce::jmax (1, (int) std::floor (tag.getNumSamples() / ratio));
#include <stdexcept>
            juce::AudioBuffer<float> resampled (tag.getNumChannels(), length);
#include <stdexcept>

#include <stdexcept>
            for (int ch = 0; ch < tag.getNumChannels(); ++ch)
#include <stdexcept>
            {
#include <stdexcept>
                juce::LagrangeInterpolator interpolator;
#include <stdexcept>
                interpolator.process (ratio, tag.getReadPointer (ch), resampled.getWritePointer (ch), length, tag.getNumSamples(), 0);
#include <stdexcept>
            }
#include <stdexcept>

#include <stdexcept>
            tag = std::move (resampled);
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        const float gain = juce::Decibels::decibelsToGain (gainDb);
#include <stdexcept>
        const int every = juce::jmax (1, juce::roundToInt (everySeconds * rate));
#include <stdexcept>
        const int length = tag.getNumSamples();
#include <stdexcept>
        int placed = 0;
#include <stdexcept>

#include <stdexcept>
        for (int at = juce::roundToInt (firstSeconds * rate); at < song.getNumSamples(); at += every)
#include <stdexcept>
        {
#include <stdexcept>
            if (placed > 0 && at + length > song.getNumSamples())
#include <stdexcept>
                break;   // a última não fica cortada no fim (a primeira entra mesmo num beat curto)
#include <stdexcept>

#include <stdexcept>
            const int n = juce::jmin (length, song.getNumSamples() - at);
#include <stdexcept>

#include <stdexcept>
            for (int ch = 0; ch < song.getNumChannels(); ++ch)
#include <stdexcept>
                song.addFrom (ch, at, tag, juce::jmin (ch, tag.getNumChannels() - 1), 0, n, gain);
#include <stdexcept>

#include <stdexcept>
            ++placed;
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        wav.deleteFile();
#include <stdexcept>
        std::unique_ptr<juce::OutputStream> stream (wav.createOutputStream().release());
#include <stdexcept>

#include <stdexcept>
        if (stream == nullptr)
#include <stdexcept>
            return juce::Result::fail ("Não consegui gravar o render com a tag."_t);
#include <stdexcept>

#include <stdexcept>
        juce::WavAudioFormat format;
#include <stdexcept>
        auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}
#include <stdexcept>
                                                          .withSampleRate (rate)
#include <stdexcept>
                                                          .withNumChannels (song.getNumChannels())
#include <stdexcept>
                                                          .withBitsPerSample (32));
#include <stdexcept>

#include <stdexcept>
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (song, 0, song.getNumSamples()))
#include <stdexcept>
            return juce::Result::fail ("Não consegui gravar o render com a tag."_t);
#include <stdexcept>

#include <stdexcept>
        return juce::Result::ok();
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    /** A tag do projeto (item 31, 07/12) para a exportação de MP3: o arquivo e o intervalo de N compassos em segundos.
#include <stdexcept>
        file = File() quando a tag está desligada. Ligada e sem o arquivo, falha: o beat não sai sem a proteção. */
#include <stdexcept>
    struct ProjectTag { juce::File file; double everySeconds = 0.0; float gainDb = 0.0f; };
#include <stdexcept>

#include <stdexcept>
    juce::Result projectTagFor (const Project& p, const juce::File& projectFolder, ProjectTag& out)
#include <stdexcept>
    {
#include <stdexcept>
        out = {};
#include <stdexcept>
        const auto& t = p.producerTag;
#include <stdexcept>

#include <stdexcept>
        if (! t.on || t.path.isEmpty())
#include <stdexcept>
            return juce::Result::ok();
#include <stdexcept>

#include <stdexcept>
        out.file = juce::File::isAbsolutePath (t.path) ? juce::File (t.path) : projectFolder.getChildFile (t.path);
#include <stdexcept>

#include <stdexcept>
        if (! out.file.existsAsFile())
#include <stdexcept>
            return juce::Result::fail ("A tag do produtor ligada no projeto não está mais lá: "_t + t.path
#include <stdexcept>
                                       + ". Escolha outra na aba MP3 do Exportar, ou desligue a tag."_t);
#include <stdexcept>

#include <stdexcept>
        // shortcut: o compasso sai do BPM e da fórmula fixos do projeto; com automação de andamento, trocar por ticks->segundos
#include <stdexcept>
        const double barSeconds = juce::jmax (1, p.timeSigNum) * (4.0 / juce::jmax (1, p.timeSigDen)) * 60.0 / juce::jmax (1.0, p.bpm);
#include <stdexcept>
        out.everySeconds = juce::jlimit (1, 64, t.everyBars) * barSeconds;
#include <stdexcept>
        out.gainDb = t.gainDb;
#include <stdexcept>
        return juce::Result::ok();
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    /** O zip do pacote: os arquivos desta exportação, com o nome da pasta na frente dos caminhos. Grava num arquivo
#include <stdexcept>
        de lado e troca no fim, para um zip pela metade nunca ficar com o nome certo. Thread de trabalho.
#include <stdexcept>
        (21/12, leva 44) Só os desta vez: a pasta inteira levava os de antes (os stems de quando eles foram pedidos, o
#include <stdexcept>
        de uma trilha renomeada, o MP3 sem tag de quando não havia tag). */
#include <stdexcept>
    juce::Result zipFolder (const juce::File& folder, const juce::StringArray& files, const juce::File& zip)
#include <stdexcept>
    {
#include <stdexcept>
        juce::ZipFile::Builder builder;
#include <stdexcept>
        int count = 0;
#include <stdexcept>

#include <stdexcept>
        for (const auto& path : files)
#include <stdexcept>
        {
#include <stdexcept>
            const juce::File file (path);
#include <stdexcept>

#include <stdexcept>
            if (! file.existsAsFile() || ! file.isAChildOf (folder))
#include <stdexcept>
                continue;
#include <stdexcept>

#include <stdexcept>
            const auto relative = file.getRelativePathFrom (folder).replaceCharacter ('\\', '/');
#include <stdexcept>
            builder.addFile (file, 6, folder.getFileName() + "/" + relative);
#include <stdexcept>
            ++count;
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        if (count == 0)
#include <stdexcept>
            return juce::Result::fail ("A pasta do pacote ficou vazia: nada para o zip."_t);
#include <stdexcept>

#include <stdexcept>
        const auto temp = zip.getSiblingFile (zip.getFileNameWithoutExtension() + ".zip-parcial");
#include <stdexcept>
        temp.deleteFile();
#include <stdexcept>

#include <stdexcept>
        {
#include <stdexcept>
            juce::FileOutputStream out (temp);
#include <stdexcept>

#include <stdexcept>
            if (! out.openedOk() || ! builder.writeToStream (out, nullptr))
#include <stdexcept>
                return juce::Result::fail ("Não consegui gravar o zip em "_t + zip.getParentDirectory().getFullPathName());
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        zip.deleteFile();
#include <stdexcept>
        return temp.moveFileTo (zip) ? juce::Result::ok() : juce::Result::fail ("Não consegui gravar o zip: "_t + zip.getFileName());
#include <stdexcept>
    }
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Result AppController::exportFlac (const juce::File& file, int loops, bool song, double sampleRate, int bitDepth)
#include <stdexcept>
{
#include <stdexcept>
    stopAudition();
#include <stdexcept>

#include <stdexcept>
    // o FLAC só é gravado depois do render inteiro: o destino é conferido antes, para não esperar à toa
#include <stdexcept>
    if (auto writable = checkWritableTarget (file, true); writable.failed())
#include <stdexcept>
        return writable;
#include <stdexcept>

#include <stdexcept>
    capturePluginStates();
#include <stdexcept>
    exportWarning = {};
#include <stdexcept>
    const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("whynot-flac", ".wav", false);
#include <stdexcept>
    auto result = renderToWav (engine, cache, model.get(), model.projectFolder(), song, loops, wav, catalog.get(),
#include <stdexcept>
                               directExport (song, sampleRate, bitDepth), exportWarning);
#include <stdexcept>

#include <stdexcept>
    if (result.wasOk())
#include <stdexcept>
        result = wavToFlac (wav, file, engine.getAudioFileFormatManager().readFormatManager);
#include <stdexcept>

#include <stdexcept>
    wav.deleteFile();
#include <stdexcept>
    return result;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Result AppController::exportOgg (const juce::File& file, int loops, bool song, double sampleRate, int quality)
#include <stdexcept>
{
#include <stdexcept>
    stopAudition();
#include <stdexcept>

#include <stdexcept>
    if (auto writable = checkWritableTarget (file, true); writable.failed())
#include <stdexcept>
        return writable;
#include <stdexcept>

#include <stdexcept>
    capturePluginStates();
#include <stdexcept>
    // 32 float no WAV do meio: o Vorbis codifica em float, sem dither nem corte no caminho
#include <stdexcept>
    const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("whynot-ogg", ".wav", false);
#include <stdexcept>
    auto settings = directExport (song, sampleRate, 32);
#include <stdexcept>
    settings.warnClip = true;   // o player corta o OGG acima de 0 dB
#include <stdexcept>
    exportWarning = {};
#include <stdexcept>
    auto result = renderToWav (engine, cache, model.get(), model.projectFolder(), song, loops, wav, catalog.get(), settings, exportWarning);
#include <stdexcept>

#include <stdexcept>
    if (result.wasOk())
#include <stdexcept>
        result = wavToOgg (wav, file, quality, engine.getAudioFileFormatManager().readFormatManager);
#include <stdexcept>

#include <stdexcept>
    wav.deleteFile();
#include <stdexcept>
    return result;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Result AppController::exportMp3 (const juce::File& file, int loops, bool song, int bitrateKbps, bool vbr)
#include <stdexcept>
{
#include <stdexcept>
    stopAudition();
#include <stdexcept>

#include <stdexcept>
    if (! mp3EncoderAvailable())
#include <stdexcept>
        return encodeMp3 ({}, {}, {});   // devolve a explicação de por que não há MP3 neste build
#include <stdexcept>

#include <stdexcept>
    // o MP3 só é gravado depois do render inteiro: o destino é conferido antes, para não esperar à toa
#include <stdexcept>
    if (auto writable = checkWritableTarget (file, true); writable.failed())
#include <stdexcept>
        return writable;
#include <stdexcept>

#include <stdexcept>
    // O MP3 sai a 44,1 kHz, a taxa que todo player aceita: render nessa taxa e codificação com o LAME.
#include <stdexcept>
    capturePluginStates();
#include <stdexcept>
    const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory)
#include <stdexcept>
                         .getNonexistentChildFile ("whynot-mp3", ".wav", false);
#include <stdexcept>
    ProjectTag tag;
#include <stdexcept>

#include <stdexcept>
    if (auto tagged = projectTagFor (model.get(), model.projectFolder(), tag); tagged.failed())
#include <stdexcept>
        return tagged;
#include <stdexcept>

#include <stdexcept>
    // Render em float (32 bits): nada é cortado em 0 dBFS antes do limitador de pico real.
#include <stdexcept>
    exportWarning = {};   // o MP3 passa pelo limitador: sem aviso de clipe
#include <stdexcept>
    auto result = renderToWav (engine, cache, model.get(), model.projectFolder(), song, loops, wav, catalog.get(),
#include <stdexcept>
                               directExport (song, 44100.0, 32), exportWarning);
#include <stdexcept>
    float limitedDb = 0.0f;
#include <stdexcept>

#include <stdexcept>
    if (result.wasOk() && tag.file != juce::File())   // tag do projeto (item 31): no começo e a cada N compassos
#include <stdexcept>
        result = mixProducerTag (wav, tag.file, 0.0, tag.everySeconds, tag.gainDb, engine.getAudioFileFormatManager().readFormatManager);
#include <stdexcept>

#include <stdexcept>
    if (result.wasOk())
#include <stdexcept>
        result = limitWavFile (wav, -1.0f, limitedDb);
#include <stdexcept>

#include <stdexcept>
    if (result.wasOk())
#include <stdexcept>
    {
#include <stdexcept>
        Mp3Settings settings;
#include <stdexcept>
        settings.bitrateKbps = bitrateKbps;
#include <stdexcept>
        settings.vbr = vbr;
#include <stdexcept>
        settings.title = projectTitle();
#include <stdexcept>
        result = encodeMp3 (wav, file, settings);
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    wav.deleteFile();
#include <stdexcept>
    return result;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
namespace
#include <stdexcept>
{
#include <stdexcept>
    // Trilhas pelas quais o som de `id` passa até o master (só saídas, sem envios).
#include <stdexcept>
    juce::StringArray outputPath (const Project& p, juce::String id)
#include <stdexcept>
    {
#include <stdexcept>
        juce::StringArray path;
#include <stdexcept>

#include <stdexcept>
        for (int guard = 0; guard < 256 && id != masterTrackId && ! path.contains (id); ++guard)
#include <stdexcept>
        {
#include <stdexcept>
            path.add (id);
#include <stdexcept>
            auto* m = p.findMixer (id);
#include <stdexcept>

#include <stdexcept>
            if (m == nullptr)
#include <stdexcept>
                break;
#include <stdexcept>

#include <stdexcept>
            id = p.resolveOutput (m->output);
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        return path;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    // O canal toca alguma coisa: notas ou passos em algum padrão, ou (áudio) um clipe na playlist.
#include <stdexcept>
    bool channelPlays (const Project& p, const Channel& c)
#include <stdexcept>
    {
#include <stdexcept>
        if (c.isAudio())
#include <stdexcept>
            return std::any_of (p.playlistItems.begin(), p.playlistItems.end(),
#include <stdexcept>
                                [&c] (const PlaylistItem& i) { return i.kind == "audio" && i.ref == c.id; });
#include <stdexcept>

#include <stdexcept>
        for (auto& pattern : p.patterns)
#include <stdexcept>
            if (! Projector::notesFor (p, pattern, c, pattern.lengthTicks() * Projector::chanceLoops).empty())
#include <stdexcept>
                return true;
#include <stdexcept>

#include <stdexcept>
        return false;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    bool receivesSound (const Project& p, const juce::String& mixerId)
#include <stdexcept>
    {
#include <stdexcept>
        for (auto& c : p.channels)
#include <stdexcept>
        {
#include <stdexcept>
            if (c.mute || ! channelPlays (p, c))
#include <stdexcept>
                continue;
#include <stdexcept>

#include <stdexcept>
            const auto out = p.resolveOutput (c.output);
#include <stdexcept>

#include <stdexcept>
            if (out == mixerId || p.reaches (out, mixerId, false))
#include <stdexcept>
                return true;
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        return false;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    /** O projeto como ele soa só pela saída da trilha `stem` (como os stems do FL):
#include <stdexcept>
        - ela em solo, com o que entra nela pela saída de outras trilhas;
#include <stdexcept>
        - quem só chega nela por envio (a voz no bus de reverb) toca, mas a saída direta vai para
#include <stdexcept>
          uma trilha muda: fica só o envio;
#include <stdexcept>
        - os buses que recebem envio dela ficam mudos: o reverb dela sai no stem do bus.
#include <stdexcept>
        Assim a soma dos stems de trilhas paralelas dá a mixagem. */
#include <stdexcept>
    Project stemProject (const Project& p, const juce::String& stem, bool masterChain)
#include <stdexcept>
    {
#include <stdexcept>
        Project copy = p;
#include <stdexcept>

#include <stdexcept>
        // Sem a cadeia do master (padrão): quem recebe os stems faz o próprio master, e cada stem não
#include <stdexcept>
        // empurra o compressor e o limitador do master sozinho. O volume e o pan do master continuam.
#include <stdexcept>
        if (! masterChain)
#include <stdexcept>
            for (auto& m : copy.mixer)
#include <stdexcept>
                if (m.isMaster())
#include <stdexcept>
                    for (auto& ins : m.inserts)
#include <stdexcept>
                        ins.bypass = true;
#include <stdexcept>

#include <stdexcept>
        MixerTrack sink;
#include <stdexcept>
        sink.id = "mx_stem_mudo";
#include <stdexcept>
        sink.name = "(stem: mudo)";
#include <stdexcept>
        sink.volumeDb = -100.0f;   // silêncio
#include <stdexcept>
        bool needsSink = false;
#include <stdexcept>
        const auto stemPath = outputPath (p, stem);
#include <stdexcept>

#include <stdexcept>
        for (auto& m : copy.mixer)
#include <stdexcept>
            m.solo = m.id == stem;
#include <stdexcept>

#include <stdexcept>
        for (auto& m : copy.mixer)
#include <stdexcept>
        {
#include <stdexcept>
            if (m.isMaster() || stemPath.contains (m.id))
#include <stdexcept>
                continue;
#include <stdexcept>

#include <stdexcept>
            if (! p.reaches (m.id, stem, false))
#include <stdexcept>
            {
#include <stdexcept>
                // Não alimenta o stem (o bus que só recebe envio dele, por exemplo). Quem só dispara um
#include <stdexcept>
                // sidechain de algo do stem (o kick no compressor do 808) não fica mudo aqui: o solo do
#include <stdexcept>
                // Projector o deixa processando com a saída muda, e o stem tem o mesmo abaixar da mixagem.
#include <stdexcept>
                if (! p.reaches (m.id, stem, true))
#include <stdexcept>
                    m.mute = true;
#include <stdexcept>
            }
#include <stdexcept>
            else if (! outputPath (p, m.id).contains (stem))
#include <stdexcept>
            {
#include <stdexcept>
                // (31/12, leva 41) a saída vai para quem manda para o stem (o kick no grupo que envia ao reverb): fica,
#include <stdexcept>
                // e o grupo leva o som até o envio. Antes ia para a muda, e o reverb do grupo não saía em stem nenhum.
#include <stdexcept>
                if (p.reaches (p.resolveOutput (m.output), stem, false))
#include <stdexcept>
                    continue;
#include <stdexcept>

#include <stdexcept>
                m.output = sink.id;   // chega só por envio
#include <stdexcept>
                m.solo = true;
#include <stdexcept>
                needsSink = true;
#include <stdexcept>
            }
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        if (needsSink)
#include <stdexcept>
        {
#include <stdexcept>
            auto master = std::find_if (copy.mixer.begin(), copy.mixer.end(), [] (const MixerTrack& m) { return m.isMaster(); });
#include <stdexcept>
            copy.mixer.insert (master, sink);
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        return copy;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    juce::var errorVar (const juce::String& text)
#include <stdexcept>
    {
#include <stdexcept>
        auto o = new juce::DynamicObject();
#include <stdexcept>
        o->setProperty ("error", text);
#include <stdexcept>
        return juce::var (o);
#include <stdexcept>
    }
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
Project AppController::soloTrackProject (const Project& p, const juce::String& mixerId, bool masterChain) const
#include <stdexcept>
{
#include <stdexcept>
    return stemProject (p, mixerId, masterChain);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
// a tag do produtor (exportar para vender, bloco 2): o caminho num arquivo de texto na pasta de dados, fora do projeto
#include <stdexcept>
juce::File AppController::producerTag() const
#include <stdexcept>
{
#include <stdexcept>
    const auto path = dataFolder.getChildFile ("tag-do-produtor.txt").loadFileAsString().trim();
#include <stdexcept>
    return path.isNotEmpty() && juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::setProducerTag (const juce::File& file)
#include <stdexcept>
{
#include <stdexcept>
    const auto store = dataFolder.getChildFile ("tag-do-produtor.txt");
#include <stdexcept>

#include <stdexcept>
    if (file == juce::File())
#include <stdexcept>
        store.deleteFile();
#include <stdexcept>
    else
#include <stdexcept>
        writeTextFile (store, file.getFullPathName());   // (31/12) troca calada com o arquivo aberto
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::StringArray AppController::defaultStemTracks() const
#include <stdexcept>
{
#include <stdexcept>
    juce::StringArray ids;
#include <stdexcept>

#include <stdexcept>
    for (auto& m : model.get().mixer)
#include <stdexcept>
        if (! m.isMaster() && ! m.mute && receivesSound (model.get(), m.id))
#include <stdexcept>
            ids.add (m.id);
#include <stdexcept>

#include <stdexcept>
    return ids;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::var AppController::exportStems (const juce::File& folder, int loops, bool song, const juce::StringArray& requested, bool masterChain)
#include <stdexcept>
{
#include <stdexcept>
    stopAudition();
#include <stdexcept>

#include <stdexcept>
    capturePluginStates();
#include <stdexcept>
    const auto& p = model.get();
#include <stdexcept>
    const auto ids = requested.isEmpty() ? defaultStemTracks() : requested;
#include <stdexcept>

#include <stdexcept>
    if (ids.isEmpty())
#include <stdexcept>
        return errorVar ("Nenhuma trilha do mixer recebe som para virar stem."_t);
#include <stdexcept>

#include <stdexcept>
    if (! folder.createDirectory())
#include <stdexcept>
        return errorVar ("Não consegui criar a pasta "_t + folder.getFullPathName());
#include <stdexcept>

#include <stdexcept>
    juce::Array<juce::var> files;
#include <stdexcept>
    juce::String stemWarning;
#include <stdexcept>
    juce::StringArray usedNames;
#include <stdexcept>

#include <stdexcept>
    for (auto& id : ids)
#include <stdexcept>
    {
#include <stdexcept>
        const auto* track = p.findMixer (id);
#include <stdexcept>

#include <stdexcept>
        if (track == nullptr || track->isMaster())
#include <stdexcept>
            continue;
#include <stdexcept>

#include <stdexcept>
        const auto name = uniqueFileName (projectTitle() + " - " + track->name, usedNames);
#include <stdexcept>

#include <stdexcept>
        usedNames.add (name);
#include <stdexcept>
        const auto out = folder.getChildFile (name + ".wav");
#include <stdexcept>
        auto settings = directExport (song, 48000.0, 24);
#include <stdexcept>
        settings.trimTail = false;   // os stems com a mesma cauda: todos do mesmo tamanho, alinhados
#include <stdexcept>
        juce::String warning;
#include <stdexcept>
        const auto result = renderToWav (engine, cache, stemProject (p, id, masterChain), model.projectFolder(), song, loops, out,
#include <stdexcept>
                                         catalog.get(), settings, warning);
#include <stdexcept>

#include <stdexcept>
        if (warning.isNotEmpty() && stemWarning.isEmpty())
#include <stdexcept>
            stemWarning = track->name + ": " + warning;
#include <stdexcept>

#include <stdexcept>
        if (result.failed())
#include <stdexcept>
            return errorVar (track->name + ": " + result.getErrorMessage());
#include <stdexcept>

#include <stdexcept>
        auto f = new juce::DynamicObject();
#include <stdexcept>
        f->setProperty ("track", track->id);
#include <stdexcept>
        f->setProperty ("name", track->name);
#include <stdexcept>
        f->setProperty ("path", out.getFullPathName());
#include <stdexcept>
        files.add (juce::var (f));
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    auto o = new juce::DynamicObject();
#include <stdexcept>
    o->setProperty ("folder", folder.getFullPathName());
#include <stdexcept>
    o->setProperty ("files", files);
#include <stdexcept>

#include <stdexcept>
    if (stemWarning.isNotEmpty())
#include <stdexcept>
        o->setProperty ("warning", stemWarning);
#include <stdexcept>

#include <stdexcept>
    return juce::var (o);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
bool AppController::isExportingInBackground() const
#include <stdexcept>
{
#include <stdexcept>
    return exportRunner != nullptr && exportRunner->isRunning();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::var AppController::backgroundExportStatus() const
#include <stdexcept>
{
#include <stdexcept>
    if (exportRunner == nullptr)
#include <stdexcept>
    {
#include <stdexcept>
        auto o = new juce::DynamicObject();
#include <stdexcept>
        o->setProperty ("running", false);
#include <stdexcept>
        o->setProperty ("finished", false);
#include <stdexcept>
        return juce::var (o);
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    return exportRunner->status();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::cancelBackgroundExport()
#include <stdexcept>
{
#include <stdexcept>
    if (exportRunner != nullptr)
#include <stdexcept>
        exportRunner->cancel();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Result AppController::startBackgroundExport (const BackgroundExport& request)
#include <stdexcept>
{
#include <stdexcept>
    if (isExportingInBackground())
#include <stdexcept>
        return juce::Result::fail ("Já tem uma exportação em andamento."_t);
#include <stdexcept>

#include <stdexcept>
    if (request.target == juce::File())
#include <stdexcept>
        return juce::Result::fail (request.kind == "stems" ? "Escolha a pasta dos stems."_t : "Escolha onde salvar o arquivo."_t);
#include <stdexcept>

#include <stdexcept>
    stopAudition();
#include <stdexcept>

#include <stdexcept>
    // O que sai é o projeto deste instante: mudar o projeto durante a exportação não muda o arquivo.
#include <stdexcept>
    capturePluginStates();
#include <stdexcept>
    const Project snapshot = model.get();
#include <stdexcept>
    const auto folder = model.projectFolder();
#include <stdexcept>
    const auto loops = juce::jlimit (1, 64, request.loops);
#include <stdexcept>
    const bool song = request.song;
#include <stdexcept>
    std::vector<ExportRunner::Step> steps;
#include <stdexcept>

#include <stdexcept>
    // só um trecho (a seleção da régua): vale para a música inteira, no tempo do projeto
#include <stdexcept>
    RenderJob::Settings range;
#include <stdexcept>

#include <stdexcept>
    if (request.toTicks > request.fromTicks)
#include <stdexcept>
    {
#include <stdexcept>
        if (! song)
#include <stdexcept>
            return juce::Result::fail ("Exportar um trecho vale só para a música inteira (SONG)."_t);
#include <stdexcept>

#include <stdexcept>
        range.fromTicks = request.fromTicks;
#include <stdexcept>
        range.toTicks = request.toTicks;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    // a música inteira vai até o som acabar (até 10 s além do último bloco); o padrão e o trecho, no tamanho exato
#include <stdexcept>
    if (song && ! (request.toTicks > request.fromTicks))
#include <stdexcept>
        range.tailSeconds = 10.0;
#include <stdexcept>

#include <stdexcept>
    std::function<void()> cleanup;
#include <stdexcept>

#include <stdexcept>
    if (request.kind == "wav")
#include <stdexcept>
    {
#include <stdexcept>
        const auto out = request.target.withFileExtension ("wav");
#include <stdexcept>
        RenderJob::Settings rs = range;
#include <stdexcept>
        rs.sampleRate = request.sampleRate;
#include <stdexcept>
        rs.bitDepth = request.bitDepth;
#include <stdexcept>
        steps.push_back ({ "Exportando WAV"_t,
#include <stdexcept>
                           [this, snapshot, folder, loops, song, out, rs] (juce::Result& error)
#include <stdexcept>
                           { return RenderJob::prepare (engine, cache, snapshot, folder, song, loops, out, catalog.get(), rs, error); },
#include <stdexcept>
                           {}, out.getFullPathName() });
#include <stdexcept>
    }
#include <stdexcept>
    else if (request.kind == "flac")
#include <stdexcept>
    {
#include <stdexcept>
        // como no WAV, na taxa e nos bits pedidos, num WAV temporário; depois a conversão sem perda
#include <stdexcept>
        const auto out = request.target.withFileExtension ("flac");
#include <stdexcept>

#include <stdexcept>
        if (auto writable = checkWritableTarget (out, true); writable.failed())
#include <stdexcept>
            return writable;
#include <stdexcept>

#include <stdexcept>
        const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("whynot-flac", ".wav", false);
#include <stdexcept>
        auto* readers = &engine.getAudioFileFormatManager().readFormatManager;
#include <stdexcept>
        RenderJob::Settings rs = range;
#include <stdexcept>
        rs.sampleRate = request.sampleRate;
#include <stdexcept>
        rs.bitDepth = request.bitDepth;
#include <stdexcept>
        steps.push_back ({ "Exportando FLAC"_t,
#include <stdexcept>
                           [this, snapshot, folder, loops, song, wav, rs] (juce::Result& error)
#include <stdexcept>
                           { return RenderJob::prepare (engine, cache, snapshot, folder, song, loops, wav, catalog.get(), rs, error); },
#include <stdexcept>
                           [wav, out, readers] (const std::function<bool()>& shouldStop)
#include <stdexcept>
                           {
#include <stdexcept>
                               const auto result = wavToFlac (wav, out, *readers, shouldStop);
#include <stdexcept>
                               wav.deleteFile();
#include <stdexcept>
                               return result;
#include <stdexcept>
                           },
#include <stdexcept>
                           out.getFullPathName() });
#include <stdexcept>
        cleanup = [wav] { wav.deleteFile(); };
#include <stdexcept>
    }
#include <stdexcept>
    else if (request.kind == "ogg")
#include <stdexcept>
    {
#include <stdexcept>
        // como no FLAC, mas o WAV do meio em 32 float e a conversão com perda, na qualidade pedida
#include <stdexcept>
        const auto out = request.target.withFileExtension ("ogg");
#include <stdexcept>

#include <stdexcept>
        if (auto writable = checkWritableTarget (out, true); writable.failed())
#include <stdexcept>
            return writable;
#include <stdexcept>

#include <stdexcept>
        const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("whynot-ogg", ".wav", false);
#include <stdexcept>
        auto* readers = &engine.getAudioFileFormatManager().readFormatManager;
#include <stdexcept>
        const int quality = request.oggQuality;
#include <stdexcept>
        RenderJob::Settings rs = range;
#include <stdexcept>
        rs.sampleRate = request.sampleRate;
#include <stdexcept>
        rs.bitDepth = 32;
#include <stdexcept>
        rs.warnClip = true;   // (30/12) o OGG estourado avisa, como o WAV e o FLAC
#include <stdexcept>
        steps.push_back ({ "Exportando OGG"_t,
#include <stdexcept>
                           [this, snapshot, folder, loops, song, wav, rs] (juce::Result& error)
#include <stdexcept>
                           { return RenderJob::prepare (engine, cache, snapshot, folder, song, loops, wav, catalog.get(), rs, error); },
#include <stdexcept>
                           [wav, out, readers, quality] (const std::function<bool()>& shouldStop)
#include <stdexcept>
                           {
#include <stdexcept>
                               const auto result = wavToOgg (wav, out, quality, *readers, shouldStop);
#include <stdexcept>
                               wav.deleteFile();
#include <stdexcept>
                               return result;
#include <stdexcept>
                           },
#include <stdexcept>
                           out.getFullPathName() });
#include <stdexcept>
        cleanup = [wav] { wav.deleteFile(); };
#include <stdexcept>
    }
#include <stdexcept>
    else if (request.kind == "mp3")
#include <stdexcept>
    {
#include <stdexcept>
        if (! mp3EncoderAvailable())
#include <stdexcept>
            return encodeMp3 ({}, {}, {});   // devolve a explicação de por que não há MP3 neste build
#include <stdexcept>

#include <stdexcept>
        const auto out = request.target.withFileExtension ("mp3");
#include <stdexcept>

#include <stdexcept>
        // o MP3 só é gravado depois do render inteiro: o destino é conferido antes, para não esperar à toa
#include <stdexcept>
        if (auto writable = checkWritableTarget (out, true); writable.failed())
#include <stdexcept>
            return writable;
#include <stdexcept>

#include <stdexcept>
        const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("whynot-mp3", ".wav", false);
#include <stdexcept>
        Mp3Settings settings;
#include <stdexcept>
        settings.bitrateKbps = request.bitrateKbps;
#include <stdexcept>
        settings.vbr = request.vbr;
#include <stdexcept>
        settings.title = projectTitle();
#include <stdexcept>
        ProjectTag tag;   // tag do projeto (item 31): no começo e a cada N compassos
#include <stdexcept>

#include <stdexcept>
        if (auto tagged = projectTagFor (snapshot, folder, tag); tagged.failed())
#include <stdexcept>
            return tagged;
#include <stdexcept>

#include <stdexcept>
        auto* readers = &engine.getAudioFileFormatManager().readFormatManager;
#include <stdexcept>

#include <stdexcept>
        // como no exportMp3: render em float a 44,1 kHz, pico real a -1 dBTP e o LAME
#include <stdexcept>
        steps.push_back ({ "Exportando MP3"_t,
#include <stdexcept>
                           [this, snapshot, folder, loops, song, wav, range] (juce::Result& error)
#include <stdexcept>
                           {
#include <stdexcept>
                               RenderJob::Settings rs = range;
#include <stdexcept>
                               rs.sampleRate = 44100.0;
#include <stdexcept>
                               rs.bitDepth = 32;
#include <stdexcept>
                               return RenderJob::prepare (engine, cache, snapshot, folder, song, loops, wav, catalog.get(), rs, error);
#include <stdexcept>
                           },
#include <stdexcept>
                           [wav, out, settings, tag, readers] (const std::function<bool()>& shouldStop)
#include <stdexcept>
                           {
#include <stdexcept>
                               float limitedDb = 0.0f;
#include <stdexcept>
                               auto result = tag.file != juce::File()
#include <stdexcept>
                                                 ? mixProducerTag (wav, tag.file, 0.0, tag.everySeconds, tag.gainDb, *readers)
#include <stdexcept>
                                                 : juce::Result::ok();
#include <stdexcept>

#include <stdexcept>
                               if (result.wasOk())
#include <stdexcept>
                                   result = limitWavFile (wav, -1.0f, limitedDb);
#include <stdexcept>

#include <stdexcept>
                               // Parar durante o LAME para na hora e não deixa o MP3 pela metade
#include <stdexcept>
                               if (result.wasOk())
#include <stdexcept>
                                   result = encodeMp3 (wav, out, settings, shouldStop);
#include <stdexcept>

#include <stdexcept>
                               if (result.failed() && shouldStop())
#include <stdexcept>
                                   out.deleteFile();
#include <stdexcept>

#include <stdexcept>
                               wav.deleteFile();
#include <stdexcept>
                               return result;
#include <stdexcept>
                           },
#include <stdexcept>
                           out.getFullPathName() });
#include <stdexcept>
        cleanup = [wav] { wav.deleteFile(); };
#include <stdexcept>
    }
#include <stdexcept>
    else if (request.kind == "stems")
#include <stdexcept>
    {
#include <stdexcept>
        const auto ids = request.tracks.isEmpty() ? defaultStemTracks() : request.tracks;
#include <stdexcept>

#include <stdexcept>
        if (ids.isEmpty())
#include <stdexcept>
            return juce::Result::fail ("Nenhuma trilha do mixer recebe som para virar stem."_t);
#include <stdexcept>

#include <stdexcept>
        if (! request.target.createDirectory())
#include <stdexcept>
            return juce::Result::fail ("Não consegui criar a pasta "_t + request.target.getFullPathName());
#include <stdexcept>

#include <stdexcept>
        juce::StringArray usedNames;
#include <stdexcept>
        const auto title = projectTitle();
#include <stdexcept>
        const bool masterChain = request.masterChain;
#include <stdexcept>

#include <stdexcept>
        for (auto& id : ids)
#include <stdexcept>
        {
#include <stdexcept>
            const auto* track = snapshot.findMixer (id);
#include <stdexcept>

#include <stdexcept>
            if (track == nullptr || track->isMaster())
#include <stdexcept>
                continue;
#include <stdexcept>

#include <stdexcept>
            // os mesmos nomes do exportStems
#include <stdexcept>
            const auto name = uniqueFileName (title + " - " + track->name, usedNames);
#include <stdexcept>

#include <stdexcept>
            usedNames.add (name);
#include <stdexcept>
            const auto out = request.target.getChildFile (name + ".wav");
#include <stdexcept>
            const auto trackId = id;
#include <stdexcept>
            steps.push_back ({ "Stem: "_t + track->name,
#include <stdexcept>
                               [this, snapshot, folder, loops, song, out, trackId, masterChain, range] (juce::Result& error)
#include <stdexcept>
                               {
#include <stdexcept>
                                   RenderJob::Settings rs = range;
#include <stdexcept>
                                   rs.trimTail = false;   // os stems com a mesma cauda: todos do mesmo tamanho, alinhados
#include <stdexcept>
                                   return RenderJob::prepare (engine, cache, stemProject (snapshot, trackId, masterChain), folder, song, loops,
#include <stdexcept>
                                                              out, catalog.get(), rs, error);
#include <stdexcept>
                               },
#include <stdexcept>
                               {}, out.getFullPathName() });
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        if (steps.empty())
#include <stdexcept>
            return juce::Result::fail ("Nenhuma trilha do mixer recebe som para virar stem."_t);
#include <stdexcept>
    }
#include <stdexcept>
    else if (request.kind == "pack")
#include <stdexcept>
    {
#include <stdexcept>
        // Exportar para vender (bloco 2, 23/10): uma pasta com o nome do beat, o BPM e o tom; dentro, o WAV limpo,
#include <stdexcept>
        // o MP3 com a tag do produtor e os stems; ao lado, o zip de tudo. Sempre a música inteira.
#include <stdexcept>
        if (snapshot.playlistItems.empty())
#include <stdexcept>
            return juce::Result::fail ("Coloque o beat na playlist (SONG): o pacote para vender leva a música inteira."_t);
#include <stdexcept>

#include <stdexcept>
        const auto base = packBaseName (snapshot, projectTitle());
#include <stdexcept>
        const auto pack = request.target.getChildFile (base);
#include <stdexcept>

#include <stdexcept>
        if (! pack.createDirectory())
#include <stdexcept>
            return juce::Result::fail ("Não consegui criar a pasta "_t + pack.getFullPathName());
#include <stdexcept>

#include <stdexcept>
        RenderJob::Settings song44 = range;
#include <stdexcept>
        song44.sampleRate = 44100.0;
#include <stdexcept>
        song44.bitDepth = 24;
#include <stdexcept>

#include <stdexcept>
        if (request.packWav)
#include <stdexcept>
        {
#include <stdexcept>
            const auto out = pack.getChildFile (base + ".wav");
#include <stdexcept>
            steps.push_back ({ "Pacote: o WAV limpo"_t,
#include <stdexcept>
                               [this, snapshot, folder, out, song44] (juce::Result& error)
#include <stdexcept>
                               { return RenderJob::prepare (engine, cache, snapshot, folder, true, 1, out, catalog.get(), song44, error); },
#include <stdexcept>
                               {}, out.getFullPathName() });
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        if (request.packMp3)
#include <stdexcept>
        {
#include <stdexcept>
            if (! mp3EncoderAvailable())
#include <stdexcept>
                return encodeMp3 ({}, {}, {});
#include <stdexcept>

#include <stdexcept>
            const bool tagged = request.tag != juce::File();
#include <stdexcept>

#include <stdexcept>
            if (tagged && ! request.tag.existsAsFile())
#include <stdexcept>
                return juce::Result::fail ("A tag do produtor não está mais lá: "_t + request.tag.getFullPathName());
#include <stdexcept>

#include <stdexcept>
            const auto out = pack.getChildFile (base + (tagged ? " (com tag).mp3"_t : juce::String (".mp3")));
#include <stdexcept>

#include <stdexcept>
            if (auto writable = checkWritableTarget (out, true); writable.failed())
#include <stdexcept>
                return writable;
#include <stdexcept>

#include <stdexcept>
            const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("whynot-pacote", ".wav", false);
#include <stdexcept>
            Mp3Settings settings;
#include <stdexcept>
            settings.bitrateKbps = 320;
#include <stdexcept>
            settings.title = projectTitle();
#include <stdexcept>
            const auto tagFile = request.tag;
#include <stdexcept>
            const double every = request.tagEverySeconds;
#include <stdexcept>
            const float gainDb = request.tagGainDb;
#include <stdexcept>
            auto* readers = &engine.getAudioFileFormatManager().readFormatManager;   // lê a tag em MP3 também
#include <stdexcept>

#include <stdexcept>
            steps.push_back ({ tagged ? "Pacote: o MP3 com a tag"_t : "Pacote: o MP3"_t,
#include <stdexcept>
                               [this, snapshot, folder, wav, range] (juce::Result& error)
#include <stdexcept>
                               {
#include <stdexcept>
                                   RenderJob::Settings rs = range;   // como no exportMp3: float a 44,1 kHz
#include <stdexcept>
                                   rs.sampleRate = 44100.0;
#include <stdexcept>
                                   rs.bitDepth = 32;
#include <stdexcept>
                                   return RenderJob::prepare (engine, cache, snapshot, folder, true, 1, wav, catalog.get(), rs, error);
#include <stdexcept>
                               },
#include <stdexcept>
                               [wav, out, settings, tagFile, every, gainDb, readers] (const std::function<bool()>& shouldStop)
#include <stdexcept>
                               {
#include <stdexcept>
                                   auto result = tagFile != juce::File() ? mixProducerTag (wav, tagFile, 0.5, juce::jmax (5.0, every), gainDb, *readers) : juce::Result::ok();
#include <stdexcept>
                                   float limitedDb = 0.0f;
#include <stdexcept>

#include <stdexcept>
                                   if (result.wasOk())
#include <stdexcept>
                                       result = limitWavFile (wav, -1.0f, limitedDb);
#include <stdexcept>

#include <stdexcept>
                                   if (result.wasOk())
#include <stdexcept>
                                       result = encodeMp3 (wav, out, settings, shouldStop);
#include <stdexcept>

#include <stdexcept>
                                   if (result.failed() && shouldStop())
#include <stdexcept>
                                       out.deleteFile();
#include <stdexcept>

#include <stdexcept>
                                   wav.deleteFile();
#include <stdexcept>
                                   return result;
#include <stdexcept>
                               },
#include <stdexcept>
                               out.getFullPathName() });
#include <stdexcept>
            cleanup = [wav] { wav.deleteFile(); };
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        if (request.packStems)
#include <stdexcept>
        {
#include <stdexcept>
            const auto stemsFolder = pack.getChildFile ("Stems");
#include <stdexcept>
            juce::StringArray usedNames;
#include <stdexcept>

#include <stdexcept>
            for (auto& id : defaultStemTracks())
#include <stdexcept>
            {
#include <stdexcept>
                const auto* track = snapshot.findMixer (id);
#include <stdexcept>

#include <stdexcept>
                if (track == nullptr || track->isMaster())
#include <stdexcept>
                    continue;
#include <stdexcept>

#include <stdexcept>
                const auto name = uniqueFileName (base + " - " + track->name, usedNames);
#include <stdexcept>

#include <stdexcept>
                usedNames.add (name);
#include <stdexcept>
                const auto out = stemsFolder.getChildFile (name + ".wav");
#include <stdexcept>
                const auto trackId = id;
#include <stdexcept>
                steps.push_back ({ "Pacote: stem "_t + track->name,
#include <stdexcept>
                                   [this, snapshot, folder, out, trackId, song44, stemsFolder] (juce::Result& error)
#include <stdexcept>
                                   {
#include <stdexcept>
                                       stemsFolder.createDirectory();
#include <stdexcept>
                                       RenderJob::Settings rs = song44;
#include <stdexcept>
                                       rs.trimTail = false;   // os stems do mesmo tamanho, alinhados
#include <stdexcept>
                                       return RenderJob::prepare (engine, cache, stemProject (snapshot, trackId, false), folder, true, 1,
#include <stdexcept>
                                                                  out, catalog.get(), rs, error);
#include <stdexcept>
                                   },
#include <stdexcept>
                                   {}, out.getFullPathName() });
#include <stdexcept>
            }
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
        if (steps.empty())
#include <stdexcept>
            return juce::Result::fail ("Escolha pelo menos um arquivo para o pacote: o WAV, o MP3 ou os stems."_t);
#include <stdexcept>

#include <stdexcept>
        // o zip vai no fim da última etapa, depois de tudo gravado
#include <stdexcept>
        if (request.packZip)
#include <stdexcept>
        {
#include <stdexcept>
            const auto zip = request.target.getChildFile (base + ".zip");
#include <stdexcept>
            auto previous = steps.back().after;
#include <stdexcept>
            juce::StringArray files;
#include <stdexcept>

#include <stdexcept>
            for (auto& step : steps)
#include <stdexcept>
                files.add (step.file);
#include <stdexcept>

#include <stdexcept>
            steps.back().after = [previous, pack, files, zip] (const std::function<bool()>& shouldStop)
#include <stdexcept>
            {
#include <stdexcept>
                auto result = previous ? previous (shouldStop) : juce::Result::ok();
#include <stdexcept>

#include <stdexcept>
                if (result.wasOk() && ! shouldStop())
#include <stdexcept>
                    result = zipFolder (pack, files, zip);
#include <stdexcept>

#include <stdexcept>
                return result;
#include <stdexcept>
            };
#include <stdexcept>
        }
#include <stdexcept>
    }
#include <stdexcept>
    else
#include <stdexcept>
    {
#include <stdexcept>
        return juce::Result::fail ("Formato desconhecido: "_t + request.kind);
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    exportRunner = nullptr;   // a anterior já terminou (o status dela fica até a próxima começar)
#include <stdexcept>
    exportRunner = std::make_unique<ExportRunner> (request.kind, std::move (steps), std::move (cleanup));
#include <stdexcept>
    exportRunner->start();
#include <stdexcept>
    return juce::Result::ok();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Result AppController::saveNewVersion()
#include <stdexcept>
{
#include <stdexcept>
    if (model.file == juce::File())
#include <stdexcept>
        return juce::Result::fail ("Salve o projeto uma vez antes de criar versões."_t);
#include <stdexcept>

#include <stdexcept>
    // "Beat" → "Beat_2"; "Beat_2" → "Beat_3" (como o FL), pulando nomes que já existem
#include <stdexcept>
    auto base = model.file.getFileNameWithoutExtension();
#include <stdexcept>
    int n = 1;
#include <stdexcept>
    const auto suffix = base.fromLastOccurrenceOf ("_", false, false);
#include <stdexcept>

#include <stdexcept>
    if (base.containsChar ('_') && suffix.isNotEmpty() && suffix.containsOnly ("0123456789"))
#include <stdexcept>
    {
#include <stdexcept>
        n = suffix.getIntValue();
#include <stdexcept>
        base = base.upToLastOccurrenceOf ("_", false, false);
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    juce::File next;
#include <stdexcept>

#include <stdexcept>
    do
#include <stdexcept>
        next = model.file.getSiblingFile (base + "_" + juce::String (++n) + ".wnl");
#include <stdexcept>
    while (next.exists());
#include <stdexcept>

#include <stdexcept>
    return saveProject (next);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::File AppController::autosaveFolder() const
#include <stdexcept>
{
#include <stdexcept>
    return model.file != juce::File() ? model.projectFolder().getChildFile ("autosave")
#include <stdexcept>
                                      : dataFolder.getChildFile ("Autosave");
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::File AppController::autosaveNow()
#include <stdexcept>
{
#include <stdexcept>
    // o comando project.autosave: na hora, lendo todos os plugins
#include <stdexcept>
    return writeAutosave (capturePluginStates (false));
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::File AppController::serviceAutosave (bool background)
#include <stdexcept>
{
#include <stdexcept>
    autosave::Busy busy;
#include <stdexcept>
    busy.gesture = registry.isInGesture();
#include <stdexcept>
    busy.recording = recording != nullptr && recording->isRecording();
#include <stdexcept>
    busy.exporting = isExportingInBackground();
#include <stdexcept>
    busy.playing = isPlaying() || autosaveSeesPlaying;   // espera o play parar (09/12)
#include <stdexcept>

#include <stdexcept>
    switch (autosaveSchedule.tick (busy))
#include <stdexcept>
    {
#include <stdexcept>
        case autosave::Action::save:
#include <stdexcept>
            if (isAutomationRecording())
#include <stdexcept>
                dirtyPlugins.markAll();
#include <stdexcept>

#include <stdexcept>
            return writeAutosave (capturePluginStates (true), background);   // só os plugins que podem ter mudado
#include <stdexcept>

#include <stdexcept>
        case autosave::Action::saveLight:
#include <stdexcept>
            return writeAutosave (false, background);   // gravando, exportando ou tocando há muito tempo: o modelo vai, os plugins ficam para depois
#include <stdexcept>

#include <stdexcept>
        case autosave::Action::wait:
#include <stdexcept>
            break;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    return {};
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::offerRecoveredTakes (int howMany)
#include <stdexcept>
{
#include <stdexcept>
    // Gancho da frente gravacao (src/record/InputRecorder: recoverOrphanTakes). Ao abrir um projeto, os takes que
#include <stdexcept>
    // uma queda deixou sem fechar na pasta de gravações já foram consertados e estão em `recoveredTakes`; aqui o
#include <stdexcept>
    // app conta ao usuário. Os arquivos continuam em gravacoes/: nada entra no projeto sozinho.
#include <stdexcept>
    if (howMany <= 0)
#include <stdexcept>
        return;
#include <stdexcept>

#include <stdexcept>
    notice (howMany == 1 ? "Uma gravação interrompida por uma queda foi recuperada. Ela está na pasta de gravações do projeto."_t
#include <stdexcept>
                         : juce::String (howMany) + " gravações interrompidas por uma queda foram recuperadas. Elas estão na pasta de gravações do projeto."_t);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::collectOrphanTakes (const juce::File& folder)
#include <stdexcept>
{
#include <stdexcept>
    // (avisos-tela) soma em vez de trocar: os takes da partida (projeto nunca salvo) não se perdem se a pessoa abrir
#include <stdexcept>
    // um projeto antes de responder. A tela oferece cada um ("Pôr na playlist") e esvazia a lista.
#include <stdexcept>
    auto found = record::InputRecorder::recoverOrphanTakes (folder);
#include <stdexcept>
    offerRecoveredTakes ((int) found.size());
#include <stdexcept>

#include <stdexcept>
    for (auto& take : found)
#include <stdexcept>
        recoveredTakes.push_back (std::move (take));
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
//==============================================================================
#include <stdexcept>
// O take recuperado vai para a playlist (avisos-tela, 16/11)
#include <stdexcept>
namespace
#include <stdexcept>
{
#include <stdexcept>
    struct RecoveredPlace
#include <stdexcept>
    {
#include <stdexcept>
        int start = 0, length = ticksPerStep;   // ticks
#include <stdexcept>
        double offsetSeconds = 0.0;             // o corte do começo do arquivo (a contagem)
#include <stdexcept>
    };
#include <stdexcept>

#include <stdexcept>
    /** Onde o take cai, só pelo marcador: o arquivo começa mais ou menos onde o transporte começou (playFrom) e
#include <stdexcept>
        vale a partir de recordFrom; o que veio antes (a contagem) fica cortado. Sem a compensação de latência,
#include <stdexcept>
        que só existe com a placa andando: por isso "aproximada". Marcador ilegível (tudo zero): do começo. */
#include <stdexcept>
    RecoveredPlace recoveredPlace (const AppController::RecoveredTake& take, const te::TempoSequence& tempo)
#include <stdexcept>
    {
#include <stdexcept>
        // (28/12) pelo mapa de tempo, como o take gravado normalmente (RecordEngine): com a curva de andamento, o BPM do
#include <stdexcept>
        // projeto punha o take em outro compasso
#include <stdexcept>
        auto ticksAt = [&tempo] (double s) { return tempo.toBeats (te::TimePosition::fromSeconds (juce::jmax (0.0, s))).inBeats() * ticksPerBeat; };
#include <stdexcept>

#include <stdexcept>
        RecoveredPlace place;
#include <stdexcept>
        const double seconds = take.seconds();
#include <stdexcept>
        const double from = juce::jmax (0.0, take.info.recordFromSeconds);
#include <stdexcept>
        place.offsetSeconds = juce::jlimit (0.0, juce::jmax (0.0, seconds - 0.05), take.info.recordFromSeconds - take.info.playFromSeconds);
#include <stdexcept>
        place.start = juce::jlimit (0, maxTimelineTicks - ticksPerStep, juce::roundToInt (ticksAt (from)));
#include <stdexcept>
        place.length = juce::jmax (ticksPerStep, juce::roundToInt (ticksAt (from + seconds - place.offsetSeconds) - ticksAt (from)));
#include <stdexcept>
        return place;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    const MixerTrack* trackNamed (const Project& p, const juce::String& name)
#include <stdexcept>
    {
#include <stdexcept>
        if (name.isNotEmpty())
#include <stdexcept>
            for (auto& m : p.mixer)
#include <stdexcept>
                if (! m.isMaster() && m.name == name)
#include <stdexcept>
                    return &m;
#include <stdexcept>

#include <stdexcept>
        return nullptr;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    juce::String takeLabel (const AppController::RecoveredTake& take)
#include <stdexcept>
    {
#include <stdexcept>
        return take.info.takeName.isNotEmpty() ? take.info.takeName : take.file.getFileNameWithoutExtension();
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    int barOf (const Project& p, int tick)
#include <stdexcept>
    {
#include <stdexcept>
        const int barTicks = juce::jmax (1, 16 / juce::jmax (1, p.timeSigDen)) * juce::jmax (1, p.timeSigNum) * ticksPerStep;
#include <stdexcept>
        return juce::jmax (0, tick) / barTicks + 1;
#include <stdexcept>
    }
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::String AppController::recoveredTakeQuestion (const RecoveredTake& take) const
#include <stdexcept>
{
#include <stdexcept>
    const auto& p = model.get();
#include <stdexcept>
    const auto place = recoveredPlace (take, edit->tempoSequence);
#include <stdexcept>
    const auto* track = trackNamed (p, take.info.trackName);
#include <stdexcept>
    const auto started = juce::Time::fromISO8601 (take.startedAt);
#include <stdexcept>

#include <stdexcept>
    juce::String text = "Achei uma gravação que não foi guardada: \""_t + takeLabel (take) + "\" ("
#include <stdexcept>
                        + juce::String (take.seconds(), 1).replaceCharacter ('.', ',') + " s)";
#include <stdexcept>

#include <stdexcept>
    if (started.toMilliseconds() > 0)
#include <stdexcept>
        text += ", começada em "_t + started.formatted ("%d/%m") + " às "_t + started.formatted ("%H:%M");
#include <stdexcept>

#include <stdexcept>
    text += ". O app fechou antes de ela entrar no projeto.\n\nPôr na playlist? Ela entra no compasso "_t + juce::String (barOf (p, place.start));
#include <stdexcept>

#include <stdexcept>
    if (track != nullptr)
#include <stdexcept>
        text += ", saindo pela trilha \""_t + track->name + "\" do mixer"_t;
#include <stdexcept>
    else if (take.info.trackName.isNotEmpty())
#include <stdexcept>
        text += ", saindo pelo master (a trilha \""_t + take.info.trackName + "\" não existe neste projeto)"_t;
#include <stdexcept>
    else
#include <stdexcept>
        text += ", saindo pelo master"_t;
#include <stdexcept>

#include <stdexcept>
    text += ". A posição é aproximada: fica sem a compensação de latência da placa e pode pedir um ajuste fino."_t;
#include <stdexcept>
    text += "\n\nSe preferir deixar na pasta, o arquivo continua em:\n"_t + take.file.getFullPathName();
#include <stdexcept>
    return text;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
CommandResult AppController::placeRecoveredTake (const RecoveredTake& take)
#include <stdexcept>
{
#include <stdexcept>
    if (! take.file.existsAsFile())
#include <stdexcept>
        return CommandResult::fail ("O arquivo da gravação não está mais na pasta: "_t + take.file.getFullPathName());
#include <stdexcept>

#include <stdexcept>
    const auto& p = model.get();
#include <stdexcept>
    const auto place = recoveredPlace (take, edit->tempoSequence);
#include <stdexcept>
    const auto* track = trackNamed (p, take.info.trackName);
#include <stdexcept>

#include <stdexcept>
    // o mesmo comando que guarda o take no stop (finishRecording): canal de áudio + bloco, um passo de desfazer
#include <stdexcept>
    auto o = new juce::DynamicObject();
#include <stdexcept>
    o->setProperty ("track", track != nullptr ? track->id : juce::String());
#include <stdexcept>
    o->setProperty ("path", take.file.getFullPathName().replaceCharacter ('\\', '/'));
#include <stdexcept>
    o->setProperty ("name", takeLabel (take));
#include <stdexcept>
    o->setProperty ("start", place.start);
#include <stdexcept>
    o->setProperty ("length", place.length);
#include <stdexcept>
    o->setProperty ("offsetSeconds", place.offsetSeconds);
#include <stdexcept>

#include <stdexcept>
    juce::Array<juce::var> audio;
#include <stdexcept>
    audio.add (juce::var (o));
#include <stdexcept>

#include <stdexcept>
    auto params = new juce::DynamicObject();
#include <stdexcept>
    params->setProperty ("audio", audio);
#include <stdexcept>
    return registry.run ("record.commitTake", juce::var (params));
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::String AppController::recoveredTakePlacedText (const RecoveredTake& take) const
#include <stdexcept>
{
#include <stdexcept>
    const auto& p = model.get();
#include <stdexcept>
    return "\""_t + takeLabel (take) + "\" está na playlist, no compasso "_t + juce::String (barOf (p, recoveredPlace (take, edit->tempoSequence).start))
#include <stdexcept>
           + " (posição aproximada, sem a compensação de latência). Ctrl+Z desfaz; o arquivo continua na pasta de gravações."_t
#include <stdexcept>
           + (p.songMode ? juce::String() : juce::String (" O bloco toca no modo SONG."));
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::String AppController::recoveredTakeLeftText (const RecoveredTake& take) const
#include <stdexcept>
{
#include <stdexcept>
    return "A gravação ficou na pasta, fora do projeto: "_t + take.file.getFullPathName()
#include <stdexcept>
           + ". Para usar depois, arraste o arquivo para a playlist."_t;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::File AppController::writeAutosave (bool pluginsChanged, bool background)
#include <stdexcept>
{
#include <stdexcept>
    if (! model.dirty || (editsSinceAutosave == 0 && ! pluginsChanged))
#include <stdexcept>
        return {};   // nada novo desde o último salvar ou autosave
#include <stdexcept>

#include <stdexcept>
    if (background && autosaveQueued)
#include <stdexcept>
        return {};   // o anterior ainda espera o disco: não empilha outro (as edições ficam contadas para a próxima vez)
#include <stdexcept>

#include <stdexcept>
    const auto folder = autosaveFolder();
#include <stdexcept>
    const auto base = safeFileName (model.file != juce::File() ? model.file.getFileNameWithoutExtension()
#include <stdexcept>
                                                               : juce::String ("Sem título"_t));
#include <stdexcept>
    const auto target = folder.getChildFile (base + " - autosave " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H%M%S") + ".wnl");
#include <stdexcept>

#include <stdexcept>
    // Cópia com caminhos absolutos: o autosave abre de qualquer pasta sem copiar samples.
#include <stdexcept>
    auto copyPtr = std::make_shared<Project> (model.get());
#include <stdexcept>
    auto& copy = *copyPtr;
#include <stdexcept>

#include <stdexcept>
    for (auto& c : copy.channels)
#include <stdexcept>
    {
#include <stdexcept>
        if (c.samplePath.isNotEmpty() && ! juce::File::isAbsolutePath (c.samplePath))
#include <stdexcept>
            c.samplePath = model.resolveSample (c.samplePath).getFullPathName().replaceCharacter ('\\', '/');
#include <stdexcept>

#include <stdexcept>
        for (auto& l : c.layers)   // as camadas por força (bloco 4f)
#include <stdexcept>
            if (l.samplePath.isNotEmpty() && ! juce::File::isAbsolutePath (l.samplePath))
#include <stdexcept>
                l.samplePath = model.resolveSample (l.samplePath).getFullPathName().replaceCharacter ('\\', '/');
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    copy.forEachPlaylistItem ([this] (PlaylistItem& i)   // o arquivo próprio do bloco (o consolidado), em todos os arranjos
#include <stdexcept>
    {
#include <stdexcept>
        if (i.file.isNotEmpty() && ! juce::File::isAbsolutePath (i.file))
#include <stdexcept>
            i.file = model.resolveSample (i.file).getFullPathName().replaceCharacter ('\\', '/');
#include <stdexcept>
    });
#include <stdexcept>

#include <stdexcept>
    // o disco (gravar, a pasta de reserva e apagar os antigos) vai para a fila de salvar, fora da tela (N4, 23/12)
#include <stdexcept>
    const auto fallback = dataFolder.getChildFile ("Autosave");
#include <stdexcept>
    auto saved = std::make_shared<juce::File> (target);
#include <stdexcept>
    editsSinceAutosave = 0;
#include <stdexcept>
    autosaveQueued = true;
#include <stdexcept>

#include <stdexcept>
    saveQueue->add ([copyPtr, target, folder, fallback, base, saved, keep = autosavesToKeep]
#include <stdexcept>
                    {
#include <stdexcept>
                        if (wnl::save (*copyPtr, *saved, false).failed())
#include <stdexcept>
                        {
#include <stdexcept>
                            // Pasta do projeto sem permissão (pendrive protegido, projeto aberto de dentro de um zip,
#include <stdexcept>
                            // pasta só de leitura): o autosave vai para a pasta de dados, em vez de não acontecer.
#include <stdexcept>
                            if (folder == fallback)
#include <stdexcept>
                                return juce::Result::fail (target.getFullPathName());
#include <stdexcept>

#include <stdexcept>
                            *saved = fallback.getChildFile (target.getFileName());
#include <stdexcept>

#include <stdexcept>
                            if (wnl::save (*copyPtr, *saved, false).failed())
#include <stdexcept>
                                return juce::Result::fail (target.getFullPathName());
#include <stdexcept>
                        }
#include <stdexcept>

#include <stdexcept>
                        // guarda só os mais novos deste projeto
#include <stdexcept>
                        auto old = saved->getParentDirectory().findChildFiles (juce::File::findFiles, false, base + " - autosave *.wnl");
#include <stdexcept>
                        std::sort (old.begin(), old.end(), [] (const juce::File& x, const juce::File& y) { return x.getFileName() > y.getFileName(); });
#include <stdexcept>

#include <stdexcept>
                        for (int i = keep; i < old.size(); ++i)
#include <stdexcept>
                            old.getReference (i).deleteFile();
#include <stdexcept>

#include <stdexcept>
                        return juce::Result::ok();
#include <stdexcept>
                    },
#include <stdexcept>
                    [this, saved, target, original = model.file] (const juce::Result& result)
#include <stdexcept>
                    {
#include <stdexcept>
                        autosaveQueued = false;
#include <stdexcept>
                        if (result.failed())
#include <stdexcept>
                        {
#include <stdexcept>
                            ++editsSinceAutosave;   // tenta de novo na próxima vez
#include <stdexcept>

#include <stdexcept>
                            // sem autosave nenhum, o usuário precisa saber (uma vez por sessão): achava que tinha cópia a cada 2 minutos
#include <stdexcept>
                            if (! autosaveFailWarned)
#include <stdexcept>
                            {
#include <stdexcept>
                                autosaveFailWarned = true;
#include <stdexcept>
                                notice ("O autosave não conseguiu gravar (disco cheio ou pasta protegida?). Salve com Ctrl+S."_t, true);
#include <stdexcept>
                            }
#include <stdexcept>

#include <stdexcept>
                            whynot::log ("autosave falhou: " + target.getFullPathName());
#include <stdexcept>
                            *saved = juce::File();
#include <stdexcept>
                            return;
#include <stdexcept>
                        }
#include <stdexcept>

#include <stdexcept>
                        if (session != nullptr)
#include <stdexcept>
                            session->noteAutosave (*saved, original);   // o par de quando entrou na fila
#include <stdexcept>
                    });
#include <stdexcept>

#include <stdexcept>
    if (background)
#include <stdexcept>
        return target;   // o nome previsto; a volta confirma ou avisa
#include <stdexcept>

#include <stdexcept>
    saveQueue->waitUntilIdle();
#include <stdexcept>
    return *saved;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Result AppController::recoverProject (const Session::Recovery& r)
#include <stdexcept>
{
#include <stdexcept>
    ++openRequest;
#include <stdexcept>
    if (! saveQueue->waitUntilIdle (switchProjectWaitMs))
#include <stdexcept>
        return juce::Result::fail (juce::String::fromUTF8 (stillSavingError));
#include <stdexcept>
    cancelMidiLearn();
#include <stdexcept>
    Project loaded;
#include <stdexcept>
    const auto result = wnl::load (r.autosave, loaded);
#include <stdexcept>

#include <stdexcept>
    if (result.failed())
#include <stdexcept>
        return result;
#include <stdexcept>

#include <stdexcept>
    stop();
#include <stdexcept>
    projectNotices.clear();    // (avisos-tela) eram do projeto de antes; o autosave é sempre desta versão
#include <stdexcept>
    newerAppFeatures.clear();
#include <stdexcept>
    newerAppFile = juce::File();
#include <stdexcept>
    model.file = r.original;   // "Salvar" grava no projeto de onde o autosave veio
#include <stdexcept>
    pluginBaselinePending = true;
#include <stdexcept>
    model.replace (std::move (loaded));
#include <stdexcept>
    registry.clearHistory();
#include <stdexcept>
    model.dirty = true;        // o que foi recuperado ainda não está salvo no projeto
#include <stdexcept>
    pluginsTouched = false;
#include <stdexcept>
    dirtyPlugins.clear();
#include <stdexcept>
    return juce::Result::ok();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Result AppController::openAutosave (const juce::File& autosave)
#include <stdexcept>
{
#include <stdexcept>
    if (! autosave.existsAsFile())
#include <stdexcept>
        return juce::Result::fail ("Autosave não encontrado: "_t + autosave.getFullPathName());
#include <stdexcept>

#include <stdexcept>
    // "<projeto> - autosave 2026-10-22 081500.wnl" dentro de <pasta do projeto>/autosave/: volta para <projeto>.wnl
#include <stdexcept>
    Session::Recovery r;
#include <stdexcept>
    r.autosave = autosave;
#include <stdexcept>
    r.when = autosave.getLastModificationTime();
#include <stdexcept>

#include <stdexcept>
    const auto base = autosave.getFileNameWithoutExtension().upToFirstOccurrenceOf (" - autosave ", false, false);
#include <stdexcept>
    const auto folder = autosave.getParentDirectory();
#include <stdexcept>

#include <stdexcept>
    if (folder.getFileName().equalsIgnoreCase ("autosave") && base.isNotEmpty())
#include <stdexcept>
        if (const auto original = folder.getParentDirectory().getChildFile (base + ".wnl"); original.existsAsFile())
#include <stdexcept>
            r.original = original;
#include <stdexcept>

#include <stdexcept>
    return recoverProject (r);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::File AppController::autosaveBrowseFolder() const
#include <stdexcept>
{
#include <stdexcept>
    const auto folder = autosaveFolder();
#include <stdexcept>
    return folder.isDirectory() ? folder : dataFolder.getChildFile ("Autosave");
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::shortcutsChanged()
#include <stdexcept>
{
#include <stdexcept>
    keys.save();
#include <stdexcept>

#include <stdexcept>
    if (onShortcutsChanged)
#include <stdexcept>
        onShortcutsChanged();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
//==============================================================================
#include <stdexcept>
juce::var AppController::audioDeviceInfo() const
#include <stdexcept>
{
#include <stdexcept>
    auto& dm = const_cast<te::Engine&> (engine).getDeviceManager().deviceManager;
#include <stdexcept>
    auto o = new juce::DynamicObject();
#include <stdexcept>
    juce::Array<juce::var> types;
#include <stdexcept>
    bool asio = false;
#include <stdexcept>

#include <stdexcept>
    for (auto* type : dm.getAvailableDeviceTypes())
#include <stdexcept>
    {
#include <stdexcept>
        type->scanForDevices();
#include <stdexcept>
        auto t = new juce::DynamicObject();
#include <stdexcept>
        t->setProperty ("name", type->getTypeName());
#include <stdexcept>
        juce::Array<juce::var> names;
#include <stdexcept>
        for (auto& n : type->getDeviceNames (false)) names.add (n);
#include <stdexcept>
        t->setProperty ("devices", names);
#include <stdexcept>
        types.add (juce::var (t));
#include <stdexcept>
        asio = asio || type->getTypeName() == "ASIO";
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    o->setProperty ("types", types);
#include <stdexcept>
    o->setProperty ("asioAvailable", asio);
#include <stdexcept>
    o->setProperty ("type", dm.getCurrentAudioDeviceType());
#include <stdexcept>

#include <stdexcept>
    if (auto* device = dm.getCurrentAudioDevice())
#include <stdexcept>
    {
#include <stdexcept>
        const double rate = device->getCurrentSampleRate();
#include <stdexcept>
        o->setProperty ("device", device->getName());
#include <stdexcept>
        o->setProperty ("sampleRate", rate);
#include <stdexcept>
        o->setProperty ("bufferSize", device->getCurrentBufferSizeSamples());
#include <stdexcept>
        o->setProperty ("outputLatencyMs", rate > 0.0 ? 1000.0 * device->getOutputLatencyInSamples() / rate : 0.0);
#include <stdexcept>

#include <stdexcept>
        juce::Array<juce::var> rates, buffers;
#include <stdexcept>
        for (auto r : device->getAvailableSampleRates()) rates.add (r);
#include <stdexcept>
        for (auto b : device->getAvailableBufferSizes()) buffers.add (b);
#include <stdexcept>
        o->setProperty ("sampleRates", rates);
#include <stdexcept>
        o->setProperty ("bufferSizes", buffers);
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    return juce::var (o);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Result AppController::setAudioDevice (const juce::String& type, const juce::String& device, double rate, int buffer)
#include <stdexcept>
{
#include <stdexcept>
    if (headless)
#include <stdexcept>
        return juce::Result::fail ("Sem placa de som no modo sem janela.");
#include <stdexcept>

#include <stdexcept>
    auto& dm = engine.getDeviceManager().deviceManager;
#include <stdexcept>

#include <stdexcept>
    if (type.isNotEmpty() && type != dm.getCurrentAudioDeviceType())
#include <stdexcept>
    {
#include <stdexcept>
        bool known = false;
#include <stdexcept>

#include <stdexcept>
        for (auto* t : dm.getAvailableDeviceTypes())
#include <stdexcept>
            known = known || t->getTypeName() == type;
#include <stdexcept>

#include <stdexcept>
        if (! known)
#include <stdexcept>
            return juce::Result::fail ("Tipo de driver desconhecido: "_t + type);
#include <stdexcept>

#include <stdexcept>
        dm.setCurrentAudioDeviceType (type, true);
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    auto setup = dm.getAudioDeviceSetup();
#include <stdexcept>

#include <stdexcept>
    if (device.isNotEmpty())
#include <stdexcept>
        setup.outputDeviceName = device;
#include <stdexcept>

#include <stdexcept>
    if (rate > 0.0)
#include <stdexcept>
        setup.sampleRate = rate;
#include <stdexcept>

#include <stdexcept>
    if (buffer > 0)
#include <stdexcept>
        setup.bufferSize = buffer;
#include <stdexcept>

#include <stdexcept>
    const auto error = dm.setAudioDeviceSetup (setup, true);
#include <stdexcept>
    return error.isEmpty() ? juce::Result::ok() : juce::Result::fail (error);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Array<juce::var> AppController::midiInputs() const
#include <stdexcept>
{
#include <stdexcept>
    juce::Array<juce::var> list;
#include <stdexcept>

#include <stdexcept>
    for (auto& d : const_cast<te::Engine&> (engine).getDeviceManager().getMidiInDevices())
#include <stdexcept>
    {
#include <stdexcept>
        // só os aparelhos de verdade: o virtual "All MIDI Ins" do Tracktion repete as notas deles
#include <stdexcept>
        if (d == nullptr || d->getDeviceType() != te::InputDevice::physicalMidiDevice)
#include <stdexcept>
            continue;
#include <stdexcept>

#include <stdexcept>
        auto o = new juce::DynamicObject();
#include <stdexcept>
        o->setProperty ("name", d->getName());
#include <stdexcept>
        o->setProperty ("id", d->getDeviceID());
#include <stdexcept>
        o->setProperty ("enabled", d->isEnabled());
#include <stdexcept>
        o->setProperty ("virtual", d->getDeviceType() == te::InputDevice::virtualMidiDevice);
#include <stdexcept>
        list.add (juce::var (o));
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    return list;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
bool AppController::setMidiInputEnabled (const juce::String& nameOrId, bool on)
#include <stdexcept>
{
#include <stdexcept>
    for (auto& d : engine.getDeviceManager().getMidiInDevices())
#include <stdexcept>
    {
#include <stdexcept>
        if (d != nullptr && (d->getName() == nameOrId || d->getDeviceID() == nameOrId))
#include <stdexcept>
        {
#include <stdexcept>
            d->setEnabled (on);
#include <stdexcept>
            liveInputCount = -1;   // a lista de entradas do Edit muda: rotear de novo
#include <stdexcept>
            return true;
#include <stdexcept>
        }
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    return false;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::setLiveScaleSnap (bool on)
#include <stdexcept>
{
#include <stdexcept>
    if (scaleSnap == on)
#include <stdexcept>
        return;
#include <stdexcept>

#include <stdexcept>
    scaleSnap = on;
#include <stdexcept>

#include <stdexcept>
    if (recording != nullptr)
#include <stdexcept>
        recording->setDirectNotes (on);
#include <stdexcept>

#include <stdexcept>
    // desligando, solta as notas encaixadas que ainda soam (a soltura do aparelho agora vai direto, na tecla crua)
#include <stdexcept>
    if (! on)
#include <stdexcept>
        for (const auto& [key, note] : std::map<int, int> (snappedHeld))
#include <stdexcept>
            liveNote ({}, key, 0, false);
#include <stdexcept>

#include <stdexcept>
    liveInputCount = -1;   // rotear de novo: o controlador volta a tocar direto, ou deixa de tocar
#include <stdexcept>
    routeLiveInputs();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::setLiveChannel (const juce::String& channel)
#include <stdexcept>
{
#include <stdexcept>
    liveChannelId = channel;
#include <stdexcept>
    routeLiveInputs();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::routeLiveInputs()
#include <stdexcept>
{
#include <stdexcept>
    // As entradas MIDI tocam o canal ao vivo (como no FL: o controlador toca o canal escolhido no rack).
#include <stdexcept>
    if (headless)
#include <stdexcept>
        return;
#include <stdexcept>

#include <stdexcept>
    // com o encaixe na escala ligado, o controlador não toca direto: a nota vem pelo RecordEngine e o liveNote encaixa
#include <stdexcept>
    auto* track = liveChannelId.isEmpty() || scaleSnap ? nullptr : projector->trackFor (liveChannelId);
#include <stdexcept>
    const auto target = track != nullptr ? track->itemID : te::EditItemID();
#include <stdexcept>
    juce::Array<te::InputDeviceInstance*> inputs;
#include <stdexcept>

#include <stdexcept>
    for (auto* in : edit->getAllInputDevices())
#include <stdexcept>
        if (in != nullptr && in->getInputDevice().getDeviceType() == te::InputDevice::physicalMidiDevice)
#include <stdexcept>
            inputs.add (in);
#include <stdexcept>

#include <stdexcept>
    if (target == liveTrack && inputs.size() == liveInputCount)
#include <stdexcept>
        return;
#include <stdexcept>

#include <stdexcept>
    for (auto* in : inputs)
#include <stdexcept>
    {
#include <stdexcept>
        for (auto old : in->getTargets())
#include <stdexcept>
            if (old != target)
#include <stdexcept>
                (void) in->removeTarget (old, nullptr);
#include <stdexcept>

#include <stdexcept>
        if (target.isValid() && ! in->getTargets().contains (target))
#include <stdexcept>
            (void) in->setTarget (target, false, nullptr);
#include <stdexcept>

#include <stdexcept>
        in->getInputDevice().setMonitorMode (te::InputDevice::MonitorMode::on);
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    liveTrack = target;
#include <stdexcept>
    liveInputCount = inputs.size();
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::rememberLiveNote (int key, int velocity, bool on, double ms)
#include <stdexcept>
{
#include <stdexcept>
    // tocando o padrão (PAT), a nota guarda onde caiu nele: o Capture MIDI põe ela no mesmo lugar
#include <stdexcept>
    double patternTick = -1.0;
#include <stdexcept>
    const auto* pat = model.get().currentPatternPtr();
#include <stdexcept>

#include <stdexcept>
    if (isPlaying() && ! model.get().songMode && pat != nullptr && pat->lengthTicks() > 0)
#include <stdexcept>
        patternTick = std::fmod (juce::jmax (0.0, positionInSteps() * ticksPerStep), (double) pat->lengthTicks());
#include <stdexcept>

#include <stdexcept>
    captured.add ({ ms, juce::jlimit (0, 127, key), juce::jlimit (0, 127, velocity), on && velocity > 0, patternTick });
#include <stdexcept>

#include <stdexcept>
    if (on && velocity > 0)
#include <stdexcept>
        liveHeld.insert (juce::jlimit (0, 127, key));
#include <stdexcept>
    else
#include <stdexcept>
        liveHeld.erase (juce::jlimit (0, 127, key));
#include <stdexcept>

#include <stdexcept>
    stepRecordNote (key, velocity, on);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::String AppController::liveChordName() const
#include <stdexcept>
{
#include <stdexcept>
    const auto& p = model.get();
#include <stdexcept>
    const bool flats = ideas::Scale::fromName (p.keyRoot, p.scale.toStdString()).prefersFlats();
#include <stdexcept>
    return juce::String::fromUTF8 (ideas::liveChordName (std::vector<int> (liveHeld.begin(), liveHeld.end()), flats).c_str());
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::stepRecordNote (int key, int velocity, bool on)
#include <stdexcept>
{
#include <stdexcept>
    // tocando ou gravando, a nota é do take; passo a passo só com o transporte parado
#include <stdexcept>
    if (! stepRec.on || isPlaying() || liveChannelId.isEmpty())
#include <stdexcept>
        return;
#include <stdexcept>

#include <stdexcept>
    key = juce::jlimit (0, 127, key);
#include <stdexcept>

#include <stdexcept>
    if (! on || velocity <= 0)
#include <stdexcept>
    {
#include <stdexcept>
        stepHeld.erase (key);
#include <stdexcept>
        return;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    // a primeira tecla de um acorde marca o passo e anda o cursor; as outras, apertadas antes de soltar, caem nele
#include <stdexcept>
    if (stepHeld.empty())
#include <stdexcept>
    {
#include <stdexcept>
        // (25/12) o padrão vai até 256 passos (o growPatternToFit não passa disso): a nota que não cabe volta ao começo
#include <stdexcept>
        constexpr int patternLimit = 256 * ticksPerStep;
#include <stdexcept>

#include <stdexcept>
        if (stepRec.at + stepRec.length > patternLimit)
#include <stdexcept>
            stepRec.at = 0;
#include <stdexcept>

#include <stdexcept>
        stepChordAt = stepRec.at;
#include <stdexcept>
        stepRec.at += stepRec.length;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    stepHeld.insert (key);
#include <stdexcept>
    auto* note = new juce::DynamicObject();
#include <stdexcept>
    note->setProperty ("t", stepChordAt);
#include <stdexcept>
    note->setProperty ("len", stepRec.length);
#include <stdexcept>
    note->setProperty ("key", key);
#include <stdexcept>
    note->setProperty ("vel", juce::jlimit (1, 127, velocity));
#include <stdexcept>
    auto* params = new juce::DynamicObject();
#include <stdexcept>
    params->setProperty ("channel", liveChannelId);
#include <stdexcept>
    params->setProperty ("notes", juce::Array<juce::var> { juce::var (note) });
#include <stdexcept>
    run ("pianoroll.addNotes", juce::var (params));
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
std::vector<Note> AppController::capturedPhrase (double bpm, bool& inTime) const
#include <stdexcept>
{
#include <stdexcept>
    return captured.phrase (bpm, juce::Time::getMillisecondCounterHiRes(), inTime);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
bool AppController::liveNote (const juce::String& channel, int key, int velocity, bool on)
#include <stdexcept>
{
#include <stdexcept>
    const auto target = channel.isNotEmpty() ? channel : liveChannelId;
#include <stdexcept>

#include <stdexcept>
    // Encaixar na escala (08/12): a nota vira a da escala mais perto (empate: a de baixo). A soltura vai para a nota
#include <stdexcept>
    // que soou, mesmo se a escala mudou no meio. O teclado MIDI físico também passa aqui com o encaixe ligado (12/12:
#include <stdexcept>
    // setLiveScaleSnap tira o alvo dele e o RecordEngine manda as notas pelo onDirectNote).
#include <stdexcept>
    // (25/12) duas teclas na mesma nota da escala: a nota soa uma vez, da primeira tecla até a última soltar
#include <stdexcept>
    auto heldByOther = [this] (int pressed, int note)
#include <stdexcept>
    { return std::any_of (snappedHeld.begin(), snappedHeld.end(), [=] (const auto& kv) { return kv.first != pressed && kv.second == note; }); };
#include <stdexcept>

#include <stdexcept>
    if (on && scaleSnap)
#include <stdexcept>
    {
#include <stdexcept>
        const auto& p = model.get();
#include <stdexcept>
        const int snapped = notetools::nearestInScale (juce::jlimit (0, 127, key), p.keyRoot, Project::scaleDegrees (p.scale));
#include <stdexcept>
        const bool sounding = heldByOther (key, snapped);
#include <stdexcept>
        snappedHeld[key] = snapped;
#include <stdexcept>

#include <stdexcept>
        if (sounding)
#include <stdexcept>
            return true;
#include <stdexcept>

#include <stdexcept>
        key = snapped;
#include <stdexcept>
    }
#include <stdexcept>
    else if (! on)
#include <stdexcept>
    {
#include <stdexcept>
        if (auto it = snappedHeld.find (key); it != snappedHeld.end())
#include <stdexcept>
        {
#include <stdexcept>
            const int pressed = key;
#include <stdexcept>
            key = it->second;
#include <stdexcept>
            snappedHeld.erase (it);
#include <stdexcept>

#include <stdexcept>
            if (heldByOther (pressed, key))
#include <stdexcept>
                return true;
#include <stdexcept>
        }
#include <stdexcept>
    }
#include <stdexcept>
    rememberLiveNote (key, velocity, on, juce::Time::getMillisecondCounterHiRes());
#include <stdexcept>

#include <stdexcept>
    // gravando: a nota entra no take com o tempo de agora (o teclado-piano e o live.note passam aqui)
#include <stdexcept>
    const bool recorded = recording != nullptr && recording->noteEvent (target, juce::jlimit (0, 127, key), velocity, on);
#include <stdexcept>
    auto* track = projector->trackFor (target);
#include <stdexcept>

#include <stdexcept>
    if (track == nullptr || headless)
#include <stdexcept>
        return recorded;
#include <stdexcept>

#include <stdexcept>
    const auto note = juce::jlimit (0, 127, key);
#include <stdexcept>
    track->injectLiveMidiMessage (on ? juce::MidiMessage::noteOn (1, note, (juce::uint8) juce::jlimit (1, 127, velocity))
#include <stdexcept>
                                     : juce::MidiMessage::noteOff (1, note),
#include <stdexcept>
                                  liveSource);
#include <stdexcept>
    return true;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
//==============================================================================
#include <stdexcept>
// Gravação (entrega 3.5)
#include <stdexcept>
juce::File AppController::takeFolder() const
#include <stdexcept>
{
#include <stdexcept>
    return model.file != juce::File() ? model.projectFolder().getChildFile ("gravacoes")
#include <stdexcept>
                                      : dataFolder.getChildFile ("Gravacoes");
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Result AppController::beginRecording (const RecordEngine::Start& start)
#include <stdexcept>
{
#include <stdexcept>
    return recording->begin (model.get(), liveChannelId, takeFolder(), start);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::Result AppController::startRecordingNow()
#include <stdexcept>
{
#include <stdexcept>
    if (recording == nullptr)
#include <stdexcept>
        return juce::Result::fail ("Gravação indisponível aqui."_t);
#include <stdexcept>

#include <stdexcept>
    // R com a música tocando: vale desde a primeira amostra que chegar, até a volta do loop
#include <stdexcept>
    auto& transport = edit->getTransport();
#include <stdexcept>
    const double now = transport.getPosition().inSeconds();
#include <stdexcept>
    const double loopEnd = transport.looping.get() && ! songSelection().isEmpty() ? transportLoopRange().getEnd().inSeconds() : record::noLimit;
#include <stdexcept>
    const auto result = beginRecording ({ now, now, model.get().songMode && loopEnd > now ? loopEnd : record::noLimit,
#include <stdexcept>
                                          transportLoopRange().getStart().inSeconds(), true });
#include <stdexcept>
    applyTransportLoop();
#include <stdexcept>
    applyLowLatency();
#include <stdexcept>
    return result;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::cancelRecording()
#include <stdexcept>
{
#include <stdexcept>
    // cancelar o take: o arquivo é apagado, nada entra no projeto, e o transporte para
#include <stdexcept>
    if (recording == nullptr || ! recording->isRecording())
#include <stdexcept>
        return;
#include <stdexcept>

#include <stdexcept>
    recording->abort();
#include <stdexcept>
    recording->setMessage ("Take cancelado: o arquivo foi apagado."_t);
#include <stdexcept>
    stop();
#include <stdexcept>
    applyLowLatency();   // os efeitos que a baixa latência tirou da escuta voltam
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::finishRecording()
#include <stdexcept>
{
#include <stdexcept>
    if (recording == nullptr || ! recording->isRecording())
#include <stdexcept>
        return;
#include <stdexcept>

#include <stdexcept>
    // O take vira um passo de desfazer ("Gravação"), como qualquer edição.
#include <stdexcept>
    const auto take = recording->finish (model.get());
#include <stdexcept>

#include <stdexcept>
    if (take.isObject())
#include <stdexcept>
        if (const auto result = registry.run ("record.commitTake", take); ! result.ok)
#include <stdexcept>
            recording->setMessage ("Não consegui guardar o take: "_t + result.error);
#include <stdexcept>

#include <stdexcept>
    applyTransportLoop();   // o loop que a gravação desligou volta
#include <stdexcept>
    applyLowLatency();      // e os efeitos que a baixa latência tirou da escuta
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
//==============================================================================
#include <stdexcept>
// Desempenho (entrega 3.5)
#include <stdexcept>
juce::var AppController::performance()
#include <stdexcept>
{
#include <stdexcept>
    const auto& s = performanceMonitor.snapshot();
#include <stdexcept>
    auto o = new juce::DynamicObject();
#include <stdexcept>
    o->setProperty ("cpu", std::round (s.cpu * 1000.0f) / 1000.0f);
#include <stdexcept>
    o->setProperty ("cpuPeak", std::round (s.cpuPeak * 1000.0f) / 1000.0f);
#include <stdexcept>
    o->setProperty ("xruns", s.xruns);
#include <stdexcept>
    o->setProperty ("secondsSinceXrun", s.secondsSinceXrun);
#include <stdexcept>
    o->setProperty ("overloaded", s.overloaded);
#include <stdexcept>

#include <stdexcept>
    if (auto* device = engine.getDeviceManager().deviceManager.getCurrentAudioDevice(); device != nullptr && ! headless)
#include <stdexcept>
    {
#include <stdexcept>
        o->setProperty ("sampleRate", device->getCurrentSampleRate());
#include <stdexcept>
        o->setProperty ("bufferSize", device->getCurrentBufferSizeSamples());
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    juce::Array<juce::var> frozen;
#include <stdexcept>

#include <stdexcept>
    for (auto& m : model.get().mixer)
#include <stdexcept>
    {
#include <stdexcept>
        if (! m.frozen)
#include <stdexcept>
            continue;
#include <stdexcept>

#include <stdexcept>
        auto f = new juce::DynamicObject();
#include <stdexcept>
        f->setProperty ("track", m.id);
#include <stdexcept>
        f->setProperty ("name", m.name);
#include <stdexcept>
        f->setProperty ("frozen", projector->isFrozen (m.id));   // false com headless = o motor ainda não renderizou ou recusou
#include <stdexcept>
        f->setProperty ("problem", projector->freezeProblems()[m.id]);
#include <stdexcept>
        frozen.add (juce::var (f));
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    o->setProperty ("frozen", frozen);
#include <stdexcept>
    return juce::var (o);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
bool AppController::previewFile (const juce::File& file)
#include <stdexcept>
{
#include <stdexcept>
    if (headless || engine.getDeviceManager().deviceManager.getCurrentAudioDevice() == nullptr)
#include <stdexcept>
        return false;
#include <stdexcept>

#include <stdexcept>
    // .mid (12/12): as notas num timbre simples, no andamento do arquivo (sem andamento: o do projeto)
#include <stdexcept>
    if (midipreview::isMidiFile (file))
#include <stdexcept>
        return preview.play (midipreview::render (file, 48000.0, model.get().bpm), 48000.0);
#include <stdexcept>

#include <stdexcept>
    return preview.play (file, engine.getAudioFileFormatManager().readFormatManager);
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
//==============================================================================
#include <stdexcept>
// MIDI learn (bloco 4d, 23/10)
#include <stdexcept>

#include <stdexcept>
void AppController::learnMidi (const MidiLink& target)
#include <stdexcept>
{
#include <stdexcept>
    finishMidiControlGesture();
#include <stdexcept>
    midiLearnFor = target;
#include <stdexcept>
    midiLearning = true;
#include <stdexcept>
    midiLearnUntil = juce::Time::getMillisecondCounterHiRes() + 20000.0;
#include <stdexcept>
    midiNotice ("Mexa um knob ou fader do controlador para ligar a "_t + describeMidiTarget (target) + " (20 s).");
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::cancelMidiLearn()
#include <stdexcept>
{
#include <stdexcept>
    if (midiLearning)
#include <stdexcept>
    {
#include <stdexcept>
        midiLearning = false;
#include <stdexcept>
        midiNotice ("O aprender do controlador parou."_t);
#include <stdexcept>
    }
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::serviceMidiLearn()
#include <stdexcept>
{
#include <stdexcept>
    const double now = juce::Time::getMillisecondCounterHiRes();
#include <stdexcept>

#include <stdexcept>
    if (midiGestureOpen && (now > midiGestureUntil || now - midiGestureSince > 2000.0))
#include <stdexcept>
        finishMidiControlGesture();   // 400 ms parado, ou 2 s girando sem parar (um fader que oscila não segura o desfazer)
#include <stdexcept>

#include <stdexcept>
    if (midiLearning && now > midiLearnUntil)
#include <stdexcept>
    {
#include <stdexcept>
        midiLearning = false;
#include <stdexcept>
        midiNotice ("Nenhum knob do controlador mexeu em 20 s: o aprender parou. Confira a entrada em F10 (Áudio e MIDI)."_t);
#include <stdexcept>
    }
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::finishMidiControlGesture()
#include <stdexcept>
{
#include <stdexcept>
    if (midiGestureOpen)
#include <stdexcept>
    {
#include <stdexcept>
        midiGestureOpen = false;
#include <stdexcept>
        registry.endGesture();
#include <stdexcept>
    }
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
juce::String AppController::describeMidiTarget (const MidiLink& t) const
#include <stdexcept>
{
#include <stdexcept>
    const auto& p = model.get();
#include <stdexcept>
    const auto* m = p.findMixer (t.track);
#include <stdexcept>
    const auto where = m != nullptr ? " (" + (m->isMaster() ? juce::String ("Master") : m->name) + ")" : juce::String();
#include <stdexcept>

#include <stdexcept>
    if (t.kind == "mixer")
#include <stdexcept>
        return (t.param == "pan" ? juce::String ("Pan") : juce::String ("Volume")) + where;
#include <stdexcept>

#include <stdexcept>
    if (t.kind == "macro")
#include <stdexcept>
    {
#include <stdexcept>
        const int index = t.param.getIntValue() - 1;
#include <stdexcept>
        static const Macro none;
#include <stdexcept>
        const auto& mac = m != nullptr && juce::isPositiveAndBelow (index, (int) m->macros.size()) ? m->macros[(size_t) index] : none;
#include <stdexcept>
        return macros::displayName (mac, juce::jmax (0, index)) + where;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    if (const auto* ins = m != nullptr ? m->findInsert (t.insert) : nullptr)
#include <stdexcept>
        if (const auto* info = dsp::findEffect (ins->type.toStdString()))
#include <stdexcept>
            if (const int i = info->indexOf (t.param.toRawUTF8()); i >= 0)
#include <stdexcept>
                return juce::String::fromUTF8 (info->shortName) + " · "_t + juce::String::fromUTF8 (info->params[(size_t) i].name) + where;
#include <stdexcept>

#include <stdexcept>
    return t.param + where;
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
void AppController::handleMidiControl (int channel, int cc, int value)
#include <stdexcept>
{
#include <stdexcept>
    value = juce::jlimit (0, 127, value);
#include <stdexcept>

#include <stdexcept>
    if (midiLearning)
#include <stdexcept>
    {
#include <stdexcept>
        const auto target = midiLearnFor;
#include <stdexcept>
        midiLearning = false;
#include <stdexcept>

#include <stdexcept>
        auto* a = new juce::DynamicObject();
#include <stdexcept>
        a->setProperty ("channel", channel);
#include <stdexcept>
        a->setProperty ("cc", cc);
#include <stdexcept>
        a->setProperty ("kind", target.kind);
#include <stdexcept>
        a->setProperty ("track", target.track);
#include <stdexcept>

#include <stdexcept>
        if (target.insert.isNotEmpty())
#include <stdexcept>
            a->setProperty ("insert", target.insert);
#include <stdexcept>

#include <stdexcept>
        a->setProperty ("param", target.param);
#include <stdexcept>
        const auto result = run ("midi.map", juce::var (a));
#include <stdexcept>
        midiNotice (result.ok ? "CC "_t + juce::String (cc) + " (canal " + juce::String (channel) + ") ligado a " + describeMidiTarget (target) + "."
#include <stdexcept>
                              : result.error,
#include <stdexcept>
                    ! result.ok);
#include <stdexcept>
        return;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    const MidiLink* found = nullptr;
#include <stdexcept>

#include <stdexcept>
    for (auto& l : model.get().midiMap)
#include <stdexcept>
        if (l.cc == cc && (l.channel == 0 || l.channel == channel))
#include <stdexcept>
        {
#include <stdexcept>
            found = &l;
#include <stdexcept>
            break;
#include <stdexcept>
        }
#include <stdexcept>

#include <stdexcept>
    if (found == nullptr)
#include <stdexcept>
        return;
#include <stdexcept>

#include <stdexcept>
    const auto target = *found;   // cópia: o comando muda o projeto
#include <stdexcept>
    const float v = (float) value / 127.0f;
#include <stdexcept>

#include <stdexcept>
    const double now = juce::Time::getMillisecondCounterHiRes();
#include <stdexcept>
    const juce::ScopedValueSetter<bool> mine (inMidiControl, true);   // o beforeAnything não fecha o próprio gesto
#include <stdexcept>

#include <stdexcept>
    if (midiGestureOpen && now - midiGestureSince > 2000.0)
#include <stdexcept>
        finishMidiControlGesture();   // girando sem parar: um passo a cada 2 s
#include <stdexcept>

#include <stdexcept>
    if (! midiGestureOpen)
#include <stdexcept>
    {
#include <stdexcept>
        registry.beginGesture ("Controlador MIDI"_t);   // a rajada inteira vira um passo de desfazer
#include <stdexcept>
        midiGestureOpen = true;
#include <stdexcept>
        midiGestureSince = now;
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    midiGestureUntil = now + 400.0;
#include <stdexcept>

#include <stdexcept>
    auto* a = new juce::DynamicObject();
#include <stdexcept>
    a->setProperty ("track", target.track);
#include <stdexcept>
    juce::String command;
#include <stdexcept>

#include <stdexcept>
    if (target.kind == "macro")
#include <stdexcept>
    {
#include <stdexcept>
        command = "mixer.setMacro";
#include <stdexcept>
        a->setProperty ("macro", target.param.getIntValue());
#include <stdexcept>
        a->setProperty ("value", v);
#include <stdexcept>
    }
#include <stdexcept>
    else if (target.kind == "mixer" && target.param == "volume")
#include <stdexcept>
    {
#include <stdexcept>
        command = "mixer.setVolume";
#include <stdexcept>
        juce::NormalisableRange<double> fader (-100.0, 6.0);   // a mesma curva do fader do mixer: o físico e o da tela juntos
#include <stdexcept>
        fader.setSkewForCentre (-12.0);
#include <stdexcept>
        a->setProperty ("db", std::round (fader.convertFrom0to1 (v) * 100.0) / 100.0);
#include <stdexcept>
    }
#include <stdexcept>
    else if (target.kind == "mixer")
#include <stdexcept>
    {
#include <stdexcept>
        command = "mixer.setPan";
#include <stdexcept>
        a->setProperty ("pan", juce::jlimit (-1.0, 1.0, (value - 64) / 63.0));   // 64 é o centro dos controladores
#include <stdexcept>
    }
#include <stdexcept>
    else if (target.kind == "insert")
#include <stdexcept>
    {
#include <stdexcept>
        const auto* m = model.get().findMixer (target.track);
#include <stdexcept>
        const auto* ins = m != nullptr ? m->findInsert (target.insert) : nullptr;
#include <stdexcept>
        const auto* info = ins != nullptr ? dsp::findEffect (ins->type.toStdString()) : nullptr;
#include <stdexcept>
        const int i = info != nullptr ? info->indexOf (target.param.toRawUTF8()) : -1;
#include <stdexcept>

#include <stdexcept>
        if (i < 0)
#include <stdexcept>
            return;
#include <stdexcept>

#include <stdexcept>
        command = "mixer.setInsertParam";
#include <stdexcept>
        a->setProperty ("insert", target.insert);
#include <stdexcept>
        a->setProperty ("param", target.param);
#include <stdexcept>
        a->setProperty ("value", automation::rangeOf (info->params[(size_t) i]).fromNormalised (v));
#include <stdexcept>
    }
#include <stdexcept>

#include <stdexcept>
    if (command.isNotEmpty())
#include <stdexcept>
        run (command, juce::var (a));
#include <stdexcept>
}
#include <stdexcept>

#include <stdexcept>
} // namespace whynot
