#pragma once

#include <JuceHeader.h>

#include <map>
#include <set>

#include "AutosavePolicy.h"
#include "KeyMap.h"
#include "SaveQueue.h"
#include "Session.h"
#include "../commands/CommandRegistry.h"
#include "../engine/BeatKey.h"
#include "../engine/PreviewPlayer.h"
#include "../engine/Projector.h"
#include "../record/MasterLog.h"
#include "../engine/SampleCache.h"
#include "../engine/StemSeparator.h"
#include "../perf/PerformanceMonitor.h"
#include "../plugins/PluginCatalog.h"
#include "../record/Capture.h"
#include "../record/RecordEngine.h"

#include <optional>
#include <utility>

namespace whynot
{

namespace te = tracktion;

namespace piano { class Prefetch; }
class AutomationRecording;
class IsolatedPluginInstance;

/** Dono de tudo que não é tela: motor, Edit ao vivo, modelo, comandos e arquivos.
    A interface e o modo headless conversam com o app só por aqui.
*/
class AppController : public AppServices,
                      private ProjectModel::Listener
{
public:
    /** dataFolder: onde ficam o catálogo de plugins e o registro de carga (padrão: %APPDATA%\\WHYNOT LAB). */
    explicit AppController (bool headless, const juce::File& dataFolder = {});
    ~AppController() override;

    te::Engine& getEngine() noexcept           { return engine; }
    te::Edit& getEdit() noexcept               { return *edit; }
    ProjectModel& getModel() noexcept          { return model; }
    CommandRegistry& getCommands() noexcept    { return registry; }
    Projector& getProjector() noexcept         { return *projector; }
    SampleCache& getSampleCache() noexcept     { return cache; }   // (3.5) o autoteste renderiza a referência do congelar

    // (Fase 4) a ponte da IA: o modo, e onde gravar o arquivo de controle
    bool isHeadless() const noexcept                { return headless; }
    const juce::File& getDataFolder() const noexcept   { return dataFolder; }

    /** Executa um comando e devolve o resultado (atalho para a UI). */
    CommandResult run (const juce::String& id, const juce::var& params = {})   { return registry.run (id, params); }

    /** Posição do transporte em passos do padrão atual (para o playhead). */
    double positionInSteps() const;
    /** (leva 46) A posição do último bloco de áudio, em segundos (sem o timer de 50 Hz do transporte); parado, a do
        transporte. Para a agulha, com fluid::HeardClock. */
    double audibleSeconds() const;
    /** A latência de saída da placa, em segundos: o bloco calculado agora só é ouvido depois disso. */
    double outputLatencySeconds() const;
    /** Segundos da música para passos, pelo mapa de tempo (o inverso de secondsAt, em passos). */
    double stepsAt (double seconds) const;
    /** Onde um tick cai, em segundos, pelo mapa de tempo do motor (com a curva de andamento, 08/12). */
    double secondsAt (int ticks) const;
    double bpmAt (double seconds) const;   // o andamento que o motor toca ali (com a curva de andamento) (28/12)

    juce::File getKitFolder() const;
    juce::File getDefaultProjectsFolder() const;

    // AppServices
    void play() override;
    void playFrom (int ticks) override;
    void stop() override;
    bool isPlaying() const override;
    void setPlayStart (int ticks) override;
    int playStart() const override              { return needleTicks; }
    void setPatternStart (int ticks) override;
    int patternStart() const override;
    juce::File recordingsFolder() const override   { return takeFolder(); }
    juce::Result renderRange (const Project&, int fromTicks, int toTicks, const juce::File&, double* startLead = nullptr) override;
    Project soloTrackProject (const Project&, const juce::String& mixerId, bool masterChain) const override;
    juce::File producerTag() const override;
    void setProducerTag (const juce::File&) override;

    /** Gravando com contagem: quantos tempos faltam para o take começar (0 = não está contando). */
    int countInBeatsLeft() const;
    juce::Result newProject() override;
    juce::Result openProject (const juce::File&) override;
    juce::Result saveProject (const juce::File&) override;   // espera gravar (o comando project.save)

    /** O Ctrl+S da tela (fluidez N3, 23/12): tira a foto do projeto, entrega a gravação à fila e volta na hora.
        O "Salvo" ou o erro chegam pelo notice; o asterisco só sai quando o arquivo foi gravado. */
    juce::Result saveProjectInBackground (const juce::File& = {});

    /** Abrir pela tela (fluidez N5, 24/12): ler o .wnl e procurar os samples sumidos vão para a fila do disco (depois
        de um Ctrl+S pendente), fora da tela; só a troca do projeto e os plugins rodam na tela, antes do `done`. Um pedido
        mais novo (outro abrir, novo, recuperar, fechar o app) passa na frente: este não troca e o `done` recebe falha. */
    void openProjectInBackground (const juce::File&, std::function<void (const juce::Result&)> done = {});
    /** Desiste do abrir em andamento (fechar o app, "Salvar como"): a volta não troca o projeto e mostra `reason`. */
    void cancelOpening (const juce::String& reason);
    void throwInNextOpenForTest() noexcept   { throwInNextRead = true; }
    /** Na fila só há a leitura de um abrir (nada de salvar): a espera do fechar diz "abrindo", não "salvando". */
    bool isOnlyOpening() const;

    /** Há salvamento, autosave ou leitura de projeto na fila do disco. */
    bool isSaving() const;

    /** Espera os salvamentos pendentes e aplica as voltas deles (fechar, abrir outro, "Salvar alterações?"). */
    void waitForSaves();

    /** Trocar de projeto (novo, abrir, recuperar) espera o salvar do anterior até este prazo; passado ele, não troca
        e devolve erro (disco travado pela ponte de IA não prende a tela para sempre). */
    int switchProjectWaitMs = 10000;

    /** Autoteste: segura a fila de salvar por `ms` (um disco lento de mentira). */
    void delaySavesForTest (int ms);

    /** Autoteste (25/12): uma marca de sessão neste app, que sem janela não tem (File() tira); e o que roda na thread que
        grava, entre a anotação do salvar e a gravação (vale para os salvares postos na fila depois). */
    Session* attachSessionForTest (const juce::File& markerFolder);
    std::function<void()> duringSaveForTest;
    juce::Result exportWav (const juce::File&, int loops, bool song) override;
    juce::String takeExportWarning() override   { return std::exchange (exportWarning, {}); }
    double fileDurationSeconds (const juce::File&) const override;

    juce::Array<juce::PluginDescription> knownPlugins() const override;
    juce::Array<juce::var> blockedPlugins() const override;
    juce::StringArray pluginFolders() const override;
    void setPluginFolders (const juce::StringArray&) override;
    juce::var scanPlugins (bool wait, int timeoutSeconds) override;
    bool unblockPlugin (const juce::String& file) override;
    bool isPluginIsolated (const juce::String& file) const override;
    void setPluginIsolated (const juce::String& file, bool) override;
    juce::AudioPluginInstance* channelPlugin (const juce::String& channel) override;
    juce::AudioPluginInstance* insertPluginInstance (const juce::String& track, const juce::String& insert) override;
    bool showChannelPluginEditor (const juce::String& channel) override;
    void pluginStateTouched() override;
    void captureLivePluginStates() override   { capturePluginStates(); }
    bool showInsertEditor (const juce::String& track, const juce::String& insert) override;

    // AppServices: acabamento (3.4)
    void togglePause() override;
    juce::Result exportMp3 (const juce::File&, int loops, bool song, int bitrateKbps, bool vbr) override;
    juce::Result exportFlac (const juce::File&, int loops, bool song, double sampleRate, int bitDepth) override;
    juce::Result exportOgg (const juce::File&, int loops, bool song, double sampleRate, int quality) override;
    juce::var exportStems (const juce::File& folder, int loops, bool song, const juce::StringArray& tracks, bool masterChain = false) override;
    juce::Result startBackgroundExport (const BackgroundExport&) override;
    juce::var backgroundExportStatus() const override;
    void cancelBackgroundExport() override;
    bool isExportingInBackground() const;
    bool isRenderingRange() const;
    juce::Result backgroundRenderBusy() const;   // falha com o motivo se a exportação ou o consolidar de fundo está rodando

    // Fluidez (23/12): o trabalho pesado dos comandos fora da thread da tela (ver AppServices)
    bool inBackground (std::function<juce::var (const std::function<bool()>& stop)> work, std::function<void (const juce::var&)> done) override;
    bool onScreenSoon (std::function<void()> done) override;
    bool renderRangeInBackground (const Project&, int fromTicks, int toTicks, const juce::File&, const juce::String& what,
                                  std::function<void (const juce::Result&, double startLead)> done) override;
    void cancelBackgroundWork() override;
    CommandRegistry* commandRegistry() override   { return &registry; }
    juce::Result saveNewVersion() override;
    juce::File autosaveNow() override;
    juce::var audioDeviceInfo() const override;
    juce::Result setAudioDevice (const juce::String& type, const juce::String& device, double rate, int buffer) override;
    juce::Array<juce::var> midiInputs() const override;
    bool setMidiInputEnabled (const juce::String& nameOrId, bool) override;
    void setLiveChannel (const juce::String&) override;
    juce::String liveChannel() const override   { return liveChannelId; }
    bool liveNote (const juce::String& channel, int key, int velocity, bool on) override;
    void setLiveScaleSnap (bool on) override;
    bool liveScaleSnap() const override        { return scaleSnap; }
    StepRecord stepRecord() const override                 { return stepRec; }
    void setStepRecord (const StepRecord& s) override      { stepRec = s; stepHeld.clear(); }
    std::vector<Note> capturedPhrase (double bpm, bool& inTime) const override;
    void clearCapture() override                { captured.clear(); }
    /** Capture MIDI: guarda uma nota tocada ao vivo (o teclado-piano, o live.note e o controlador). */
    void rememberLiveNote (int key, int velocity, bool on, double ms);

    /** O acorde das teclas apertadas agora (teclado do computador, live.note e controlador MIDI), para o visor
        do transporte; "" com menos de três notas (10/12). */
    juce::String liveChordName() const;
    /** As teclas apertadas agora no canal ao vivo (teclado-piano, teclado MIDI, live.note): o piano roll acende. */
    const std::set<int>& liveKeys() const noexcept   { return liveHeld; }

    void stepRecordNote (int key, int velocity, bool on);   // gravação passo a passo: põe a nota e anda o cursor
    KeyMap* keyMap() override                   { return &keys; }
    void shortcutsChanged() override;

    // AppServices: comparação A/B da mixagem
    void setAudition (bool bypassInserts, float trimDb) override;
    void setInsertSolo (const juce::String& mixerId, const juce::String& insertId) override;
    juce::String soloedInsert() const override   { return soloInsertId; }
    bool isAuditioning() const override         { return auditionOn; }
    float renderLoudness (const Project&, bool song, bool bypassInserts, float trimDb) override;
    bool renderMix (const Project&, bool song, juce::AudioBuffer<float>& out, double& sampleRate) override;

    // AppServices: gravação (3.5). Com o REC ligado, o play grava e o stop guarda o take.
    RecordEngine* recorder() override           { return recording.get(); }
    record::MasterLog* masterLog() override     { return &masterLogger; }
    juce::Result startRecordingNow() override;
    void finishRecording() override;
    void cancelRecording() override;
    void refreshMonitoring() override   { syncMonitoring(); }

    /** Takes que uma queda do app deixou sem fechar em gravacoes/, já consertados ao abrir o projeto (e, na
        partida, os da pasta Gravacoes dos dados do app, onde grava o projeto que nunca foi salvo).
        Quem oferece ao usuário (a tela) lê e esvazia. Abrir outro projeto soma, não apaga os que faltam oferecer. */
    std::vector<record::InputRecorder::RecoveredTake> recoveredTakes;

    using RecoveredTake = record::InputRecorder::RecoveredTake;

    /** O texto da caixa que oferece o take recuperado ("Pôr na playlist" ou "Deixar na pasta"). */
    juce::String recoveredTakeQuestion (const RecoveredTake&) const;

    /** "Pôr na playlist": o take vira um canal de áudio e um bloco, pelo mesmo comando da gravação normal
        (record.commitTake; um passo de desfazer, "Gravação"). Cai onde o marcador diz que o take começava a valer
        (recordFromSeconds, sem a compensação de latência: a posição é aproximada) e sai pela trilha do mixer que
        tem o nome do marcador, se ela ainda existe (senão, pelo master). */
    CommandResult placeRecoveredTake (const RecoveredTake&);

    /** O que a barra de status diz depois: o take foi para a playlist, ou ficou na pasta (e onde). */
    juce::String recoveredTakePlacedText (const RecoveredTake&) const;
    juce::String recoveredTakeLeftText (const RecoveredTake&) const;

    //--------------------------------------------------------------------------
    // Avisos do .wnl (avisos-tela, 16/11): o que o wnl::LoadReport e o wnl::SaveReport têm para contar.
    struct ProjectNotice
    {
        juce::String text;
        bool warning = false;   // true: pílula de aviso (fica até fechar); false: orientação neutra (também fica)
    };

    /** Os avisos do último abrir e do último salvar: projeto de uma versão mais nova, caminhos de sample
        recusados, arquivos que não foram para samples/. A tela lê e esvazia (um por vez, no pé). */
    std::vector<ProjectNotice> takeProjectNotices()   { return std::exchange (projectNotices, {}); }

    /** O projeto aberto veio de uma versão mais nova e salvar em `target` (File() = o arquivo atual) grava por
        cima dele: o texto da pergunta que a tela faz antes. Vazio = pode salvar sem perguntar. Depois do
        primeiro salvar por cima o arquivo já é desta versão, e a pergunta não volta. */
    juce::String newerAppSaveQuestion (const juce::File& target = {}) const;

    // AppServices: desempenho (3.5)
    juce::var performance() override;
    void resetXruns() override                  { performanceMonitor.resetXruns(); }

    // AppServices: tom do beat (21/10, noite). Todo beat que entra no projeto é analisado sozinho, em segundo plano.
    BeatKeyAnalyzer* beatKey() override         { return beatKeys.get(); }

    // AppServices: o BPM e o tom dos sons do navegador (bloco 4b, 23/10), com o cache em sons-analise.json
    SoundInfoCache* soundInfo() override        { return soundInfos.get(); }
    juce::Array<juce::File> soundFolders() const override;

    // AppServices: separação de stems por IA (06/12). Quando acaba, os stems entram na playlist (placeStems).
    StemSeparator* stems() override             { return stemSeparator.get(); }
    /** Os 4 WAVs na playlist, em raias novas: embaixo do bloco que pediu (no mesmo lugar, e o bloco fica mudo), ou na
        agulha, no fim da playlist. Um passo de desfazer. */
    CommandResult placeStems (const StemSeparator::Status&);
    /** Espera a separação (até timeoutMs) e entrega o resultado agora, sem a fila de mensagens: o autoteste usa. */
    void finishStems (int timeoutMs);
    /** Uma separação ou o download do modelo acabou (thread de mensagem), com o resultado de pôr na playlist. */
    std::function<void (const StemSeparator::Status&, const CommandResult& placed)> onStems;

    // AppServices: MIDI learn (bloco 4d, 23/10). O próximo CC liga ao alvo; aprender de novo troca o alvo; 20 s sem
    // CC cancela. Os links ficam no projeto (Project::midiMap).
    void learnMidi (const MidiLink& target) override;
    void cancelMidiLearn() override;
    bool isLearningMidi() const override               { return midiLearning; }
    const MidiLink& midiLearnTarget() const noexcept   { return midiLearnFor; }

    /** Um CC do controlador (thread de mensagem; o autoteste chama direto): aprendendo, liga; senão, move o alvo ligado
        a ele. Uma rajada de CCs vira um passo de desfazer, fechado 400 ms depois do último. */
    void handleMidiControl (int channel, int cc, int value);
    void finishMidiControlGesture();

    /** O alvo em palavras: "EQ · Ganho agudo (Rack)", "Volume (Kick)", "Brilho (Rack)". */
    juce::String describeMidiTarget (const MidiLink&) const;

    // AppServices: gravar automação (26/10). Com o modo ligado, mexer num controle no play do SONG escreve a curva.
    bool canRecordAutomation() const override   { return automationRecording != nullptr; }
    void setAutomationRecording (bool on) override;
    bool isAutomationRecording() const override;
    juce::Array<juce::var> capturedAutomation() const override;
    void clearCapturedAutomation() override;
    void rememberCapturedPluginBases() override;
    void forgetCapturedPluginBases() override;
    AutomationRecording* automationRecorder() noexcept   { return automationRecording.get(); }

    /** Um aviso para o pé da janela: o MIDI learn (aprendendo, ligado, parado), a automação criada pelo botão direito. */
    std::function<void (const juce::String& text, bool isError)> onNotice;
    void notice (const juce::String& text, bool isError = false) override   { if (onNotice) onNotice (text, isError); }

    /** (26/12) Um VST3 vai abrir na thread da tela, dentro do sync do projeto, e a tela fica parada até ele abrir: quem
        tem janela mostra o texto antes (pluginOpeningText). Texto vazio = acabaram as aberturas deste sync (esconder).
        Só no sync do app com janela: o render, a exportação e o plugin isolado não passam por aqui. */
    std::function<void (const juce::String& text)> onPluginOpening;

    /** "Abrindo Nome (2 de 5)"; sem total (0) ou com a contagem passando dele, só "Abrindo Nome". */
    static juce::String pluginOpeningText (const juce::String& name, int index, int total);

    /** Quem quer saber do fim de um trabalho de fundo (a playlist seleciona o bloco consolidado, o rack o canal
        fatiado). Thread da tela. Quem se inscreve leva um SafePointer: a inscrição fica, o componente morto é pulado. */
    using BackgroundListener = std::function<void (const juce::String& command, const juce::var& value)>;
    void addBackgroundListener (BackgroundListener f)   { backgroundListeners.push_back (std::move (f)); }
    void backgroundDone (const juce::String& command, const juce::var& value) override
    {
        for (auto& f : std::vector<BackgroundListener> (backgroundListeners))
            f (command, value);
    }
    std::vector<BackgroundListener> backgroundListeners;

    /** Uma análise de beat terminou (thread de mensagem): a tela mostra o aviso e as dicas do piano roll. */
    std::function<void (const juce::File&)> onBeatKey;

    /** Espera as análises de beat na fila (até timeoutMs) e entrega os avisos agora: a captura de tela usa. */
    void finishBeatAnalysis (int timeoutMs);
    // AppServices: tela Projetos (pedidos de 21/10, item 3.3)
    library::ProjectLibrary* library() override   { return projectLibrary.get(); }

    /** Medidor de CPU e de falhas de buffer, para a tela (atualizado a cada 100 ms com janela). */
    const perf::Snapshot& performanceSnapshot() const noexcept   { return performanceMonitor.snapshot(); }

    //--------------------------------------------------------------------------
    // Acabamento, para a interface
    KeyMap& getKeyMap() noexcept                { return keys; }
    std::function<void()> onShortcutsChanged;

    /** Autosave que uma sessão anterior deixou ao cair (autosave == File() = nada). Lê e limpa. */
    Session::Recovery takeRecovery()            { return session != nullptr ? session->takeRecovery() : Session::Recovery(); }

    /** Abre um autosave como o projeto atual: salvar volta para o .wnl de onde ele veio. */
    juce::Result recoverProject (const Session::Recovery&);

    /** Menu Arquivo → "Abrir um autosave": abre um autosave escolhido à mão. Se ele veio da pasta autosave/
        de um projeto, salvar volta para esse projeto; senão, o projeto fica sem arquivo (Salvar pergunta onde). */
    juce::Result openAutosave (const juce::File& autosave);

    /** Onde o "Abrir um autosave" começa: a pasta autosave/ do projeto aberto, ou a da pasta de dados. */
    juce::File autosaveBrowseFolder() const;

    /** Prévia de um arquivo de áudio do navegador (até 30 s, por cima da música). */
    bool previewFile (const juce::File&);
    /** A prévia com o áudio já decodificado (o navegador decodifica fora da tela, 24/12). false sem placa ou sem janela. */
    bool previewBuffer (juce::AudioBuffer<float>&& audio, double sampleRate)
    {
        if (headless || engine.getDeviceManager().deviceManager.getCurrentAudioDevice() == nullptr)
            return false;

        return preview.play (std::move (audio), sampleRate);
    }
    void stopPreview()                          { preview.stop(); }
    bool isPreviewing() const noexcept          { return ! headless && preview.isPlaying(); }

    /** O nome que o projeto mostra (o do arquivo, se ainda se chama "Sem título"). */
    juce::String projectTitle() const;

    /** Trilhas de mixer que viram stem quando nenhuma é escolhida: as que recebem som e não estão mudas. */
    juce::StringArray defaultStemTracks() const;

    static constexpr int autosaveMinutes = 2;
    static constexpr int autosavesToKeep = 10;
    static constexpr int autosaveRetrySeconds = 3;   // gesto, gravação ou export na hora do autosave: tenta de novo em 3 s
    static constexpr int autosaveMaxDeferrals = 10;  // ...até 10 vezes; depois, salva assim que o gesto fechar

    /** O autosave periódico, um passo a cada 100 ms (o Housekeeping chama; o autoteste chama direto).
        Vencidos os 2 minutos, espera o gesto, a gravação e o export acabarem (autosave::Schedule) e lê só o
        estado dos plugins que podem ter mudado. Devolve o arquivo gravado, ou File() se não gravou agora.
        O project.autosave (autosaveNow) não passa por aqui: grava na hora e lê todos os plugins. */
    juce::File serviceAutosave (bool background = false);   // background: o timer; o disco vai para a fila
    void makeAutosaveDue() noexcept             { autosaveSchedule.makeDue(); }
    int autosaveDeferrals() const noexcept      { return autosaveSchedule.deferrals; }
    bool autosaveSeesPlaying = false;           // autoteste: sem placa, o transporte do Tracktion não toca de verdade

    //--------------------------------------------------------------------------
    // Plugins, para a interface
    PluginCatalog& getPluginCatalog() noexcept   { return *catalog; }
    juce::StringArray defaultPluginFolders() const   { return PluginCatalog::defaultFolders(); }
    bool isScanning() const noexcept            { return scanThread != nullptr; }

    /** Grava no modelo o estado atual dos plugins vivos (sem passo de desfazer). true se algo mudou.
        Só marca o projeto como alterado se houve chance de edição (janela de plugin aberta desde o
        último salvar, ou parâmetro mudado por comando): alguns plugins devolvem bytes diferentes
        para o mesmo som, e comparar o estado sozinho acusaria alteração à toa. */
    bool capturePluginStates()   { return capturePluginStates (false); }
    /** (24/12) A janela de um plugin fechou: pode ter havido ajuste nela depois do último salvar (que zera o
        pluginsTouched). Lê os plugins e marca o asterisco se o estado mudou. */
    void pluginWindowClosed();

    //--------------------------------------------------------------------------
    // Suspeitos de uma queda fora do carregamento (o carregando-plugin.txt só cobre o createPluginInstance).
    // A sessão anota em sessoes/suspeitos-<pid>.txt as janelas de plugin abertas agora e os últimos plugins
    // adicionados; fechar direito apaga. Na abertura seguinte, a anotação de um processo que não é mais a
    // WHYNOT vira aviso (takeStartupWarning) e a oferta de bloquear (takeCrashNotice). Nada é bloqueado sozinho.
    struct CrashNotice
    {
        juce::String question;      // o texto da caixa que oferece bloquear
        juce::String file, name;    // o suspeito (file vazio = ninguém a oferecer)
        bool offerIsolate = false;  // (25/12) Windows: a caixa também oferece "Rodar isolado"
    };

    /** A queda da sessão anterior: a frase do registro e, se houver, o suspeito a bloquear. Lê e limpa. */
    CrashNotice takeCrashNotice()               { return std::exchange (crashNotice, {}); }

    /** O usuário aceitou bloquear o suspeito: vai para Bloqueados. Devolve o texto para a barra de status. */
    juce::String blockSuspect (const CrashNotice&);

    /** (25/12) O usuário escolheu rodar o suspeito isolado (Windows). Devolve o texto para a barra de status. */
    juce::String isolateSuspect (const CrashNotice&);

    /** Liga a anotação dos suspeitos. Com janela já nasce ligada; sem janela (IA, autoteste) fica desligada,
        porque um processo sem janela morto de propósito pareceria queda. O autoteste liga para verificar. */
    void setCrashSuspectTracking (bool on);

    /** Confere quais janelas de plugin continuam abertas e atualiza a anotação (o Housekeeping chama a cada 1 s). */
    void refreshPluginWindowMarker();

    /** As janelas de plugin anotadas como abertas agora (nomes), para o autoteste. */
    juce::StringArray openPluginWindowNames() const;
    juce::File crashSuspectsFile() const;

    /** Aviso para mostrar ao abrir (ex.: plugin que derrubou o app na última vez). Lê e limpa. */
    juce::String takeStartupWarning()   { return std::exchange (startupWarning, {}); }

    /** A interface registra aqui como abrir a janela de um plugin. */
    void setPluginWindowFactory (std::function<std::unique_ptr<juce::Component> (te::Plugin&)>);

    std::function<void()> onPluginsChanged;                                     // scan terminou, bloqueou, desbloqueou

    /** Um plugin isolado caiu ou travou (thread de mensagem): o texto e a ação "Recarregar". */
    std::function<void (const juce::String& text, std::function<void()> reload)> onPluginFailure;
    std::function<void (const juce::String& text, double progress)> onScanProgress;   // progress < 0 = parado

    /** Toca uma nota no canal agora (prévia ao desenhar no piano roll). */
    void previewNote (const juce::String& channel, int key, int velocity);
    void togglePanel (const juce::String& panel) override   { if (onTogglePanel) onTogglePanel (panel); }

    std::function<void (const juce::String&)> onTogglePanel;

    /** A seleção de tempo da playlist (estado da tela, não vai para o .wnl): a janela Exportar oferece o trecho. */
    void setTimeSelection (juce::Range<int> r) override;
    juce::Range<int> getTimeSelection() const noexcept override     { return timeSelection; }

    /** Autoteste: a remontagem do motor que o gesto deixou para depois (até 30 ms), agora; true se havia. */
    bool flushDeferredSyncForTest()
    {
        const bool had = syncPending;
        if (had) syncProjector();
        return had;
    }

private:
    void isolatedPluginFailed (IsolatedPluginInstance&);
    struct ScanThread;
    struct Housekeeping;
    class ExportRunner;
    struct DeferredSync;

    void projectChanged (const ProjectModel&) override;
    void projectChangedMasked (const ProjectModel& m, change::Mask what) override   { pendingSync |= change::normalised (what); projectChanged (m); }
    void syncProjector();
    void installPluginLoader();
    void recoverFromPluginCrash();
    void collectCrashSuspects();
    struct CrashModule
    {
        juce::File file;      // o binário, com a letra do disco (vazio: o caminho não deu para ler, como \Device\Mup)
        juce::String name;    // só o nome do arquivo ("Plugin.vst3"); vazio = ninguém
    };
    CrashModule crashModuleFromReport() const;
    void writeCrashSuspects();
    void notePluginWindowOpening (te::Plugin&);
    void noteInsertedPlugins();
    bool capturePluginStates (bool onlyDirty);
    juce::File writeAutosave (bool pluginsChanged, bool background = false);
    juce::Result queueSave (const juce::File& requested, bool background);
    void finishSave (const juce::File& target, const Project& before, const Project& saved, const wnl::SaveReport&, bool untouched);
    bool autosaveFailWarned = false;
    void offerRecoveredTakes (int howMany);
    void collectOrphanTakes (const juce::File& folder);
    void addProjectNotice (const juce::String& text, bool warning);
    juce::StringArray pluginsNotOpened() const;   // (31/12) VST3 do projeto que não abriram, canais e inserts
    void finishScan (const PluginCatalog::ScanReport&);
    juce::var describeReport (const PluginCatalog::ScanReport&) const;
    juce::File loadingMarker() const   { return dataFolder.getChildFile ("carregando-plugin.txt"); }
    juce::File autosaveFolder() const;
    void routeLiveInputs();
    void stopAudition();
    juce::Result beginRecording (const RecordEngine::Start&);
    juce::File takeFolder() const;

    // Gravar voz (21/10): de onde o play começa (a agulha, a seleção de tempo), a contagem e o loop.
    juce::Range<int> songSelection() const;     // a seleção de tempo, só no modo SONG (vazia no PAT)
    te::TimeRange transportLoopRange() const;   // a seleção no SONG; sem ela, o padrão (PAT) ou a música inteira
    record::StartPlan startPlan (int countInBars, bool forTake = false) const;   // forTake: gravando (no PAT, do começo)
    void applyTransportLoop (bool starting = false);
    void serviceTransport();

    // Monitoração pelo app e baixa latência ao gravar (gravar voz, fatia 2).
    void syncMonitoring();
    void applyLowLatency();

    juce::File dataFolder;
    std::unique_ptr<PluginCatalog> catalog;
    te::Engine engine;
    SampleCache cache;
    ProjectModel model;
    std::map<juce::String, int> savesQueuedTo;   // (25/12) salvamentos na fila por arquivo: a checagem na hora não sonda esses
    std::unique_ptr<SaveQueue> saveQueue = std::make_unique<SaveQueue> (model);   // salvar e autosave fora da tela (23/12)

    // abrir fora da tela (N5): o que a leitura deixa pronto para a troca na tela, e o número do pedido mais novo
    juce::String openCancelReason;   // o motivo do cancelOpening, para a volta do abrir mostrar
    bool throwInNextRead = false;     // autoteste: a próxima leitura lança
    // (26/12) o aviso "Abrindo Nome (2 de 5)": a profundidade dos syncs com aviso, a contagem e se algo apareceu
    struct OpeningScope;
    int openingDepth = 0, openingIndex = 0, openingTotal = 0;
    bool openingShown = false, openingDone = false;
    int pluginsToOpen() const;
    void endPluginOpening();

    int readsOutstanding = 0;         // leituras de abrir na fila, ainda sem volta (o autosave de rotina espera)
    std::set<std::string> restlessPlugins;   // plugins cujo estado muda sozinho (LFO, hora): a volta do abrir não conta
    bool skipRestlessPlugins = false;
    void findRestlessPlugins();
    struct OpenedFile { juce::Result result = juce::Result::ok(); Project loaded; wnl::LoadReport report; };
    juce::Result applyOpenedProject (const juce::File&, OpenedFile&);
    std::uint64_t openRequest = 0;
    record::MasterLog masterLogger;   // antes do edit e do projector: vive mais que o plugin que escreve nele
    std::unique_ptr<te::Edit> edit;
    std::unique_ptr<Projector> projector;
    CommandRegistry registry;
    bool auditionOn = false;
    std::vector<MixerTrack> auditionMixer;   // o mixer quando a comparação ligou: mudou, ela desliga
    const bool headless;

    std::unique_ptr<ScanThread> scanThread;
    int scanTimeoutMs = 30000;
    bool pluginsTouched = false;   // janela de plugin aberta ou parâmetro mudado desde o último salvar
    juce::String startupWarning;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    KeyMap keys;
    std::unique_ptr<Session> session;               // só com janela: o autoteste não deixa marcas
    PreviewPlayer preview;
    std::unique_ptr<Housekeeping> housekeeping;     // prévia, entradas MIDI e autosave
    int editsSinceAutosave = 0;
    bool autosaveQueued = false;   // um autosave na fila do disco (o timer não empilha outro)
    autosave::Schedule autosaveSchedule { autosaveMinutes * 60 * 10, autosaveRetrySeconds * 10, autosaveMaxDeferrals };
    autosave::DirtyPlugins dirtyPlugins;            // os VST3 cujo estado pode ter mudado desde a última leitura
    autosave::SuspectLog suspects;                  // janelas de plugin abertas e últimos plugins adicionados (desta sessão)
    juce::String openingWindowFile;                 // o plugin cuja janela está sendo criada agora (não sai da anotação)
    juce::StringArray knownPluginFiles;             // os plugins que o projeto já tinha: o que aparecer a mais foi adicionado
    bool pluginBaselinePending = true;              // projeto trocado: a próxima mudança só refaz a lista acima
    bool trackSuspects = false, wroteSuspects = false;
    CrashNotice crashNotice;
    std::vector<ProjectNotice> projectNotices;      // (avisos-tela) do abrir e do salvar, até a tela ler
    juce::StringArray newerAppFeatures;             // o projeto aberto declara recursos que este app não conhece...
    juce::File newerAppFile;                        // ...e este é o arquivo dele, ainda não salvo por cima
    juce::String liveChannelId;
    bool scaleSnap = false;              // encaixar na escala ao tocar (08/12)
    std::map<int, int> snappedHeld;      // tecla apertada → nota que soou (a soltura vai para a mesma, mesmo se a escala mudar)
    StepRecord stepRec;
    std::set<int> liveHeld;   // as teclas apertadas agora, de qualquer entrada ao vivo (nome do acorde)
    std::set<int> stepHeld;   // teclas apertadas agora (passo a passo): enquanto houver uma, a próxima entra no mesmo passo (acorde)
    juce::String soloInsertTrack, soloInsertId;   // solo de um insert (10/12), fora do modelo
    int stepChordAt = 0;
    te::EditItemID liveTrack;
    int liveInputCount = -1;
    const te::MPESourceID liveSource = te::createUniqueMPESourceID();

    std::unique_ptr<RecordEngine> recording;        // gravação (3.5); sai antes do Edit
    capture::Buffer captured;                       // Capture MIDI (bloco 3): as últimas notas tocadas ao vivo
    perf::PerformanceMonitor performanceMonitor;    // desempenho (3.5)
    juce::String exportWarning;   // (31/12) o aviso do último export direto, para o comando devolver
    std::unique_ptr<ExportRunner> exportRunner;     // exportação em segundo plano; sai primeiro no destrutor
    // Fluidez (23/12): a análise do beat e o render do consolidar, fora da tela. A geração muda ao abrir ou criar projeto e
    // no cancelar: o que terminou de uma geração velha não entra no projeto.
    class BackgroundWork;
    std::unique_ptr<BackgroundWork> backgroundWork;
    std::unique_ptr<ExportRunner> rangeRunner;
    juce::File rangeTarget;   // o WAV que o rangeRunner grava (apagado se o app fechar no meio)
    std::atomic<int> backgroundGeneration { 0 };
    /** `dropped` roda (em vez de `deliver`) quando o resultado não entra: o app fechou, o projeto trocou ou cancelaram. */
    void deliverBackground (int generation, std::function<void()> deliver, std::function<void()> dropped = {});
    std::unique_ptr<DeferredSync> deferredSync;     // remontagem do motor agrupada durante um arraste
    std::unique_ptr<library::ProjectLibrary> projectLibrary;   // tela Projetos: prévias e deck; sai primeiro no destrutor
    std::unique_ptr<piano::Prefetch> pianoPrefetch; // carga do WHYNOT Piano ao abrir (só com janela)
    std::unique_ptr<AutomationRecording> automationRecording;   // (26/10) gravar automação; sai antes do motor
    bool syncPending = false;
    change::Mask pendingSync = 0;   // o que mudou desde o último sync do motor (somado no gesto); 0 = tudo
    juce::Range<int> timeSelection;
    int needleTicks = 0;                            // a agulha: o play do modo SONG começa aqui e o stop volta para cá
    int patternStartTicks = 0;                      // (29/10) o começo do play no PAT, dentro do padrão patternStartFor
    juce::String patternStartFor;
    std::optional<double> loopHoldUntil;            // a contagem começou antes do loop: ele liga quando a agulha chegar aqui (s)

    void requestBeatKeys();
    std::unique_ptr<BeatKeyAnalyzer> beatKeys;      // tom do beat (21/10, noite): a thread de análise
    std::unique_ptr<SoundInfoCache> soundInfos;     // BPM e tom do navegador de sons (bloco 4b, 23/10)
    std::unique_ptr<StemSeparator> stemSeparator;   // separação de stems por IA (06/12): a thread e o modelo
    void deliverStems (const StemSeparator::Status&);

    // MIDI learn (bloco 4d): o alvo armado e o gesto aberto pelos CCs (fechado no Housekeeping)
    void serviceMidiLearn();
    void midiNotice (const juce::String& text, bool isError = false)   { if (onNotice) onNotice (text, isError); }
    bool midiLearning = false, midiGestureOpen = false, inMidiControl = false;
    MidiLink midiLearnFor;
    double midiLearnUntil = 0.0, midiGestureUntil = 0.0, midiGestureSince = 0.0;
    juce::StringArray requestedBeats;               // arquivos já pedidos (o audio.detectKey pede de novo se o arquivo mudar)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AppController)
};

} // namespace whynot
