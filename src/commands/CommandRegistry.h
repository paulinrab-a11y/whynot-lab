#pragma once

#include "../model/ProjectModel.h"
#include "../model/WnlFormat.h"
#include "ChangeScope.h"
#include "Params.h"

#include <atomic>
#include <functional>
#include <map>
#include <optional>
#include <vector>

namespace whynot
{

class KeyMap;
class RecordEngine;
class BeatKeyAnalyzer;
class SoundInfoCache;
class StemSeparator;
class CommandRegistry;
namespace library { class ProjectLibrary; }
namespace record { class MasterLog; }

struct CommandResult
{
    bool ok = true;
    juce::String error;
    juce::var value;

    static CommandResult success (juce::var v = {})       { return { true, {}, std::move (v) }; }
    static CommandResult fail (const juce::String& why)   { return { false, why, {} }; }
};

/** O que os comandos precisam além do modelo: transporte, arquivos, render, telas.
    A AppController implementa; nos testes headless, a versão sem janela.
*/
struct AppServices
{
    virtual ~AppServices() = default;

    virtual void play() = 0;
    /** Toca a partir de um tick da linha do tempo (a ferramenta Tocar da playlist). */
    virtual void playFrom (int /*ticks*/)   { play(); }
    virtual void stop() = 0;
    virtual bool isPlaying() const = 0;
    virtual void togglePause()   { if (isPlaying()) stop(); else play(); }   // Ctrl+Espaço: para sem voltar ao início

    // A agulha (gravar voz, 21/10): no modo SONG o play e a gravação começam dela, e o stop volta para ela.
    virtual void setPlayStart (int /*ticks*/) {}
    virtual int playStart() const   { return 0; }
    // O começo do play no PAT (29/10): de onde o padrão atual toca, em ticks dentro dele; o stop volta para lá. Vale
    // para o padrão em que foi marcado (trocar de padrão volta ao começo). Estado do transporte, fora do projeto.
    virtual void setPatternStart (int /*ticks*/) {}
    virtual int patternStart() const   { return 0; }
    // A seleção de tempo da playlist (playlist fatia 6, 27/10 noite: o trecho e o laço entre dois marcadores). Estado da tela.
    virtual void setTimeSelection (juce::Range<int>) {}
    virtual juce::Range<int> getTimeSelection() const   { return {}; }

    // Gravar voz, fatia 4: onde as gravações e os WAVs feitos a partir delas ficam, e o render de um trecho
    // de um projeto montado só para isso (consolidar: os blocos escolhidos, sem o mixer).
    virtual juce::File recordingsFolder() const   { return {}; }
    // (26/12) o trecho em ticks: o render converte pela curva de andamento dele. startLead recebe quanto o render começou
    // antes do primeiro tick (a amostra de antes), para o corte do bloco
    virtual juce::Result renderRange (const Project&, int /*fromTicks*/, int /*toTicks*/, const juce::File&, double* /*startLead*/ = nullptr)
    {
        return juce::Result::fail ("Render indisponível aqui."_t);
    }

    /** Renderizar no lugar (bloco 2, 23/10): o projeto como ele soa só pela saída de uma trilha do mixer, a mesma
        conta dos stems (a trilha em solo, quem dispara o sidechain dela continua processando, os buses dos envios
        dela mudos). Sem a cadeia do master quando masterChain é false. */
    virtual Project soloTrackProject (const Project& p, const juce::String& /*mixerId*/, bool /*masterChain*/) const   { return p; }

    /** A tag do produtor (exportar para vender, bloco 2): o áudio que entra no MP3 de divulgação. Preferência do
        usuário, fora do projeto; File() = sem tag. */
    virtual juce::File producerTag() const   { return {}; }
    virtual void setProducerTag (const juce::File&) {}

    virtual juce::Result newProject() = 0;
    virtual juce::Result openProject (const juce::File&) = 0;
    virtual juce::Result saveProject (const juce::File&) = 0;   // File() = salvar no arquivo atual
    virtual juce::Result exportWav (const juce::File&, int loops, bool song) = 0;   // song = playlist; senão o padrão atual
    virtual juce::String takeExportWarning()   { return {}; }   // (31/12) o aviso do último export direto (o WAV clipou); vazio = nada

    virtual void togglePanel (const juce::String& /*panel*/) {}

    /** Duração de um arquivo de áudio, para o tamanho padrão de um clipe na playlist. */
    virtual double fileDurationSeconds (const juce::File&) const   { return 0.0; }

