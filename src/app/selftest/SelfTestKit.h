#pragma once

// Ajudas comuns do autoteste (--self-test). Cada área fica num arquivo próprio em src/app/selftest/
// e recebe o SelfTestContext; a ordem e o relatório final ficam em src/app/SelfTest.cpp.

#include <JuceHeader.h>

#include "../AppController.h"

namespace whynot::selftest
{

struct Report
{
    juce::File file;
    juce::StringArray lines;
    int failures = 0;

    void check (bool ok, const juce::String& what);
    void section (const juce::String& title);

    // grava a cada linha: se o processo cair no meio, o relatório mostra até onde chegou. (31/12) Acrescenta só as
    // linhas novas: reescrever o arquivo inteiro troca ele por um temporário, e a troca falha enquanto outro programa
    // o tem aberto (quem lê o relatório, o antivírus); o JUCE tentava 5 vezes em 0,5 s e desistia calado. O
    // relatório parava de andar e o autoteste seguia lento, linha a linha: era o "travou" da contagem (leva 32).
    void flush() const;

private:
    mutable int written = 0;   // linhas já gravadas no arquivo
};

/** O que todas as áreas recebem. Os dois últimos campos passam o resultado de uma área para outra. */
struct SelfTestContext
{
    Report& rep;
    AppController& app;
    ProjectModel& model;
    juce::File work;          // pasta do autoteste (apagada a cada execução)
    juce::File data;          // dados do app de teste: catálogo de plugins, atalhos, registro de carga

