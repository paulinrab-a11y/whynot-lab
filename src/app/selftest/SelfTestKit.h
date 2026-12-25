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
/** (25/12) A maior espera de um comando em segundo plano, por etapa, em 5 voltas (SoundOffUi.cpp). `start` faz a volta e
    devolve quantos canais havia; a volta acaba quando entra um canal a mais. */
void measureArrivalByStage (SelfTestContext&, const juce::String& what, const std::function<size_t (int round)>& start);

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

} // namespace whynot::selftest