    //--------------------------------------------------------------------------
    // Plugins (entrega 3.3). Os padrões servem para um app sem hospedagem de plugins.
    virtual juce::Array<juce::PluginDescription> knownPlugins() const       { return {}; }
    virtual juce::Array<juce::var> blockedPlugins() const                   { return {}; }   // { file, name, reason, when }
    virtual juce::StringArray pluginFolders() const                         { return {}; }
    virtual void setPluginFolders (const juce::StringArray&)                {}
    virtual juce::var scanPlugins (bool /*wait*/, int /*timeoutSeconds*/)   { return {}; }   // relatório; "error" = falhou
    virtual bool unblockPlugin (const juce::String& /*file*/)               { return false; }
    virtual bool isPluginIsolated (const juce::String& /*file*/) const      { return false; }
    virtual void setPluginIsolated (const juce::String& /*file*/, bool)     {}

    /** Instância viva do instrumento de um canal, ou nullptr. */
    virtual juce::AudioPluginInstance* channelPlugin (const juce::String& /*channel*/)   { return nullptr; }

    /** Instância viva de um insert VST3 do mixer, ou nullptr. */
    virtual juce::AudioPluginInstance* insertPluginInstance (const juce::String& /*track*/, const juce::String& /*insert*/)   { return nullptr; }
    virtual bool showChannelPluginEditor (const juce::String& /*channel*/)               { return false; }

    /** Um parâmetro de plugin mudou: o projeto passa a ter alterações não salvas. */
    virtual void pluginStateTouched() {}

    /** Lê o estado dos plugins VST3 vivos para o modelo (sem passo de desfazer). O registro chama antes da foto
        dos comandos que removem um plugin, para o Ctrl+Z trazer o timbre de agora, e não o do último salvar. */
    virtual void captureLivePluginStates() {}

    /** Abre a janela de um efeito do mixer (nativo ou VST3). false se não há interface. */
    virtual bool showInsertEditor (const juce::String& /*track*/, const juce::String& /*insert*/)   { return false; }

    //--------------------------------------------------------------------------
    // Acabamento (entrega 3.4)
    /** MP3 com o LAME: bitrate em kbps (CBR) ou VBR de qualidade 0 (melhor) a 9. */
    virtual juce::Result exportMp3 (const juce::File&, int /*loops*/, bool /*song*/, int /*bitrateKbps*/, bool /*vbr*/)
    {
        return juce::Result::fail ("Exportar MP3 não está disponível aqui.");
    }

    /** FLAC sem perda (10/12): render na taxa e nos bits dados (16 com dither ou 24) e a conversão para FLAC. */
    virtual juce::Result exportFlac (const juce::File&, int /*loops*/, bool /*song*/, double /*sampleRate*/, int /*bitDepth*/)
    {
        return juce::Result::fail ("Exportar FLAC não está disponível aqui."_t);
    }

    /** OGG Vorbis (10/12): render em 32 float na taxa dada e a conversão, na qualidade 0 a 10 do Vorbis. */
    virtual juce::Result exportOgg (const juce::File&, int /*loops*/, bool /*song*/, double /*sampleRate*/, int /*quality*/)
    {
        return juce::Result::fail ("Exportar OGG não está disponível aqui."_t);
    }

    /** Um WAV por trilha de mixer (cada uma em solo), na pasta. tracks vazio = as que recebem som.
        masterChain = false (padrão): os efeitos do master ficam em bypass, como nos stems para mixar ou
        masterizar em outro lugar; a soma dos stems de trilhas paralelas dá a mixagem sem a cadeia do master.
        Devolve { files: [...] } ou { error }. */
    virtual juce::var exportStems (const juce::File& /*folder*/, int /*loops*/, bool /*song*/, const juce::StringArray& /*tracks*/,
                                   bool /*masterChain*/ = false)   { return {}; }

    /** Exportação sem travar a tela (pedido do usuário, 21/10): começa e volta na hora, e o render
        roda numa thread de trabalho, um arquivo por vez. Só uma de cada vez. */
    struct BackgroundExport
    {
        juce::String kind;          // wav, flac, ogg, mp3 ou stems
        juce::File target;          // arquivo (wav, mp3) ou pasta (stems)
        int loops = 4;
        bool song = false;
        int bitrateKbps = 320;
        bool vbr = false;
        juce::StringArray tracks;   // stems: ids das trilhas; vazio = as que recebem som
        bool masterChain = false;
        int fromTicks = 0, toTicks = 0;   // só um trecho da música (SONG); to <= from = a música inteira
        double sampleRate = 48000.0;      // wav e flac: 44100, 48000, 88200 ou 96000
        int bitDepth = 24;                // wav: 16 (com dither), 24 ou 32 (float); flac: 16 ou 24
        int oggQuality = 6;               // ogg: 0 a 10, de 64 a 500 kbps em média (6 = 192 kbps)

        // pack (exportar para vender, bloco 2, 23/10): numa pasta com o nome do beat (BPM e tom), o WAV limpo, o MP3
        // com a tag do produtor a cada tagEverySeconds, os stems e o zip de tudo
        juce::File tag;                   // vazio = o MP3 sai sem tag
        double tagEverySeconds = 30.0;
        float tagGainDb = 0.0f;
        bool packWav = true, packMp3 = true, packStems = false, packZip = true;
    };

