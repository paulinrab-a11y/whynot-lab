#include "AppController.h"
#include <stdexcept>
#include "../ideas/Analysis.h"
#include "AutomationRecording.h"
#include "../automation/Macros.h"
#include "../common/FileWrite.h"
#include "../common/ScreenWork.h"
#include "../common/SettingsFolder.h"
#include "../common/StartupTimes.h"
#include "../common/Log.h"
#include "../dsp/FxCatalog.h"
#include "../dsp/Master.h"
#include "../engine/Exporter.h"
#include "../engine/KitGenerator.h"
#include "../engine/MidiPreview.h"
#include "../engine/NanGuard.h"
#include "../engine/Mp3Encoder.h"
#include "../engine/FlacExport.h"
#include "../engine/PianoLibrary.h"
#include "../engine/PluginHost.h"
#include "../model/NoteTools.h"
#include "../plugins/IsolatedPlugin.h"
#include "../engine/SoundInfo.h"
#include "../engine/WhynotFx.h"
#include "../engine/WhynotPiano.h"
#include "../engine/WhynotSampler.h"
#include "Favorites.h"
#include "../engine/UserMix.h"
#include "../engine/WhynotSynth.h"
#include "../library/ProjectLibrary.h"
#include "../library/Templates.h"
#include "../library/SoundTags.h"
#include "../model/WnlFormat.h"
#include "../record/RecordEngine.h"
#include "../common/StopThread.h"

#include <deque>
#include <optional>

namespace whynot
{

namespace
{
    const char* const stillSavingError = "Ainda salvando o projeto anterior no disco. Tente de novo quando terminar.";   // novo/abrir/recuperar com o Ctrl+S preso no disco
// Um nome por chamada e por processo: dois apps exportando juntos não disputam o mesmo WAV
// (getNonexistentChildFile só olha o disco agora, e o arquivo nasce depois, no render).
juce::File uniqueTempWav (const juce::String& prefix)
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory)
               .getChildFile (prefix + "-" + juce::Uuid().toDashedString() + ".wav");
}

    struct WhynotEngineBehaviour : te::EngineBehaviour
    {
        WhynotEngineBehaviour (bool h, const PluginCatalog& c) : headless (h), catalog (c) {}

        bool autoInitialiseDeviceManager() override     { return ! headless; }
        bool shouldOpenAudioInputByDefault() override   { return false; }   // gravação chega na 3.4

        // Plugin bloqueado (travou no scan ou derrubou o app) não é aberto, nem dentro de um projeto.
        bool shouldLoadPlugin (te::ExternalPlugin& p) override   { return ! catalog.isBlocked (p.desc.fileOrIdentifier); }

        // Trilha muda não envia para os buses. O Tracktion continua processando uma trilha muda que dispara
        // um sidechain (o kick mudo ainda abaixa o 808); sem isto, o reverb dela continuaria saindo.
        // (29/12) De propósito: o mute de um grupo também cala os envios das trilhas de dentro (o motor dá a trilha
        // como muda quando o destino dela está mudo). É o que as outras DAWs fazem: mutar o grupo cala tudo o que
        // vem dele, reverb incluído. Não "consertar" isso.
        bool shouldProcessAuxSendWhenTrackIsMuted (te::AuxSendPlugin&) override   { return false; }

        // O padrão do Tracktion (4 no master, 16 por trilha) não cabe 8 inserts, envios e medidores.
        te::EditLimits getEditLimits() override
        {
            te::EditLimits limits;
            limits.maxPluginsOnTrack = 64;      // volume, medidor, retorno, 10 inserts e muitos envios
            limits.maxNumMasterPlugins = 16;    // o fader, 10 inserts, o medidor e o LUFS do master
            return limits;
        }

        // Baixa latência ao gravar (gravar voz, 21/10): enquanto dura, os plugins desligados saem do grafo, e o
        // atraso deles some da escuta. Fora disso ficam no grafo (desligar e religar não remonta nada).
        bool shouldBypassedPluginsBeRemovedFromPlaybackGraph() override   { return removeBypassed; }

        const bool headless;
        const PluginCatalog& catalog;
        bool removeBypassed = false;
    };

    struct WhynotUIBehaviour : te::UIBehaviour
    {
        std::unique_ptr<juce::Component> createPluginWindow (te::PluginWindowState& state) override
        {
            if (auto* ws = dynamic_cast<te::Plugin::WindowState*> (&state); ws != nullptr && createWindow)
                return createWindow (ws->plugin);

            return {};
        }

        std::function<std::unique_ptr<juce::Component> (te::Plugin&)> createWindow;

        // O padrão do Tracktion não executa a tarefa; aqui ela roda até o fim.
        void runTaskWithProgressBar (te::ThreadPoolJobWithProgress& job) override
        {
            while (job.runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain)
            {}
        }
    };
}

namespace
{
    /** O Settings.xml do Tracktion (placa de som, plugins) na pasta de dados: no app é a mesma de sempre
        (%APPDATA%\\WHYNOT LAB); no autoteste é a pasta dele, e as preferências reais ficam intactas. */
    struct WhynotPropertyStorage : te::PropertyStorage
    {
        explicit WhynotPropertyStorage (const juce::File& folder) : te::PropertyStorage ("WHYNOT LAB"), prefs (folder) {}

        juce::File getAppPrefsFolder() override
        {
            prefs.createDirectory();
            return prefs;
        }

        const juce::File prefs;
    };

    juce::File chooseDataFolder (const juce::File& requested)
    {
        return requested != juce::File() ? requested
                                         : juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("WHYNOT LAB");
    }

    std::unique_ptr<PluginCatalog> openCatalog (const juce::File& folder)
    {
        auto c = std::make_unique<PluginCatalog> (folder.getChildFile ("plugins.xml"));
        c->load();
        startup::mark ("pasta de dados e catálogo");
        return c;
    }
}

/** Scan numa thread de trabalho: cada plugin abre num processo filho; o resultado volta pela thread de mensagem. */
struct AppController::ScanThread : juce::Thread
{
    ScanThread (AppController& o, int timeout) : juce::Thread ("WHYNOT scan de plugins"), owner (o), timeoutMs (timeout), alive (o.alive) {}

    void run() override
    {
        auto progress = [this] (int done, int total, const juce::String& name)
        {
            const auto text = name.isEmpty() ? juce::String() : "Escaneando "_t + juce::String (done + 1) + " de " + juce::String (total) + ": " + name;
            const double fraction = total > 0 ? done / (double) total : 0.0;
            juce::MessageManager::callAsync ([a = alive, &o = owner, text, fraction]
            {
                if (*a && o.onScanProgress && text.isNotEmpty())
                    o.onScanProgress (text, fraction);
            });
        };

        const auto report = owner.catalog->scan (timeoutMs, progress, [this] { return threadShouldExit(); });

        juce::MessageManager::callAsync ([a = alive, &o = owner, report]
        {
            if (*a)
                o.finishScan (report);
        });
    }

    AppController& owner;
    const int timeoutMs;
    std::shared_ptr<bool> alive;
};

/** Tarefas de fundo na thread de mensagem: a prévia, as entradas MIDI ao vivo e o autosave. */
struct AppController::Housekeeping : juce::Timer
{
    explicit Housekeeping (AppController& o) : owner (o)   { startTimer (100); }

    void timerCallback() override
    {
        owner.preview.service();
        owner.routeLiveInputs();

        if (owner.recording != nullptr)
            owner.recording->service (owner.liveChannelId);   // relógio da placa x linha do tempo; notas do controlador

        owner.serviceTransport();   // a contagem passou do começo do loop: o loop liga
        owner.serviceMidiLearn();   // o gesto do controlador fecha 400 ms depois do último CC; o aprender para em 20 s
        owner.syncMonitoring();     // a monitoração pelo app: a placa pode ter mudado

        // desempenho (3.5): a carga da thread de áudio e as falhas de buffer que a placa e o JUCE contam
        auto& devices = owner.engine.getDeviceManager();
        owner.performanceMonitor.update (juce::Time::getMillisecondCounterHiRes() * 0.001, devices.getCpuUsage(),
                                         devices.deviceManager.getCurrentAudioDevice() != nullptr ? devices.deviceManager.getXRunCount() : -1);

        // congelar de novo: a trilha que mudou toca ao vivo e o render sai 1 s depois da última mudança
        // (fluidez, 22/10); fora de um gesto, para não renderizar no meio de um arraste
        if (! owner.registry.isInGesture() && owner.projector->isRefreezeDue())
            owner.syncProjector();

        // autosave: a cada 2 minutos, fora de gesto, gravação e export (autosave::Schedule)
        owner.serviceAutosave (true);   // o disco fica na fila de salvar, fora da tela (fluidez N4, 23/12)

        // a cada 1 s: as janelas de plugin que fecharam saem da anotação de suspeitos
        if (++windowTicks >= 10)
        {
            windowTicks = 0;
            owner.refreshPluginWindowMarker();
        }

        // a cada 10 s: os samples que saíram do projeto (canal apagado, sample trocado) saem da memória
        if (++pruneTicks >= 100)
        {
            pruneTicks = 0;
            owner.cache.prune();
        }
    }

    AppController& owner;
    int windowTicks = 0, pruneTicks = 0;
};

//==============================================================================
/** Durante um gesto da tela (arrastar nota, bloco ou fader), cada passo do mouse é um comando, e
    remontar o motor a cada um deixava o arraste aos trancos (pedido do usuário, 21/10). No gesto,
    a remontagem fica para no máximo a cada 30 ms; fora dele, e logo depois dele, é na hora. */
struct AppController::DeferredSync : juce::Timer
{
    explicit DeferredSync (AppController& o) : owner (o) {}

    void timerCallback() override
    {
        if (owner.syncPending)
            owner.syncProjector();

        if (! owner.registry.isInGesture())
            stopTimer();
    }

    AppController& owner;
};

//==============================================================================
/** Exportação em segundo plano: uma fila de etapas, uma por arquivo. Cada render é preparado aqui,
    na thread de mensagem (o Edit do render nasce e morre aqui), e o laço do render roda numa thread
    de trabalho, junto com o que vem depois dele (o limitador e o LAME do MP3). Um Timer acompanha. */
class AppController::ExportRunner : private juce::Timer
{
public:
    struct Step
    {
        juce::String label;
        std::function<std::unique_ptr<RenderJob> (juce::Result&)> prepare;   // thread de mensagem
        std::function<juce::Result (const std::function<bool()>& shouldStop)> after;   // thread de trabalho, depois do render
        juce::String file;                                                   // o que a etapa grava
    };

    ExportRunner (juce::String k, std::vector<Step> s, std::function<void()> cleanupFn)
        : kind (std::move (k)), steps (std::move (s)), cleanup (std::move (cleanupFn)) {}

    ~ExportRunner() override
    {
        // Fechar o app no meio: a thread do render pode estar esperando a thread de mensagem (o
        // Tracktion monta e desmonta o grafo nela), e esta aqui vai esperar a outra no join. O aviso de
        // saída faz essa espera desistir; o grafo que sobrou sai no job = nullptr, já aqui.
        stopTimer();
        cancel();
        worker.join (true);
        job = nullptr;

        if (cleanup)
            cleanup();
    }

    void start()
    {
        startTimerHz (20);
        next();
    }

    void cancel()
    {
        cancelled = true;

        if (job != nullptr)
            job->cancel();
    }

    bool isRunning() const noexcept   { return ! finished; }

    // (23/12) o consolidar de fundo: o andamento (20 vezes por segundo) e o resultado, na thread de mensagem
    std::function<void (float)> onProgress;
    std::function<void (const juce::Result&)> onFinished;

    juce::var status() const
    {
        auto o = new juce::DynamicObject();
        const int n = juce::jmax (1, (int) steps.size());
        const float inStep = job != nullptr ? job->getProgress() : 0.0f;
        const float done = finished ? (ok ? 1.0f : progressAtEnd) : ((float) index + juce::jlimit (0.0f, 1.0f, inStep)) / (float) n;

        o->setProperty ("kind", kind);
        o->setProperty ("running", ! finished);
        o->setProperty ("progress", juce::jlimit (0.0, 1.0, (double) done));
        o->setProperty ("step", juce::jmin ((int) index + 1, n));
        o->setProperty ("steps", n);
        o->setProperty ("stage", index < steps.size() ? steps[index].label : juce::String());
        o->setProperty ("finished", finished);
        o->setProperty ("ok", finished && ok);
        o->setProperty ("cancelled", finished && cancelled.load());
        o->setProperty ("message", message);
        o->setProperty ("warning", warnings.joinIntoString (" "));   // deu certo, mas com algo a avisar (o WAV clipou)

        juce::Array<juce::var> files;
        for (size_t i = 0; i < steps.size() && i < index; ++i)
            if (steps[i].file.isNotEmpty())
                files.add (steps[i].file);
        o->setProperty ("files", files);
        return juce::var (o);
    }

private:
    void next()
    {
        if (cancelled)
            return finish (juce::Result::fail ("Exportação cancelada."_t));

        if (index >= steps.size())
            return finish (juce::Result::ok());

        auto error = juce::Result::ok();
        job = steps[index].prepare (error);

        if (job == nullptr)
            return finish (error.failed() ? error : juce::Result::fail ("Não consegui preparar o render."_t));

        workerDone = false;
        worker.start ([this]
        {
            auto r = job->run();

            if (r.wasOk())
                stepWarning = job->getWarning();   // lido pela thread de mensagem só depois do workerDone

            if (r.wasOk() && ! cancelled && steps[index].after)
                r = steps[index].after ([this] { return cancelled.load(); });

            workerResult = r;
            workerDone = true;
        });
    }

    void timerCallback() override
    {
        if (! finished && job != nullptr && onProgress)
            onProgress (juce::jlimit (0.0f, 1.0f, job->getProgress()));

        if (finished || ! workerDone)
            return;

        worker.join (false);
        job = nullptr;   // o Edit do render sai na thread de mensagem

        if (stepWarning.isNotEmpty())
            warnings.addIfNotAlreadyThere (stepWarning);

        stepWarning = {};

        if (cancelled)
            return finish (juce::Result::fail ("Exportação cancelada."_t));

        if (workerResult.failed())
            return finish (workerResult);

        ++index;
        next();
    }

    void finish (const juce::Result& r)
    {
        stopTimer();
        progressAtEnd = ((float) index) / (float) juce::jmax (1, (int) steps.size());
        finished = true;
        ok = r.wasOk();
        message = r.wasOk() ? juce::String() : r.getErrorMessage();

        if (cleanup)
            cleanup();

        cleanup = nullptr;

        if (auto f = std::exchange (onFinished, nullptr))
            f (r);
    }

    const juce::String kind;
    std::vector<Step> steps;
    std::function<void()> cleanup;
    size_t index = 0;
    std::unique_ptr<RenderJob> job;
    RenderThread worker;   // o join (true) interrompe as esperas do Tracktion pela thread de mensagem
    std::atomic<bool> workerDone { false }, cancelled { false };
    juce::Result workerResult = juce::Result::ok();
    bool finished = false, ok = false;
    float progressAtEnd = 0.0f;
    juce::String message;
    juce::String stepWarning;    // escrito pela thread do render antes do workerDone
    juce::StringArray warnings;  // thread de mensagem
};

//==============================================================================
// Fluidez (23/12): uma thread para o trabalho pesado dos comandos (a análise do andamento do beat que caiu na playlist).
// Um trabalho por vez, em fila; o fim volta para a thread da tela pelo deliverBackground. Sai sem matar a thread (50b).
class AppController::BackgroundWork : private juce::Thread
{
public:
    using Work = std::function<juce::var (const std::function<bool()>&)>;
    using Done = std::function<void (const juce::var&)>;

    explicit BackgroundWork (AppController& o) : juce::Thread ("WHYNOT trabalho de fundo"), owner (o) {}

    ~BackgroundWork() override
    {
        {
            const juce::ScopedLock sl (lock);
            queue.clear();
        }

        stopThreadWithoutKilling (*this, 2000);   // o trabalho em andamento vê o "pare?" e sai
    }

    void add (Work work, Done done)
    {
        {
            const juce::ScopedLock sl (lock);
            queue.push_back ({ std::move (work), std::move (done), owner.backgroundGeneration.load() });
        }

        if (! isThreadRunning())
            startThread (Priority::low);

        notify();
    }

private:
    struct Task
    {
        Work work;
        Done done;
        int generation = 0;
    };

    void run() override
    {
        while (! threadShouldExit())
        {
            std::optional<Task> task;

            {
                const juce::ScopedLock sl (lock);

                if (! queue.empty())
                {
                    task = std::move (queue.front());
                    queue.pop_front();
                }
            }

            if (! task.has_value())
            {
                wait (-1);
                continue;
            }

            const int generation = task->generation;
            auto& gen = owner.backgroundGeneration;
            auto result = task->work ([this, &gen, generation] { return threadShouldExit() || gen.load() != generation; });

            if (threadShouldExit() || gen.load() != generation)
                continue;   // cancelado: o resultado não serve mais

            juce::MessageManager::callAsync ([alive = owner.alive, o = &owner, generation, done = std::move (task->done), result]
            {
                if (*alive)
                    o->deliverBackground (generation, [done, result] { done (result); });
            });
        }
    }

    AppController& owner;
    juce::CriticalSection lock;
    std::deque<Task> queue;
};

AppController::AppController (bool isHeadless, const juce::File& requestedDataFolder)
    : dataFolder (chooseDataFolder (requestedDataFolder)),
      catalog (openCatalog (dataFolder)),
      engine (std::make_unique<WhynotPropertyStorage> (dataFolder),
              std::make_unique<WhynotUIBehaviour>(),
              std::make_unique<WhynotEngineBehaviour> (isHeadless, *catalog)),
      cache (engine.getAudioFileFormatManager().readFormatManager),
      registry (model, *this),
      headless (isHeadless),
      keys (dataFolder.getChildFile ("atalhos.json"))
{
    startup::mark ("motor (Tracktion)");

    if (requestedDataFolder != juce::File())
        settingsFolderOverride() = dataFolder.getFullPathName();

    keys.load();

    engine.getPluginManager().createBuiltInType<WhynotSamplerPlugin>();
    engine.getPluginManager().createBuiltInType<WhynotSynthPlugin>();
    engine.getPluginManager().createBuiltInType<WhynotPianoPlugin>();
    engine.getPluginManager().createBuiltInType<NanGuardPlugin>();   // (24/12) Projector: guarda de NaN por trilha
    WhynotFxPlugin::registerAll (engine);
    Favorites::get().setFolder (dataFolder);   // favoritos.json; migra o synth-favoritos.txt antigo
    piano::setDataFolder (dataFolder);
    usermix::setDataFolder (dataFolder);   // cadeias e presets do artista (Mixagem, 21/10)
    templates::setDataFolder (dataFolder);   // <dados>/Templates (16/11)
    soundtags::Store::get().setFolder (dataFolder);   // <dados>/tags-sons.json (16/11)
    startup::mark ("atalhos, tipos de plugin e pastas");

    if (! headless)
        pianoPrefetch = std::make_unique<piano::Prefetch>();

    trackSuspects = ! headless;
    recoverFromPluginCrash();
    collectCrashSuspects();
    catalog->fillKnownList (engine.getPluginManager().knownPluginList);
    installPluginLoader();
    startup::mark ("catálogo de plugins");

    edit = te::Edit::createSingleTrackEdit (engine);
    projector = std::make_unique<Projector> (*edit, cache, Projector::Mode::followProject, 1, catalog.get());
    projector->onBeforeFreeze = [this] { if (openingDepth > 0) endPluginOpening(); };
    projector->setTransportLoopManaged (true);
    masterLogger.start();   // os últimos 60 s do master, sempre (23/12)
    projector->setMasterSink (&masterLogger);   // o loop do transporte é o applyTransportLoop (seleção de tempo e contagem)

    // A contagem toca a partir de um tempo negativo quando a agulha está no começo: o transporte do
    // Tracktion só aceita posições até "- contagem - 0,5 s" com o modo de contagem dele ligado.
    edit->setCountInMode (te::Edit::CountIn::twoBar);

    // Com janela, congelar de novo espera 1 s sem mudança (o render roda na thread da tela). Sem janela (autoteste,
    // modo da IA) continua na hora, no próprio comando.
    if (! headless)
        projector->setRefreezeDelay (1.0);

    // Com janela, o sample que não está no cache carrega numa thread de trabalho (samples-async, 10/11): abrir um
    // projeto ou soltar um arquivo longo não trava a tela. Sem janela (autoteste, --render, IA) decodifica na hora.
    if (! headless)
        projector->setAsyncSampleLoads (true);

    if (! headless)
        edit->getTransport().ensureContextAllocated();

    startup::mark ("edit e projetor");
    recording = std::make_unique<RecordEngine> (engine, *edit, dataFolder, headless);

    // Capture MIDI (bloco 3): as notas do controlador também ficam guardadas, com a hora em que chegaram
    recording->onLiveNote = [this] (int key, int velocity, bool on, double ageMs)
    {
        rememberLiveNote (key, velocity, on, juce::Time::getMillisecondCounterHiRes() - juce::jmax (0.0, ageMs));
    };

    // MIDI learn (bloco 4d): os knobs e faders do controlador
    recording->onLiveControl = [this] (int channel, int cc, int value) { handleMidiControl (channel, cc, value); };

    // encaixe na escala com o teclado MIDI físico (12/12): a nota do controlador passa pelo liveNote, que encaixa
    recording->onDirectNote = [this] (int key, int velocity, bool on) { liveNote ({}, key, velocity, on); };

    // tom do beat: uma thread de trabalho só para isso, também sem janela (o audio.detectKey da IA)
    beatKeys = std::make_unique<BeatKeyAnalyzer>();
    beatKeys->onAnalysed = [this] (const juce::File& f) { if (onBeatKey) onBeatKey (f); };

    // o BPM e o tom dos sons do navegador (bloco 4b): uma thread de leitura e o cache na pasta de dados
    soundInfos = std::make_unique<SoundInfoCache> (dataFolder.getChildFile ("sons-analise.json"));

    // separação de stems (06/12): o modelo fica na pasta de dados, baixado na primeira vez
    stemSeparator = std::make_unique<StemSeparator> (dataFolder.getChildFile ("Modelos").getChildFile ("ggml-model-htdemucs-4s-f16.bin"));
    stemSeparator->onFinished = [this] (const StemSeparator::Status& s) { deliverStems (s); };

    startup::mark ("gravação, análises e stems");
    registerCoreCommands (registry);
    registerCompositionCommands (registry);
    registerPluginCommands (registry);
    registerMixCommands (registry);
    registerExportCommands (registry);
    registerDeviceCommands (registry);
    registerIdeasCommands (registry);
    registerSynthCommands (registry);
    registerPianoCommands (registry);
    registerRecordCommands (registry);
    registerAutomationCommands (registry);
    registerPerformanceCommands (registry);
    registerSliceCommands (registry);
    registerBeatCommands (registry);
    registerLibraryCommands (registry);
    registerFavoritesCommands (registry);
    registerBrowserCommands (registry);
    registerMidiLearnCommands (registry);

    // o gesto dos knobs do controlador (bloco 4d) fecha antes de qualquer outro comando, gesto ou desfazer
    registry.beforeAnything = [this] { if (! inMidiControl) finishMidiControlGesture(); };
    registerAudioMidiCommands (registry);
    registerLayerCommands (registry);
    registerPitchBendCommands (registry);
    registerPlaylistEditCommands (registry);
    registerNoteTuneCommands (registry);   // afinação nota a nota (27/10)
    registerGrooveCommands (registry);     // swing e começo do play no PAT (29/10)
    registerTemplateCommands (registry);   // templates de projeto (16/11)
    registerGroupCommands (registry);      // grupos no mixer e pastas na playlist (04/12)
    registerStemCommands (registry);       // separação de stems por IA (06/12)

    // Prévia do navegador de sons: depende do player daqui, então o comando mora aqui.
    registry.add ({ "browser.preview", "Ouvir prévia"_t,
                    params::schema ({ { "path", "string", true, "Arquivo de áudio (WAV, AIFF, FLAC, OGG, MP3); toca até 30 s"_t } }), false,
                    [this] (CommandContext&, const juce::var& a)
                    {
                        const juce::File file (params::string (a, "path"));

                        if (! file.existsAsFile())
                            return CommandResult::fail ("Arquivo não encontrado: "_t + file.getFullPathName());

                        if (previewFile (file))
                            return CommandResult::success();

                        return CommandResult::fail (headless ? "Sem placa de som no modo sem janela."_t
                                                             : "Não consegui abrir esse arquivo de áudio (ou a placa de som está fechada)."_t);
                    } });

    registry.add ({ "browser.stopPreview", "Parar prévia"_t, params::schema ({}), false,
                    [this] (CommandContext&, const juce::var&) { stopPreview(); return CommandResult::success(); } });

    startup::mark ("comandos");
    model.addListener (this);
    newProject();
    startup::mark ("projeto novo");

    // (avisos-tela) o projeto que nunca foi salvo grava em <dados>/Gravacoes: o take que uma queda deixou lá sem
    // fechar só é achado aqui, na partida (o openProject varre a gravacoes/ do projeto aberto).
    collectOrphanTakes (dataFolder.getChildFile ("Gravacoes"));

    if (! headless)
    {
        session = std::make_unique<Session> (dataFolder);
        engine.getDeviceManager().deviceManager.addAudioCallback (&preview);
        housekeeping = std::make_unique<Housekeeping> (*this);
    }

    // Tela Projetos (21/10, 3.3): as prévias renderizam num Edit próprio e o deck toca por fora do Edit,
    // como a prévia do navegador. Sem janela não há placa nem render a cada salvar.
    projectLibrary = std::make_unique<library::ProjectLibrary> (library::ProjectLibrary::Host {
        engine, cache, catalog.get(), dataFolder,
        [this] { return isPlaying(); },
        [this] { return isExportingInBackground() || isRenderingRange(); },   // a prévia espera o consolidar também
        [this] { stop(); },
        headless ? nullptr : &engine.getDeviceManager().deviceManager });
    projectLibrary->renderOnSave = ! headless;

    if (! headless)
        projectLibrary->setRoots ({ getDefaultProjectsFolder() });

    // Gravar automação (26/10): abre a volta antes do primeiro knob e fecha antes de outra edição
    automationRecording = std::make_unique<AutomationRecording> (*this);
    registry.beforeCommand = [this] (const juce::String& id) { if (automationRecording != nullptr) automationRecording->beforeCommand (id); };
    registry.beforeGestureBegins = [this] { if (automationRecording != nullptr) automationRecording->beforeGesture(); };
    startup::mark ("sessão, faxina e biblioteca");
}

