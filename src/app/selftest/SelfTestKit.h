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
// As áreas, na ordem do relatório (src/app/SelfTest.cpp chama nesta ordem).
void runCoreSelfTest (SelfTestContext&);          // 3.1 (núcleo)
void runCompositionSelfTest (SelfTestContext&);   // 3.2 (núcleo)
void runMixingSelfTest (SelfTestContext&);        // mixagem (Mixagem)
void runPluginsSelfTest (SelfTestContext&);       // 3.3 (núcleo)
void runFinishingSelfTest (SelfTestContext&);     // 3.4 (núcleo)
void runSamplerSelfTest (SelfTestContext&);       // sampler (Sampler)
void runIdeasSelfTest (SelfTestContext&);         // WHYNOT Ideias (Ideias)
void runSynthSelfTest (SelfTestContext&);         // WHYNOT Synth (Synth)
void runDesignSelfTest (SelfTestContext&);        // galeria da base visual (Design)
void runRecordingSelfTest (SelfTestContext&);     // 3.5: gravação (Gravação e automação)
void runAutomationSelfTest (SelfTestContext&);    // 3.5: automação (Gravação e automação)
void runPerformanceSelfTest (SelfTestContext&);   // 3.5: CPU, falhas de buffer e congelar (Gravação e automação)
void runRobustnessSelfTest (SelfTestContext&);    // comandos aleatórios, só com WHYNOT_SELFTEST_FUZZ (Sampler)
void runPianoSelfTest (SelfTestContext&);         // WHYNOT Piano: biblioteca, canal, timbres e o Salamander (Sampler)
void runGridSelfTest (SelfTestContext&);          // grade que segue o zoom no piano roll e na playlist (Sampler)
void runStretchSelfTest (SelfTestContext&);       // esticar o áudio no tempo: duração, tom, fita, gesto (Esticar áudio)
void runVoiceSelfTest (SelfTestContext&);         // gravar voz para MCs: agulha, contagem, PAT e SONG (Gravação de voz)
void runSlicingSelfTest (SelfTestContext&);       // 808 do kit, laço, fatiador e kits (Fatiar e 808)
void runProducerSelfTest (SelfTestContext&);      // caça de bugs do produtor: exportar MP3/FLAC/OGG, fechar no meio, destinos, samples (Recomendações)
void runFluiditySelfTest (SelfTestContext&);     // fluidez: paint das telas, comandos, toJson, abrir e salvar num projeto grande (Fluidez)
void runBeatKeySelfTest (SelfTestContext&);       // tom do beat e as dicas do 808 no piano roll (Tom do beat)
void runLibrarySelfTest (SelfTestContext&);       // tela Projetos: biblioteca, prévia em FLAC e deck (Projetos)
void runFavoritesSelfTest (SelfTestContext&);     // favoritos: estrelas, favoritos.json e menus (Favoritos)
void runCommunitySelfTest (SelfTestContext&);     // bloco 1 da pesquisa das comunidades: piano roll do FL, MIDI, marcadores, mixer, tap (Recomendações)
void runProducerPianoSelfTest (SelfTestContext&); // pedidos do produtor no piano roll (22/10): importar MIDI, colar em outro canal, oitava, linhas das teclas (Importar MIDI)
void runRenderPackSelfTest (SelfTestContext&);    // bloco 2 da pesquisa: renderizar no lugar e exportar para vender (Recomendações)
void runWarpCaptureSelfTest (SelfTestContext&);   // bloco 3: warp, groove, strum, Capture MIDI e reamostrar (Recomendações)
void runControlSelfTest (SelfTestContext&);       // a ponte de controle da IA (Fase 4)
void runAutomationRecordSelfTest (SelfTestContext&);   // automação completa (26/10): gravar mexendo, tensão, VST3 que volta (Automação completa)
void runPitchBendSelfTest (SelfTestContext&);     // pitch bend e mod wheel desenhados na nota: curvas, comandos, render, MIDI e a raia (Pitch bend)
void runTuneSelfTest (SelfTestContext&);          // afinação completa (27/10): render, escala nota a nota, guia e a tela (Afinação)
void runVoicePlaylistSelfTest (SelfTestContext&);  // voz na playlist (27/10): corte sem buraco, ripple, fades, tom e reverso por clipe (Voz na playlist)
void runNoteTuneSelfTest (SelfTestContext&);       // afinação nota a nota (27/10): análise, editor, edições, render não destrutivo e formante (Afinação nota a nota)
void runPlaylistBlocksSelfTest (SelfTestContext&); // playlist fatia 6 (27/10 noite): propriedades, zoom, marcadores, consolidar e ripple (Playlist fatia 6)
void runSamplerBendSelfTest (SelfTestContext&);    // pitch bend e mod wheel no sampler e no WHYNOT Piano (27/10): Hz, bit a bit, 808 e vibrato (Bend no sampler)
void runUxReviewSelfTest (SelfTestContext&);       // revisão de usabilidade (28/10): rodinha e nome no painel do bloco, a IA e o travado, capturas (Revisão de usabilidade)
void runHeavyProjectSelfTest (SelfTestContext&);    // desempenho (29/10): voz picotada com 300 blocos e 2000 notas num canal mono, tempos do motor e das telas (Desempenho)
void runGrooveSelfTest (SelfTestContext&);         // swing global, groove das notas, humanizar e o começo do play no PAT (29/10) (Swing e início do play)
void runBpmLiveSelfTest (SelfTestContext&);        // BPM com o motor vivo (10/11): os clipes MIDI ficam, o render sai igual (bpm)
void runWnlFuzzSelfTest (SelfTestContext&);        // .wnl de terceiros (10/11): caminhos, tetos, app mais novo e fuzz do fromJson (wnl-seguro)
void runAutosaveGuardSelfTest (SelfTestContext&);   // app-autosave (10/11): autosave que espera o gesto, plugins sujos e suspeitos de queda (Autosave e queda)
void runPaletteSelfTest (SelfTestContext&);        // paleta de comandos (10/11): o que entra, a busca, as teclas, executar e a captura (Paleta)
void runItemChannelSelfTest (SelfTestContext&);    // bloco por canal (16/11): o padrão na playlist tocando um canal só, separar por canal, o .wnl (bloco-canal)
void runSoundTagsSelfTest (SelfTestContext&);      // tags dos sons (16/11)
void runTemplatesSelfTest (SelfTestContext&);      // templates de projeto (16/11)
void runScreenNoticesSelfTest (SelfTestContext&);  // avisos na tela (16/11): o .wnl, o take recuperado, a queda sem autosave e o sample carregando (avisos-tela)
void runGroupsSelfTest (SelfTestContext&);         // grupos no mixer e pastas na playlist (04/12) (Grupos e pastas)
void runPluginGlideSelfTest (SelfTestContext&);     // glide e bend por nota em VST3 (item 5, 06/12): o MIDI que o plugin recebe (Glide em VST3)
void runIsolatedSelfTest (SelfTestContext&);      // plugin isolado em processo separado (item 11)
void runStemsSelfTest (SelfTestContext&);         // separação de stems por IA (06/12): thread, WAVs, playlist, cancelar e o modelo (Stems)
void runProducerTagSelfTest (SelfTestContext&);    // tag de produtor do projeto no MP3 (item 31, 07/12) (Tag de produtor no MP3)
void runArpeggioSelfTest (SelfTestContext&);      // arpejador do piano roll (07/12, pesquisa da comunidade) (Arpejador)
void runMidiChannelSelfTest (SelfTestContext&);   // MIDI de um canal só (07/12, pesquisa da comunidade) (MIDI por canal)
void runAutomationShapesSelfTest (SelfTestContext&);   // formas prontas (LFO) na automação (07/12, pesquisa da comunidade) (Formas)
void runAutomationClipsSelfTest (SelfTestContext&);    // clips de automação: um trecho que se repete, ligado (22/12)
void runGuidedTourSelfTest (SelfTestContext&);         // tour da primeira abertura (22/12)
void runMeterScopeSelfTest (SelfTestContext&);         // osciloscópio e vetorscópio do Medidor (22/12)
void runMasterLoggerSelfTest (SelfTestContext&);       // gravador dos últimos 60 s do master (23/12)
void runTransientSplitSelfTest (SelfTestContext&);     // separador de ataque e corpo (23/12)
void runChordFromNotesSelfTest (SelfTestContext&);     // virar acorde: as notas viram acordes (23/12)
void runExportKeepsOldSelfTest (SelfTestContext&);   // exportar por cima: Parar não apaga o antigo (24/12)
void runExportRangeCheckSelfTest (SelfTestContext&);   // trecho de exportação incompleto é recusado (24/12)
void runUndoInGestureSelfTest (SelfTestContext&);   // Ctrl+Z no meio de um arraste espera (24/12)
void runHistoryClearGestureSelfTest (SelfTestContext&);   // projeto novo fecha o gesto aberto (24/12)
void runScanBlockSavedSelfTest (SelfTestContext&);   // bloqueio do scan vai para o disco na hora (24/12)
void runWnlDamagedArrangementSelfTest (SelfTestContext&);   // arranjo ativo fora da lista não apaga arranjo (24/12)
void runWnlClipOverflowSelfTest (SelfTestContext&);   // cópia de clip no fim do int sai (24/12)
void runTempoMapRangeSelfTest (SelfTestContext&);   // trecho exportado e take gravado seguem a curva de andamento (25/12)
void runStepRecordWrapSelfTest (SelfTestContext&);   // passo a passo volta ao começo no fim do padrão (25/12)
void runScaleSnapSharedSelfTest (SelfTestContext&);   // encaixe na escala: duas teclas na mesma nota (25/12)
void runIsolatedWindowHideSelfTest (SelfTestContext&);   // plugin isolado: a janela fecha com a do app (25/12)
void runIsolatedSlowStateSelfTest (SelfTestContext&);   // plugin isolado lento não é travado (25/12)
void runGestureOnDestroySelfTest (SelfTestContext&);   // controle destruído no arraste fecha o gesto (25/12)
void runIsolatedStateDeadlineSelfTest (SelfTestContext&);   // estado do plugin isolado que passa do prazo avisa (26/12)
void runIsolatedReloadIdentitySelfTest (SelfTestContext&);   // o Recarregar confere a instância, não só o endereço (26/12)
void runRenderRangeTempoSelfTest (SelfTestContext&);   // reamostrar segue a curva de andamento (26/12)
void runPatternEndNotesSelfTest (SelfTestContext&);   // nota depois do fim do padrão é recusada (26/12)
void runUndoStashOnOpenSelfTest (SelfTestContext&);   // projeto novo não guarda o ramo de refazer do anterior (26/12)
void runTempoRenderBounceSelfTest (SelfTestContext&);   // renderizar o canal e consolidar seguem a curva de andamento (27/12)
void runWnlNewerSchemaSaveSelfTest (SelfTestContext&);   // salvar por cima de esquema mais novo guarda o original (27/12)
void runWnlHistoryFailSelfTest (SelfTestContext&);   // sem cópia em history/, o save não grava por cima (27/12)
void runAutomationRecordTempoSelfTest (SelfTestContext&);   // gravar automação segue a curva de andamento (27/12)
void runFreezeTempoCurveSelfTest (SelfTestContext&);   // trilha congelada renderiza de novo quando a curva muda (27/12)
void runMidiExportRampSelfTest (SelfTestContext&);   // rampa de andamento no MIDI exportado (27/12)
void runMidiPreviewSmpteSelfTest (SelfTestContext&);   // prévia de MIDI em SMPTE na velocidade certa (27/12)
void runIsolatedPingLoadSelfTest (SelfTestContext&);   // plugin isolado firme com o PC carregado (ping IPC) (28/12)
void runRecordTempoCurveSelfTest (SelfTestContext&);   // contagem, take recuperado e gravação com a curva de andamento (28/12)
void runFxTempoCurveSelfTest (SelfTestContext&);   // efeitos presos à grade com a curva de andamento (28/12)
void runIsolatedLatencyChangeSelfTest (SelfTestContext&);   // plugin isolado que muda a latência depois de aberto (28/12)
void runWnlUnknownValuesSelfTest (SelfTestContext&);   // abrir .wnl com valores desconhecidos avisa (28/12)
void runFreezeSidechainSelfTest (SelfTestContext&);   // trilha com sidechain não congela sem o ducking (28/12)
void runMidiGlideTempoSelfTest (SelfTestContext&);   // glide do 808 com a curva de andamento (29/12)
void runQuantizeHalfwaySelfTest (SelfTestContext&);   // quantizar no meio do caminho entre duas linhas (29/12)
void runRepeatSlideSelfTest (SelfTestContext&);   // note repeat numa nota com slide (29/12)
void runRepeatCurvesSelfTest (SelfTestContext&);   // note repeat numa nota com curva (29/12)
void runSingleSliceSelfTest (SelfTestContext&);   // fatiador com uma fatia só (29/12)
void runSoloGroupSendSelfTest (SelfTestContext&);   // solo do reverb com a voz num grupo (29/12)
void runSamplerDecimalsSelfTest (SelfTestContext&);   // valores do sampler no .wnl sem perder casas (29/12, leva 30)
void runSliceRootCentsSelfTest (SelfTestContext&);   // fatias sem o desvio da nota raiz (29/12, leva 30)
void runFreezeGroupSendSelfTest (SelfTestContext&);   // grupo congelado com envio de dentro para fora (29/12, leva 30)
void runSplitGainCurveSelfTest (SelfTestContext&);   // cortar um bloco com curva de ganho (29/12, leva 30)
void runShapeOutsideSelfTest (SelfTestContext&);   // forma pronta não mexe fora do trecho (29/12, leva 30)
void runLibraryMetaCaseSelfTest (SelfTestContext&);   // marcas do projeto com o caminho em outra caixa (29/12, leva 30)
void runCopyClipSettingsSelfTest (SelfTestContext&);   // a cópia de um bloco de áudio leva tudo (29/12, leva 31)
void runReverseGainCurveSelfTest (SelfTestContext&);   // inverter espelha a curva de ganho (29/12, leva 31)
void runAutomationSpaceSelfTest (SelfTestContext&);   // abrir e apagar espaço com automação (29/12, leva 31)
void runBrowserFindStaleSelfTest (SelfTestContext&);   // navegador com som que mudou no disco (29/12, leva 31)
void runLibraryKeySearchSelfTest (SelfTestContext&);   // busca de projetos por tom com bemol e maj (29/12, leva 31)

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