    virtual juce::Result startBackgroundExport (const BackgroundExport&)
    {
        return juce::Result::fail ("Exportar em segundo plano não está disponível aqui."_t);
    }

    /** { running, progress (0 a 1), stage, step, steps, finished, ok, cancelled, message, files }. */
    virtual juce::var backgroundExportStatus() const   { return {}; }
    virtual void cancelBackgroundExport() {}

    /** Salva uma versão nova ao lado da atual ("Beat_2.wnl"), como o Ctrl+N do FL. */
    virtual juce::Result saveNewVersion()   { return juce::Result::fail ("Salve o projeto uma vez antes de criar versões."); }

    /** Grava um autosave agora (se houver mudanças desde o último). Devolve o arquivo, ou File() se não precisou. */
    virtual juce::File autosaveNow()   { return {}; }

    /** Placa de som: tipos (WASAPI, ASIO...), aparelho atual, taxa e buffer. */
    virtual juce::var audioDeviceInfo() const   { return {}; }
    virtual juce::Result setAudioDevice (const juce::String& /*type*/, const juce::String& /*device*/, double /*rate*/, int /*buffer*/)
    {
        return juce::Result::fail ("Sem placa de som neste modo.");
    }

    /** Entradas MIDI (controladores): [{ name, id, enabled }]. */
    virtual juce::Array<juce::var> midiInputs() const   { return {}; }
    virtual bool setMidiInputEnabled (const juce::String& /*nameOrId*/, bool)   { return false; }

    /** Canal que recebe as notas tocadas ao vivo (controlador MIDI e teclado do computador). */
    virtual void setLiveChannel (const juce::String&) {}
    virtual juce::String liveChannel() const   { return {}; }

    /** Toca ou solta uma nota ao vivo no canal (vazio = o canal ao vivo). false se o canal não toca. */
    virtual bool liveNote (const juce::String& /*channel*/, int /*key*/, int /*velocity*/, bool /*on*/)   { return false; }

    /** Encaixar na escala ao tocar (08/12): as notas do teclado do computador e do live.note caem na escala do projeto. */
    virtual void setLiveScaleSnap (bool) {}
    virtual bool liveScaleSnap() const   { return false; }
    /** Gravação passo a passo (07/12, docs/fl-x-whynot-2026-12.md): ligada e com o transporte parado, cada nota tocada ao
        vivo entra no canal ao vivo em `at` (ticks do padrão), com `length`, e o cursor anda `length`; as teclas apertadas
        juntas (acorde) caem no mesmo passo. */
    struct StepRecord { bool on = false; int at = 0, length = 240; };
    virtual StepRecord stepRecord() const   { return {}; }
    virtual void setStepRecord (const StepRecord&) {}

    /** Capture MIDI (bloco 3, 23/10): a última frase tocada ao vivo (o teclado e o controlador), em notas do padrão;
        `inTime` = tocada com o padrão rodando (as notas ficam onde caíram). clearCapture esquece o que foi tocado. */
    virtual std::vector<Note> capturedPhrase (double /*bpm*/, bool& inTime) const   { inTime = false; return {}; }
    virtual void clearCapture() {}

    /** Atalhos de teclado (nullptr = sem atalhos neste modo). shortcutsChanged grava e avisa a tela. */
    virtual KeyMap* keyMap()   { return nullptr; }
    virtual void shortcutsChanged() {}

    //--------------------------------------------------------------------------
    // Comparação A/B da mixagem (Mixagem): só no motor ao vivo, fora do modelo e do desfazer.
    // Desliga sozinha ao exportar, salvar, trocar de projeto ou mudar qualquer coisa no mixer.

    /** Todos os inserts em bypass (e os envios desligados) e/ou um ganho no fim do master. */
    virtual void setAudition (bool /*bypassInserts*/, float /*trimDb*/) {}
    virtual bool isAuditioning() const   { return false; }

    /** Solo de um insert (10/12): ouvir só este efeito da trilha; os outros dela ficam em bypass só no motor.
        insertId vazio desliga. Desliga sozinho quando o insert some. */
    virtual void setInsertSolo (const juce::String& /*mixerId*/, const juce::String& /*insertId*/) {}
    virtual juce::String soloedInsert() const   { return {}; }   // "" = nenhum

    /** LUFS integrado de um render do projeto (1 passada), com a audição dada; -100 = sem som ou erro. */
    virtual float renderLoudness (const Project&, bool /*song*/, bool /*bypassInserts*/, float /*trimDb*/)   { return -100.0f; }