void AppController::setAutomationRecording (bool on)
{
    if (automationRecording != nullptr)
        automationRecording->setArmed (on);

    if (on)
        dirtyPlugins.markAll();   // a automação gravada pode mexer em parâmetro de VST3 sem janela aberta
}

bool AppController::isAutomationRecording() const
{
    return automationRecording != nullptr && automationRecording->isArmed();
}

juce::Array<juce::var> AppController::capturedAutomation() const
{
    return automationRecording != nullptr ? automationRecording->capturedPasses() : juce::Array<juce::var>();
}

void AppController::clearCapturedAutomation()
{
    if (automationRecording != nullptr)
        automationRecording->clearCaptured();
}

void AppController::rememberCapturedPluginBases()
{
    if (automationRecording != nullptr)
        automationRecording->rememberCapturedBases();
}

void AppController::forgetCapturedPluginBases()
{
    if (automationRecording != nullptr)
        automationRecording->forgetCapturedBases();
}

AppController::~AppController()
{
    ++openRequest;    // um abrir pela tela ainda na fila não troca o projeto no meio do fechar
    waitForSaves();   // o Ctrl+S de logo antes de fechar vai inteiro para o disco, e a volta roda com tudo vivo
    registry.beforeCommand = nullptr;
    registry.beforeGestureBegins = nullptr;
    automationRecording = nullptr;   // sai do Edit antes do motor (uma volta aberta ao fechar o app se perde)
    beatKeys = nullptr;       // cancela a análise de tom em andamento e espera a thread sair
    stemSeparator = nullptr;  // cancela a separação em andamento (o trecho do modelo termina) e espera a thread
    soundInfos = nullptr;     // a leitura dos sons do navegador para, e o cache vai para o disco
    projectLibrary = nullptr;   // cancela a prévia renderizando e tira o deck da placa, antes do motor
    ++backgroundGeneration;   // (23/12) o que terminar agora não entra mais no projeto
    backgroundWork = nullptr;   // a análise em andamento para, e a thread sai sem ser morta
    {
        // o consolidar de fundo: cancela e espera o render, antes de o motor sair; o WAV pela metade não fica
        const bool unfinished = rangeRunner != nullptr && rangeRunner->isRunning();
        rangeRunner = nullptr;

        if (unfinished && rangeTarget.getSize() == 0)
            rangeTarget.deleteFile();   // (revisão 25/12) só a reserva vazia: o parcial o RenderJob já apagou
    }
    exportRunner = nullptr;   // cancela e espera o render em andamento, antes de o motor sair
    IsolatedPluginInstance::stopAllLoading();   // (25/12) plugin isolado ainda abrindo: a thread sai e o processo dele morre
    plugin_host::finishOpening();   // (25/12) fechar sem queda não acusa o último plugin aberto
    deferredSync = nullptr;
    *alive = false;
    housekeeping = nullptr;

    if (wroteSuspects)
        crashSuspectsFile().deleteFile();   // fechou direito: ninguém a culpar

    if (! headless)
        engine.getDeviceManager().deviceManager.removeAudioCallback (&preview);

    if (scanThread != nullptr)
        whynot::stopThreadWithoutKilling (*scanThread, 5000);   // o scan mata o processo filho ao ser cancelado

    model.removeListener (this);
    recording = nullptr;   // descarta uma gravação em andamento e sai da placa antes do Edit
    edit->getTransport().stop (false, true);
    projector = nullptr;
    edit = nullptr;
}

juce::Array<juce::File> AppController::soundFolders() const
{
    // as mesmas do navegador de sons: o kit, a Biblioteca e as pastas extras (a configuração que o SampleBrowser grava)
    juce::Array<juce::File> folders;

    if (const auto kit = getKitFolder(); kit.isDirectory())
        folders.add (kit);

    folders.add (getDefaultProjectsFolder().getChildFile ("Biblioteca"));

    juce::PropertiesFile::Options options;
    options.applicationName = "Navegador";
    options.filenameSuffix = ".settings";
    options.folderName = settingsFolderName();
    options.osxLibrarySubFolder = "Application Support";

    if (const auto file = options.getDefaultFile(); file.existsAsFile())
    {
        juce::PropertiesFile settings (file, options);

        for (auto& path : juce::StringArray::fromLines (settings.getValue ("extraFolders")))
            if (const juce::File folder (path); path.isNotEmpty() && folder.isDirectory())
                folders.addIfNotAlreadyThere (folder);
    }

    return folders;
}

juce::File AppController::getKitFolder() const
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
             .getChildFile ("WHYNOT LAB").getChildFile ("Kit");
}

juce::File AppController::getDefaultProjectsFolder() const
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("WHYNOT LAB");
}

void AppController::projectChanged (const ProjectModel&)
{
    // A comparação A/B vale para o mixer de quando ligou: qualquer mudança nele a desliga.
    if (auditionOn && model.get().mixer != auditionMixer)
    {
        auditionOn = false;
        projector->setAudition (false, 0.0f);
    }

    // solo de um insert: o insert (ou a trilha) sumiu, o solo some junto
    if (soloInsertId.isNotEmpty())
    {
        auto* m = model.get().findMixer (soloInsertTrack);

        if (m == nullptr || m->findInsert (soloInsertId) == nullptr)
        {
            soloInsertTrack = soloInsertId = {};
            projector->setInsertSolo ({}, {});
        }
    }

    ++editsSinceAutosave;
    noteInsertedPlugins();

    if (registry.isInGesture())
    {
        syncPending = true;

        if (deferredSync == nullptr)
            deferredSync = std::make_unique<DeferredSync> (*this);

        if (! deferredSync->isTimerRunning())
            deferredSync->startTimer (30);

        return;
    }

    syncProjector();
}

/** (26/12) Os VST3 que abrirem dentro deste escopo mostram o aviso; ao sair (por onde for, até exceção) o aviso some. */
struct AppController::OpeningScope
{
    explicit OpeningScope (AppController& a) : app (a)
    {
        if (app.openingDepth++ == 0)
        {
            app.openingIndex = 0;
            app.openingDone = false;
            app.openingTotal = app.onPluginOpening ? app.pluginsToOpen() : 0;
        }
    }

    ~OpeningScope()
    {
        if (--app.openingDepth == 0)
            app.endPluginOpening();
    }

    AppController& app;
};

juce::String AppController::pluginOpeningText (const juce::String& name, int index, int total)
{
    return "Abrindo "_t + name + (total > 1 && index >= 1 && index <= total ? " (" + juce::String (index) + " de " + juce::String (total) + ")" : juce::String());
}

void AppController::endPluginOpening()
{
    // a última abertura terminou: o aviso some já, antes do congelamento (um "5 de 5" parado nele culparia o plugin)
    openingDone = true;

    if (std::exchange (openingShown, false) && onPluginOpening)
        onPluginOpening ({});
}

int AppController::pluginsToOpen() const
{
    // os VST3 do projeto que ainda não estão vivos (o que falhou antes e abre depois da varredura também conta) e que abrem aqui (bloqueado não abre; isolado abre em segundo plano).
    // Plugin que falta no disco também conta: a contagem pode não chegar ao total, nunca passar dele.
    auto opensHere = [this] (const PluginRef& ref)
    {
        const auto file = juce::File::isAbsolutePath (ref.file) ? juce::File (ref.file).getFullPathName() : ref.file;
       #if JUCE_WINDOWS
        if (catalog->isIsolated (file))
            return false;
       #endif
        return ! catalog->isBlocked (file);
    };

    int n = 0;

    for (auto& c : model.get().channels)
        if (c.isPlugin() && ! plugin_host::isOpen (projector->instrumentFor (c.id)) && opensHere (c.plugin))
            ++n;

    for (auto& m : model.get().mixer)
        for (auto& ins : m.inserts)
            if (ins.kind == "vst3" && ! plugin_host::isOpen (projector->insertPlugin (m.id, ins.id)) && opensHere (ins.plugin))
                ++n;

    return n;
}

void AppController::syncProjector()
{
    syncPending = false;
    OpeningScope opening (*this);
    projector->sync (model.get(), model.projectFolder(), std::exchange (pendingSync, change::Mask (0)));
    plugin_host::finishOpening();   // (25/12) plugin que abriu fora do plugin_host::create (o create já apagou o dele)
    applyTransportLoop();
    syncMonitoring();
    requestBeatKeys();
}

void AppController::syncMonitoring()
{
    if (recording != nullptr)
        recording->syncMonitoring (model.get(), [this] (const juce::String& id) { return projector->mixerTrackFor (id); });
}

void AppController::applyLowLatency()
{
    // Baixa latência ao gravar: gravando com a monitoração, os efeitos com atraso das trilhas que
    // monitoram e do master saem do que se ouve. O take é seco de qualquer jeito. Voltam ao parar.
    std::set<juce::String> cut;
    juce::StringArray names;

    if (recording != nullptr && recording->isRecording() && recording->settings().lowLatency && ! recording->monitoredTracks().isEmpty())
    {
        auto addTrack = [&] (const juce::String& id)
        {
            if (const auto* m = model.get().findMixer (id))
            {
                for (auto& ins : m->inserts)
                {
                    if (auto* plugin = projector->insertPlugin (id, ins.id); plugin != nullptr && plugin->getLatencySeconds() > 0.0)
                    {
                        cut.insert (ins.id);
                        names.add (plugin->getName());
                    }
                }
            }
        };

        for (auto& id : recording->monitoredTracks())
            addTrack (id);

        addTrack (masterTrackId);
    }

    if (cut == projector->getLowLatencyOff())
        return;

    if (auto* behaviour = dynamic_cast<WhynotEngineBehaviour*> (&engine.getEngineBehaviour()))
        behaviour->removeBypassed = ! cut.empty();

    projector->setLowLatencyOff (cut);
    syncProjector();
    edit->restartPlayback();

    if (! cut.empty())
        recording->setMessage ("Baixa latência: fora da escuta enquanto grava: "_t + names.joinIntoString (", ") + ".");
}

void AppController::requestBeatKeys()
{
    // beat novo no projeto (canal de áudio, bloco na playlist ou sample longo): analisa sozinho, em segundo plano
    if (beatKeys == nullptr)
        return;

    for (auto& beat : beatKeys->beatsOf (model))
    {
        const auto path = beat.file.getFullPathName();

        if (! requestedBeats.contains (path))
        {
            requestedBeats.add (path);
            beatKeys->request (beat.file);
        }
    }
}

void AppController::finishBeatAnalysis (int timeoutMs)
{
    if (beatKeys != nullptr)
        beatKeys->finishAll (timeoutMs);
}

//==============================================================================
// Separação de stems por IA (06/12)

void AppController::finishStems (int timeoutMs)
{
    if (stemSeparator != nullptr && stemSeparator->waitUntilIdle (timeoutMs))
        if (auto f = stemSeparator->takeFinished())
            deliverStems (*f);
}

void AppController::deliverStems (const StemSeparator::Status& s)
{
    const auto placed = s.state == StemSeparator::State::done && ! s.download ? placeStems (s) : CommandResult::success();

    if (onStems)
        onStems (s, placed);
}

CommandResult AppController::placeStems (const StemSeparator::Status& s)
{
    const auto& p = model.get();
    const auto* item = s.item.isNotEmpty() ? p.findItem (s.item) : nullptr;   // pode ter sido apagado no meio
    int at = (int) p.playlistTracks.size();   // a posição (de 0) da primeira raia nova
    int start = needleTicks;

    if (item != nullptr && item->kind == "audio")
    {
        for (int i = 0; i < (int) p.playlistTracks.size(); ++i)
            if (p.playlistTracks[(size_t) i].id == item->track)
                at = i + 1;

        start = item->start;
    }
    else
    {
        item = nullptr;
    }

    juce::Array<juce::var> steps;
    auto step = [&steps] (const char* id, juce::DynamicObject* params)
    {
        auto o = new juce::DynamicObject();
        o->setProperty ("id", id);
        o->setProperty ("params", juce::var (params));
        steps.add (juce::var (o));
    };

    const auto names = StemSeparator::stemNames();

    for (int k = 0; k < s.stems.size(); ++k)
    {
        auto t = new juce::DynamicObject();
        t->setProperty ("at", at + k + 1);
        t->setProperty ("name", names[k].substring (0, 1).toUpperCase() + names[k].substring (1) + " (stem)");
        step ("playlist.addTrack", t);
    }

    for (int k = 0; k < s.stems.size(); ++k)
    {
        auto a = new juce::DynamicObject();
        a->setProperty ("path", s.stems[k].getFullPathName());
        a->setProperty ("track", at + k + 1);
        a->setProperty ("start", start);

        if (item != nullptr)
        {
            // o mesmo trecho do bloco, no mesmo tempo: os WAVs têm a duração do original
            a->setProperty ("length", item->length);
            a->setProperty ("offsetSeconds", item->offsetSeconds);
            a->setProperty ("stretch", item->stretch);
            a->setProperty ("tape", item->tape);
            a->setProperty ("pan", item->pan);
        }

        step ("playlist.addItem", a);
    }

    if (item != nullptr)
    {
        auto m = new juce::DynamicObject();
        m->setProperty ("item", item->id);
        m->setProperty ("muted", true);   // os stems somados já tocam a música; o original fica mudo, para comparar
        step ("playlist.updateItem", m);
    }

    return registry.runBatch (steps, "Separar stems"_t);
}

//==============================================================================
void AppController::play()
{
    auto& transport = edit->getTransport();
    const bool willRecord = recording != nullptr && recording->isRecordMode() && ! recording->isRecording();

    // Gravar áudio no PAT: o take é um clipe da playlist, que só toca no SONG. Com algo na playlist, o
    // app passa para o SONG antes (é um passo de desfazer à parte). Com a playlist vazia não há o que
    // tocar no SONG: grava o padrão como ele toca, e o padrão vai junto para a playlist ao guardar.
    const bool toSong = willRecord && ! model.get().songMode && ! model.get().playlistItems.empty()
                        && std::any_of (model.get().mixer.begin(), model.get().mixer.end(), [] (const MixerTrack& m) { return m.armed; });

    if (toSong)
    {
        auto on = new juce::DynamicObject();
        on->setProperty ("on", true);
        registry.run ("transport.setSongMode", juce::var (on));
    }

    // A agulha (ou a seleção de tempo) no SONG; o começo do padrão no PAT. Gravando com contagem, o
    // transporte começa N compassos antes, mais meio tempo: o clique sai só no primeiro tempo cheio.
    auto plan = startPlan (willRecord ? recording->settings().countInBars : 0, willRecord);
    double halfBeat = plan.countIn > 0.0 ? 30.0 / bpmAt (plan.recordFrom) : 0.0;
    double transportStart = plan.playFrom - halfBeat;

    // REC ligado: grava junto. Se não der (nada armado, placa sem entrada), toca assim mesmo, sem a
    // contagem; o motivo fica em record.state e na barra de status.
    if (willRecord && beginRecording ({ plan.recordFrom, transportStart, plan.passEnd, transportLoopRange().getStart().inSeconds(), false }).failed())
    {
        plan = startPlan (0);
        halfBeat = 0.0;
        transportStart = plan.playFrom;
    }
    else if (toSong)
    {
        recording->setMessage ("Passei para o SONG: o take de áudio é um clipe da playlist."_t);   // depois do begin, que limpa
    }

    applyLowLatency();

    loopHoldUntil.reset();

    if (transportStart < transportLoopRange().getStart().inSeconds() - 1.0e-9)
        loopHoldUntil = transportLoopRange().getStart().inSeconds();

    applyTransportLoop (true);
    transport.setPosition (te::TimePosition::fromSeconds (transportStart));

    // Sem janela não há placa: o play do Tracktion montaria um contexto de reprodução (threads e grafo)
    // que nada consome, como o construtor já evita. A gravação simulada do autoteste começa igual.
    if (headless)
        return;

    transport.play (false);

    // O play do Tracktion limpa a faixa do clique: ela vale a partir daqui. Com o metrônomo desligado,
    // o clique toca só na contagem; o último tempo dela fica meio tempo antes do take.
    if (plan.countIn > 0.0 && recording != nullptr && recording->isRecording())
        edit->setClickTrackRange ({ te::TimePosition::fromSeconds (plan.playFrom - 0.001),
                                    te::TimePosition::fromSeconds (plan.recordFrom - halfBeat) });
}

void AppController::playFrom (int ticks)
{
    // a ferramenta Tocar da playlist: começa onde a pessoa clicou (a agulha fica onde estava)
    auto& transport = edit->getTransport();
    loopHoldUntil.reset();
    applyTransportLoop();
    transport.setPosition (te::TimePosition::fromSeconds (secondsAt (ticks)));

    if (! headless)
        transport.play (false);
}

void AppController::stop()
{
    finishRecording();   // antes de parar: com o transporte ainda tocando dá para medir o relógio, se faltava

    auto& transport = edit->getTransport();
    transport.stop (false, false);
    loopHoldUntil.reset();
    applyTransportLoop();

    // volta para onde o play começa: a seleção de tempo ou a agulha (no PAT, o começo do padrão), como o
    // FL volta para a marca de posição
    transport.setPosition (te::TimePosition::fromSeconds (startPlan (0).recordFrom));
}

void AppController::setPlayStart (int ticks)
{
    needleTicks = juce::jlimit (0, maxTimelineTicks, ticks);

    // parado, o transporte já fica na agulha (a posição na barra e o playhead mostram); tocando, pula para ela
    auto& transport = edit->getTransport();

    if (model.get().songMode || transport.isPlaying())
        transport.setPosition (te::TimePosition::fromSeconds (secondsAt (needleTicks)));
}

void AppController::setPatternStart (int ticks)
{
    const auto* pat = model.get().currentPatternPtr();
    patternStartFor = pat != nullptr ? pat->id : juce::String();
    patternStartTicks = pat != nullptr ? juce::jlimit (0, juce::jmax (ticksPerStep, pat->lengthTicks()) - 1, ticks) : 0;

    // como a agulha do SONG: parado, o transporte já fica no ponto; tocando o padrão, pula para ele
    if (! model.get().songMode)
        edit->getTransport().setPosition (te::TimePosition::fromSeconds (secondsAt (patternStartTicks)));
}

int AppController::patternStart() const
{
    // vale só no padrão em que foi marcado, e dentro dele (o padrão pode ter encolhido)
    const auto* pat = model.get().currentPatternPtr();
    return pat != nullptr && pat->id == patternStartFor && patternStartTicks < pat->lengthTicks() ? patternStartTicks : 0;
}

int AppController::countInBeatsLeft() const
{
    if (recording == nullptr || ! recording->isRecording())
        return 0;

    // um número por clique: 4, 3, 2, 1 (o meio tempo antes do primeiro clique já mostra o 4)
    const auto& p = model.get();
    // (28/12) em tempos do mapa de tempo, que é o que o clique toca: com a curva de andamento o BPM do projeto erra
    const auto& tempo = edit->tempoSequence;
    const double left = tempo.toBeats (te::TimePosition::fromSeconds (recording->recordFromSeconds())).inBeats()
                        - tempo.toBeats (edit->getTransport().getPosition()).inBeats();
    const int beats = recording->settings().countInBars * juce::jmax (1, p.timeSigNum);
    return left > 0.0 ? juce::jlimit (1, juce::jmax (1, beats), (int) std::ceil (left - 1.0e-9)) : 0;
}

