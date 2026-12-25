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

        /** (25/12, a prova de queda) Um salvar que começou e não terminou nem falhou com aviso: o arquivo no disco ficou
            como estava antes dele (wasSaved = a data dele; false = ele nem existia). Vazio = nenhum. */
        juce::File unfinishedSave;
        juce::Time unfinishedSaveAsOf;
        bool unfinishedSaveExisted = false;

        /** Exportações que não terminaram e deixaram o arquivo pela metade (o ".parcial" ainda existe): o pedido e o
            parcial, em pares. Nada é apagado: o arquivo é da pessoa. */
        struct Export { juce::File requested, partial; };
        juce::Array<Export> unfinishedExports;

        bool empty() const   { return autosave == juce::File() && unfinishedSave == juce::File() && unfinishedExports.isEmpty(); }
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

    /** Um salvar do projeto (Ctrl+S, project.save) entrou na fila (started) ou acabou, bem ou com aviso. Se o app morrer
        no meio, a próxima abertura diz que ele não terminou. */
    void noteSaving (const juce::File& target, bool started);

    /** Um render (exportação) abriu o parcial (started) ou saiu, terminado ou não. Chamado de qualquer thread, pelo
        renderWatcher do Exporter; vale para a sessão aberta agora. */
    static void noteExport (const juce::File& partial, const juce::File& requested, bool started);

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
    std::map<juce::String, std::pair<int, juce::int64>> saving;   // caminho -> (quantos na fila, data dele antes do 1º; -1 = não existia)
    std::map<juce::String, std::pair<juce::String, int>> exporting;   // parcial -> (pedido, quantos)
    Session* previous = nullptr;   // a sessão que era a "atual" antes desta (o autoteste abre uma dentro do app)
    juce::File marker;
    Recovery recovery;
    CrashReport::LastCrash crashRecord;
};

} // namespace whynot