    /** Checar a mix (12/12): o render do projeto como ele sai no export (1 passada), em `out`; false = sem som ou erro. */
    virtual bool renderMix (const Project&, bool /*song*/, juce::AudioBuffer<float>& /*out*/, double& /*sampleRate*/)   { return false; }

    // Gravação (entrega 3.5). Sem gravador (nullptr), os comandos record.* recusam.
    virtual RecordEngine* recorder()   { return nullptr; }

    /** O gravador do master (23/12): os últimos 60 s do que saiu do master; nullptr = sem (testes). */
    virtual record::MasterLog* masterLog()   { return nullptr; }

    /** Começa a gravar com o transporte já tocando (o REC apertado no meio da música). */
    virtual juce::Result startRecordingNow()   { return juce::Result::fail ("Gravação indisponível aqui."_t); }

    /** Termina a gravação em andamento e guarda o take (o transporte continua como está). */
    virtual void finishRecording() {}

    // Gravar voz (fatia 5): cancela o take em andamento e apaga o arquivo dele.
    virtual void cancelRecording() {}

    /** A escuta pelo app: refaz quem toca a entrada (o fone ou o microfone mudaram; não é mudança do modelo). */
    virtual void refreshMonitoring() {}

    //--------------------------------------------------------------------------
    // Desempenho (entrega 3.5)
    /** CPU, falhas de buffer e trilhas congeladas: { cpu, cpuPeak, xruns, secondsSinceXrun, overloaded, frozen: [...] }. */
    virtual juce::var performance()   { return {}; }
    virtual void resetXruns() {}

    //--------------------------------------------------------------------------
    // Tom do beat (21/10, noite): a análise roda numa thread de trabalho. nullptr = audio.detectKey recusa.
    virtual BeatKeyAnalyzer* beatKey()   { return nullptr; }
    // Projetos (pedidos de 21/10, item 3.3): os projetos, as prévias em áudio e o deck.
    // nullptr = sem a tela Projetos; os comandos library.* recusam.
    virtual library::ProjectLibrary* library()   { return nullptr; }

    // Navegador de sons com BPM e tom (bloco 4b, 23/10): o cache com a thread que lê os sons, e as pastas do navegador
    // (o Kit WHYNOT, a Biblioteca e as extras). nullptr = o browser.info e o browser.find recusam.
    virtual SoundInfoCache* soundInfo()                 { return nullptr; }
    virtual juce::Array<juce::File> soundFolders() const   { return {}; }

    // Separação de stems por IA (06/12): a thread que separa e baixa o modelo. nullptr = os comandos audio.*Stems recusam.
    virtual StemSeparator* stems()   { return nullptr; }

    // MIDI learn (bloco 4d, 23/10): o próximo CC do controlador liga ao alvo (o cc e o canal do link são ignorados).
    virtual void learnMidi (const MidiLink&) {}
    virtual void cancelMidiLearn() {}
    virtual bool isLearningMidi() const   { return false; }

    // Gravar automação (26/10): com o modo ligado, mexer num controle durante o play no SONG escreve a curva dele
    // (automation.recordPass no fim de cada volta). Sem gravador, o automation.setRecording recusa.
    virtual bool canRecordAutomation() const   { return false; }
    virtual void setAutomationRecording (bool) {}
    virtual bool isAutomationRecording() const   { return false; }

    // Capturar automação (22/12): o que os controles fizeram tocando no SONG com o modo desligado, no formato das
    // passadas do automation.recordPass. Vazio = nada (ou sem gravador).
    virtual juce::Array<juce::var> capturedAutomation() const   { return {}; }
    virtual void clearCapturedAutomation() {}
    // (23/12) antes de escrever a captura: o VST3 capturado volta ao valor de antes da passada quando a curva sair
    virtual void rememberCapturedPluginBases() {}
    virtual void forgetCapturedPluginBases() {}   // a captura não escreveu: a base guardada não fica sobrando

    // Fluidez (23/12): o trabalho pesado de um comando sai da thread da tela (soltar beat, consolidar).
    /** Roda `work` numa thread de fundo (ela recebe o "pare?" e devolve o resultado) e, depois, `done` na thread da tela
        com esse resultado, quando não há gesto nem lote aberto. Fechar o app, abrir ou criar projeto, ou o
        audio.cancelBackground cancelam: o done não roda. false = não há thread aqui (testes do controle): faça na hora. */
    virtual bool inBackground (std::function<juce::var (const std::function<bool()>& stop)> /*work*/,
                               std::function<void (const juce::var&)> /*done*/)   { return false; }

    /** O `done` do inBackground sem passar pela thread de fundo: roda na thread da tela uma volta depois (a tela pinta
        antes), com as mesmas esperas (gesto ou lote aberto, projeto sendo lido) e o mesmo cancelamento. Para o passo seguinte de um trabalho que já
        voltou (o próximo lote do kit) não esperar na fila atrás da leitura de outro. false = faça na hora. */
    virtual bool onScreenSoon (std::function<void()> /*done*/)   { return false; }