void AppController::setTimeSelection (juce::Range<int> r)
{
    timeSelection = r;
    applyTransportLoop();   // no SONG, a seleção é o loop
}

te::TimeRange AppController::transportLoopRange() const
{
    const auto selection = songSelection();

    if (selection.isEmpty())
        return { te::TimePosition(), te::TimePosition::fromSeconds (projector->lengthSeconds()) };

    return { te::TimePosition::fromSeconds (secondsAt (selection.getStart())), te::TimePosition::fromSeconds (secondsAt (selection.getEnd())) };
}

juce::Range<int> AppController::songSelection() const
{
    return model.get().songMode && timeSelection.getLength() > 0 ? timeSelection : juce::Range<int>();
}

record::StartPlan AppController::startPlan (int countInBars, bool forTake) const
{
    const auto& p = model.get();
    const int barTicks = juce::jmax (1, p.timeSigNum) * ticksPerBar4 / juce::jmax (1, p.timeSigDen);
    const double barSeconds = ticksToSeconds (barTicks, p.bpm);

    // PAT: o padrão em loop, do começo do play que a pessoa marcou (29/10; o loop dá a volta no padrão inteiro).
    // Gravando, do começo do padrão: o take dura o que a pessoa gravar (o padrão vai junto para a playlist).
    if (! p.songMode)
        return record::planStart (forTake ? 0.0 : secondsAt (patternStart()), 0.0, 0.0, record::noLimit, countInBars, barSeconds);

    // Gravando no SONG sem seleção, a música passa do fim em vez de voltar (applyTransportLoop), como
    // no FL: o take segue. Com seleção e o loop ligado, o take vale até a volta.
    const auto selection = songSelection();
    const double selStart = secondsAt (selection.getStart()), selEnd = secondsAt (selection.getEnd());
    const double loopEnd = p.loop && ! selection.isEmpty() ? selEnd : record::noLimit;
    const double needle = secondsAt (needleTicks);

    // (28/12) a contagem no andamento de onde o take começa (o que o clique toca ali), não no BPM do projeto
    const double from = selection.isEmpty() ? needle : selStart;
    return record::planStart (needle, selStart, selEnd, loopEnd, countInBars, ticksToSeconds (barTicks, bpmAt (from)));
}

void AppController::applyTransportLoop (bool starting)
{
    // O loop: a seleção de tempo no SONG, como no FL; sem ela, o padrão (PAT) ou a música inteira.
    auto& transport = edit->getTransport();
    const auto range = transportLoopRange();
    bool loopOn = model.get().loop;

    // gravando no SONG sem seleção de tempo: a música passa do fim, para o take seguir (como no FL)
    if (recording != nullptr && recording->isRecording() && model.get().songMode && songSelection().isEmpty())
        loopOn = false;

    // A contagem começa antes do loop: ligado, o Tracktion pularia para dentro dele. Liga quando a
    // agulha entrar no loop (serviceTransport, a cada 100 ms).
    if (loopHoldUntil.has_value())
    {
        if (starting || (transport.isPlaying() && transport.getPosition().inSeconds() < *loopHoldUntil))
            loopOn = false;
        else
            loopHoldUntil.reset();
    }

    if (transport.getLoopRange() != range)
        transport.setLoopRange (range);

    if (transport.looping.get() != loopOn)
        transport.looping = loopOn;
}

void AppController::serviceTransport()
{
    if (loopHoldUntil.has_value()
        && (! edit->getTransport().isPlaying() || edit->getTransport().getPosition().inSeconds() >= *loopHoldUntil))
        applyTransportLoop();
}

bool AppController::isPlaying() const
{
    return edit->getTransport().isPlaying();
}

void AppController::togglePause()
{
    // como o Ctrl+Espaço do FL: para onde está e continua dali
    auto& transport = edit->getTransport();

    if (transport.isPlaying())
    {
        finishRecording();
        transport.stop (false, false);
    }
    else
    {
        // continua de onde parou, sem contagem: o take vale daqui até a volta do loop
        if (recording != nullptr && recording->isRecordMode() && ! recording->isRecording())
        {
            const double from = transport.getPosition().inSeconds();
            const double loopEnd = transport.looping.get() && ! songSelection().isEmpty() ? transportLoopRange().getEnd().inSeconds() : record::noLimit;
            beginRecording ({ from, from, model.get().songMode && loopEnd > from ? loopEnd : record::noLimit,
                              transportLoopRange().getStart().inSeconds(), false });
            applyTransportLoop();
            applyLowLatency();
        }

        if (! headless)
            transport.play (false);
    }
}

double AppController::positionInSteps() const
{
    // pelo mapa de tempo, como o Projector põe as notas (toTime): segue a curva de andamento (08/12)
    return edit->tempoSequence.toBeats (edit->getTransport().getPosition()).inBeats() * (ticksPerBeat / (double) ticksPerStep);
}

double AppController::audibleSeconds() const
{
    auto& transport = edit->getTransport();

    if (auto* context = transport.getCurrentPlaybackContext(); context != nullptr && transport.isPlaying())
        return context->getAudibleTimelineTime().inSeconds();

    return transport.getPosition().inSeconds();
}

double AppController::outputLatencySeconds() const
{
    if (auto* device = const_cast<te::Engine&> (engine).getDeviceManager().deviceManager.getCurrentAudioDevice())
        if (const double rate = device->getCurrentSampleRate(); rate > 0.0)
            return device->getOutputLatencyInSamples() / rate;

    return 0.0;
}

double AppController::stepsAt (double seconds) const
{
    return edit->tempoSequence.toBeats (te::TimePosition::fromSeconds (juce::jmax (0.0, seconds))).inBeats() * (ticksPerBeat / (double) ticksPerStep);
}

double AppController::bpmAt (double seconds) const
{
    return juce::jmax (1.0, edit->tempoSequence.getBpmAt (te::TimePosition::fromSeconds (juce::jmax (0.0, seconds))));
}

double AppController::secondsAt (int ticks) const
{
    return edit->tempoSequence.toTime (te::BeatPosition::fromBeats (juce::jmax (0, ticks) / (double) ticksPerBeat)).inSeconds();
}

//==============================================================================
juce::Result AppController::newProject()
{
    ++openRequest;   // um abrir pela tela ainda na fila perde a vez para o novo
    if (! saveQueue->waitUntilIdle (switchProjectWaitMs))   // um Ctrl+S pendente termina no projeto dele, não no novo
        return juce::Result::fail (juce::String::fromUTF8 (stillSavingError));

    cancelBackgroundWork();   // (23/12) depois da espera: um "novo" recusado não cancela o trabalho de fundo
    cancelMidiLearn();
    needleTicks = 0;
    patternStartTicks = 0;
    timeSelection = {};
    stop();
    stopAudition();

    juce::String error;
    const auto kit = KitGenerator::ensureKit (getKitFolder(), error);

    if (kit.isEmpty())
        return juce::Result::fail (error);

    // templates (16/11): o template pedido (template.new) ou o padrão do usuário pode trazer o projeto inteiro;
    // senão vale o de sempre, o kit, e o de fábrica com kit ajusta BPM, tom e mixagem depois (finishNewProject)
    Project fresh;
    const bool fromTemplate = templates::beginNewProject (fresh);
    wnl::normalise (fresh);
    projectNotices.clear();   // (avisos-tela) eram do projeto de antes
    newerAppFeatures.clear();
    newerAppFile = juce::File();
    model.file = juce::File();
    // (21/12, leva 43) Os plugins do projeto de antes saem primeiro: com os mesmos ids de canal e de insert (reabrir o
    // mesmo arquivo, ou o mesmo template), o Projector reaproveitava a instância viva, e o timbre não salvo ficava.
    Project none;
    wnl::normalise (none);
    projector->sync (none, model.projectFolder());
    pluginBaselinePending = true;
    model.replace (fresh);
    dirtyPlugins.clear();

    for (auto& sound : fromTemplate ? decltype (kit) {} : kit)
    {
        auto params = new juce::DynamicObject();
        params->setProperty ("path", sound.file.getFullPathName());
        params->setProperty ("name", sound.name);
        params->setProperty ("rootKey", sound.rootKey);
        // 808: mono com glide e respeitando a duração da nota; open hat corta a si mesmo
        params->setProperty ("cutItself", sound.name == "Open hat");
        params->setProperty ("mono", sound.name == "808");
        params->setProperty ("oneShot", sound.name != "808");
        registry.run ("channel.addSampler", juce::var (params));
    }

    templates::finishNewProject (registry, model);
    registry.clearHistory();
    // (25/12, maratona) O desfazer do Edit do Tracktion guarda cada trilha e plugin que o Projector monta e desmonta, e o
    // app não usa esse histórico (o Ctrl+Z é o do registry, acima). Sem limpar, ficavam ~45 MB presos depois de 300 projetos.
    edit->getUndoManager().clearUndoHistory();
    model.dirty = false;
    pluginsTouched = false;
    cache.prune();   // os samples do projeto anterior que ninguém mais usa saem da memória
    return juce::Result::ok();
}

namespace
{
    /** Sample que não está onde o .wnl diz (caça de bugs do produtor, 21/10): projeto vindo de outro PC,
        pasta movida, kit em outro usuário do Windows, autosave com caminho absoluto. Procura pelo nome
        do arquivo, nesta ordem: a pasta samples/ do projeto, ao lado do .wnl, o caminho de origem
        (originalPath) e o kit da WHYNOT deste PC. Devolve quantos achou. */
    int relinkMissingSamples (Project& p, const juce::File& projectFolder, const juce::File& kitFolder)
    {
        int found = 0;

        // as camadas por força (bloco 4f): pelo nome, na pasta samples/ e na pasta do projeto
        for (auto& c : p.channels)
        {
            for (auto& l : c.layers)
            {
                const auto current = juce::File::isAbsolutePath (l.samplePath) ? juce::File (l.samplePath) : projectFolder.getChildFile (l.samplePath);
                const auto name = l.samplePath.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false);

                if (current.existsAsFile() || name.isEmpty())
                    continue;

                for (auto& f : { projectFolder.getChildFile ("samples").getChildFile (name), projectFolder.getChildFile (name), kitFolder.getChildFile (name) })
                {
                    if (f.existsAsFile())
                    {
                        l.samplePath = (f.isAChildOf (projectFolder) ? f.getRelativePathFrom (projectFolder) : f.getFullPathName()).replaceCharacter ('\\', '/');
                        ++found;
                        break;
                    }
                }
            }
        }

        // o arquivo próprio de um bloco (o consolidado, playlist fatia 6): pelo nome, em samples/ e na pasta do projeto;
        // (31/12) em todos os arranjos
        p.forEachPlaylistItem ([&] (PlaylistItem& i)
        {
            const auto current = juce::File::isAbsolutePath (i.file) ? juce::File (i.file) : projectFolder.getChildFile (i.file);
            const auto name = i.file.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false);

            if (i.file.isEmpty() || current.existsAsFile() || name.isEmpty())
                return;

            for (auto& f : { projectFolder.getChildFile ("samples").getChildFile (name), projectFolder.getChildFile (name) })
            {
                if (f.existsAsFile())
                {
                    i.file = (f.isAChildOf (projectFolder) ? f.getRelativePathFrom (projectFolder) : f.getFullPathName()).replaceCharacter ('\\', '/');
                    ++found;
                    break;
                }
            }
        });

        for (auto& c : p.channels)
        {
            if (c.samplePath.isEmpty())
                continue;

            const auto current = juce::File::isAbsolutePath (c.samplePath) ? juce::File (c.samplePath)
                                                                           : projectFolder.getChildFile (c.samplePath);

            if (current.existsAsFile())
                continue;

            const auto name = c.samplePath.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false);

            if (name.isEmpty())
                continue;

            juce::Array<juce::File> candidates { projectFolder.getChildFile ("samples").getChildFile (name),
                                                 projectFolder.getChildFile (name) };

            if (juce::File::isAbsolutePath (c.originalPath))
                candidates.add (juce::File (c.originalPath));

            candidates.add (kitFolder.getChildFile (name));

            for (auto& f : candidates)
            {
                if (! f.existsAsFile())
                    continue;

                c.samplePath = (f.isAChildOf (projectFolder) ? f.getRelativePathFrom (projectFolder) : f.getFullPathName())
                                   .replaceCharacter ('\\', '/');
                ++found;
                break;
            }
        }

        return found;
    }

    /** O pesado do abrir (N5): ler o .wnl e procurar os samples sumidos. Só disco e o Project local, sem tocar no
        app: roda na fila do disco (abrir pela tela) ou direto (project.open). */
    void readProjectFile (const juce::File& file, const juce::File& kitFolder, Project& loaded, wnl::LoadReport& report,
                          juce::Result& result)
    {
        result = wnl::load (file, loaded, &report);

        if (result.wasOk())
            relinkMissingSamples (loaded, file.getParentDirectory(), kitFolder);
    }
}

//==============================================================================
// Avisos do .wnl (avisos-tela, 16/11): os textos do que o LoadReport e o SaveReport contam.
namespace
{
    /** "a, b, c e mais 4": os primeiros `most` da lista. */
    juce::String firstOnes (const juce::StringArray& list, int most)
    {
        juce::StringArray shown;

        for (int i = 0; i < juce::jmin (most, list.size()); ++i)
            shown.add (list[i]);

        return shown.joinIntoString (", ") + (list.size() > most ? " e mais "_t + juce::String (list.size() - most) : juce::String());
    }

    juce::String newerAppOpenText (const juce::StringArray& features)
    {
        return "Este projeto foi salvo por uma versão mais nova da WHYNOT LAB, com recursos que esta versão não conhece ("_t
               + firstOnes (features, 3) + "). Dá para abrir e tocar, mas salvar por cima apaga o que esta versão não entende."_t;
    }

    juce::String refusedPathsText (const wnl::LoadReport& report)
    {
        // o relatório não diz o motivo de cada um: de rede é o que começa com duas barras (WnlPaths.h)
        int network = 0;

        for (auto& path : report.refusedPaths)
        {
            const auto start = path.trimStart();
            network += (start.startsWith ("\\\\") || start.startsWith ("//")) ? 1 : 0;
        }

        const int listed = report.refusedPaths.size();
        const int n = report.refusedPathCount;
        const bool one = n == 1;
        const auto why = network == listed && listed > 0 ? (one ? "porque é de rede"_t : "porque são de rede"_t)
                                                               + " (o app não abre caminho de rede de um projeto)"_t
                       : network == 0                    ? (one ? "porque sai da pasta do projeto ou é inválido"_t
                                                                : "porque saem da pasta do projeto ou são inválidos"_t)
                                                         : "porque são de rede, saem da pasta do projeto ou são inválidos"_t;
        juce::String text = n == 1 ? "1 caminho de arquivo deste projeto foi recusado "_t
                                   : juce::String (n) + " caminhos de arquivo deste projeto foram recusados "_t;
        text += why + ". Ficou só o nome do arquivo: o que não estiver na pasta do projeto aparece como ausente."_t;

        if (listed > 0)
            text += " Exemplo: "_t + report.refusedPaths[0].substring (0, 80);

        return text;
    }

    juce::String notCollectedText (const juce::StringArray& files)
    {
        juce::StringArray names;

        for (auto& f : files)
            names.add (juce::File::isAbsolutePath (f) ? juce::File (f).getFileName() : f);

        return (files.size() == 1 ? "1 arquivo não foi copiado para samples/ porque não é áudio: "_t
                                  : juce::String (files.size()) + " arquivos não foram copiados para samples/ porque não são áudio: "_t)
               + firstOnes (names, 3)
               + (files.size() == 1 ? ". Continua onde estava; a pasta do projeto não leva esse arquivo."_t
                                    : ". Continuam onde estavam; a pasta do projeto não leva esses arquivos."_t);
    }
}

void AppController::addProjectNotice (const juce::String& text, bool warning)
{
    if (projectNotices.size() < 20)   // sem tela (IA, autoteste) ninguém esvazia: não cresce sem fim
        projectNotices.push_back ({ text, warning });
}

juce::String AppController::newerAppSaveQuestion (const juce::File& target) const
{
    if (newerAppFeatures.isEmpty() || newerAppFile == juce::File())
        return {};

    if ((target == juce::File() ? model.file : target.withFileExtension ("wnl")) != newerAppFile)
        return {};   // "Salvar como" em outro lugar não toca o original

    return "\""_t + newerAppFile.getFileNameWithoutExtension()
           + "\" foi salvo por uma versão mais nova da WHYNOT LAB. Salvar por cima apaga o que esta versão não conhece ("_t
           + firstOnes (newerAppFeatures, 3) + ").\n\nO arquivo original fica guardado na pasta history, ao lado do projeto. "_t
           + "Para não mexer nele, cancele e use Arquivo > Salvar nova versão."_t;
}

juce::StringArray AppController::pluginsNotOpened() const
{
    // os nomes dos VST3 do projeto que o Projector não conseguiu abrir: o instrumento dos canais e os inserts do mixer
    juce::StringArray names;
    const auto& p = model.get();

    for (auto& c : p.channels)
        if (c.isPlugin() && projector->sampleProblems().containsKey (c.id))
            names.addIfNotAlreadyThere (c.plugin.name);

    for (auto& m : p.mixer)
        for (auto& ins : m.inserts)
            if (ins.kind == "vst3" && projector->insertProblems().containsKey (ins.id))
                names.addIfNotAlreadyThere (ins.plugin.name);

    return names;
}

juce::Result AppController::openProject (const juce::File& file)
{
    ++openRequest;   // um abrir pela tela ainda na fila perde a vez para este

    if (! saveQueue->waitUntilIdle (switchProjectWaitMs))   // um Ctrl+S pendente termina no projeto dele, não no que vai abrir
        return juce::Result::fail (juce::String::fromUTF8 (stillSavingError));

    OpenedFile opened;
    readProjectFile (file, getKitFolder(), opened.loaded, opened.report, opened.result);
    return applyOpenedProject (file, opened);
}

void AppController::openProjectInBackground (const juce::File& file, std::function<void (const juce::Result&)> done)
{
    // o que o run ("project.open") faz antes do comando: a captura de automação e o gesto do MIDI fecham agora
    if (registry.beforeCommand)
        registry.beforeCommand ("project.open");

    if (registry.beforeAnything)
        registry.beforeAnything();

    const auto request = ++openRequest;
    openCancelReason.clear();

    // o knob girado antes do pedido (com o seletor aberto) entra agora, antes de contar; um segundo olhar acha os
    // plugins que mudam sozinhos (LFO, hora), que a volta não conta como "mexeu"
    capturePluginStates();
    findRestlessPlugins();

    const auto editsAtRequest = saveQueue->edits();
    auto opened = std::make_shared<OpenedFile>();
    const bool throwNow = std::exchange (throwInNextRead, false);
    const auto addsAtRequest = saveQueue->added() + 1;   // contando esta leitura: o que entrar depois volta depois da troca

    // a leitura e a caça de samples (o pesado, N5) na fila do disco; a troca volta para a tela, na ordem da fila
    ++readsOutstanding;
    saveQueue->add ([file, kit = getKitFolder(), opened, throwNow]
                    {
                        if (throwNow)
                            throw std::runtime_error ("leitura que lança (autoteste)");

                        readProjectFile (file, kit, opened->loaded, opened->report, opened->result);
                        return juce::Result::ok();
                    },
                    [this, file, opened, request, editsAtRequest, addsAtRequest, done] (const juce::Result& read)
                    {
                        --readsOutstanding;

                        // Regra (revisão da #250): o modelo nunca troca com volta de salvar, autosave ou gravação
                        // pendente. Um salvar do projeto de antes que voltasse depois da troca faria model.file = A
                        // com o projeto B na tela, e o Ctrl+S seguinte gravaria B por cima de A.
                        if (request == openRequest)
                        {
                            skipRestlessPlugins = true;   // knob girado na janela durante a leitura conta como edição
                            capturePluginStates();
                            skipRestlessPlugins = false;
                        }

                        const auto fail = [] (const char* text) { return juce::Result::fail (juce::String::fromUTF8 (text)); };
                        const auto result = request != openRequest
                                              ? (openCancelReason.isNotEmpty() ? juce::Result::fail (openCancelReason)
                                                                               : fail ("Outro projeto foi pedido antes deste terminar de abrir."))
                                          : saveQueue->added() != addsAtRequest
                                              ? fail ("Um salvar entrou enquanto o outro projeto abria: nada foi trocado, e o projeto "
                                                      "de antes ficou no arquivo dele. Abra de novo.")
                                          : recording != nullptr && recording->isRecording()
                                              ? fail ("Gravando: o outro projeto não abriu, para não jogar a gravação fora. "
                                                      "Pare e abra de novo.")
                                          : saveQueue->edits() != editsAtRequest
                                              ? fail ("Você mexeu no projeto enquanto o outro abria: nada foi trocado. "
                                                      "Salve se quiser e abra de novo.")
                                          : read.failed()   // a leitura lançou: o projeto aberto fica
                                              ? juce::Result::fail (juce::String::fromUTF8 ("Não consegui ler ") + file.getFileName()
                                                                    + juce::String::fromUTF8 (": o projeto aberto ficou como estava."))
                                              : applyOpenedProject (file, *opened);
                        if (done)
                            done (result);
                    });
}

bool AppController::isOnlyOpening() const
{
    return readsOutstanding > 0 && saveQueue->added() - saveQueue->delivered() == (std::uint64_t) readsOutstanding;
}

void AppController::cancelOpening (const juce::String& reason)
{
    openCancelReason = reason;
    ++openRequest;
}

juce::Result AppController::applyOpenedProject (const juce::File& file, OpenedFile& opened)
{
    stopAudition();
    cancelMidiLearn();   // o alvo era do projeto de antes

    if (opened.result.failed())
        return opened.result;

    auto& loaded = opened.loaded;
    const auto& report = opened.report;

    cancelBackgroundWork();   // (23/12) a análise ou o consolidar do projeto anterior não entram no que abriu
    needleTicks = 0;
    patternStartTicks = 0;
    timeSelection = {};

    stop();
    model.file = file;
    // (21/12, leva 43) Os plugins do projeto de antes saem primeiro: com os mesmos ids de canal e de insert (reabrir o
    // mesmo arquivo, ou o mesmo template), o Projector reaproveitava a instância viva, e o timbre não salvo ficava.
    Project none;
    wnl::normalise (none);
    projector->sync (none, model.projectFolder());
    pluginBaselinePending = true;   // os plugins que vieram com o projeto não contam como "adicionados nesta sessão"
    model.replace (std::move (loaded));
    registry.clearHistory();
    edit->getUndoManager().clearUndoHistory();   // (25/12, maratona) ver o comentário em newProject
    model.dirty = false;
    pluginsTouched = false;
    dirtyPlugins.clear();   // os plugins nasceram agora, com o estado do arquivo
    cache.prune();   // os samples do projeto anterior que ninguém mais usa saem da memória

    // (avisos-tela) o que a leitura teve para contar: a tela mostra no pé (takeProjectNotices)
    projectNotices.clear();
    newerAppFeatures = report.unknownFeatures;
    newerAppFile = report.savedByNewerApp() ? file : juce::File();

    if (report.savedByNewerApp())
        addProjectNotice (newerAppOpenText (report.unknownFeatures), true);

    if (report.refusedPathCount > 0)
        addProjectNotice (refusedPathsText (report), true);

    // (28/12) valores que esta versão não conhece viraram o padrão: salvar por cima grava o padrão
    if (! report.unknownValues.isEmpty())
        addProjectNotice ("Este arquivo tem valores que esta versão não conhece e trocou pelo padrão ("_t
                              + firstOnes (report.unknownValues, 3) + "). Salvar por cima grava o padrão no lugar."_t, true);

    // (31/12) plugin que não abriu (falta nesta máquina, bloqueado, com erro): o do canal só aparecia no pé como "sem
    // sample", e o dos inserts do mixer em lugar nenhum. O aviso diz quais e que o preset fica guardado.
    if (const auto missing = pluginsNotOpened(); ! missing.isEmpty())
        addProjectNotice ((missing.size() == 1 ? "Um plugin não abriu: "_t : juce::String (missing.size()) + " plugins não abriram: "_t)
                              + firstOnes (missing, 3) + ". O preset deles fica guardado no projeto, e salvar não perde: "_t
                              + "instale o plugin ou escaneie (F8) e ele volta como estava."_t, true);

    // Takes que ficaram sem fechar (o app caiu gravando) voltam a ser WAVs legíveis, e a pessoa é avisada.
    collectOrphanTakes (takeFolder());

    if (projectLibrary != nullptr)
        projectLibrary->noteOpened (file);

    return juce::Result::ok();
}