    juce::File beatWav;       // 3.1 → 3.2: o beat exportado em 2 passadas a 140 BPM ("a.wav")
    juce::File demoProject;   // 3.2 → mixagem: "Demo 3.2", o beat arranjado na playlist
};

/** Um tempo a 140 BPM, o andamento do projeto novo. */
constexpr double beat140 = 60.0 / 140.0;

juce::var args (std::initializer_list<std::pair<const char*, juce::var>> kv);

struct Audio
{
    juce::AudioBuffer<float> buffer;
    double sampleRate = 0;
    bool valid = false;
};

Audio readWav (const juce::File&);   // WAV, MP3 e o que mais o JUCE ler
float peakDb (const Audio&);
float rmsDb (const Audio&);
float maxDiff (const Audio&, const Audio&);

/** Frequência média por cruzamentos de zero subindo, no canal 0, entre t0 e t1 segundos. */
double measureHz (const Audio&, double t0, double t1);
float peakIn (const Audio&, double t0, double t1);

/** Correlação normalizada entre `b` (inteiro) e o trecho de `a` que começa em `startSeconds`. */
double correlation (const Audio& a, double startSeconds, const Audio& b);

juce::var noteVar (double t, double len, int key, bool slide);
juce::String channelId (const Project&, const juce::String& name);

/** steps.setGrid num canal ("x...x..." com rolls 2-8); true se deu certo. */
bool setGrid (AppController&, const juce::String& channel, const char* grid, int velocity = 100);

/** pianoroll.addNotes em tempos (beats). */
CommandResult addNotes (AppController&, const juce::String& channel, const juce::Array<juce::var>& notes);

//==============================================================================
// As funções das áreas (run<Área>SelfTest) ficam no SelfTestAreas.h, que só o SelfTest.cpp inclui: área nova
// não muda este arquivo, que todas as áreas incluem (cada linha nova aqui recompilava as ~220; 25/12).

/** (30/12, leva 32) O vigia do autoteste: se o relatório passa `limit` sem linha nova (a volta inteira leva uns
    17 min, uma linha a cada 0,3 s), a thread principal travou. O vigia grava a pilha dela e um minidump com todas
    as threads (CrashReport::writeHangReport, na pasta quedas ao lado do relatório), escreve a falha no relatório
    e encerra o processo com código 1, em vez de deixar o autoteste parado até alguém matar. Crie na thread
    principal, antes de tudo. */
class HangWatch
{
public:
    explicit HangWatch (const juce::File& report, juce::RelativeTime limit = juce::RelativeTime::minutes (10));
    ~HangWatch();

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

void runMidiBendRestSelfTest (SelfTestContext&);   // MIDI: o bloco sem curva não herda o bend do anterior (30/12, leva 32)
void runExportRangeTailSelfTest (SelfTestContext&);   // exportar um trecho que passa do último bloco (30/12, leva 32)
void runOggClipWarningSelfTest (SelfTestContext&);   // OGG estourado avisa (30/12, leva 32)
void runExportDirectTailSelfTest (SelfTestContext&);   // exportar sem background: a cauda e o aviso do clipe (31/12, leva 33)
void runPluginDuplicateStateSelfTest (SelfTestContext&);   // duplicar canal VST3 leva o timbre que está tocando (31/12, leva 33)
void runReportLockedSelfTest (SelfTestContext&);   // o relatório anda com outro programa lendo o arquivo (31/12, leva 33)
void runSoundCacheLockedSelfTest (SelfTestContext&);   // o cache de BPM e tom grava com o cache.json aberto (31/12, leva 34)
void runTakeLockedSelfTest (SelfTestContext&);   // o take grava por cima de um arquivo aberto (31/12, leva 35)
void runSessionMarkerLockedSelfTest (SelfTestContext&);   // a marca da sessão anota o autosave com o arquivo aberto (31/12, leva 35)
void runSettingsLockedSelfTest (SelfTestContext&);   // a tag do produtor fica guardada com o arquivo aberto (31/12, leva 35)
void runPluginMissingNoticeSelfTest (SelfTestContext&);   // VST3 que falta: o aviso e o preset guardado ao salvar (31/12, leva 36)
void runQuantizeEdgeSelfTest (SelfTestContext&);   // quantizar perto do fim não aumenta o padrão (31/12, leva 36)
void runTransposeEdgeSelfTest (SelfTestContext&);   // transpor e andar a seleção na borda: as notas andam juntas (31/12, leva 37)
void runMixer128SelfTest (SelfTestContext&);   // mixer com 128 canais: tela, solo e mudo em massa, áudio (31/12, leva 37)
void runTempoSplitSelfTest (SelfTestContext&);   // cortar áudio com a curva de andamento: o arquivo continua onde o motor corta (31/12, leva 38)
void runCleanupSelfTest (SelfTestContext&);        // limpar o projeto (07/12)
void runChannelColourSelfTest (SelfTestContext&);  // a cor do canal (07/12)
void runNoteChopSelfTest (SelfTestContext&);       // picotar e flam no piano roll (07/12)
void runPicoteSelfTest (SelfTestContext&);         // Picote: gate, stutter, freio de fita e meia velocidade na grade (08/12)
void runScaleSnapSelfTest (SelfTestContext&);      // encaixar na escala ao tocar (08/12)
void runTempoSelfTest (SelfTestContext&);          // curva de andamento: beat switch e rampa (08/12)
void runCrashNoticeSelfTest (SelfTestContext&);    // relatório de travamento (item 7, 09/12): .txt, .dmp, os 10 guardados e o aviso na abertura seguinte
void runNoteFlipSelfTest (SelfTestContext&);       // espelhar e limitar a uma faixa (08/12)
void runSimilarSoundsSelfTest (SelfTestContext&);   // sons parecidos no navegador (08/12)
void runArrangementsSelfTest (SelfTestContext&);    // arranjos alternativos da playlist (08/12)
void runGainReductionSelfTest (SelfTestContext&);  // medidor de redução de ganho na trilha do mixer (07/12, pesquisa FL x WHYNOT)
void runStepRecordSelfTest (SelfTestContext&);    // gravação passo a passo no piano roll (07/12, pesquisa FL x WHYNOT)
void runVelocityShapeSelfTest (SelfTestContext&); // forma da força no piano roll (07/12, pesquisa FL x WHYNOT)
void runStepTripletSelfTest (SelfTestContext&);   // passos em tercina no channel rack (07/12)
void runAudioLoggerSelfTest (SelfTestContext&);   // gravador de entrada sempre ligado (07/12)
void runPluginOnTopSelfTest (SelfTestContext&);     // janela do plugin na frente (09/12)
void runAutosavePlaySelfTest (SelfTestContext&);    // o autosave espera o play parar (09/12)
void runLiveChordSelfTest (SelfTestContext&);       // nome do acorde ao vivo no visor (10/12)
void runInsertSoloSelfTest (SelfTestContext&);      // solo de um insert (10/12)
void runGainCurveSelfTest (SelfTestContext&);       // curva de ganho no bloco de áudio (10/12)
void runAudioQuantizeSelfTest (SelfTestContext&);   // quantizar áudio (10/12)
void runMidiCompingSelfTest (SelfTestContext&);     // comping de MIDI (10/12)
void runStepFillSelfTest (SelfTestContext&);        // preencher e girar passos (10/12)
void runNoteQuantizeSelfTest (SelfTestContext&);    // quantizar com força (10/12)
void runSamplerFilterSelfTest (SelfTestContext&);   // filtro do sampler (10/12)
void runPortaGlideSelfTest (SelfTestContext&);      // porta: glide em toda nota ligada (10/12)
void runFlacExportSelfTest (SelfTestContext&);      // exportar em FLAC (10/12)
void runSamplerLfoSelfTest (SelfTestContext&);      // LFO do sampler (10/12)
void runStepShiftSelfTest (SelfTestContext&);       // atraso por passo (10/12)
void runSamplerLfoSyncSelfTest (SelfTestContext&);  // LFO do sampler no tempo (10/12)
void runOggExportSelfTest (SelfTestContext&);       // exportar em OGG Vorbis (10/12)
void runStepFineSelfTest (SelfTestContext&);        // ajuste fino do tom por passo (11/12)
void runRackFilterSelfTest (SelfTestContext&);      // filtro de canais no rack (11/12)
void runStepModSelfTest (SelfTestContext&);         // mod por passo (11/12)
void runStepRampSelfTest (SelfTestContext&);        // rampa de força nos passos (11/12)
void runStepGateSelfTest (SelfTestContext&);        // duração (gate) por passo (11/12)
void runStepTransformSelfTest (SelfTestContext&);   // espelhar e inverter passos (11/12)
void runNoteStretchSelfTest (SelfTestContext&);     // esticar notas no tempo (12/12)
void runNoteLengthsSelfTest (SelfTestContext&);     // duração igual nas notas (12/12)
void runNoteThinSelfTest (SelfTestContext&);        // rarear notas (12/12)
void runChannelDuplicateSelfTest (SelfTestContext&); // duplicar canal (12/12)
void runPatternDoubleSelfTest (SelfTestContext&);    // dobrar o padrão repetindo (12/12)
void runStepHumanizeSelfTest (SelfTestContext&);     // humanizar a força dos passos (12/12)
void runFollowRhythmSelfTest (SelfTestContext&);     // o 808 no ritmo do kick (12/12)
void runNoteShuffleSelfTest (SelfTestContext&);      // embaralhar as teclas (12/12)
void runNoteTrimSelfTest (SelfTestContext&);         // cortar sobreposições (12/12)
void runCheckLoudnessSelfTest (SelfTestContext&);    // checar o volume (12/12)
void runCheckMonoSelfTest (SelfTestContext&);        // checar o mono e a fase (12/12)
void runCheckMixSelfTest (SelfTestContext&);         // checar a mix (12/12)
void runExamplesSelfTest (SelfTestContext&);         // projetos de exemplo (12/12)
void runBeginnerTipsSelfTest (SelfTestContext&);     // dicas para começar (12/12)
void runPlayHintSelfTest (SelfTestContext&);         // o play que não toca nada (12/12)
void runLoadSelfTest (SelfTestContext&);             // carga: 100 canais, 50 padrões (12/12)
void runSidechainDuckSelfTest (SelfTestContext&);    // sidechain em um clique (12/12)
void runAutoPanSelfTest (SelfTestContext&);          // auto pan e tremolo no Picote (12/12)
void runVoiceChainSelfTest (SelfTestContext&);       // voz pronta: a trilha da gravação com a cadeia de voz (12/12)
void runVocoderSelfTest (SelfTestContext&);          // vocoder, a voz robô do funk (12/12)
void runMidiScaleSnapSelfTest (SelfTestContext&);    // teclado MIDI físico encaixando na escala (12/12)
void runNoteRepeatSelfTest (SelfTestContext&);       // note repeat no piano roll (12/12)
void runMidiPreviewSelfTest (SelfTestContext&);      // prévia de MIDI no navegador (12/12)
void runDeclipSelfTest (SelfTestContext&);           // declip por clipe (12/12)
void runNotePanSelfTest (SelfTestContext&);          // pan por nota no piano roll (12/12)
void runNoteReleaseSelfTest (SelfTestContext&);      // release por nota (12/12)
void runDeverbSelfTest (SelfTestContext&);           // deverb por clipe (12/12)
void runEnvFilterSelfTest (SelfTestContext&);        // filtro que segue (12/12)
void runNoteNamesSelfTest (SelfTestContext&);        // nomes de nota por canal (12/12)
void runTimingKitSelfTest (SelfTestContext&);        // medidas de tempo sob carga (12/12)
void runPeakControllerSelfTest (SelfTestContext&);   // controlador de pico (12/12)
void runPanShapeSelfTest (SelfTestContext&);         // forma no pan (12/12)
void runFormulaControllerSelfTest (SelfTestContext&); // controlador de fórmula (20/12)
void runEventEditorSelfTest (SelfTestContext&);       // editor de eventos (20/12)
void runZipperCheckSelfTest (SelfTestContext&);       // zíper e estalo (21/12)
void runCpuBudgetSelfTest (SelfTestContext&);         // orçamento de CPU: 40 trilhas com efeitos (21/12)
void runPatternGateSelfTest (SelfTestContext&);       // gate de passos (21/12)
void runPianoKeysLitSelfTest (SelfTestContext&);      // a tecla do piano roll acende enquanto a nota soa (leva 46)
void runPlayheadHeardSelfTest (SelfTestContext&);     // a agulha na posição que se ouve (leva 46)
void runMixerVolumeShownSelfTest (SelfTestContext&);  // subir o volume aparece no fader e no medidor (leva 46)
void runMeterTunerSelfTest (SelfTestContext&);  // afinador no Medidor (leva 47, pesquisa FL/Ableton)
void runAutomationCaptureSelfTest (SelfTestContext&);   // capturar automação sem o AUTO (leva 48, pesquisa FL/Ableton)
void runThreadStopSelfTest (SelfTestContext&);           // parar threads sem matar: o loader lock (leva 50b)
void runAudioOffUiSelfTest (SelfTestContext&);     // fluidez (23/12): soltar beat, consolidar e abrir áudio sem parar a tela (Fluidez do áudio)
void runKitOffUiSelfTest (SelfTestContext&);       // fluidez N6 (24/12): kit e beat para fatiar no rack sem parar a tela (Fluidez do áudio)
void runSoundOffUiSelfTest (SelfTestContext&);     // fluidez (25/12): um som avulso no rack sem parar a tela
void runTrackOrderSelfTest (SelfTestContext&);           // trilha já na ordem do Tracktion: SONG com muitos blocos (24/12)
void runFluidMixerSelfTest (SelfTestContext&);     // (23/12) fluidez do mixer e das janelas de efeito: custo do quadro, parado sem redesenho, medidores no relógio
void runInsertABSelfTest (SelfTestContext&);            // A/B de ajustes do efeito (leva 51, pesquisa FL/Ableton)
void runBeatInteiroSelfTest (SelfTestContext&);         // beat inteiro: montar, desfazer, salvar, reabrir, exportar (noite da 1.0, 24/12)
void runSettingsProjectsDiskSelfTest (SelfTestContext&);   // F10 e Projetos sem disco na thread da tela (fluidez N11 e N12)
void runMaratonaSelfTest (SelfTestContext&, double minutes);   // sessão longa (só com WHYNOT_MARATONA=<min>): vazamento e lentidão (24/12)
void runPluginWindowSaveSelfTest (SelfTestContext&);  // fluido-janela (24/12): ajuste na janela aberta durante o salvar
void runBackgroundSaveSelfTest (SelfTestContext&);  // fluido-salvar (23/12): Ctrl+S e autosave fora da tela
void runNanGuardTrackSelfTest (SelfTestContext&); // VST3 que devolve NaN e infinito numa trilha (25/12, guarda-nan)
void runDesfazerEditSelfTest (SelfTestContext&);  // (25/12, maratona) o desfazer do Edit do Tracktion não acumula ao trocar de projeto
void runInvalidFilesSelfTest (SelfTestContext&);  // fecha o relatório (núcleo)

} // namespace whynot::selftest