    /** O renderRange sem parar a tela: prepara aqui, renderiza numa thread (o andamento sai em avisos com `what`) e
        chama `done` na thread da tela com o resultado e o começo (startLead). Cancelado como o inBackground.
        false = não há thread aqui: use o renderRange. */
    virtual bool renderRangeInBackground (const Project&, int /*fromTicks*/, int /*toTicks*/, const juce::File&, const juce::String& /*what*/,
                                          std::function<void (const juce::Result&, double /*startLead*/)> /*done*/)   { return false; }

    /** Cancela o que o inBackground e o renderRangeInBackground estão fazendo. */
    virtual void cancelBackgroundWork() {}

    /** O registro de comandos, para o done de um trabalho de fundo empilhar o passo dele (CommandRegistry::runAsStep). */
    virtual CommandRegistry* commandRegistry()   { return nullptr; }

    /** Um aviso na barra de status (o fim de um trabalho de fundo). */
    virtual void notice (const juce::String& /*text*/, bool /*isError*/ = false) {}

    /** O fim de um trabalho de fundo que mudou o projeto: o comando e o resultado dele (o bloco ou o canal novo), para a
        tela selecionar o que chegou. Thread da tela. */
    virtual void backgroundDone (const juce::String& /*command*/, const juce::var& /*value*/) {}
};

struct CommandContext
{
    ProjectModel& model;
    AppServices& app;
};

struct CommandInfo
{
    juce::String id;
    juce::String title;          // em português, aparece no menu de desfazer
    juce::var params;            // JSON Schema (type: object) dos parâmetros
    bool changesModel = true;    // false: transporte, arquivos, telas
    std::function<CommandResult (CommandContext&, const juce::var&)> run;
};

/** Toda ação da WHYNOT passa por aqui: a interface, os atalhos e a IA (MCP).

    Comandos que mudam o modelo viram um passo de desfazer: guardamos o projeto
    em JSON antes e depois. Entre beginGesture() e endGesture() (um arrasto de
    fader, por exemplo) tudo vira um passo só.

    Os parâmetros são conferidos aqui contra o schema do próprio comando, antes de ele rodar (10/11): vale
    para a interface, os atalhos, o autoteste e qualquer cliente da ponte, não só para o MCP.

    Depois de um comando que mudou o modelo, o aviso (ProjectModel::changed) leva o que ele muda (16/11): a
    máscara vem do id, pela tabela de ChangeScope.h, e quem escuta só refaz o que depende dela. Num gesto e num
    lote cada comando avisa com a máscara dele (quem escuta soma). Desfazer, refazer e o comando que falha e
    volta trocam o projeto inteiro (ProjectModel::replace): valem change::all.
*/
class CommandRegistry
{
public:
    CommandRegistry (ProjectModel&, AppServices&);

    void add (CommandInfo);
    const CommandInfo* find (const juce::String& id) const;

    /** O que o comando muda no projeto (ChangeScope.h): a máscara que vai no aviso depois dele. Id desconhecido,
        ou comando que ninguém conferiu, vale change::all. */
    change::Mask changeMaskOf (const juce::String& id) const;

    /** Para a IA: [{ id, title, params }] em ordem alfabética. */
    juce::var describe() const;

    CommandResult run (const juce::String& id, const juce::var& params = {});

    /** Confere os parâmetros contra o schema do comando, sem rodar nada: vazio = pode rodar; senão, o motivo da
        recusa (o mesmo texto que o run() devolve). Recusa: params que não é objeto, campo obrigatório ausente,
        lista ou objeto num campo simples (e o contrário), número que não é finito (em qualquer nível), e valor
        fora do "enum", do "minimum" ou do "maximum" quando o schema declara. Valores simples trocam de tipo como
        os leitores do namespace params leem (ver params::check em Params.h). Chaves fora do schema passam.
        Não aloca quando está tudo certo: o schema é compilado uma vez, no add(). */
    juce::String checkParams (const juce::String& id, const juce::var& params) const;

    /** Chamado antes de cada comando, gesto, lote, desfazer, refazer e limpar o histórico. O AppController fecha
        ali o gesto aberto pelos knobs do controlador MIDI (bloco 4d): nada de outra origem entra no passo dele. */
    std::function<void()> beforeAnything;

    /** (26/10) Chamado no começo de cada run(), com o id, antes do beforeAnything: gravando automação, o app abre a
        volta antes do primeiro knob mexido (um passo de desfazer por volta) e fecha antes de qualquer outra edição. */
    std::function<void (const juce::String& id)> beforeCommand;