juce::Result AppController::saveProject (const juce::File& requested)
{
    // o comando project.save (IA, autoteste): espera gravar e devolve o resultado, na ordem da fila
    return queueSave (requested, false);
}

juce::Result AppController::saveProjectInBackground (const juce::File& requested)
{
    // o Ctrl+S da tela (fluidez N3, 23/12): volta na hora; o "Salvo" ou o erro chegam pelo notice
    return queueSave (requested, true);
}

bool AppController::isSaving() const
{
    return saveQueue != nullptr && saveQueue->busy();
}

void AppController::waitForSaves()
{
    if (saveQueue != nullptr)
        saveQueue->waitUntilIdle();
}

Session* AppController::attachSessionForTest (const juce::File& markerFolder)
{
    waitForSaves();
    session = markerFolder == juce::File() ? nullptr : std::make_unique<Session> (markerFolder);
    return session.get();
}

void AppController::delaySavesForTest (int ms)
{
    saveQueue->add ([ms] { juce::Thread::sleep (ms); return juce::Result::ok(); }, {});
}

juce::Result AppController::queueSave (const juce::File& requested, bool background)
{
    stopAudition();

    const auto target = requested == juce::File() ? model.file : requested.withFileExtension ("wnl");

    if (target == juce::File())
        return juce::Result::fail ("Escolha onde salvar o projeto.");

    // nome reservado, caminho longo demais, pasta sem permissão ou .wnl só de leitura: o motivo, em português.
    // (25/12) Com uma gravação do mesmo arquivo na fila, a sonda da checagem (abrir o .wnl para escrever) cruzava
    // com a troca dela: recusava este Ctrl+S na hora, ou prendia o arquivo no meio da troca. Aí só o "só leitura"
    // recusa na hora; o resto decide a fila, que insiste.
    const auto path = target.getFullPathName();
    const bool sameQueued = savesQueuedTo.count (path) > 0;

    if (sameQueued && target.existsAsFile() && ! target.hasWriteAccess())
        return juce::Result::fail ("O arquivo "_t + path + " está marcado como só leitura (ou sem permissão)."_t);

    if (! sameQueued)
        if (auto writable = checkWritableTarget (target, true); writable.failed())
            return writable;

    // a foto: o projeto e o estado dos plugins como estão agora, no Ctrl+S (os plugins só se leem na tela)
    capturePluginStates();
    auto copy = std::make_shared<Project> (model.get());
    const auto previousFolder = model.projectFolder();

    if (copy->name == "Sem título"_t)
        copy->name = target.getFileNameWithoutExtension();

    const auto before = std::make_shared<Project> (*copy);
    auto report = std::make_shared<wnl::SaveReport>();
    const auto editsAtPhoto = saveQueue->edits();
    pluginsTouched = false;   // mexer num plugin depois da foto volta a marcar
    auto outcome = std::make_shared<juce::Result> (juce::Result::ok());

    ++savesQueuedTo[path];

    // em segundo plano (Ctrl+S) a troca insiste até 2,5 s com o arquivo preso (antes dos 3 s do "Ainda salvando"); a sincrona, não
    // (25/12) a marca da sessão anota o salvar na thread que grava, logo antes e logo depois: se o app morrer no meio, a
    // próxima abertura diz que ele não terminou (com a data do arquivo de antes); a tela não espera a marca
    saveQueue->add ([copy, target, previousFolder, report, insistMs = background ? 2500 : 0, marks = session.get(), during = duringSaveForTest]
                    {
                        if (marks != nullptr)
                            marks->noteSaving (target, true);

                        // a anotação sai mesmo se a gravação lançar exceção (a fila a transforma em erro)
                        struct Unmark
                        {
                            Session* marks;
                            juce::File target;
                            ~Unmark()   { if (marks != nullptr) marks->noteSaving (target, false); }
                        } unmark { marks, target };

                        if (during)
                            during();

                        return wnl::save (*copy, target, true, previousFolder, report.get(), insistMs);
                    },
                    [this, copy, before, target, report, editsAtPhoto, background, outcome, path] (const juce::Result& result)
                    {
                        if (--savesQueuedTo[path] <= 0)
                            savesQueuedTo.erase (path);

                        *outcome = result;

                        if (result.failed())
                        {
                            // o projeto continua "não salvo" (o asterisco fica) e a pessoa sabe por quê
                            if (background)
                                notice (result.getErrorMessage(), true);

                            return;
                        }

                        finishSave (target, *before, *copy, *report, saveQueue->edits() == editsAtPhoto);

                        if (background)
                            notice ("Salvo"_t);
                    });

    if (background)
        return juce::Result::ok();

    saveQueue->waitUntilIdle();
    return *outcome;
}

void AppController::finishSave (const juce::File& target, const Project& before, const Project& saved,
                                const wnl::SaveReport& report, bool untouched)
{
    // (avisos-tela) salvou por cima do arquivo de uma versão mais nova: o formato guardou o original (keepOlderSchema)
    if (newerAppSaveQuestion (target).isNotEmpty())
        addProjectNotice ("Salvo nesta versão. O arquivo original, da versão mais nova, ficou guardado em "_t
                              + target.getParentDirectory().getChildFile ("history").getFullPathName() + ".", false);

    newerAppFeatures.clear();   // o arquivo agora é desta versão (ou é outro arquivo): a pergunta não volta
    newerAppFile = juce::File();

    if (! report.notCollected.isEmpty())
        addProjectNotice (notCollectedText (report.notCollected), false);

    // Os caminhos dos samples coletados mudaram para relativos: não é um passo de desfazer. Só eles e o nome mudam
    // no salvar; o resto do projeto aberto fica como está, com o que a pessoa fez depois do Ctrl+S.
    model.file = target;
    auto& open = model.data();

    if (open.name == "Sem título"_t)
        open.name = saved.name;

    saveQueue->withoutCounting ([&]
    {
        if (applySavedPaths (before, saved, open) > 0)
            model.changed (change::channels | change::playlist);
    });

    // o asterisco só sai se o que está aberto é o que foi para o disco
    model.dirty = ! untouched;

    if (projectLibrary != nullptr)
        projectLibrary->projectSaved (target);   // a prévia vai para a fila (decisão do usuário: a cada Ctrl+S)
}

juce::Result AppController::renderRange (const Project& p, int fromTicks, int toTicks, const juce::File& out, double* startLead)
{
    if (auto busy = backgroundRenderBusy(); busy.failed())   // (revisão 24/12) dois renders ao mesmo tempo no motor: um de cada vez
        return busy;

    // consolidar (gravar voz, fatia 4): o projeto montado pelo comando, só o trecho, em 32 bits float
    RenderJob::Settings settings;
    settings.sampleRate = 48000.0;
    settings.bitDepth = 32;
    settings.fromTicks = fromTicks;
    settings.toTicks = toTicks;

    auto error = juce::Result::ok();
    auto job = RenderJob::prepare (engine, cache, p, model.projectFolder(), true, 1, out, catalog.get(), settings, error);

    if (job == nullptr)
        return error;

    if (startLead != nullptr)
        *startLead = job->getStartLead();

    return job->run();
}

// (31/12) o export direto com as regras do de fundo: a música inteira vai até o som acabar (até 10 s além do último
// bloco); o padrão, no tamanho exato. Antes ele saía cortado no fim do bloco e sem o aviso do clipe.
static RenderJob::Settings directExport (bool song, double sampleRate, int bitDepth)
{
    RenderJob::Settings s;
    s.sampleRate = sampleRate;
    s.bitDepth = bitDepth;
    s.tailSeconds = song ? 10.0 : 0.0;
    return s;
}

juce::Result AppController::exportWav (const juce::File& file, int loops, bool song)
{
    if (auto busy = backgroundRenderBusy(); busy.failed())
        return busy;

    stopAudition();
    exportWarning = {};

    // o render monta um Edit próprio: os plugins de lá abrem com o estado atual dos daqui
    capturePluginStates();
    return renderToWav (engine, cache, model.get(), model.projectFolder(), song, loops, file.withFileExtension ("wav"), catalog.get(),
                        directExport (song, 48000.0, 24), exportWarning);
}

//==============================================================================
void AppController::installPluginLoader()
{
    // Toda instância de plugin passa por aqui. Antes de abrir, o app anota qual plugin está abrindo;
    // se ele derrubar o app, a próxima abertura acha a anotação e bloqueia o plugin.
    auto& pm = engine.getPluginManager();

    pm.createPluginInstance = [this, &pm] (const juce::PluginDescription& d, double rate, int block, juce::String& error)
        -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (catalog->isBlocked (d.fileOrIdentifier))
        {
            error = "Plugin bloqueado: "_t + catalog->blockReason (d.fileOrIdentifier);
            return {};
        }

        // rodar isolado: o plugin abre noutro processo; se cair, quem cai é ele, não o app.
        // Só no Windows (IsolatedPlugin.h): no Mac a marca fica guardada e o plugin abre no próprio app.
       #if JUCE_WINDOWS
        if (catalog->isIsolated (d.fileOrIdentifier))
        {
            // (24/12) no Edit que toca, sem a tela esperar o plugin abrir; (25/12) no render, esperando: sem isso o som saía mudo
            auto isolated = IsolatedPluginInstance::opensInBackground() ? IsolatedPluginInstance::createLoading (d, rate, block, error)
                                                                        : IsolatedPluginInstance::create (d, rate, block, error);

            if (isolated != nullptr)
            {
                isolated->onFailure = [this] (IsolatedPluginInstance& p) { isolatedPluginFailed (p); };

                // (25/12) abriu (ou não): o congelamento que esperava por ele, ou que o deixou ao vivo por estar parado, sai
                // agora; sem janela não há Housekeeping. Depois, fora do temporizador do plugin: o sync pode trocá-lo.
                isolated->onLoadFinished = [this, flag = alive]
                {
                    juce::MessageManager::callAsync ([this, flag]
                    {
                        if (*flag && projector != nullptr && ! registry.isInGesture())
                            syncProjector();
                    });
                };
            }

            return isolated;
        }
       #endif

        // (26/12) a tela vai parar até este plugin abrir: o aviso antes, só no sync do app e na thread da tela
        if (openingDepth > 0 && ! openingDone && onPluginOpening && juce::MessageManager::existsAndIsCurrentThread())
        {
            ++openingIndex;
            openingShown = true;
            onPluginOpening (pluginOpeningText (d.name, openingIndex, openingTotal));
        }

        const auto marker = loadingMarker();
        marker.getParentDirectory().createDirectory();
        // (25/12) com o pid: outra janela da WHYNOT LAB que abre agora não acusa este plugin (recoverFromPluginCrash)
        marker.replaceWithText (d.fileOrIdentifier + "\n" + d.name + "\n" + juce::String (Session::currentPid()));

        auto instance = pm.pluginFormatManager.createPluginInstance (d, rate > 0.0 ? rate : 48000.0, block > 0 ? block : 512, error);

        // (25/12) o Tracktion aplica o estado salvo (setStateInformation) logo depois que esta função volta: o marcador
        // fica até lá, senão o plugin que cai no estado derrubava o projeto a cada abertura. O plugin_host::create o
        // apaga assim que o plugin montou, antes do congelamento e do laço do render.
        if (instance == nullptr)
            marker.deleteFile();
        else
            plugin_host::noteOpeningMarker (marker);

        return instance;
    };
}

void AppController::isolatedPluginFailed (IsolatedPluginInstance& p)
{
    auto* which = &p;
    auto reload = [this, which, serial = p.serialNumber()]
    {
        if (! IsolatedPluginInstance::isAlive (which, serial))
            notice ("Esse plugin já saiu do projeto."_t, true);
        else
        {
            which->reloadInBackground();   // (25/12) sem a tela esperar; se não abrir, a barra avisa de novo
            notice (which->getName() + " abrindo de novo no processo isolado."_t);
        }
    };

    if (onPluginFailure)
        onPluginFailure (p.problem(), reload);
    else
        notice (p.problem(), true);
}

bool AppController::isPluginIsolated (const juce::String& file) const
{
    return catalog->isIsolated (file);
}

void AppController::setPluginIsolated (const juce::String& file, bool on)
{
    catalog->setIsolated (file, on);
    catalog->save();

    if (onPluginsChanged)
        onPluginsChanged();
}

void AppController::recoverFromPluginCrash()
{
    const auto marker = loadingMarker();

    if (! marker.existsAsFile())
        return;

    const auto lines = juce::StringArray::fromLines (marker.loadFileAsString());

    // (25/12) é de outra janela da WHYNOT LAB, viva, que está abrindo o plugin agora: não caiu, e o marcador é dela
    if (const int pid = lines[2].getIntValue(); pid > 0 && pid != Session::currentPid() && Session::isWhynotProcess (pid))
        return;

    marker.deleteFile();

    if (lines[0].isEmpty())
        return;

    const auto name = lines[1].isNotEmpty() ? lines[1] : juce::File (lines[0]).getFileNameWithoutExtension();
    catalog->block (lines[0], name, "derrubou o app ao abrir ("_t + juce::Time::getCurrentTime().formatted ("%d/%m/%Y %H:%M") + ")");
    catalog->save();
    startupWarning = name + " derrubou o app na última vez que foi aberto e foi bloqueado. Para tentar de novo: Plugins (F8), Bloqueados."_t;
}

void AppController::setPluginWindowFactory (std::function<std::unique_ptr<juce::Component> (te::Plugin&)> factory)
{
    if (auto* ui = dynamic_cast<WhynotUIBehaviour*> (&engine.getUIBehaviour()))
    {
        ui->createWindow = [this, factory = std::move (factory)] (te::Plugin& p) -> std::unique_ptr<juce::Component>
        {
            pluginsTouched = true;   // com a janela aberta, o usuário pode mexer no plugin
            notePluginWindowOpening (p);   // anota antes de criar o editor: se ele derrubar o app, a anotação fica
            auto window = factory != nullptr ? factory (p) : nullptr;
            openingWindowFile.clear();
            return window;
        };
    }
}

namespace
{
    bool isWindowShowing (te::Plugin& p)   { return p.windowState != nullptr && p.windowState->isWindowShowing(); }

    /** Cada VST3 vivo do projeto: o instrumento dos canais de plugin e os inserts "vst3" do mixer.
        fn (chave do autosave::DirtyPlugins, o plugin vivo, o PluginRef dele no modelo). */
    template <typename Fn>
    void forEachLiveVst3 (Project& project, const Projector& projector, Fn&& fn)
    {
        for (auto& c : project.channels)
            if (c.isPlugin())
                if (auto* plugin = projector.instrumentFor (c.id))
                    fn (autosave::DirtyPlugins::channelKey (c.id.toStdString()), *plugin, c.plugin);

        for (auto& m : project.mixer)
            for (auto& ins : m.inserts)
                if (ins.kind == "vst3")
                    if (auto* plugin = projector.insertPlugin (m.id, ins.id))
                        fn (autosave::DirtyPlugins::insertKey (m.id.toStdString(), ins.id.toStdString()), *plugin, ins.plugin);
    }
}

void AppController::findRestlessPlugins()
{
    // logo depois de um capturePluginStates(): o que já difere do modelo mudou sozinho
    restlessPlugins.clear();

    forEachLiveVst3 (model.data(), *projector, [this] (const std::string& key, te::Plugin& plugin, PluginRef& ref)
    {
        if (const auto state = plugin_host::readState (plugin); state.isNotEmpty() && state != ref.state)
            restlessPlugins.insert (key);
    });
}

bool AppController::capturePluginStates (bool onlyDirty)
{
    // onlyDirty (o autosave periódico): lê só os plugins que podem ter mudado desde a última leitura, pelo mesmo
    // critério do "projeto alterado" (janela aberta, parâmetro mudado por comando, automação gravando) e os que o
    // modelo ainda não conhece. Salvar, exportar, fechar a janela e o project.autosave leem todos.
    bool changed = false, windowOpen = false;

    if (! onlyDirty)
        dirtyPlugins.clear();

    forEachLiveVst3 (model.data(), *projector, [&] (const std::string& key, te::Plugin& plugin, PluginRef& ref)
    {
        const bool showing = isWindowShowing (plugin);
        windowOpen = windowOpen || showing;

        if (showing)
            dirtyPlugins.mark (key);   // enquanto a janela estiver aberta, continua sujo

        if (onlyDirty && ! dirtyPlugins.shouldCapture (key, showing, ref.state.isEmpty()))
            return;

        if (skipRestlessPlugins && restlessPlugins.count (key) > 0)
            return;   // muda sozinho: a diferença não é ajuste de ninguém

        const auto state = plugin_host::readState (plugin);

        if (state.isNotEmpty() && state != ref.state)
        {
            ref.state = state;   // direto no modelo: estado de plugin não é passo de desfazer
            changed = true;
        }

        dirtyPlugins.captured (key, showing);
    });

    if (onlyDirty)
        dirtyPlugins.allCaptured();

    if (changed && (pluginsTouched || windowOpen))
    {
        model.dirty = true;
        saveQueue->touch();   // fora do model.changed(): sem isto a volta de um salvar em andamento tirava o asterisco
    }

    return changed;
}

//==============================================================================
// Suspeitos de uma queda fora do carregamento: janela de plugin aberta e últimos plugins adicionados.

juce::File AppController::crashSuspectsFile() const
{
    return dataFolder.getChildFile ("sessoes").getChildFile ("suspeitos-" + juce::String (Session::currentPid()) + ".txt");
}

void AppController::writeCrashSuspects()
{
    const auto file = crashSuspectsFile();

    if (suspects.isEmpty())
    {
        if (wroteSuspects)
            file.deleteFile();

        return;
    }

    file.getParentDirectory().createDirectory();
    const auto text = suspects.toText();
    wroteSuspects = file.replaceWithText (juce::String::fromUTF8 (text.c_str(), (int) text.size())) || wroteSuspects;
}

void AppController::setCrashSuspectTracking (bool on)
{
    trackSuspects = on;

    if (! on)
    {
        suspects = {};
        writeCrashSuspects();
    }
}

void AppController::notePluginWindowOpening (te::Plugin& p)
{
    // o estado deste plugin pode mudar daqui em diante: o autosave periódico volta a ler
    bool found = false;

    forEachLiveVst3 (model.data(), *projector, [&] (const std::string& key, te::Plugin& plugin, PluginRef&)
    {
        if (&plugin == &p)
        {
            dirtyPlugins.mark (key);
            found = true;
        }
    });

    if (! found)
        dirtyPlugins.markAll();   // plugin que não achei no projeto: na dúvida, todos

    // só os de fora: os plugins nativos da WHYNOT não entram na lista de suspeitos
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&p); ext != nullptr && trackSuspects)
    {
        openingWindowFile = ext->desc.fileOrIdentifier;
        suspects.windowOpened (ext->desc.fileOrIdentifier.toStdString(), ext->desc.name.toStdString());
        writeCrashSuspects();
    }
}

void AppController::refreshPluginWindowMarker()
{
    if (suspects.windows.empty())
        return;

    juce::StringArray showing;

    forEachLiveVst3 (model.data(), *projector, [&] (const std::string&, te::Plugin& plugin, PluginRef&)
    {
        if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&plugin); ext != nullptr && isWindowShowing (plugin))
            showing.add (ext->desc.fileOrIdentifier);
    });

    bool changed = false;

    for (const auto& w : std::vector<autosave::Suspect> (suspects.windows))   // cópia: o laço tira itens
    {
        const auto file = juce::String::fromUTF8 (w.file.c_str(), (int) w.file.size());

        // a janela que está sendo criada agora ainda não aparece: fica (um editor pode rodar mensagens ao abrir)
        if (! showing.contains (file) && file != openingWindowFile)
            changed = suspects.windowClosed (w.file) || changed;
    }

    if (changed)
        writeCrashSuspects();
}

juce::StringArray AppController::openPluginWindowNames() const
{
    juce::StringArray names;

    for (auto& w : suspects.windows)
        names.add (juce::String::fromUTF8 (w.name.c_str(), (int) w.name.size()));

    return names;
}

void AppController::noteInsertedPlugins()
{
    // Chamado a cada mudança do modelo: um plugin que o projeto não tinha foi adicionado nesta sessão. Os que
    // vieram com o projeto (abrir, novo, recuperar) só refazem a lista. Barato: uma passada por canais e inserts.
    const bool baseline = std::exchange (pluginBaselinePending, false);
    bool added = false;

    if (baseline)
        knownPluginFiles.clear();

    auto see = [&] (const PluginRef& ref)
    {
        if (ref.file.isEmpty() || knownPluginFiles.contains (ref.file))
            return;

        knownPluginFiles.add (ref.file);

        if (! baseline && trackSuspects)
        {
            suspects.inserted (ref.file.toStdString(), ref.name.toStdString(),
                               juce::Time::getCurrentTime().formatted ("%H:%M").toStdString());
            added = true;
        }
    };

    for (auto& c : model.get().channels)
        if (c.isPlugin())
            see (c.plugin);

    for (auto& m : model.get().mixer)
        for (auto& ins : m.inserts)
            if (ins.kind == "vst3")
                see (ins.plugin);

    if (added)
        writeCrashSuspects();
}

