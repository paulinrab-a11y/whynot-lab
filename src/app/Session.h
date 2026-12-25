#pragma once

#include <JuceHeader.h>

#include <map>

#include "CrashReport.h"

namespace whynot
{

/** Marca de sessão para achar autosaves depois de uma queda.

    Ao abrir, o app grava `sessoes/sessao-<pid>.txt` na pasta de dados; ao fechar direito, apaga.
    Uma marca cujo processo já não existe é de um app que caiu (ou foi morto): se ela aponta
    para um autosave que ainda existe, ele é oferecido para recuperar.
*/
class Session
{
public:
    struct Recovery
    {
        juce::File autosave;   // o autosave mais novo da sessão que caiu
        juce::File original;   // o .wnl de onde ele veio (vazio = projeto nunca salvo)
        juce::Time when;

        /** Onde a sessão anterior caiu, pelo registro de queda (CrashReport): "caiu em Plugin.vst3 (acesso
            inválido à memória)", sem ponto final. Vazio = não há registro novo. Vem preenchido mesmo sem
            autosave a recuperar (autosave == File()). */
        juce::String crash;
        juce::File crashReport;   // o .txt desse registro (a janela "fechou sozinha" abre a pasta dele)

        /** (25/12, a prova de queda) Um salvar que começou e não terminou: o arquivo no disco ficou como estava antes dele
            (unfinishedSaveAsOf = a data dele; unfinishedSaveExisted false = ele nem existia). Vazio = nenhum, ou na dúvida. */
        juce::File unfinishedSave;
        juce::Time unfinishedSaveAsOf;
        bool unfinishedSaveExisted = false;

        bool empty() const   { return autosave == juce::File() && unfinishedSave == juce::File(); }
    };

    explicit Session (const juce::File& dataFolder);
    ~Session();

    /** O que uma sessão anterior deixou para trás (autosave == File() = nada). Lê e limpa. */
    Recovery takeRecovery()   { return std::exchange (recovery, {}); }

    /** O registro da queda mais nova que ainda não tinha sido vista (found == false = nenhuma): caminho do
        .txt e do .dmp, módulo, suspeito. Lido uma vez, ao abrir; não é limpo pelo takeRecovery. */
    const CrashReport::LastCrash& lastCrash() const noexcept   { return crashRecord; }

    /** Anota o último autosave desta sessão na marca. */
    void noteAutosave (const juce::File& autosave, const juce::File& original);

    /** Um salvar do projeto (Ctrl+S, project.save) começou a gravar (started) ou acabou, bem ou mal. Chamado na thread
        que grava, logo antes e logo depois da gravação: a data de antes é a do arquivo naquela hora, e a tela não espera
        a marca. Se o app morrer no meio, a próxima abertura diz que ele não terminou. */
    void noteSaving (const juce::File& target, bool started);

    /** Autoteste: alguma anotação (salvar ou autosave) foi gravada na marca pela thread da tela? Nunca deveria: com a
        marca presa, a insistência pararia a tela. */
    bool markerWrittenOnMessageThread() const noexcept   { return wroteOnMessageThread.load(); }

    /** true se há um processo vivo com esse PID. */
    static bool processAlive (int pid);

    /** true se o processo com esse PID está vivo e é este mesmo programa (WHYNOT LAB.exe). Depois de
        reiniciar o Windows, o PID de uma sessão que caiu pode ter ido para outro programa. */
    static bool isWhynotProcess (int pid);

    static int currentPid();

private:
    void writeMarker();   // com o lock

    juce::CriticalSection lock;
    juce::File lastAutosave, lastOriginal;
    std::atomic<bool> wroteOnMessageThread { false };
    std::map<juce::String, juce::int64> saving;   // gravando agora -> a data dele antes (ms; -1 = não existia)
    juce::File marker;
    Recovery recovery;
    CrashReport::LastCrash crashRecord;
};

} // namespace whynot