    /** (29/10) Chamado depois de cada comando que mudou o modelo e deu certo, com o projeto de antes e o de agora. Um
        texto não vazio recusa o comando: o projeto volta ao de antes e o run() devolve a falha com esse texto (num lote,
        o lote inteiro volta). A ponte da IA liga enquanto roda um comando dela: o bloco travado não muda pela IA. */
    std::function<juce::String (const Project& before, const Project& after)> vetoChange;

    /** Vários comandos num passo de desfazer só, tudo ou nada (Fase 4: o command_batch da IA).
        steps = [{ id, params }]. Recusa o lote inteiro, sem rodar nada, se um id não existe, não muda o
        modelo ou é project.new/open (limpam o desfazer). Cada passo é um run() normal (normaliza e projeta
        no motor, para o passo seguinte achar a instância viva), sem empilhar desfazer; no fim entra um passo
        só, com o título. Se um passo falha, o projeto volta à foto de antes e nada entra no desfazer nem no
        refazer. Chame fora de um gesto. Devolve { results: [value de cada passo] }. */
    CommandResult runBatch (const juce::Array<juce::var>& steps, const juce::String& title);

    /** false = não havia passo, ou a foto do passo não abriu. Nesse segundo caso o projeto fica como estava, o
        passo continua no histórico (no mesmo lugar) e o motivo sai no lastHistoryError(). */
    bool undo();
    bool redo();

    /** O motivo da falha do último undo() ou redo(); vazio se deu certo ou se só não havia passo. */
    juce::String lastHistoryError() const   { return historyError; }

    /** Lê a foto de um passo de desfazer (padrão: wnl::fromJson). Existe para o autoteste simular uma foto
        estragada; fora dele, não troque. */
    std::function<juce::Result (const juce::String& json, Project& out)> readSnapshot;
    bool canUndo() const               { return undoManager->canUndo(); }
    /** Quantas vezes a foto do antes saiu da do comando anterior, e quantas precisou do toJson (teste de carga). */
    std::pair<int, int> snapshotReuseCount() const noexcept   { return { snapshotReuses, snapshotMisses }; }
    /** Padrões que saíram do texto guardado nas fotos, e os que foram escritos de novo (teste de carga). */
    std::pair<int, int> patternJsonCount() const noexcept     { return { jsonCache.hits, jsonCache.misses }; }
    bool canRedo() const               { return undoManager->canRedo(); }
    juce::String undoDescription() const   { return undoManager->getUndoDescription(); }
    juce::String redoDescription() const   { return undoManager->getRedoDescription(); }
    /** Zera o histórico (projeto novo ou aberto). (24/12) O gesto aberto também sai: fechado depois, ele guardava o
        projeto anterior como o antes de um passo, e o Ctrl+Z trazia o outro projeto de volta. */
    void clearHistory()
    {
        if (beforeAnything) beforeAnything();
        // (26/12) um UndoManager novo: o clearUndoHistory do JUCE deixa o ramo de refazer que um passo novo afastou
        // (stashedFutureTransactions), com as fotos do projeto anterior, na memória até o próximo ramo
        undoManager = makeUndoManager();
        gestureDepth = 0;
        gestureStart.reset();
        lastSnapshotProject.reset();
        ++historyEvents;
    }

    void beginGesture (const juce::String& name);
    void endGesture();

    /** (26/10) Troca o nome do passo do gesto aberto (gravar automação: a volta que começou dentro do arrasto do fader
        sai como "Gravar automação", não como "Volume"). */
    void renameGesture (const juce::String& name)   { if (gestureDepth > 0) { gestureTitle = name; undoManager->setCurrentTransactionName (name); } }

    /** (26/10) O nome do gesto aberto (vazio fora de um gesto), quantos estão abertos, e se um lote está rodando. */
    // o nome guardado aqui: antes do primeiro comando, o getCurrentTransactionName do JUCE ainda dá o passo anterior
    juce::String gestureName() const   { return gestureDepth > 0 ? gestureTitle : juce::String(); }
    int gestureLevels() const noexcept   { return gestureDepth; }

    /** Só para o autoteste (26/12): passos do desfazer ainda na memória, de todos os registros. */
    static inline std::atomic<int> liveSnapshots { 0 };
    bool isInBatch() const noexcept      { return batchDepth > 0; }

    /** (26/10) Chamado no começo de cada beginGesture, antes do beforeAnything: gravando automação, um gesto que começa
        (arrastar nota, bloco, outro knob) fecha antes a volta aberta, para não entrar no passo dela. */
    std::function<void()> beforeGestureBegins;

    /** Há um gesto aberto (arrasto de fader, de nota...)? A ponte da IA espera ele acabar. */
    bool isInGesture() const noexcept   { return gestureDepth > 0; }

    /** (23/12) Marca do histórico de desfazer: muda a cada passo empilhado, desfeito, refeito ou limpo. Com um gesto
        aberto, já conta o passo que ele empilha ao fechar. Quem começa um trabalho de fundo guarda a marca. */
    int historyMark() const noexcept   { return historyEvents + (gestureDepth > 0 ? 1 : 0); }