AppController::CrashModule AppController::crashModuleFromReport() const
{
    // O binário (DLL ou .vst3) que o registro da última queda culpa, com a letra do disco; vazio = ninguém. O
    // autosave::describeCrash e a queda sem suspeito comparam o caminho inteiro com o arquivo de cada plugin.
    // (25/12) o registro lido direto da pasta: o Session nasce depois do collectCrashSuspects (e só com janela), e isto
    // voltava sempre vazio. Sem marcar como visto: a recuperação do Session ainda conta a queda.
    const auto crash = CrashReport::lastCrash (std::filesystem::path (dataFolder.getChildFile ("quedas").getFullPathName().toWideCharPointer()), false);

    if (! crash.found)
        return {};

    auto local = [] (const std::string& reportPath)
    {
        const auto path = CrashReport::localPath (reportPath);
        return path.has_root_name() ? juce::File (juce::String (path.wstring().c_str())) : juce::File();
    };

    // (25/12) caiu no exe ou numa DLL da pasta do app: a falha é nossa, mesmo com o plugin na pilha (um retorno nosso
    // que ele chamou). Não acusa ninguém.
    const auto appFolder = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();

    if (const auto fault = local (crash.modulePath); fault != juce::File() && fault.getParentDirectory() == appFolder)
        return {};

    const auto& blamed = crash.suspect.empty() ? crash.modulePath : crash.suspectPath;
    return { local (blamed), juce::String::fromUTF8 ((crash.suspect.empty() ? crash.moduleName() : crash.suspect).c_str()) };
}

void AppController::collectCrashSuspects()
{
    // As anotações de sessões que não fecharam direito (o processo não é mais uma WHYNOT), como o Session faz
    // com os autosaves. Lê e apaga.
    autosave::SuspectLog fallen;

    for (auto& f : dataFolder.getChildFile ("sessoes").findChildFiles (juce::File::findFiles, false, "suspeitos-*.txt"))
    {
        const int pid = f.getFileNameWithoutExtension().fromFirstOccurrenceOf ("suspeitos-", false, false).getIntValue();

        if (Session::isWhynotProcess (pid))
            continue;   // outra WHYNOT aberta agora: não é queda

        fallen.merge (autosave::SuspectLog::fromText (f.loadFileAsString().toStdString()));
        f.deleteFile();
    }

    // Se o carregando-plugin.txt já achou (e bloqueou) quem derrubou o app, o culpado é aquele: não há suspeitos.
    if (startupWarning.isNotEmpty())
        return;

    // (25/12) Windows: além de bloquear, a pergunta oferece rodar o suspeito isolado (num processo próprio, IsolatedPlugin);
    // no Mac não há isolamento e fica só o bloquear
    auto offerIsolate = [this] (const juce::String& file)
    {
       #if JUCE_WINDOWS
        return ! catalog->isIsolated (file);
       #else
        juce::ignoreUnused (file);
        return false;
       #endif
    };
    auto isolateText = [] (const juce::String& name)
    {
        return "\n\nRodar isolado: o "_t + name + " abre num processo só dele e, se cair de novo, a WHYNOT LAB continua aberta."_t;
    };

    const auto module = crashModuleFromReport();

    if (fallen.isEmpty())
    {
        if (module.name.isEmpty())
            return;

        // (25/12) queda sem suspeito anotado (nenhuma janela de plugin aberta, nada adicionado há pouco: no meio do som,
        // por exemplo): o registro da queda aponta o módulo. Só acusa um plugin do catálogo; um módulo qualquer, ninguém.
        // (25/12) o caminho inteiro: duas cópias com o mesmo nome em pastas diferentes não se confundem. O binário pode
        // estar dentro da pasta .vst3 (Contents\x86_64-win\...). Pasta em junção, link simbólico ou rede (\Device\Mup):
        // nenhum caminho casa, e o nome vale se um só plugin do catálogo o tem.
        const auto types = catalog->getTypes();
        const juce::PluginDescription* found = nullptr;
        const juce::PluginDescription* named = nullptr;
        int sameName = 0;

        for (auto& d : types)
        {
            const juce::File file (d.fileOrIdentifier);

            if (module.file != juce::File() && (module.file == file || module.file.isAChildOf (file)))
            {
                found = &d;
                break;
            }

            if (file.getFileName().equalsIgnoreCase (module.name))
            {
                named = &d;
                ++sameName;
            }
        }

        if (found == nullptr && sameName == 1)
            found = named;

        if (found != nullptr && ! catalog->isBlocked (found->fileOrIdentifier))
        {
            const auto& d = *found;
            const auto said = "A WHYNOT LAB fechou sem aviso na última vez, e o relatório da queda aponta o plugin "_t + d.name + ".";
            startupWarning = said + " Nada foi bloqueado."_t;
            const bool isolate = offerIsolate (d.fileOrIdentifier);
            crashNotice = { said + "\n\nIsso não prova que a culpa é dele, por isso nada foi mudado."_t + (isolate ? isolateText (d.name) : juce::String())
                                + "\n\nBloquear: ele deixa de abrir, também dentro dos projetos, até você desbloquear em Plugins (F8), Bloqueados."_t,
                            d.fileOrIdentifier, d.name, isolate };
        }

        return;
    }

    const auto message = autosave::describeCrash (fallen, module.file.getFullPathName().toStdString());
    auto text = [] (const std::string& s) { return juce::String::fromUTF8 (s.c_str(), (int) s.size()); };

    startupWarning = text (message.status);

    // Janela aberta não prova culpa (diferente do carregamento): só oferece o bloqueio (e, no Windows, rodar isolado), e a
    // tela pergunta.
    // (25/12) o "adicionado há pouco" vem do PluginRef do projeto, com "/"; o catálogo e a abertura comparam o texto
    // exato, com "\": sem isto o Bloquear e o Rodar isolado confirmavam e o plugin abria como antes
    const auto noted = text (message.suspect.file);

    if (const auto file = juce::File::isAbsolutePath (noted) ? juce::File (noted).getFullPathName() : noted; ! catalog->isBlocked (file))
    {
        const auto name = text (message.suspect.name);
        const bool isolate = offerIsolate (file);
        crashNotice = { text (message.question) + (isolate ? isolateText (name) : juce::String()), file, name, isolate };
    }
}

juce::String AppController::isolateSuspect (const CrashNotice& suspect)
{
    if (suspect.file.isEmpty())
        return {};

    setPluginIsolated (suspect.file, true);
    return suspect.name + " vai rodar isolado. Para voltar: Plugins (F8)."_t;
}

juce::String AppController::blockSuspect (const CrashNotice& suspect)
{
    if (suspect.file.isEmpty())
        return {};

    catalog->block (suspect.file, suspect.name,
                    "bloqueado por você depois de uma queda ("_t + juce::Time::getCurrentTime().formatted ("%d/%m/%Y %H:%M") + ")");
    catalog->save();
    catalog->fillKnownList (engine.getPluginManager().knownPluginList);

    if (onPluginsChanged)
        onPluginsChanged();

    return suspect.name + " bloqueado. Para liberar: Plugins (F8), Bloqueados."_t;
}

juce::Array<juce::PluginDescription> AppController::knownPlugins() const
{
    return catalog->getTypes();
}

juce::Array<juce::var> AppController::blockedPlugins() const
{
    juce::Array<juce::var> list;

    for (auto& b : catalog->getBlocked())
    {
        auto o = new juce::DynamicObject();
        o->setProperty ("file", b.file);
        o->setProperty ("name", b.name);
        o->setProperty ("reason", b.reason);
        o->setProperty ("when", b.when.toISO8601 (true));
        list.add (juce::var (o));
    }

    return list;
}

juce::StringArray AppController::pluginFolders() const
{
    return catalog->getFolders();
}

void AppController::setPluginFolders (const juce::StringArray& folders)
{
    catalog->setFolders (folders);
    catalog->save();
}

juce::var AppController::describeReport (const PluginCatalog::ScanReport& r) const
{
    auto o = new juce::DynamicObject();
    o->setProperty ("candidates", r.candidates);
    o->setProperty ("scanned", r.scanned);
    o->setProperty ("reused", r.reused);
    o->setProperty ("found", r.found);
    o->setProperty ("newlyBlocked", r.newlyBlocked);
    o->setProperty ("aborted", r.aborted);
    return juce::var (o);
}

juce::var AppController::scanPlugins (bool wait, int timeoutSeconds)
{
    scanTimeoutMs = juce::jlimit (2, 300, timeoutSeconds) * 1000;

    if (scanThread != nullptr)
    {
        auto o = new juce::DynamicObject();
        o->setProperty ("error", "Já tem um scan de plugins em andamento."_t);
        return juce::var (o);
    }

    if (wait)
    {
        const auto report = catalog->scan (scanTimeoutMs);
        finishScan (report);
        return describeReport (report);
    }

    scanThread = std::make_unique<ScanThread> (*this, scanTimeoutMs);
    scanThread->startThread();

    if (onScanProgress)
        onScanProgress ("Procurando plugins..."_t, 0.0);

    auto o = new juce::DynamicObject();
    o->setProperty ("started", true);
    return juce::var (o);
}

void AppController::finishScan (const PluginCatalog::ScanReport& report)
{
    if (scanThread != nullptr)
    {
        whynot::stopThreadWithoutKilling (*scanThread, 1000);
        scanThread = nullptr;
    }

    catalog->save();
    catalog->fillKnownList (engine.getPluginManager().knownPluginList);

    {
        OpeningScope opening (*this);
        projector->sync (model.get(), model.projectFolder());   // plugins que faltavam podem abrir agora
    }

    auto text = juce::String (report.found) + " plugins conhecidos";

    if (report.scanned > 0)
        text << ", " << report.scanned << " lidos agora";

    if (! report.newlyBlocked.isEmpty())
        text << ", " << report.newlyBlocked.size() << " bloqueados";

    if (onScanProgress)
        onScanProgress (text, -1.0);

    if (onPluginsChanged)
        onPluginsChanged();
}

bool AppController::unblockPlugin (const juce::String& file)
{
    if (! catalog->unblock (file))
        return false;

    catalog->save();
    catalog->fillKnownList (engine.getPluginManager().knownPluginList);

    if (onPluginsChanged)
        onPluginsChanged();

    return true;
}

juce::AudioPluginInstance* AppController::channelPlugin (const juce::String& channel)
{
    return plugin_host::instanceOf (projector->instrumentFor (channel));
}

juce::AudioPluginInstance* AppController::insertPluginInstance (const juce::String& track, const juce::String& insert)
{
    return plugin_host::instanceOf (projector->insertPlugin (track, insert));
}

bool AppController::showChannelPluginEditor (const juce::String& channel)
{
    // WHYNOT Synth: a janela nativa dele (a mesma do Tracktion, com o editor da WHYNOT).
    if (auto* synthPlugin = projector->synthFor (channel))
    {
        if (headless || synthPlugin->windowState == nullptr)
            return false;

        synthPlugin->windowState->showWindowExplicitly();
        return true;
    }

    auto* plugin = projector->instrumentFor (channel);

    if (headless || plugin_host::instanceOf (plugin) == nullptr)
        return false;

    plugin->windowState->showWindowExplicitly();
    return true;
}

bool AppController::showInsertEditor (const juce::String& track, const juce::String& insert)
{
    auto* plugin = projector->insertPlugin (track, insert);

    if (headless || plugin == nullptr || plugin->windowState == nullptr)
        return false;

    plugin->windowState->showWindowExplicitly();
    return true;
}

void AppController::pluginStateTouched()
{
    pluginsTouched = true;
    model.dirty = true;
    saveQueue->touch();   // idem: um Ctrl+S na fila não pode apagar esta marca
    dirtyPlugins.markAll();   // o comando não diz qual plugin: na dúvida, todos
}

void AppController::pluginWindowClosed()
{
    // a janela aberta durante o salvar continuou aceitando ajustes; o salvar zerou o pluginsTouched e, ao fechar, a
    // janela já não conta como aberta: sem isto a leitura do fechar mudava o estado sem asterisco e sair não perguntava
    pluginsTouched = true;
    capturePluginStates();
}

double AppController::fileDurationSeconds (const juce::File& file) const
{
    std::unique_ptr<juce::AudioFormatReader> reader (const_cast<te::Engine&> (engine).getAudioFileFormatManager()
                                                       .readFormatManager.createReaderFor (file));
    return reader != nullptr && reader->sampleRate > 0.0 ? (double) reader->lengthInSamples / reader->sampleRate : 0.0;
}

void AppController::previewNote (const juce::String& channel, int key, int velocity)
{
    auto* track = projector->trackFor (channel);

    if (track == nullptr || headless)
        return;

    const auto note = juce::jlimit (0, 127, key);
    track->injectLiveMidiMessage (juce::MidiMessage::noteOn (1, note, (juce::uint8) juce::jlimit (1, 127, velocity)),
                                  te::createUniqueMPESourceID());

    // a prévia dura um quarto de segundo; a referência à trilha garante que ela ainda existe
    te::AudioTrack::Ptr keep (track);
    juce::Timer::callAfterDelay (250, [keep, note]
    {
        keep->injectLiveMidiMessage (juce::MidiMessage::noteOff (1, note), te::createUniqueMPESourceID());
    });
}


//==============================================================================
// Acabamento (entrega 3.4)
juce::String AppController::projectTitle() const
{
    const auto& name = model.get().name;
    return (name.isEmpty() || name == "Sem título"_t) && model.file != juce::File() ? model.file.getFileNameWithoutExtension() : name;
}

//==============================================================================
// Comparação A/B da mixagem
void AppController::setAudition (bool bypassInserts, float trimDb)
{
    auditionOn = bypassInserts || std::abs (trimDb) > 0.001f;
    auditionMixer = auditionOn ? model.get().mixer : std::vector<MixerTrack>();
    projector->setAudition (bypassInserts, trimDb);
    projector->sync (model.get(), model.projectFolder());
}

void AppController::setInsertSolo (const juce::String& mixerId, const juce::String& insertId)
{
    soloInsertTrack = insertId.isEmpty() ? juce::String() : mixerId;
    soloInsertId = insertId;
    projector->setInsertSolo (soloInsertTrack, soloInsertId);
    projector->sync (model.get(), model.projectFolder());
}

void AppController::stopAudition()
{
    if (auditionOn)
        setAudition (false, 0.0f);
}

bool AppController::renderMix (const Project& p, bool song, juce::AudioBuffer<float>& out, double& sampleRate)
{
    if (auto busy = backgroundRenderBusy(); busy.failed())
    {
        notice (busy.getErrorMessage(), true);   // a barra diz por quê; o comando só sabe que não renderizou
        return false;
    }

    capturePluginStates();
    const auto wav = uniqueTempWav ("whynot-check");
    bool ok = false;

    if (renderToWav (engine, cache, p, model.projectFolder(), song, 1, wav, catalog.get(), 48000.0, 32, RenderAudition {}).wasOk())
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();

        if (std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (wav)); reader != nullptr && reader->lengthInSamples > 0)
        {
            out.setSize (2, (int) reader->lengthInSamples);
            reader->read (&out, 0, out.getNumSamples(), 0, true, true);   // mono vira os dois lados
            sampleRate = reader->sampleRate;
            ok = true;
        }
    }

    wav.deleteFile();
    return ok;
}

float AppController::renderLoudness (const Project& p, bool song, bool bypassInserts, float trimDb)
{
    if (auto busy = backgroundRenderBusy(); busy.failed())
    {
        notice (busy.getErrorMessage(), true);
        return dsp::LoudnessMeter::silence;
    }

    capturePluginStates();
    const auto wav = uniqueTempWav ("whynot-ab");
    const RenderAudition audition { bypassInserts, trimDb };
    float lufs = dsp::LoudnessMeter::silence;

    if (renderToWav (engine, cache, p, model.projectFolder(), song, 1, wav, catalog.get(), 48000.0, 32, audition).wasOk())
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();

        if (std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (wav)); reader != nullptr && reader->lengthInSamples > 0)
        {
            juce::AudioBuffer<float> buffer ((int) reader->numChannels, (int) reader->lengthInSamples);
            reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
            dsp::LoudnessMeter meter;
            meter.prepare (reader->sampleRate);
            meter.process (buffer.getReadPointer (0), buffer.getReadPointer (buffer.getNumChannels() > 1 ? 1 : 0), buffer.getNumSamples());
            lufs = meter.integrated();
        }
    }

    wav.deleteFile();
    return lufs;
}

namespace
{
    /** Relê o render (float), limita a `ceilingDb` de pico real e, se precisou, regrava em 24 bits.
        O MP3 cria picos entre as amostras ao decodificar: -1 dBTP deixa folga para eles. */
    juce::Result limitWavFile (const juce::File& wav, float ceilingDb, float& reductionDb)
    {
        reductionDb = 0.0f;
        juce::AudioBuffer<float> buffer;
        double rate = 0.0;

        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (wav));

            if (reader == nullptr || reader->lengthInSamples <= 0)
                return juce::Result::fail ("Não consegui reler o render para o MP3."_t);

            rate = reader->sampleRate;
            buffer.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
            reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
        }

        reductionDb = dsp::limitTruePeakOffline (buffer.getArrayOfWritePointers(), buffer.getNumChannels(),
                                                 buffer.getNumSamples(), rate, ceilingDb);

        if (reductionDb <= 0.0f)
            return juce::Result::ok();   // nada passou do teto: o render vai como está

        wav.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (wav.createOutputStream().release());

        if (stream == nullptr)
            return juce::Result::fail ("Não consegui gravar o render limitado para o MP3."_t);

        juce::WavAudioFormat format;
        auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                          .withSampleRate (rate)
                                                          .withNumChannels (buffer.getNumChannels())
                                                          .withBitsPerSample (24));

        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()))
            return juce::Result::fail ("Não consegui gravar o render limitado para o MP3."_t);

        return juce::Result::ok();
    }

    /** A tag do produtor somada ao render: a primeira em `firstSeconds` e as outras a cada `everySeconds`, sem passar
        do fim da música. Serve ao MP3 de divulgação do pacote (bloco 2, 23/10) e à tag do projeto (item 31, 07/12).
        Regrava o WAV do render em float. Thread de trabalho. */
    juce::Result mixProducerTag (const juce::File& wav, const juce::File& tagFile, double firstSeconds, double everySeconds, float gainDb,
                                 juce::AudioFormatManager& formats)
    {
        juce::AudioBuffer<float> song;
        double rate = 0.0;

        {
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (wav));

            if (reader == nullptr || reader->lengthInSamples <= 0)
                return juce::Result::fail ("Não consegui reler o render para pôr a tag."_t);

            rate = reader->sampleRate;
            song.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
            reader->read (&song, 0, song.getNumSamples(), 0, true, true);
        }

        std::unique_ptr<juce::AudioFormatReader> tagReader (formats.createReaderFor (tagFile));

        if (tagReader == nullptr || tagReader->lengthInSamples <= 0)
            return juce::Result::fail ("Não consegui ler a tag do produtor: "_t + tagFile.getFileName() + ". Use um WAV ou MP3."_t);

        if (tagReader->lengthInSamples > (juce::int64) (tagReader->sampleRate * 30.0))
            return juce::Result::fail ("A tag do produtor passa de 30 s: use só a vinheta curta."_t);

        juce::AudioBuffer<float> tag ((int) tagReader->numChannels, (int) tagReader->lengthInSamples);
        tagReader->read (&tag, 0, tag.getNumSamples(), 0, true, true);

        // na taxa do render (a tag pode vir a 48 kHz e o MP3 sai a 44,1)
        if (std::abs (tagReader->sampleRate - rate) > 0.5)
        {
            const double ratio = tagReader->sampleRate / rate;
            const int length = juce::jmax (1, (int) std::floor (tag.getNumSamples() / ratio));
            juce::AudioBuffer<float> resampled (tag.getNumChannels(), length);

            for (int ch = 0; ch < tag.getNumChannels(); ++ch)
            {
                juce::LagrangeInterpolator interpolator;
                interpolator.process (ratio, tag.getReadPointer (ch), resampled.getWritePointer (ch), length, tag.getNumSamples(), 0);
            }

            tag = std::move (resampled);
        }

        const float gain = juce::Decibels::decibelsToGain (gainDb);
        const int every = juce::jmax (1, juce::roundToInt (everySeconds * rate));
        const int length = tag.getNumSamples();
        int placed = 0;

        for (int at = juce::roundToInt (firstSeconds * rate); at < song.getNumSamples(); at += every)
        {
            if (placed > 0 && at + length > song.getNumSamples())
                break;   // a última não fica cortada no fim (a primeira entra mesmo num beat curto)

            const int n = juce::jmin (length, song.getNumSamples() - at);

            for (int ch = 0; ch < song.getNumChannels(); ++ch)
                song.addFrom (ch, at, tag, juce::jmin (ch, tag.getNumChannels() - 1), 0, n, gain);

            ++placed;
        }

        wav.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (wav.createOutputStream().release());

        if (stream == nullptr)
            return juce::Result::fail ("Não consegui gravar o render com a tag."_t);

        juce::WavAudioFormat format;
        auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                          .withSampleRate (rate)
                                                          .withNumChannels (song.getNumChannels())
                                                          .withBitsPerSample (32));

        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (song, 0, song.getNumSamples()))
            return juce::Result::fail ("Não consegui gravar o render com a tag."_t);

        return juce::Result::ok();
    }

    /** A tag do projeto (item 31, 07/12) para a exportação de MP3: o arquivo e o intervalo de N compassos em segundos.
        file = File() quando a tag está desligada. Ligada e sem o arquivo, falha: o beat não sai sem a proteção. */
    struct ProjectTag { juce::File file; double everySeconds = 0.0; float gainDb = 0.0f; };

    juce::Result projectTagFor (const Project& p, const juce::File& projectFolder, ProjectTag& out)
    {
        out = {};
        const auto& t = p.producerTag;

        if (! t.on || t.path.isEmpty())
            return juce::Result::ok();

        out.file = juce::File::isAbsolutePath (t.path) ? juce::File (t.path) : projectFolder.getChildFile (t.path);

        if (! out.file.existsAsFile())
            return juce::Result::fail ("A tag do produtor ligada no projeto não está mais lá: "_t + t.path
                                       + ". Escolha outra na aba MP3 do Exportar, ou desligue a tag."_t);

        // shortcut: o compasso sai do BPM e da fórmula fixos do projeto; com automação de andamento, trocar por ticks->segundos
        const double barSeconds = juce::jmax (1, p.timeSigNum) * (4.0 / juce::jmax (1, p.timeSigDen)) * 60.0 / juce::jmax (1.0, p.bpm);
        out.everySeconds = juce::jlimit (1, 64, t.everyBars) * barSeconds;
        out.gainDb = t.gainDb;
        return juce::Result::ok();
    }

    /** O zip do pacote: os arquivos desta exportação, com o nome da pasta na frente dos caminhos. Grava num arquivo
        de lado e troca no fim, para um zip pela metade nunca ficar com o nome certo. Thread de trabalho.
        (21/12, leva 44) Só os desta vez: a pasta inteira levava os de antes (os stems de quando eles foram pedidos, o
        de uma trilha renomeada, o MP3 sem tag de quando não havia tag). */
    juce::Result zipFolder (const juce::File& folder, const juce::StringArray& files, const juce::File& zip)
    {
        juce::ZipFile::Builder builder;
        int count = 0;

        for (const auto& path : files)
        {
            const juce::File file (path);

            if (! file.existsAsFile() || ! file.isAChildOf (folder))
                continue;

            const auto relative = file.getRelativePathFrom (folder).replaceCharacter ('\\', '/');
            builder.addFile (file, 6, folder.getFileName() + "/" + relative);
            ++count;
        }

        if (count == 0)
            return juce::Result::fail ("A pasta do pacote ficou vazia: nada para o zip."_t);

        const auto temp = zip.getSiblingFile (zip.getFileNameWithoutExtension() + ".zip-parcial");
        temp.deleteFile();

        {
            juce::FileOutputStream out (temp);

            if (! out.openedOk() || ! builder.writeToStream (out, nullptr))
                return juce::Result::fail ("Não consegui gravar o zip em "_t + zip.getParentDirectory().getFullPathName());
        }

        zip.deleteFile();
        return temp.moveFileTo (zip) ? juce::Result::ok() : juce::Result::fail ("Não consegui gravar o zip: "_t + zip.getFileName());
    }
}

