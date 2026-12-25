#pragma once

// Salvar e autosave fora da thread da tela (fluidez N3 e N4, 23/12).
//
// Quem salva tira a foto do projeto na thread da tela (a cópia do modelo e o estado dos plugins, que só se leem ali)
// e entrega à fila só o trabalho de disco: juntar os samples em samples/, gerar o JSON e gravar (o wnl::save já
// grava num arquivo novo e troca no fim). A fila tem uma thread só, então dois salvamentos seguidos nunca se
// cruzam: o segundo começa quando o primeiro acabou. A volta (o "Salvo", o asterisco, o aviso de erro) chega na
// thread da tela, na mesma ordem.
//
// Fechar o app ou abrir outro projeto logo depois do Ctrl+S chama waitUntilIdle(): espera o disco e entrega as
// voltas na hora, antes de perguntar "Salvar alterações?".

#include <JuceHeader.h>

#include "../model/ProjectModel.h"

#include <cstdint>
#include <deque>
#include <functional>

namespace whynot
{

class SaveQueue final : private juce::Thread,
                        private juce::AsyncUpdater,
                        private ProjectModel::Listener
{
public:
    using Work = std::function<juce::Result()>;               // roda na thread do disco, com uma cópia do projeto
    using Done = std::function<void (const juce::Result&)>;   // roda na thread da tela, na ordem em que entrou

    explicit SaveQueue (ProjectModel&);

    /** Espera o que está na fila ir para o disco. As voltas que faltam não são entregues: quem fecha já saiu. */
    ~SaveQueue() override;

    void add (Work, Done);

    /** Há salvamento na fila ou gravando agora. */
    bool busy() const;

    /** Espera tudo ir para o disco e entrega as voltas que faltam, aqui mesmo (thread da tela). Com prazo
        (timeoutMs >= 0), desiste quando ele passa e devolve false: as voltas ficam para depois. */
    bool waitUntilIdle (int timeoutMs = -1);

    /** Quantas mudanças o modelo teve desde que a fila nasceu. Quem tirou a foto compara na volta: se mudou,
        o projeto aberto já não é o que foi gravado e continua "não salvo". */
    std::uint64_t edits() const noexcept   { return editCount; }

    /** Mudança que marca o asterisco sem passar pelo model.changed() (estado de plugin): conta como edição, para a
        volta de um salvar que tirou a foto antes dela não apagar a marca. Só na thread de mensagem. */
    void touch() noexcept   { ++editCount; }

    /** Quantos trabalhos já entraram na fila (só a thread da tela chama add). Quem abre outro projeto compara na
        volta: se entrou um salvar depois da leitura, a troca não acontece, para a volta dele não cair no projeto novo. */
    std::uint64_t added() const noexcept   { return addCount; }

    /** Quantos trabalhos já tiveram a volta entregue (ou sem volta, terminaram). added() - delivered() = ainda na fila. */
    std::uint64_t delivered() const noexcept   { return deliveredCount; }

    /** Roda `f` sem contar as mudanças que ele fizer no modelo (a volta do salvar troca os caminhos dos samples:
        não é edição da pessoa, e o salvar seguinte na fila não pode achar que o projeto mudou). */
    template <typename F>
    void withoutCounting (F&& f)
    {
        quiet = true;
        f();
        quiet = false;
    }

private:
    struct Job
    {
        Work work;
        Done done;
        juce::Result result = juce::Result::ok();
    };

    void run() override;
    void handleAsyncUpdate() override;
    void projectChanged (const ProjectModel&) override   { if (! quiet) ++editCount; }

    ProjectModel& model;
    std::uint64_t editCount = 0, addCount = 0, deliveredCount = 0;
    bool quiet = false;

    juce::CriticalSection lock;
    std::deque<Job> pending, finished;
    bool writing = false;
    juce::WaitableEvent wake, drained { true };   // drained: manual, fica aceso enquanto a fila está vazia

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SaveQueue)
};

/** Os caminhos que o salvar trocou (sample copiado para samples/, absoluto que virou relativo) entre a foto `before`
    e o projeto gravado `after`, aplicados a `into`, o projeto aberto que mudou durante o salvar. O resto de `into`
    fica como está. Devolve quantos caminhos trocou. */
int applySavedPaths (Project before, Project after, Project& into);

} // namespace whynot