    /** (23/12) O fim de um trabalho de fundo: o que `apply` muda no projeto (rodando comandos, ou direto no
        model.data()) vira um passo de desfazer. Se o histórico ainda está na `mark` (nada foi feito, desfeito nem
        refeito desde que o trabalho começou), o passo entra no último: um Ctrl+Z desfaz os dois (soltar o beat e o
        andamento dele). Senão vira um passo próprio, com o título. Se `apply` falha, o projeto volta e nada entra.
        Chame fora de gesto e de lote. */
    CommandResult runAsStep (int mark, const juce::String& title, const std::function<CommandResult()>& apply);

    struct ScopedGesture
    {
        ScopedGesture (CommandRegistry& r, const juce::String& name) : registry (r) { registry.beginGesture (name); }
        ~ScopedGesture() { registry.endGesture(); }
        CommandRegistry& registry;
    };

private:
    friend class SnapshotAction;

    /** Troca o projeto pelo da foto. Se a foto não abre, o projeto fica como está e devolve o motivo. */
    juce::Result applySnapshot (const juce::String& json);
    void applyHistoryStep (const juce::String& json);   // a foto de um passo, pedida pelo UndoManager
    bool stepHistory (bool forward);

    // Um campo do schema, já lido do juce::var: conferir um parâmetro não procura texto nem aloca.
    struct Field
    {
        juce::Identifier name;
        params::Rule rule;
    };

    struct Entry
    {
        CommandInfo info;
        std::vector<Field> fields;
        change::Mask scope = change::all;   // o que o comando muda (ChangeScope.h), lido uma vez no add()
    };

    static std::vector<Field> compileSchema (const juce::var& schema);
    static juce::String problemIn (const Entry&, const juce::var& params);
    const Entry* findEntry (const juce::String& id) const;

    ProjectModel& model;
    AppServices& app;
    std::map<juce::String, Entry> commands;
    // Até 64 M caracteres de fotos (o getSizeInUnits é o tamanho do JSON), guardando no mínimo 30 passos.
    // Com 200 de mínimo, um projeto com 2 MB de estado de VST3 chegava a ~800 MB de RAM (revisão profissional, 22/10).
    std::unique_ptr<juce::UndoManager> undoManager = makeUndoManager();
    static std::unique_ptr<juce::UndoManager> makeUndoManager()   { return std::make_unique<juce::UndoManager> (64 * 1024 * 1024, 30); }
    int gestureDepth = 0;
    juce::String gestureTitle;   // o nome do gesto aberto (o gestureName)
    std::optional<Project> gestureStart;   // o projeto antes do primeiro comando do gesto
    int batchDepth = 0;   // > 0 dentro de um runBatch: o run() não empilha desfazer (o lote empilha um só)
    int historyEvents = 0;   // (23/12) passos empilhados, desfeitos, refeitos e limpezas: o historyMark()
    juce::String historyError;         // a foto que não abriu no undo() ou redo() em andamento
    bool replayingHistory = false;     // devolvendo um passo ao lugar depois da falha: as fotos não são aplicadas