juce::Result AppController::exportFlac (const juce::File& file, int loops, bool song, double sampleRate, int bitDepth)
{
    if (auto busy = backgroundRenderBusy(); busy.failed())
        return busy;

    stopAudition();

    // o FLAC só é gravado depois do render inteiro: o destino é conferido antes, para não esperar à toa
    if (auto writable = checkWritableTarget (file, true); writable.failed())
        return writable;

    capturePluginStates();
    exportWarning = {};
    const auto wav = uniqueTempWav ("whynot-flac");
    auto result = renderToWav (engine, cache, model.get(), model.projectFolder(), song, loops, wav, catalog.get(),
                               directExport (song, sampleRate, bitDepth), exportWarning);

    if (result.wasOk())
        result = wavToFlac (wav, file, engine.getAudioFileFormatManager().readFormatManager);

    wav.deleteFile();
    return result;
}

juce::Result AppController::exportOgg (const juce::File& file, int loops, bool song, double sampleRate, int quality)
{
    if (auto busy = backgroundRenderBusy(); busy.failed())
        return busy;

    stopAudition();

    if (auto writable = checkWritableTarget (file, true); writable.failed())
        return writable;

    capturePluginStates();
    // 32 float no WAV do meio: o Vorbis codifica em float, sem dither nem corte no caminho
    const auto wav = uniqueTempWav ("whynot-ogg");
    auto settings = directExport (song, sampleRate, 32);
    settings.warnClip = true;   // o player corta o OGG acima de 0 dB
    exportWarning = {};
    auto result = renderToWav (engine, cache, model.get(), model.projectFolder(), song, loops, wav, catalog.get(), settings, exportWarning);

    if (result.wasOk())
        result = wavToOgg (wav, file, quality, engine.getAudioFileFormatManager().readFormatManager);

    wav.deleteFile();
    return result;
}

juce::Result AppController::exportMp3 (const juce::File& file, int loops, bool song, int bitrateKbps, bool vbr)
{
    if (auto busy = backgroundRenderBusy(); busy.failed())
        return busy;

    stopAudition();

    if (! mp3EncoderAvailable())
        return encodeMp3 ({}, {}, {});   // devolve a explicação de por que não há MP3 neste build

    // o MP3 só é gravado depois do render inteiro: o destino é conferido antes, para não esperar à toa
    if (auto writable = checkWritableTarget (file, true); writable.failed())
        return writable;

    // O MP3 sai a 44,1 kHz, a taxa que todo player aceita: render nessa taxa e codificação com o LAME.
    capturePluginStates();
    const auto wav = uniqueTempWav ("whynot-mp3");
    ProjectTag tag;

    if (auto tagged = projectTagFor (model.get(), model.projectFolder(), tag); tagged.failed())
        return tagged;

    // Render em float (32 bits): nada é cortado em 0 dBFS antes do limitador de pico real.
    exportWarning = {};   // o MP3 passa pelo limitador: sem aviso de clipe
    auto result = renderToWav (engine, cache, model.get(), model.projectFolder(), song, loops, wav, catalog.get(),
                               directExport (song, 44100.0, 32), exportWarning);
    float limitedDb = 0.0f;

    if (result.wasOk() && tag.file != juce::File())   // tag do projeto (item 31): no começo e a cada N compassos
        result = mixProducerTag (wav, tag.file, 0.0, tag.everySeconds, tag.gainDb, engine.getAudioFileFormatManager().readFormatManager);

    if (result.wasOk())
        result = limitWavFile (wav, -1.0f, limitedDb);

    if (result.wasOk())
    {
        Mp3Settings settings;
        settings.bitrateKbps = bitrateKbps;
        settings.vbr = vbr;
        settings.title = projectTitle();
        result = encodeMp3 (wav, file, settings);
    }

    wav.deleteFile();
    return result;
}

namespace
{
    // Trilhas pelas quais o som de `id` passa até o master (só saídas, sem envios).
    juce::StringArray outputPath (const Project& p, juce::String id)
    {
        juce::StringArray path;

        for (int guard = 0; guard < 256 && id != masterTrackId && ! path.contains (id); ++guard)
        {
            path.add (id);
            auto* m = p.findMixer (id);

            if (m == nullptr)
                break;

            id = p.resolveOutput (m->output);
        }

        return path;
    }

    // O canal toca alguma coisa: notas ou passos em algum padrão, ou (áudio) um clipe na playlist.
    bool channelPlays (const Project& p, const Channel& c)
    {
        if (c.isAudio())
            return std::any_of (p.playlistItems.begin(), p.playlistItems.end(),
                                [&c] (const PlaylistItem& i) { return i.kind == "audio" && i.ref == c.id; });

        for (auto& pattern : p.patterns)
            if (! Projector::notesFor (p, pattern, c, pattern.lengthTicks() * Projector::chanceLoops).empty())
                return true;

        return false;
    }

    bool receivesSound (const Project& p, const juce::String& mixerId)
    {
        for (auto& c : p.channels)
        {
            if (c.mute || ! channelPlays (p, c))
                continue;

            const auto out = p.resolveOutput (c.output);

            if (out == mixerId || p.reaches (out, mixerId, false))
                return true;
        }

        return false;
    }

    /** O projeto como ele soa só pela saída da trilha `stem` (como os stems do FL):
        - ela em solo, com o que entra nela pela saída de outras trilhas;
        - quem só chega nela por envio (a voz no bus de reverb) toca, mas a saída direta vai para
          uma trilha muda: fica só o envio;
        - os buses que recebem envio dela ficam mudos: o reverb dela sai no stem do bus.
        Assim a soma dos stems de trilhas paralelas dá a mixagem. */
    Project stemProject (const Project& p, const juce::String& stem, bool masterChain)
    {
        Project copy = p;

        // Sem a cadeia do master (padrão): quem recebe os stems faz o próprio master, e cada stem não
        // empurra o compressor e o limitador do master sozinho. O volume e o pan do master continuam.
        if (! masterChain)
            for (auto& m : copy.mixer)
                if (m.isMaster())
                    for (auto& ins : m.inserts)
                        ins.bypass = true;

        MixerTrack sink;
        sink.id = "mx_stem_mudo";
        sink.name = "(stem: mudo)";
        sink.volumeDb = -100.0f;   // silêncio
        bool needsSink = false;
        const auto stemPath = outputPath (p, stem);

        for (auto& m : copy.mixer)
            m.solo = m.id == stem;

        for (auto& m : copy.mixer)
        {
            if (m.isMaster() || stemPath.contains (m.id))
                continue;

            if (! p.reaches (m.id, stem, false))
            {
                // Não alimenta o stem (o bus que só recebe envio dele, por exemplo). Quem só dispara um
                // sidechain de algo do stem (o kick no compressor do 808) não fica mudo aqui: o solo do
                // Projector o deixa processando com a saída muda, e o stem tem o mesmo abaixar da mixagem.
                if (! p.reaches (m.id, stem, true))
                    m.mute = true;
            }
            else if (! outputPath (p, m.id).contains (stem))
            {
                // (31/12, leva 41) a saída vai para quem manda para o stem (o kick no grupo que envia ao reverb): fica,
                // e o grupo leva o som até o envio. Antes ia para a muda, e o reverb do grupo não saía em stem nenhum.
                if (p.reaches (p.resolveOutput (m.output), stem, false))
                    continue;

                m.output = sink.id;   // chega só por envio
                m.solo = true;
                needsSink = true;
            }
        }

        if (needsSink)
        {
            auto master = std::find_if (copy.mixer.begin(), copy.mixer.end(), [] (const MixerTrack& m) { return m.isMaster(); });
            copy.mixer.insert (master, sink);
        }

        return copy;
    }

    juce::var errorVar (const juce::String& text)
    {
        auto o = new juce::DynamicObject();
        o->setProperty ("error", text);
        return juce::var (o);
    }
}

Project AppController::soloTrackProject (const Project& p, const juce::String& mixerId, bool masterChain) const
{
    return stemProject (p, mixerId, masterChain);
}

// a tag do produtor (exportar para vender, bloco 2): o caminho num arquivo de texto na pasta de dados, fora do projeto
juce::File AppController::producerTag() const
{
    const auto path = dataFolder.getChildFile ("tag-do-produtor.txt").loadFileAsString().trim();
    return path.isNotEmpty() && juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
}

void AppController::setProducerTag (const juce::File& file)
{
    const auto store = dataFolder.getChildFile ("tag-do-produtor.txt");

    if (file == juce::File())
        store.deleteFile();
    else
        writeTextFile (store, file.getFullPathName());   // (31/12) troca calada com o arquivo aberto
}

juce::StringArray AppController::defaultStemTracks() const
{
    juce::StringArray ids;

    for (auto& m : model.get().mixer)
        if (! m.isMaster() && ! m.mute && receivesSound (model.get(), m.id))
            ids.add (m.id);

    return ids;
}

juce::var AppController::exportStems (const juce::File& folder, int loops, bool song, const juce::StringArray& requested, bool masterChain)
{
    if (auto busy = backgroundRenderBusy(); busy.failed())
        return errorVar (busy.getErrorMessage());

    stopAudition();

    capturePluginStates();
    const auto& p = model.get();
    const auto ids = requested.isEmpty() ? defaultStemTracks() : requested;

    if (ids.isEmpty())
        return errorVar ("Nenhuma trilha do mixer recebe som para virar stem."_t);

    if (! folder.createDirectory())
        return errorVar ("Não consegui criar a pasta "_t + folder.getFullPathName());

    juce::Array<juce::var> files;
    juce::String stemWarning;
    juce::StringArray usedNames;

    for (auto& id : ids)
    {
        const auto* track = p.findMixer (id);

        if (track == nullptr || track->isMaster())
            continue;

        const auto name = uniqueFileName (projectTitle() + " - " + track->name, usedNames);

        usedNames.add (name);
        const auto out = folder.getChildFile (name + ".wav");
        auto settings = directExport (song, 48000.0, 24);
        settings.trimTail = false;   // os stems com a mesma cauda: todos do mesmo tamanho, alinhados
        juce::String warning;
        const auto result = renderToWav (engine, cache, stemProject (p, id, masterChain), model.projectFolder(), song, loops, out,
                                         catalog.get(), settings, warning);

        if (warning.isNotEmpty() && stemWarning.isEmpty())
            stemWarning = track->name + ": " + warning;

        if (result.failed())
            return errorVar (track->name + ": " + result.getErrorMessage());

        auto f = new juce::DynamicObject();
        f->setProperty ("track", track->id);
        f->setProperty ("name", track->name);
        f->setProperty ("path", out.getFullPathName());
        files.add (juce::var (f));
    }

    auto o = new juce::DynamicObject();
    o->setProperty ("folder", folder.getFullPathName());
    o->setProperty ("files", files);

    if (stemWarning.isNotEmpty())
        o->setProperty ("warning", stemWarning);

    return juce::var (o);
}

bool AppController::isExportingInBackground() const
{
    return exportRunner != nullptr && exportRunner->isRunning();
}

bool AppController::isRenderingRange() const
{
    return rangeRunner != nullptr && rangeRunner->isRunning();
}

juce::Result AppController::backgroundRenderBusy() const
{
    // (revisão 25/12) um render de cada vez no motor, também para os de esperar a resposta (a IA, o MCP, o Comparar)
    if (isExportingInBackground())
        return juce::Result::fail ("Espere a exportação em segundo plano acabar."_t);

    if (isRenderingRange())
        return juce::Result::fail ("Espere o consolidar em segundo plano acabar."_t);

    return juce::Result::ok();
}

juce::var AppController::backgroundExportStatus() const
{
    if (exportRunner == nullptr)
    {
        auto o = new juce::DynamicObject();
        o->setProperty ("running", false);
        o->setProperty ("finished", false);
        return juce::var (o);
    }

    return exportRunner->status();
}

void AppController::cancelBackgroundExport()
{
    if (exportRunner != nullptr)
        exportRunner->cancel();
}

//==============================================================================
bool AppController::inBackground (std::function<juce::var (const std::function<bool()>&)> work, std::function<void (const juce::var&)> done)
{
    if (backgroundWork == nullptr)
        backgroundWork = std::make_unique<BackgroundWork> (*this);

    backgroundWork->add (std::move (work), std::move (done));
    return true;
}

bool AppController::onScreenSoon (std::function<void()> done)
{
    // por um timer, não direto na fila de mensagens: entre um passo e outro a fila esvazia e a tela pinta e recebe o
    // mouse (uma corrente de callAsync passaria na frente da pintura e do teclado até acabar)
    juce::Timer::callAfterDelay (1, [alive = alive, this, generation = backgroundGeneration.load(), done = std::move (done)]
                                 {
                                     if (*alive)
                                         deliverBackground (generation, done);
                                 });
    return true;
}

bool AppController::renderRangeInBackground (const Project& p, int fromTicks, int toTicks, const juce::File& out, const juce::String& what,
                                             std::function<void (const juce::Result&, double)> done)
{
    const int generation = backgroundGeneration.load();

    // um de cada vez (e não junto com a exportação): o pedido que chega com outro rodando volta como falha, depois,
    // como o resultado de um render
    if (isRenderingRange() || isExportingInBackground())
    {
        const auto why = isExportingInBackground() ? "Espere a exportação acabar ("_t + what + ")."
                                                   : "Espere o outro trabalho de fundo acabar ("_t + what + ").";
        if (out.getSize() == 0)
            out.deleteFile();   // a reserva vazia do nome (o consolidar cria antes) não fica

        deliverBackground (generation, [done, why] { done (juce::Result::fail (why), 0.0); });
        return true;
    }

    auto lead = std::make_shared<double> (0.0);
    ExportRunner::Step step;
    step.label = what;
    step.file = out.getFullPathName();
    step.prepare = [this, p, fromTicks, toTicks, out, lead] (juce::Result& error) -> std::unique_ptr<RenderJob>
    {
        // as mesmas regras do renderRange: o trecho, em 32 bits float, a 48 kHz
        RenderJob::Settings settings;
        settings.sampleRate = 48000.0;
        settings.bitDepth = 32;
        settings.fromTicks = fromTicks;
        settings.toTicks = toTicks;
        auto job = RenderJob::prepare (engine, cache, p, model.projectFolder(), true, 1, out, catalog.get(), settings, error);

        if (job != nullptr)
            *lead = job->getStartLead();

        return job;
    };

    rangeRunner = nullptr;   // o anterior já terminou
    rangeTarget = out;
    rangeRunner = std::make_unique<ExportRunner> ("range", std::vector<ExportRunner::Step> { std::move (step) }, nullptr);

    auto shown = std::make_shared<int> (0);
    rangeRunner->onProgress = [this, what, shown] (float progress)
    {
        // um aviso a cada 10%: a barra de status mostra que ainda está trabalhando
        if (const int tenth = (int) (progress * 10.0f); tenth > *shown)
        {
            *shown = tenth;
            notice (what + ": " + juce::String (tenth * 10) + "% (dá para continuar usando o app)"_t);
        }
    };

    rangeRunner->onFinished = [this, generation, done, lead, out, what, alive = alive] (const juce::Result& r)
    {
        // (revisão 25/12) cancelado ou falhou: o RenderJob já apagou o parcial; aqui só sai a reserva vazia do nome.
        // Um WAV com som no lugar é de outro app (outra janela consolidando o mesmo arquivo) e fica.
        if (r.failed() && out.getSize() == 0)
            out.deleteFile();

        // pronto mas descartado (projeto aberto ou trocado, cancelado): o WAV que este render gravou também não fica
        deliverBackground (generation, [done, r, lead] { done (r, *lead); },
                           [out, ok = r.wasOk(), what, alive, this]
                           {
                               if (ok)
                                   out.deleteFile();

                               if (ok && *alive)
                                   notice (what + ": descartado (outro projeto entrou ou o trabalho foi cancelado)."_t, true);
                           });
    };

    notice (what + " em segundo plano: dá para continuar usando o app."_t);
    rangeRunner->start();   // o prepare roda aqui (monta o Edit do trecho); o render, numa thread
    return true;
}

void AppController::cancelBackgroundWork()
{
    ++backgroundGeneration;

    if (rangeRunner != nullptr)
        rangeRunner->cancel();
}

void AppController::deliverBackground (int generation, std::function<void()> deliver, std::function<void()> dropped)
{
    // sempre depois, pela fila de mensagens: o comando que começou o trabalho já terminou quando o fim chega
    juce::MessageManager::callAsync ([alive = alive, this, generation, deliver, dropped]
    {
        if (! *alive || generation != backgroundGeneration.load())
        {
            if (dropped)
                dropped();   // o app fechou, o projeto trocou ou cancelaram (o dropped confere o alive antes de usar o this)

            return;
        }

        // um arraste ou um lote aberto: o passo do trabalho espera ele acabar. (revisão 25/12) Um projeto sendo lido
        // também: o passo contaria como "mexeu" e o abrir seria recusado; abriu, a geração muda e o resultado cai
        if (registry.isInGesture() || registry.isInBatch() || readsOutstanding > 0)
            return juce::Timer::callAfterDelay (50, [alive, this, generation, deliver, dropped]
                                                {
                                                    if (*alive)
                                                        deliverBackground (generation, deliver, dropped);
                                                    else if (dropped)
                                                        dropped();
                                                });

        const screenwork::Scope work;   // a régua da tela (autoteste): o que volta do fundo é trabalho nosso
        deliver();
    });
}