    // A foto do depois do último comando e o projeto dela (carga, 12/12): se ninguém mexeu no projeto entre um comando
    // e o seguinte (o == confere), a foto do antes do seguinte é esta, sem outro toJson.
    std::optional<Project> lastSnapshotProject;
    juce::String lastSnapshotJson;
    int snapshotReuses = 0, snapshotMisses = 0;
    wnl::PatternJsonCache jsonCache;   // o texto dos padrões que não mudaram, para as fotos (carga, 12/12)
};

/** Registra todos os comandos da entrega 3.1. */
void registerCoreCommands (CommandRegistry&);

/** Piano roll, tonalidade, modo song, canais de áudio e playlist (entrega 3.2). */
void registerCompositionCommands (CommandRegistry&);

/** Catálogo e scan de plugins, instrumento VST3 no channel rack e parâmetros (entrega 3.3). */
void registerPluginCommands (CommandRegistry&);

/** Efeitos nativos nos inserts, envios, papéis das trilhas e estilos de mixagem (entrega 3.3). */
void registerMixCommands (CommandRegistry&);

/** Voz pronta (12/12): a cadeia de voz principal do estilo de mixagem do projeto, com ids novos. O estilo é o que o
    master tem aplicado; sem nenhum, o de trap. `style` recebe o id do estilo usado. */
std::vector<Insert> vocalChainFor (const Project&, juce::String& style);

/** MP3, MIDI, stems, versões e autosave (entrega 3.4). */
void registerExportCommands (CommandRegistry&);

/** Placa de som, entradas MIDI e notas ao vivo (entrega 3.4). */
void registerDeviceCommands (CommandRegistry&);

/** WHYNOT Ideias: acordes, melodia, baixo, 808 e bateria por gênero; análise de acordes. */
void registerIdeasCommands (CommandRegistry&);
/** WHYNOT Synth: canal, presets, parâmetros, "Variar" e favoritos. */
void registerSynthCommands (CommandRegistry&);

/** WHYNOT Piano: canal, timbre e a biblioteca de samples (pedido de 21/10). */
void registerPianoCommands (CommandRegistry&);

/** Gravação de áudio e MIDI: armar, REC, punch, latência e o take (entrega 3.5). */
void registerRecordCommands (CommandRegistry&);

/** Automação: uma curva por parâmetro, em ticks (entrega 3.5). */
void registerAutomationCommands (CommandRegistry&);

/** Medidor de CPU e de falhas de buffer, e congelar trilha ou canal (entrega 3.5). */
void registerPerformanceCommands (CommandRegistry&);

/** Fatiador: fatiar um beat por ataque ou pela grade, as fatias no piano roll e picotar o clipe (21/10). */
void registerSliceCommands (CommandRegistry&);
/** Tom do beat: audio.detectKey (tom, confiança, alternativas e o acorde de cada compasso). */
void registerBeatCommands (CommandRegistry&);
/** Tela Projetos: listar, renderizar a prévia, ouvir sem abrir (pedidos de 21/10, item 3.3). */
void registerLibraryCommands (CommandRegistry&);
/** Favoritos (as estrelas): listar, marcar e alternar. Preferência do usuário, fora do projeto e do desfazer. */
void registerFavoritesCommands (CommandRegistry&);
/** Navegador de sons com BPM e tom (bloco 4b): browser.info e browser.find. */
void registerBrowserCommands (CommandRegistry&);
/** MIDI learn (bloco 4d): midi.learn, midi.cancelLearn, midi.map, midi.unmap e midi.mappings. */
void registerMidiLearnCommands (CommandRegistry&);
/** Áudio para MIDI (bloco 4e): audio.toMidi (o beatbox vira o kit; a melodia vira notas). */
void registerAudioMidiCommands (CommandRegistry&);
/** Camadas por força no sampler (bloco 4f): channel.layers, addLayer, setLayer e removeLayer. */
void registerLayerCommands (CommandRegistry&);
/** Pitch bend e mod wheel desenhados na nota (26/10): pianoroll.setNoteCurve e channel.setBendRange. */
void registerPitchBendCommands (CommandRegistry&);
/** Voz na playlist (27/10): cortar na agulha, apagar o trecho puxando o resto e abrir espaço. */
void registerPlaylistEditCommands (CommandRegistry&);
/** Afinação nota a nota (27/10): audio.analyzeNotes, setNoteTune, editNotes, splitNote, mergeNotes, tuneToScale e clearNoteTune. */
void registerNoteTuneCommands (CommandRegistry&);
void registerTemplateCommands (CommandRegistry&);
/** Swing e começo do play no PAT (29/10): project.setSwing, channel.setGroove e transport.setPatternStart. */
void registerGrooveCommands (CommandRegistry&);
/** Grupos e pastas (04/12): mixer.group, mixer.ungroup, mixer.setCollapsed, playlist.groupLanes, playlist.setLaneFolder,
    playlist.ungroupLanes e playlist.setLaneCollapsed. */
void registerGroupCommands (CommandRegistry&);
/** Separação de stems por IA (06/12): audio.separateStems, stemsStatus, cancelStems e downloadStemsModel. */
void registerStemCommands (CommandRegistry&);

//==============================================================================
// Ajudas para ler parâmetros com mensagens de erro claras.
namespace params
{
    juce::var schema (std::initializer_list<std::tuple<const char*, const char*, bool, juce::String>> fields);

    bool has (const juce::var& p, const char* key);
    juce::String string (const juce::var& p, const char* key, const juce::String& fallback = {});

    /** Sempre finito e dentro da faixa do int: `(int) params::number (...)` e `(float) params::number (...)` são
        definidos para qualquer entrada (NaN, infinito e texto que não é número finito viram o fallback; 1e300
        satura em 2147483647). A exceção é a chave "seed", que os comandos leem com mais de 32 bits: satura na
        faixa do int64. Chave ausente devolve o fallback como veio. */
    double number (const juce::var& p, const char* key, double fallback);

    /** O número truncado para int, saturado (params::toInt). Prefira a `(int) params::number (...)` em código novo. */
    int integer (const juce::var& p, const char* key, int fallback);

    /** O mesmo em 64 bits (sementes e contagens que passam de 2^31). */
    juce::int64 integer64 (const juce::var& p, const char* key, juce::int64 fallback);

    bool boolean (const juce::var& p, const char* key, bool fallback);
}

} // namespace whynot