juce::Result AppController::startBackgroundExport (const BackgroundExport& request)
{
    if (isExportingInBackground())
        return juce::Result::fail ("Já tem uma exportação em andamento."_t);

    if (isRenderingRange())   // (revisão 24/12) o consolidar em segundo plano também renderiza no motor
        return juce::Result::fail ("Espere o consolidar em segundo plano acabar para exportar."_t);

    if (request.target == juce::File())
        return juce::Result::fail (request.kind == "stems" ? "Escolha a pasta dos stems."_t : "Escolha onde salvar o arquivo."_t);

    stopAudition();

    // O que sai é o projeto deste instante: mudar o projeto durante a exportação não muda o arquivo.
    capturePluginStates();
    const Project snapshot = model.get();
    const auto folder = model.projectFolder();
    const auto loops = juce::jlimit (1, 64, request.loops);
    const bool song = request.song;
    std::vector<ExportRunner::Step> steps;

    // só um trecho (a seleção da régua): vale para a música inteira, no tempo do projeto
    RenderJob::Settings range;

    if (request.toTicks > request.fromTicks)
    {
        if (! song)
            return juce::Result::fail ("Exportar um trecho vale só para a música inteira (SONG)."_t);

        range.fromTicks = request.fromTicks;
        range.toTicks = request.toTicks;
    }

    // a música inteira vai até o som acabar (até 10 s além do último bloco); o padrão e o trecho, no tamanho exato
    if (song && ! (request.toTicks > request.fromTicks))
        range.tailSeconds = 10.0;

    std::function<void()> cleanup;

    if (request.kind == "wav")
    {
        const auto out = request.target.withFileExtension ("wav");
        RenderJob::Settings rs = range;
        rs.sampleRate = request.sampleRate;
        rs.bitDepth = request.bitDepth;
        steps.push_back ({ "Exportando WAV"_t,
                           [this, snapshot, folder, loops, song, out, rs] (juce::Result& error)
                           { return RenderJob::prepare (engine, cache, snapshot, folder, song, loops, out, catalog.get(), rs, error); },
                           {}, out.getFullPathName() });
    }
    else if (request.kind == "flac")
    {
        // como no WAV, na taxa e nos bits pedidos, num WAV temporário; depois a conversão sem perda
        const auto out = request.target.withFileExtension ("flac");

        if (auto writable = checkWritableTarget (out, true); writable.failed())
            return writable;

        const auto wav = uniqueTempWav ("whynot-flac");
        auto* readers = &engine.getAudioFileFormatManager().readFormatManager;
        RenderJob::Settings rs = range;
        rs.sampleRate = request.sampleRate;
        rs.bitDepth = request.bitDepth;
        steps.push_back ({ "Exportando FLAC"_t,
                           [this, snapshot, folder, loops, song, wav, rs] (juce::Result& error)
                           { return RenderJob::prepare (engine, cache, snapshot, folder, song, loops, wav, catalog.get(), rs, error); },
                           [wav, out, readers] (const std::function<bool()>& shouldStop)
                           {
                               const auto result = wavToFlac (wav, out, *readers, shouldStop);
                               wav.deleteFile();
                               return result;
                           },
                           out.getFullPathName() });
        cleanup = [wav] { wav.deleteFile(); };
    }
    else if (request.kind == "ogg")
    {
        // como no FLAC, mas o WAV do meio em 32 float e a conversão com perda, na qualidade pedida
        const auto out = request.target.withFileExtension ("ogg");

        if (auto writable = checkWritableTarget (out, true); writable.failed())
            return writable;

        const auto wav = uniqueTempWav ("whynot-ogg");
        auto* readers = &engine.getAudioFileFormatManager().readFormatManager;
        const int quality = request.oggQuality;
        RenderJob::Settings rs = range;
        rs.sampleRate = request.sampleRate;
        rs.bitDepth = 32;
        rs.warnClip = true;   // (30/12) o OGG estourado avisa, como o WAV e o FLAC
        steps.push_back ({ "Exportando OGG"_t,
                           [this, snapshot, folder, loops, song, wav, rs] (juce::Result& error)
                           { return RenderJob::prepare (engine, cache, snapshot, folder, song, loops, wav, catalog.get(), rs, error); },
                           [wav, out, readers, quality] (const std::function<bool()>& shouldStop)
                           {
                               const auto result = wavToOgg (wav, out, quality, *readers, shouldStop);
                               wav.deleteFile();
                               return result;
                           },
                           out.getFullPathName() });
        cleanup = [wav] { wav.deleteFile(); };
    }
    else if (request.kind == "mp3")
    {
        if (! mp3EncoderAvailable())
            return encodeMp3 ({}, {}, {});   // devolve a explicação de por que não há MP3 neste build

        const auto out = request.target.withFileExtension ("mp3");

        // o MP3 só é gravado depois do render inteiro: o destino é conferido antes, para não esperar à toa
        if (auto writable = checkWritableTarget (out, true); writable.failed())
            return writable;

        const auto wav = uniqueTempWav ("whynot-mp3");
        Mp3Settings settings;
        settings.bitrateKbps = request.bitrateKbps;
        settings.vbr = request.vbr;
        settings.title = projectTitle();
        ProjectTag tag;   // tag do projeto (item 31): no começo e a cada N compassos

        if (auto tagged = projectTagFor (snapshot, folder, tag); tagged.failed())
            return tagged;

        auto* readers = &engine.getAudioFileFormatManager().readFormatManager;

        // como no exportMp3: render em float a 44,1 kHz, pico real a -1 dBTP e o LAME
        steps.push_back ({ "Exportando MP3"_t,
                           [this, snapshot, folder, loops, song, wav, range] (juce::Result& error)
                           {
                               RenderJob::Settings rs = range;
                               rs.sampleRate = 44100.0;
                               rs.bitDepth = 32;
                               return RenderJob::prepare (engine, cache, snapshot, folder, song, loops, wav, catalog.get(), rs, error);
                           },
                           [wav, out, settings, tag, readers] (const std::function<bool()>& shouldStop)
                           {
                               float limitedDb = 0.0f;
                               auto result = tag.file != juce::File()
                                                 ? mixProducerTag (wav, tag.file, 0.0, tag.everySeconds, tag.gainDb, *readers)
                                                 : juce::Result::ok();

                               if (result.wasOk())
                                   result = limitWavFile (wav, -1.0f, limitedDb);

                               // Parar durante o LAME para na hora e não deixa o MP3 pela metade
                               if (result.wasOk())
                                   result = encodeMp3 (wav, out, settings, shouldStop);

                               if (result.failed() && shouldStop())
                                   out.deleteFile();

                               wav.deleteFile();
                               return result;
                           },
                           out.getFullPathName() });
        cleanup = [wav] { wav.deleteFile(); };
    }
    else if (request.kind == "stems")
    {
        const auto ids = request.tracks.isEmpty() ? defaultStemTracks() : request.tracks;

        if (ids.isEmpty())
            return juce::Result::fail ("Nenhuma trilha do mixer recebe som para virar stem."_t);

        if (! request.target.createDirectory())
            return juce::Result::fail ("Não consegui criar a pasta "_t + request.target.getFullPathName());

        juce::StringArray usedNames;
        const auto title = projectTitle();
        const bool masterChain = request.masterChain;

        for (auto& id : ids)
        {
            const auto* track = snapshot.findMixer (id);

            if (track == nullptr || track->isMaster())
                continue;

            // os mesmos nomes do exportStems
            const auto name = uniqueFileName (title + " - " + track->name, usedNames);

            usedNames.add (name);
            const auto out = request.target.getChildFile (name + ".wav");
            const auto trackId = id;
            steps.push_back ({ "Stem: "_t + track->name,
                               [this, snapshot, folder, loops, song, out, trackId, masterChain, range] (juce::Result& error)
                               {
                                   RenderJob::Settings rs = range;
                                   rs.trimTail = false;   // os stems com a mesma cauda: todos do mesmo tamanho, alinhados
                                   return RenderJob::prepare (engine, cache, stemProject (snapshot, trackId, masterChain), folder, song, loops,
                                                              out, catalog.get(), rs, error);
                               },
                               {}, out.getFullPathName() });
        }

        if (steps.empty())
            return juce::Result::fail ("Nenhuma trilha do mixer recebe som para virar stem."_t);
    }
    else if (request.kind == "pack")
    {
        // Exportar para vender (bloco 2, 23/10): uma pasta com o nome do beat, o BPM e o tom; dentro, o WAV limpo,
        // o MP3 com a tag do produtor e os stems; ao lado, o zip de tudo. Sempre a música inteira.
        if (snapshot.playlistItems.empty())
            return juce::Result::fail ("Coloque o beat na playlist (SONG): o pacote para vender leva a música inteira."_t);

        const auto base = packBaseName (snapshot, projectTitle());
        const auto pack = request.target.getChildFile (base);

        if (! pack.createDirectory())
            return juce::Result::fail ("Não consegui criar a pasta "_t + pack.getFullPathName());

        RenderJob::Settings song44 = range;
        song44.sampleRate = 44100.0;
        song44.bitDepth = 24;

        if (request.packWav)
        {
            const auto out = pack.getChildFile (base + ".wav");
            steps.push_back ({ "Pacote: o WAV limpo"_t,
                               [this, snapshot, folder, out, song44] (juce::Result& error)
                               { return RenderJob::prepare (engine, cache, snapshot, folder, true, 1, out, catalog.get(), song44, error); },
                               {}, out.getFullPathName() });
        }

        if (request.packMp3)
        {
            if (! mp3EncoderAvailable())
                return encodeMp3 ({}, {}, {});

            const bool tagged = request.tag != juce::File();

            if (tagged && ! request.tag.existsAsFile())
                return juce::Result::fail ("A tag do produtor não está mais lá: "_t + request.tag.getFullPathName());

            const auto out = pack.getChildFile (base + (tagged ? " (com tag).mp3"_t : juce::String (".mp3")));

            if (auto writable = checkWritableTarget (out, true); writable.failed())
                return writable;

            const auto wav = uniqueTempWav ("whynot-pacote");
            Mp3Settings settings;
            settings.bitrateKbps = 320;
            settings.title = projectTitle();
            const auto tagFile = request.tag;
            const double every = request.tagEverySeconds;
            const float gainDb = request.tagGainDb;
            auto* readers = &engine.getAudioFileFormatManager().readFormatManager;   // lê a tag em MP3 também

            steps.push_back ({ tagged ? "Pacote: o MP3 com a tag"_t : "Pacote: o MP3"_t,
                               [this, snapshot, folder, wav, range] (juce::Result& error)
                               {
                                   RenderJob::Settings rs = range;   // como no exportMp3: float a 44,1 kHz
                                   rs.sampleRate = 44100.0;
                                   rs.bitDepth = 32;
                                   return RenderJob::prepare (engine, cache, snapshot, folder, true, 1, wav, catalog.get(), rs, error);
                               },
                               [wav, out, settings, tagFile, every, gainDb, readers] (const std::function<bool()>& shouldStop)
                               {
                                   auto result = tagFile != juce::File() ? mixProducerTag (wav, tagFile, 0.5, juce::jmax (5.0, every), gainDb, *readers) : juce::Result::ok();
                                   float limitedDb = 0.0f;

                                   if (result.wasOk())
                                       result = limitWavFile (wav, -1.0f, limitedDb);

                                   if (result.wasOk())
                                       result = encodeMp3 (wav, out, settings, shouldStop);

                                   if (result.failed() && shouldStop())
                                       out.deleteFile();

                                   wav.deleteFile();
                                   return result;
                               },
                               out.getFullPathName() });
            cleanup = [wav] { wav.deleteFile(); };
        }

        if (request.packStems)
        {
            const auto stemsFolder = pack.getChildFile ("Stems");
            juce::StringArray usedNames;

            for (auto& id : defaultStemTracks())
            {
                const auto* track = snapshot.findMixer (id);

                if (track == nullptr || track->isMaster())
                    continue;

                const auto name = uniqueFileName (base + " - " + track->name, usedNames);

                usedNames.add (name);
                const auto out = stemsFolder.getChildFile (name + ".wav");
                const auto trackId = id;
                steps.push_back ({ "Pacote: stem "_t + track->name,
                                   [this, snapshot, folder, out, trackId, song44, stemsFolder] (juce::Result& error)
                                   {
                                       stemsFolder.createDirectory();
                                       RenderJob::Settings rs = song44;
                                       rs.trimTail = false;   // os stems do mesmo tamanho, alinhados
                                       return RenderJob::prepare (engine, cache, stemProject (snapshot, trackId, false), folder, true, 1,
                                                                  out, catalog.get(), rs, error);
                                   },
                                   {}, out.getFullPathName() });
            }
        }

        if (steps.empty())
            return juce::Result::fail ("Escolha pelo menos um arquivo para o pacote: o WAV, o MP3 ou os stems."_t);

        // o zip vai no fim da última etapa, depois de tudo gravado
        if (request.packZip)
        {
            const auto zip = request.target.getChildFile (base + ".zip");
            auto previous = steps.back().after;
            juce::StringArray files;

            for (auto& step : steps)
                files.add (step.file);

            steps.back().after = [previous, pack, files, zip] (const std::function<bool()>& shouldStop)
            {
                auto result = previous ? previous (shouldStop) : juce::Result::ok();

                if (result.wasOk() && ! shouldStop())
                    result = zipFolder (pack, files, zip);

                return result;
            };
        }
    }
    else
    {
        return juce::Result::fail ("Formato desconhecido: "_t + request.kind);
    }

    exportRunner = nullptr;   // a anterior já terminou (o status dela fica até a próxima começar)
    exportRunner = std::make_unique<ExportRunner> (request.kind, std::move (steps), std::move (cleanup));
    exportRunner->start();
    return juce::Result::ok();
}

juce::Result AppController::saveNewVersion()
{
    if (model.file == juce::File())
        return juce::Result::fail ("Salve o projeto uma vez antes de criar versões."_t);

    // "Beat" → "Beat_2"; "Beat_2" → "Beat_3" (como o FL), pulando nomes que já existem
    auto base = model.file.getFileNameWithoutExtension();
    int n = 1;
    const auto suffix = base.fromLastOccurrenceOf ("_", false, false);

    if (base.containsChar ('_') && suffix.isNotEmpty() && suffix.containsOnly ("0123456789"))
    {
        n = suffix.getIntValue();
        base = base.upToLastOccurrenceOf ("_", false, false);
    }

    juce::File next;

    do
        next = model.file.getSiblingFile (base + "_" + juce::String (++n) + ".wnl");
    while (next.exists());

    return saveProject (next);
}

juce::File AppController::autosaveFolder() const
{
    return model.file != juce::File() ? model.projectFolder().getChildFile ("autosave")
                                      : dataFolder.getChildFile ("Autosave");
}

juce::File AppController::autosaveNow()
{
    // o comando project.autosave: na hora, lendo todos os plugins
    return writeAutosave (capturePluginStates (false));
}

juce::File AppController::serviceAutosave (bool background)
{
    // (revisão da #250) com um abrir lendo, o autosave de rotina espera: entrar na fila recusaria a troca com um aviso
    // que não é verdade. Sem o tick o prazo não anda; a primeira chamada depois da volta grava.
    if (readsOutstanding > 0)
        return {};

    autosave::Busy busy;
    busy.gesture = registry.isInGesture();
    busy.recording = recording != nullptr && recording->isRecording();
    busy.exporting = isExportingInBackground();
    busy.playing = isPlaying() || autosaveSeesPlaying;   // espera o play parar (09/12)

    switch (autosaveSchedule.tick (busy))
    {
        case autosave::Action::save:
            if (isAutomationRecording())
                dirtyPlugins.markAll();

            return writeAutosave (capturePluginStates (true), background);   // só os plugins que podem ter mudado

        case autosave::Action::saveLight:
            return writeAutosave (false, background);   // gravando, exportando ou tocando há muito tempo: o modelo vai, os plugins ficam para depois

        case autosave::Action::wait:
            break;
    }

    return {};
}

void AppController::offerRecoveredTakes (int howMany)
{
    // Gancho da frente gravacao (src/record/InputRecorder: recoverOrphanTakes). Ao abrir um projeto, os takes que
    // uma queda deixou sem fechar na pasta de gravações já foram consertados e estão em `recoveredTakes`; aqui o
    // app conta ao usuário. Os arquivos continuam em gravacoes/: nada entra no projeto sozinho.
    if (howMany <= 0)
        return;

    notice (howMany == 1 ? "Uma gravação interrompida por uma queda foi recuperada. Ela está na pasta de gravações do projeto."_t
                         : juce::String (howMany) + " gravações interrompidas por uma queda foram recuperadas. Elas estão na pasta de gravações do projeto."_t);
}

void AppController::collectOrphanTakes (const juce::File& folder)
{
    // (avisos-tela) soma em vez de trocar: os takes da partida (projeto nunca salvo) não se perdem se a pessoa abrir
    // um projeto antes de responder. A tela oferece cada um ("Pôr na playlist") e esvazia a lista.
    auto found = record::InputRecorder::recoverOrphanTakes (folder);
    offerRecoveredTakes ((int) found.size());

    for (auto& take : found)
        recoveredTakes.push_back (std::move (take));
}

//==============================================================================
// O take recuperado vai para a playlist (avisos-tela, 16/11)
namespace
{
    struct RecoveredPlace
    {
        int start = 0, length = ticksPerStep;   // ticks
        double offsetSeconds = 0.0;             // o corte do começo do arquivo (a contagem)
    };

    /** Onde o take cai, só pelo marcador: o arquivo começa mais ou menos onde o transporte começou (playFrom) e
        vale a partir de recordFrom; o que veio antes (a contagem) fica cortado. Sem a compensação de latência,
        que só existe com a placa andando: por isso "aproximada". Marcador ilegível (tudo zero): do começo. */
    RecoveredPlace recoveredPlace (const AppController::RecoveredTake& take, const te::TempoSequence& tempo)
    {
        // (28/12) pelo mapa de tempo, como o take gravado normalmente (RecordEngine): com a curva de andamento, o BPM do
        // projeto punha o take em outro compasso
        auto ticksAt = [&tempo] (double s) { return tempo.toBeats (te::TimePosition::fromSeconds (juce::jmax (0.0, s))).inBeats() * ticksPerBeat; };

        RecoveredPlace place;
        const double seconds = take.seconds();
        const double from = juce::jmax (0.0, take.info.recordFromSeconds);
        place.offsetSeconds = juce::jlimit (0.0, juce::jmax (0.0, seconds - 0.05), take.info.recordFromSeconds - take.info.playFromSeconds);
        place.start = juce::jlimit (0, maxTimelineTicks - ticksPerStep, juce::roundToInt (ticksAt (from)));
        place.length = juce::jmax (ticksPerStep, juce::roundToInt (ticksAt (from + seconds - place.offsetSeconds) - ticksAt (from)));
        return place;
    }

    const MixerTrack* trackNamed (const Project& p, const juce::String& name)
    {
        if (name.isNotEmpty())
            for (auto& m : p.mixer)
                if (! m.isMaster() && m.name == name)
                    return &m;

        return nullptr;
    }

    juce::String takeLabel (const AppController::RecoveredTake& take)
    {
        return take.info.takeName.isNotEmpty() ? take.info.takeName : take.file.getFileNameWithoutExtension();
    }

    int barOf (const Project& p, int tick)
    {
        const int barTicks = juce::jmax (1, 16 / juce::jmax (1, p.timeSigDen)) * juce::jmax (1, p.timeSigNum) * ticksPerStep;
        return juce::jmax (0, tick) / barTicks + 1;
    }
}

juce::String AppController::recoveredTakeQuestion (const RecoveredTake& take) const
{
    const auto& p = model.get();
    const auto place = recoveredPlace (take, edit->tempoSequence);
    const auto* track = trackNamed (p, take.info.trackName);
    const auto started = juce::Time::fromISO8601 (take.startedAt);

    juce::String text = "Achei uma gravação que não foi guardada: \""_t + takeLabel (take) + "\" ("
                        + juce::String (take.seconds(), 1).replaceCharacter ('.', ',') + " s)";

    if (started.toMilliseconds() > 0)
        text += ", começada em "_t + started.formatted ("%d/%m") + " às "_t + started.formatted ("%H:%M");

    text += ". O app fechou antes de ela entrar no projeto.\n\nPôr na playlist? Ela entra no compasso "_t + juce::String (barOf (p, place.start));

    if (track != nullptr)
        text += ", saindo pela trilha \""_t + track->name + "\" do mixer"_t;
    else if (take.info.trackName.isNotEmpty())
        text += ", saindo pelo master (a trilha \""_t + take.info.trackName + "\" não existe neste projeto)"_t;
    else
        text += ", saindo pelo master"_t;

    text += ". A posição é aproximada: fica sem a compensação de latência da placa e pode pedir um ajuste fino."_t;
    text += "\n\nSe preferir deixar na pasta, o arquivo continua em:\n"_t + take.file.getFullPathName();
    return text;
}

CommandResult AppController::placeRecoveredTake (const RecoveredTake& take)
{
    if (! take.file.existsAsFile())
        return CommandResult::fail ("O arquivo da gravação não está mais na pasta: "_t + take.file.getFullPathName());

    const auto& p = model.get();
    const auto place = recoveredPlace (take, edit->tempoSequence);
    const auto* track = trackNamed (p, take.info.trackName);

    // o mesmo comando que guarda o take no stop (finishRecording): canal de áudio + bloco, um passo de desfazer
    auto o = new juce::DynamicObject();
    o->setProperty ("track", track != nullptr ? track->id : juce::String());
    o->setProperty ("path", take.file.getFullPathName().replaceCharacter ('\\', '/'));
    o->setProperty ("name", takeLabel (take));
    o->setProperty ("start", place.start);
    o->setProperty ("length", place.length);
    o->setProperty ("offsetSeconds", place.offsetSeconds);

    juce::Array<juce::var> audio;
    audio.add (juce::var (o));

    auto params = new juce::DynamicObject();
    params->setProperty ("audio", audio);
    return registry.run ("record.commitTake", juce::var (params));
}

juce::String AppController::recoveredTakePlacedText (const RecoveredTake& take) const
{
    const auto& p = model.get();
    return "\""_t + takeLabel (take) + "\" está na playlist, no compasso "_t + juce::String (barOf (p, recoveredPlace (take, edit->tempoSequence).start))
           + " (posição aproximada, sem a compensação de latência). Ctrl+Z desfaz; o arquivo continua na pasta de gravações."_t
           + (p.songMode ? juce::String() : juce::String (" O bloco toca no modo SONG."));
}

juce::String AppController::recoveredTakeLeftText (const RecoveredTake& take) const
{
    return "A gravação ficou na pasta, fora do projeto: "_t + take.file.getFullPathName()
           + ". Para usar depois, arraste o arquivo para a playlist."_t;
}

juce::File AppController::writeAutosave (bool pluginsChanged, bool background)
{
    if (! model.dirty || (editsSinceAutosave == 0 && ! pluginsChanged))
        return {};   // nada novo desde o último salvar ou autosave

    if (background && autosaveQueued)
        return {};   // o anterior ainda espera o disco: não empilha outro (as edições ficam contadas para a próxima vez)

    const auto folder = autosaveFolder();
    const auto base = safeFileName (model.file != juce::File() ? model.file.getFileNameWithoutExtension()
                                                               : juce::String ("Sem título"_t));
    const auto target = folder.getChildFile (base + " - autosave " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H%M%S") + ".wnl");

    // Cópia com caminhos absolutos: o autosave abre de qualquer pasta sem copiar samples.
    auto copyPtr = std::make_shared<Project> (model.get());
    auto& copy = *copyPtr;

    for (auto& c : copy.channels)
    {
        if (c.samplePath.isNotEmpty() && ! juce::File::isAbsolutePath (c.samplePath))
            c.samplePath = model.resolveSample (c.samplePath).getFullPathName().replaceCharacter ('\\', '/');

        for (auto& l : c.layers)   // as camadas por força (bloco 4f)
            if (l.samplePath.isNotEmpty() && ! juce::File::isAbsolutePath (l.samplePath))
                l.samplePath = model.resolveSample (l.samplePath).getFullPathName().replaceCharacter ('\\', '/');
    }

    copy.forEachPlaylistItem ([this] (PlaylistItem& i)   // o arquivo próprio do bloco (o consolidado), em todos os arranjos
    {
        if (i.file.isNotEmpty() && ! juce::File::isAbsolutePath (i.file))
            i.file = model.resolveSample (i.file).getFullPathName().replaceCharacter ('\\', '/');
    });

    // o disco (gravar, a pasta de reserva e apagar os antigos) vai para a fila de salvar, fora da tela (N4, 23/12)
    const auto fallback = dataFolder.getChildFile ("Autosave");
    auto saved = std::make_shared<juce::File> (target);
    editsSinceAutosave = 0;
    autosaveQueued = true;

    saveQueue->add ([copyPtr, target, folder, fallback, base, saved, keep = autosavesToKeep, marks = session.get(), original = model.file]
                    {
                        if (wnl::save (*copyPtr, *saved, false).failed())
                        {
                            // Pasta do projeto sem permissão (pendrive protegido, projeto aberto de dentro de um zip,
                            // pasta só de leitura): o autosave vai para a pasta de dados, em vez de não acontecer.
                            if (folder == fallback)
                                return juce::Result::fail (target.getFullPathName());

                            *saved = fallback.getChildFile (target.getFileName());

                            if (wnl::save (*copyPtr, *saved, false).failed())
                                return juce::Result::fail (target.getFullPathName());
                        }

                        // guarda só os mais novos deste projeto
                        auto old = saved->getParentDirectory().findChildFiles (juce::File::findFiles, false, base + " - autosave *.wnl");
                        old.removeIf ([] (const juce::File& f) { return isWriteLeftover (f); });   // (25/12) a sobra nunca sai no rodízio
                        std::sort (old.begin(), old.end(), [] (const juce::File& x, const juce::File& y) { return x.getFileName() > y.getFileName(); });

                        const auto newestWhole = old.isEmpty() ? juce::Time() : old.getFirst().getLastModificationTime();

                        for (int i = keep; i < old.size(); ++i)
                            old.getReference (i).deleteFile();

                        // (25/12) as sobras de um autosave interrompido têm rodízio próprio: as 5 mais novas ficam, e uma
                        // mais velha só sai com um autosave inteiro mais novo deste projeto
                        pruneWriteLeftovers (saved->getParentDirectory().findChildFiles (juce::File::findFiles, false, base + " - autosave *"),
                                             newestWhole);

                        // (25/12) a marca da sessão aqui, na thread que grava: com a marca presa, a insistência não para a tela
                        if (marks != nullptr)
                            marks->noteAutosave (*saved, original);   // o par de quando entrou na fila

                        return juce::Result::ok();
                    },
                    [this, saved, target] (const juce::Result& result)
                    {
                        autosaveQueued = false;
                        if (result.failed())
                        {
                            ++editsSinceAutosave;   // tenta de novo na próxima vez

                            // sem autosave nenhum, o usuário precisa saber (uma vez por sessão): achava que tinha cópia a cada 2 minutos
                            if (! autosaveFailWarned)
                            {
                                autosaveFailWarned = true;
                                notice ("O autosave não conseguiu gravar (disco cheio ou pasta protegida?). Salve com Ctrl+S."_t, true);
                            }

                            whynot::log ("autosave falhou: " + target.getFullPathName());
                            *saved = juce::File();
                            return;
                        }
                    });

    if (background)
        return target;   // o nome previsto; a volta confirma ou avisa

    saveQueue->waitUntilIdle();
    return *saved;
}

juce::Result AppController::recoverProject (const Session::Recovery& r)
{
    ++openRequest;
    if (! saveQueue->waitUntilIdle (switchProjectWaitMs))
        return juce::Result::fail (juce::String::fromUTF8 (stillSavingError));
    cancelMidiLearn();
    Project loaded;
    const auto result = wnl::load (r.autosave, loaded);

    if (result.failed())
        return result;

    stop();
    projectNotices.clear();    // (avisos-tela) eram do projeto de antes; o autosave é sempre desta versão
    newerAppFeatures.clear();
    newerAppFile = juce::File();
    model.file = r.original;   // "Salvar" grava no projeto de onde o autosave veio
    pluginBaselinePending = true;
    cancelBackgroundWork();    // (revisão 24/12) o kit, o beat ou o consolidado do projeto de antes não entram no recuperado
    model.replace (std::move (loaded));
    registry.clearHistory();
    edit->getUndoManager().clearUndoHistory();   // (25/12, maratona) ver o comentário em newProject
    model.dirty = true;        // o que foi recuperado ainda não está salvo no projeto
    pluginsTouched = false;
    dirtyPlugins.clear();
    return juce::Result::ok();
}

juce::Result AppController::openAutosave (const juce::File& autosave)
{
    if (! autosave.existsAsFile())
        return juce::Result::fail ("Autosave não encontrado: "_t + autosave.getFullPathName());

    // "<projeto> - autosave 2026-10-22 081500.wnl" dentro de <pasta do projeto>/autosave/: volta para <projeto>.wnl
    Session::Recovery r;
    r.autosave = autosave;
    r.when = autosave.getLastModificationTime();

    const auto base = autosave.getFileNameWithoutExtension().upToFirstOccurrenceOf (" - autosave ", false, false);
    const auto folder = autosave.getParentDirectory();

    if (folder.getFileName().equalsIgnoreCase ("autosave") && base.isNotEmpty())
        if (const auto original = folder.getParentDirectory().getChildFile (base + ".wnl"); original.existsAsFile())
            r.original = original;

    return recoverProject (r);
}

juce::File AppController::autosaveBrowseFolder() const
{
    const auto folder = autosaveFolder();
    return folder.isDirectory() ? folder : dataFolder.getChildFile ("Autosave");
}

void AppController::shortcutsChanged()
{
    // (25/12) a falha ao gravar os atalhos era calada: a pessoa só descobria ao reabrir o app
    if (keys.getFile() != juce::File() && ! keys.save())
        notice ("Não consegui gravar os atalhos em "_t + keys.getFile().getFullPathName()
                + ". Eles valem até fechar o app; confira o espaço no disco e salve de novo."_t, true);

    if (onShortcutsChanged)
        onShortcutsChanged();
}

//==============================================================================
juce::var AppController::audioDeviceInfo() const
{
    auto& dm = const_cast<te::Engine&> (engine).getDeviceManager().deviceManager;
    auto o = new juce::DynamicObject();
    juce::Array<juce::var> types;
    bool asio = false;

    for (auto* type : dm.getAvailableDeviceTypes())
    {
        type->scanForDevices();
        auto t = new juce::DynamicObject();
        t->setProperty ("name", type->getTypeName());
        juce::Array<juce::var> names;
        for (auto& n : type->getDeviceNames (false)) names.add (n);
        t->setProperty ("devices", names);
        types.add (juce::var (t));
        asio = asio || type->getTypeName() == "ASIO";
    }

    o->setProperty ("types", types);
    o->setProperty ("asioAvailable", asio);
    o->setProperty ("type", dm.getCurrentAudioDeviceType());

    if (auto* device = dm.getCurrentAudioDevice())
    {
        const double rate = device->getCurrentSampleRate();
        o->setProperty ("device", device->getName());
        o->setProperty ("sampleRate", rate);
        o->setProperty ("bufferSize", device->getCurrentBufferSizeSamples());
        o->setProperty ("outputLatencyMs", rate > 0.0 ? 1000.0 * device->getOutputLatencyInSamples() / rate : 0.0);

        juce::Array<juce::var> rates, buffers;
        for (auto r : device->getAvailableSampleRates()) rates.add (r);
        for (auto b : device->getAvailableBufferSizes()) buffers.add (b);
        o->setProperty ("sampleRates", rates);
        o->setProperty ("bufferSizes", buffers);
    }

    return juce::var (o);
}

juce::Result AppController::setAudioDevice (const juce::String& type, const juce::String& device, double rate, int buffer)
{
    if (headless)
        return juce::Result::fail ("Sem placa de som no modo sem janela.");

    auto& dm = engine.getDeviceManager().deviceManager;

    if (type.isNotEmpty() && type != dm.getCurrentAudioDeviceType())
    {
        bool known = false;

        for (auto* t : dm.getAvailableDeviceTypes())
            known = known || t->getTypeName() == type;

        if (! known)
            return juce::Result::fail ("Tipo de driver desconhecido: "_t + type);

        dm.setCurrentAudioDeviceType (type, true);
    }

    auto setup = dm.getAudioDeviceSetup();

    if (device.isNotEmpty())
        setup.outputDeviceName = device;

    if (rate > 0.0)
        setup.sampleRate = rate;

    if (buffer > 0)
        setup.bufferSize = buffer;

    const auto error = dm.setAudioDeviceSetup (setup, true);
    return error.isEmpty() ? juce::Result::ok() : juce::Result::fail (error);
}

juce::Array<juce::var> AppController::midiInputs() const
{
    juce::Array<juce::var> list;

    for (auto& d : const_cast<te::Engine&> (engine).getDeviceManager().getMidiInDevices())
    {
        // só os aparelhos de verdade: o virtual "All MIDI Ins" do Tracktion repete as notas deles
        if (d == nullptr || d->getDeviceType() != te::InputDevice::physicalMidiDevice)
            continue;

        auto o = new juce::DynamicObject();
        o->setProperty ("name", d->getName());
        o->setProperty ("id", d->getDeviceID());
        o->setProperty ("enabled", d->isEnabled());
        o->setProperty ("virtual", d->getDeviceType() == te::InputDevice::virtualMidiDevice);
        list.add (juce::var (o));
    }

    return list;
}

bool AppController::setMidiInputEnabled (const juce::String& nameOrId, bool on)
{
    for (auto& d : engine.getDeviceManager().getMidiInDevices())
    {
        if (d != nullptr && (d->getName() == nameOrId || d->getDeviceID() == nameOrId))
        {
            d->setEnabled (on);
            liveInputCount = -1;   // a lista de entradas do Edit muda: rotear de novo
            return true;
        }
    }

    return false;
}

void AppController::setLiveScaleSnap (bool on)
{
    if (scaleSnap == on)
        return;

    scaleSnap = on;

    if (recording != nullptr)
        recording->setDirectNotes (on);

    // desligando, solta as notas encaixadas que ainda soam (a soltura do aparelho agora vai direto, na tecla crua)
    if (! on)
        for (const auto& [key, note] : std::map<int, int> (snappedHeld))
            liveNote ({}, key, 0, false);

    liveInputCount = -1;   // rotear de novo: o controlador volta a tocar direto, ou deixa de tocar
    routeLiveInputs();
}

void AppController::setLiveChannel (const juce::String& channel)
{
    liveChannelId = channel;
    routeLiveInputs();
}

void AppController::routeLiveInputs()
{
    // As entradas MIDI tocam o canal ao vivo (como no FL: o controlador toca o canal escolhido no rack).
    if (headless)
        return;

    // com o encaixe na escala ligado, o controlador não toca direto: a nota vem pelo RecordEngine e o liveNote encaixa
    auto* track = liveChannelId.isEmpty() || scaleSnap ? nullptr : projector->trackFor (liveChannelId);
    const auto target = track != nullptr ? track->itemID : te::EditItemID();
    juce::Array<te::InputDeviceInstance*> inputs;

    for (auto* in : edit->getAllInputDevices())
        if (in != nullptr && in->getInputDevice().getDeviceType() == te::InputDevice::physicalMidiDevice)
            inputs.add (in);

    if (target == liveTrack && inputs.size() == liveInputCount)
        return;

    for (auto* in : inputs)
    {
        for (auto old : in->getTargets())
            if (old != target)
                (void) in->removeTarget (old, nullptr);

        if (target.isValid() && ! in->getTargets().contains (target))
            (void) in->setTarget (target, false, nullptr);

        in->getInputDevice().setMonitorMode (te::InputDevice::MonitorMode::on);
    }

    liveTrack = target;
    liveInputCount = inputs.size();
}

void AppController::rememberLiveNote (int key, int velocity, bool on, double ms)
{
    // tocando o padrão (PAT), a nota guarda onde caiu nele: o Capture MIDI põe ela no mesmo lugar
    double patternTick = -1.0;
    const auto* pat = model.get().currentPatternPtr();

    if (isPlaying() && ! model.get().songMode && pat != nullptr && pat->lengthTicks() > 0)
        patternTick = std::fmod (juce::jmax (0.0, positionInSteps() * ticksPerStep), (double) pat->lengthTicks());

    captured.add ({ ms, juce::jlimit (0, 127, key), juce::jlimit (0, 127, velocity), on && velocity > 0, patternTick });

    if (on && velocity > 0)
        liveHeld.insert (juce::jlimit (0, 127, key));
    else
        liveHeld.erase (juce::jlimit (0, 127, key));

    stepRecordNote (key, velocity, on);
}

juce::String AppController::liveChordName() const
{
    const auto& p = model.get();
    const bool flats = ideas::Scale::fromName (p.keyRoot, p.scale.toStdString()).prefersFlats();
    return juce::String::fromUTF8 (ideas::liveChordName (std::vector<int> (liveHeld.begin(), liveHeld.end()), flats).c_str());
}

void AppController::stepRecordNote (int key, int velocity, bool on)
{
    // tocando ou gravando, a nota é do take; passo a passo só com o transporte parado
    if (! stepRec.on || isPlaying() || liveChannelId.isEmpty())
        return;

    key = juce::jlimit (0, 127, key);

    if (! on || velocity <= 0)
    {
        stepHeld.erase (key);
        return;
    }

    // a primeira tecla de um acorde marca o passo e anda o cursor; as outras, apertadas antes de soltar, caem nele
    if (stepHeld.empty())
    {
        // (25/12) o padrão vai até 256 passos (o growPatternToFit não passa disso): a nota que não cabe volta ao começo
        constexpr int patternLimit = 256 * ticksPerStep;

        if (stepRec.at + stepRec.length > patternLimit)
            stepRec.at = 0;

        stepChordAt = stepRec.at;
        stepRec.at += stepRec.length;
    }

    stepHeld.insert (key);
    auto* note = new juce::DynamicObject();
    note->setProperty ("t", stepChordAt);
    note->setProperty ("len", stepRec.length);
    note->setProperty ("key", key);
    note->setProperty ("vel", juce::jlimit (1, 127, velocity));
    auto* params = new juce::DynamicObject();
    params->setProperty ("channel", liveChannelId);
    params->setProperty ("notes", juce::Array<juce::var> { juce::var (note) });
    run ("pianoroll.addNotes", juce::var (params));
}

std::vector<Note> AppController::capturedPhrase (double bpm, bool& inTime) const
{
    return captured.phrase (bpm, juce::Time::getMillisecondCounterHiRes(), inTime);
}

bool AppController::liveNote (const juce::String& channel, int key, int velocity, bool on)
{
    const auto target = channel.isNotEmpty() ? channel : liveChannelId;

    // Encaixar na escala (08/12): a nota vira a da escala mais perto (empate: a de baixo). A soltura vai para a nota
    // que soou, mesmo se a escala mudou no meio. O teclado MIDI físico também passa aqui com o encaixe ligado (12/12:
    // setLiveScaleSnap tira o alvo dele e o RecordEngine manda as notas pelo onDirectNote).
    // (25/12) duas teclas na mesma nota da escala: a nota soa uma vez, da primeira tecla até a última soltar
    auto heldByOther = [this] (int pressed, int note)
    { return std::any_of (snappedHeld.begin(), snappedHeld.end(), [=] (const auto& kv) { return kv.first != pressed && kv.second == note; }); };

    if (on && scaleSnap)
    {
        const auto& p = model.get();
        const int snapped = notetools::nearestInScale (juce::jlimit (0, 127, key), p.keyRoot, Project::scaleDegrees (p.scale));
        const bool sounding = heldByOther (key, snapped);
        snappedHeld[key] = snapped;

        if (sounding)
            return true;

        key = snapped;
    }
    else if (! on)
    {
        if (auto it = snappedHeld.find (key); it != snappedHeld.end())
        {
            const int pressed = key;
            key = it->second;
            snappedHeld.erase (it);

            if (heldByOther (pressed, key))
                return true;
        }
    }
    rememberLiveNote (key, velocity, on, juce::Time::getMillisecondCounterHiRes());

    // gravando: a nota entra no take com o tempo de agora (o teclado-piano e o live.note passam aqui)
    const bool recorded = recording != nullptr && recording->noteEvent (target, juce::jlimit (0, 127, key), velocity, on);
    auto* track = projector->trackFor (target);

    if (track == nullptr || headless)
        return recorded;

    const auto note = juce::jlimit (0, 127, key);
    track->injectLiveMidiMessage (on ? juce::MidiMessage::noteOn (1, note, (juce::uint8) juce::jlimit (1, 127, velocity))
                                     : juce::MidiMessage::noteOff (1, note),
                                  liveSource);
    return true;
}

//==============================================================================
// Gravação (entrega 3.5)
juce::File AppController::takeFolder() const
{
    return model.file != juce::File() ? model.projectFolder().getChildFile ("gravacoes")
                                      : dataFolder.getChildFile ("Gravacoes");
}

juce::Result AppController::beginRecording (const RecordEngine::Start& start)
{
    return recording->begin (model.get(), liveChannelId, takeFolder(), start);
}

juce::Result AppController::startRecordingNow()
{
    if (recording == nullptr)
        return juce::Result::fail ("Gravação indisponível aqui."_t);

    // R com a música tocando: vale desde a primeira amostra que chegar, até a volta do loop
    auto& transport = edit->getTransport();
    const double now = transport.getPosition().inSeconds();
    const double loopEnd = transport.looping.get() && ! songSelection().isEmpty() ? transportLoopRange().getEnd().inSeconds() : record::noLimit;
    const auto result = beginRecording ({ now, now, model.get().songMode && loopEnd > now ? loopEnd : record::noLimit,
                                          transportLoopRange().getStart().inSeconds(), true });
    applyTransportLoop();
    applyLowLatency();
    return result;
}

void AppController::cancelRecording()
{
    // cancelar o take: o arquivo é apagado, nada entra no projeto, e o transporte para
    if (recording == nullptr || ! recording->isRecording())
        return;

    recording->abort();
    recording->setMessage ("Take cancelado: o arquivo foi apagado."_t);
    stop();
    applyLowLatency();   // os efeitos que a baixa latência tirou da escuta voltam
}

void AppController::finishRecording()
{
    if (recording == nullptr || ! recording->isRecording())
        return;

    // O take vira um passo de desfazer ("Gravação"), como qualquer edição.
    const auto take = recording->finish (model.get());

    if (take.isObject())
        if (const auto result = registry.run ("record.commitTake", take); ! result.ok)
            recording->setMessage ("Não consegui guardar o take: "_t + result.error);

    applyTransportLoop();   // o loop que a gravação desligou volta
    applyLowLatency();      // e os efeitos que a baixa latência tirou da escuta
}

//==============================================================================
// Desempenho (entrega 3.5)
juce::var AppController::performance()
{
    const auto& s = performanceMonitor.snapshot();
    auto o = new juce::DynamicObject();
    o->setProperty ("cpu", std::round (s.cpu * 1000.0f) / 1000.0f);
    o->setProperty ("cpuPeak", std::round (s.cpuPeak * 1000.0f) / 1000.0f);
    o->setProperty ("xruns", s.xruns);
    o->setProperty ("secondsSinceXrun", s.secondsSinceXrun);
    o->setProperty ("overloaded", s.overloaded);

    if (auto* device = engine.getDeviceManager().deviceManager.getCurrentAudioDevice(); device != nullptr && ! headless)
    {
        o->setProperty ("sampleRate", device->getCurrentSampleRate());
        o->setProperty ("bufferSize", device->getCurrentBufferSizeSamples());
    }

    juce::Array<juce::var> frozen;

    for (auto& m : model.get().mixer)
    {
        if (! m.frozen)
            continue;

        auto f = new juce::DynamicObject();
        f->setProperty ("track", m.id);
        f->setProperty ("name", m.name);
        f->setProperty ("frozen", projector->isFrozen (m.id));   // false com headless = o motor ainda não renderizou ou recusou
        f->setProperty ("problem", projector->freezeProblems()[m.id]);
        frozen.add (juce::var (f));
    }

    o->setProperty ("frozen", frozen);
    return juce::var (o);
}

bool AppController::previewFile (const juce::File& file)
{
    if (headless || engine.getDeviceManager().deviceManager.getCurrentAudioDevice() == nullptr)
        return false;

    // .mid (12/12): as notas num timbre simples, no andamento do arquivo (sem andamento: o do projeto)
    if (midipreview::isMidiFile (file))
        return preview.play (midipreview::render (file, 48000.0, model.get().bpm), 48000.0);

    return preview.play (file, engine.getAudioFileFormatManager().readFormatManager);
}

//==============================================================================
// MIDI learn (bloco 4d, 23/10)

void AppController::learnMidi (const MidiLink& target)
{
    finishMidiControlGesture();
    midiLearnFor = target;
    midiLearning = true;
    midiLearnUntil = juce::Time::getMillisecondCounterHiRes() + 20000.0;
    midiNotice ("Mexa um knob ou fader do controlador para ligar a "_t + describeMidiTarget (target) + " (20 s).");
}

void AppController::cancelMidiLearn()
{
    if (midiLearning)
    {
        midiLearning = false;
        midiNotice ("O aprender do controlador parou."_t);
    }
}

void AppController::serviceMidiLearn()
{
    const double now = juce::Time::getMillisecondCounterHiRes();

    if (midiGestureOpen && (now > midiGestureUntil || now - midiGestureSince > 2000.0))
        finishMidiControlGesture();   // 400 ms parado, ou 2 s girando sem parar (um fader que oscila não segura o desfazer)

    if (midiLearning && now > midiLearnUntil)
    {
        midiLearning = false;
        midiNotice ("Nenhum knob do controlador mexeu em 20 s: o aprender parou. Confira a entrada em F10 (Áudio e MIDI)."_t);
    }
}

void AppController::finishMidiControlGesture()
{
    if (midiGestureOpen)
    {
        midiGestureOpen = false;
        registry.endGesture();
    }
}

juce::String AppController::describeMidiTarget (const MidiLink& t) const
{
    const auto& p = model.get();
    const auto* m = p.findMixer (t.track);
    const auto where = m != nullptr ? " (" + (m->isMaster() ? juce::String ("Master") : m->name) + ")" : juce::String();

    if (t.kind == "mixer")
        return (t.param == "pan" ? juce::String ("Pan") : juce::String ("Volume")) + where;

    if (t.kind == "macro")
    {
        const int index = t.param.getIntValue() - 1;
        static const Macro none;
        const auto& mac = m != nullptr && juce::isPositiveAndBelow (index, (int) m->macros.size()) ? m->macros[(size_t) index] : none;
        return macros::displayName (mac, juce::jmax (0, index)) + where;
    }

    if (const auto* ins = m != nullptr ? m->findInsert (t.insert) : nullptr)
        if (const auto* info = dsp::findEffect (ins->type.toStdString()))
            if (const int i = info->indexOf (t.param.toRawUTF8()); i >= 0)
                return juce::String::fromUTF8 (info->shortName) + " · "_t + juce::String::fromUTF8 (info->params[(size_t) i].name) + where;

    return t.param + where;
}

void AppController::handleMidiControl (int channel, int cc, int value)
{
    value = juce::jlimit (0, 127, value);

    if (midiLearning)
    {
        const auto target = midiLearnFor;
        midiLearning = false;

        auto* a = new juce::DynamicObject();
        a->setProperty ("channel", channel);
        a->setProperty ("cc", cc);
        a->setProperty ("kind", target.kind);
        a->setProperty ("track", target.track);

        if (target.insert.isNotEmpty())
            a->setProperty ("insert", target.insert);

        a->setProperty ("param", target.param);
        const auto result = run ("midi.map", juce::var (a));
        midiNotice (result.ok ? "CC "_t + juce::String (cc) + " (canal " + juce::String (channel) + ") ligado a " + describeMidiTarget (target) + "."
                              : result.error,
                    ! result.ok);
        return;
    }

    const MidiLink* found = nullptr;

    for (auto& l : model.get().midiMap)
        if (l.cc == cc && (l.channel == 0 || l.channel == channel))
        {
            found = &l;
            break;
        }

    if (found == nullptr)
        return;

    const auto target = *found;   // cópia: o comando muda o projeto
    const float v = (float) value / 127.0f;

    const double now = juce::Time::getMillisecondCounterHiRes();
    const juce::ScopedValueSetter<bool> mine (inMidiControl, true);   // o beforeAnything não fecha o próprio gesto

    if (midiGestureOpen && now - midiGestureSince > 2000.0)
        finishMidiControlGesture();   // girando sem parar: um passo a cada 2 s

    if (! midiGestureOpen)
    {
        registry.beginGesture ("Controlador MIDI"_t);   // a rajada inteira vira um passo de desfazer
        midiGestureOpen = true;
        midiGestureSince = now;
    }

    midiGestureUntil = now + 400.0;

    auto* a = new juce::DynamicObject();
    a->setProperty ("track", target.track);
    juce::String command;

    if (target.kind == "macro")
    {
        command = "mixer.setMacro";
        a->setProperty ("macro", target.param.getIntValue());
        a->setProperty ("value", v);
    }
    else if (target.kind == "mixer" && target.param == "volume")
    {
        command = "mixer.setVolume";
        juce::NormalisableRange<double> fader (-100.0, 6.0);   // a mesma curva do fader do mixer: o físico e o da tela juntos
        fader.setSkewForCentre (-12.0);
        a->setProperty ("db", std::round (fader.convertFrom0to1 (v) * 100.0) / 100.0);
    }
    else if (target.kind == "mixer")
    {
        command = "mixer.setPan";
        a->setProperty ("pan", juce::jlimit (-1.0, 1.0, (value - 64) / 63.0));   // 64 é o centro dos controladores
    }
    else if (target.kind == "insert")
    {
        const auto* m = model.get().findMixer (target.track);
        const auto* ins = m != nullptr ? m->findInsert (target.insert) : nullptr;
        const auto* info = ins != nullptr ? dsp::findEffect (ins->type.toStdString()) : nullptr;
        const int i = info != nullptr ? info->indexOf (target.param.toRawUTF8()) : -1;

        if (i < 0)
            return;

        command = "mixer.setInsertParam";
        a->setProperty ("insert", target.insert);
        a->setProperty ("param", target.param);
        a->setProperty ("value", automation::rangeOf (info->params[(size_t) i]).fromNormalised (v));
    }

    if (command.isNotEmpty())
        run (command, juce::var (a));
}

} // namespace whynot
