#pragma once

// Atualização automática (05/12): o app confere se há beta nova nas Releases do GitHub, baixa só os arquivos que
// mudaram, confere o SHA-256 de cada um contra o manifesto e troca os arquivos da pasta do app, com volta atrás.
//
// O manifesto (manifesto.json, ao lado do exe e como arquivo da release) é gerado pelo tools/portatil/manifesto.ps1:
//   { "formato": 1, "versao": "<tag>", "arquivos": [ { "caminho": "WHYNOT LAB.exe", "tamanho": N,
//     "sha256": "<64 hex>", "tag": "<tag da release que guarda o arquivo>" }, ... ] }
// Cada arquivo fica na release como um arquivo chamado pelo próprio sha256. Arquivo que não mudou aponta para a
// release antiga (campo "tag"), então a biblioteca do piano sobe uma vez só.
//
// Confiança: sem assinatura digital, ela vem do HTTPS do github.com/paulinrab-a11y/whynot-lab. O app só monta
// endereços desse repositório (o manifesto não traz URL), confere tamanho e SHA-256 de tudo antes de trocar, e só
// abre o exe depois que ele passou na conferência. Projetos e configurações (Músicas, %APPDATA%) nunca entram: só
// caminhos dentro da pasta do exe, sem "..", sem unidade e fora da pasta .atualizacao.

#include <JuceHeader.h>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace whynot::update
{

struct Entry
{
    juce::String path;      // relativo à pasta do exe, com "/"
    juce::int64 size = 0;
    juce::String sha256;    // 64 hex minúsculos
    juce::String tag;       // release que guarda o arquivo
};

struct Manifest
{
    juce::String version;
    std::vector<Entry> files;
    juce::int64 order = 0;  // "ordem": quando a release foi montada (segundos UTC); 0 = release antiga sem o campo
};

/** true só se a release remota é mais nova que a instalada: nunca volta para uma versão mais velha (24/12), mesmo
    que o GitHub marque uma release antiga como a última. Com "ordem" nos dois, vale a ordem; só um com ela, ele é o
    mais novo (o campo chegou depois); sem ela, a comparação natural das tags (beta-2026-12-24b > beta-2026-12-24).
    Manifesto local estragado (versão vazia): tudo é novo, e a atualização baixa a pasta inteira de novo. */
bool isNewer (const Manifest& remote, const Manifest& local);

/** Lê e confere o manifesto inteiro (formato, versão, caminhos, hashes, tamanhos). Qualquer coisa fora do
    combinado recusa o manifesto todo. */
juce::Result parseManifest (const juce::String& json, Manifest& out);
juce::String toJson (const Manifest&);

bool isSafePath (const juce::String& relativePath);
bool isValidTag (const juce::String& tag);

/** O manifesto da cópia instalada (manifesto.json ao lado do exe). Sem ele, a cópia é de desenvolvimento e a
    atualização automática fica desligada. Estragado (existe e não se lê): devolve um manifesto vazio, e a próxima
    atualização baixa e confere tudo, em vez de a cópia nunca mais se atualizar (24/12). */
juce::File localManifestFile (const juce::File& appFolder);
juce::Result readLocal (const juce::File& appFolder, Manifest& out);

/** De onde vêm os bytes. O de produção só fala com o GitHub do projeto; o de pasta é do autoteste e do teste
    de ponta a ponta (--atualizar-de), e confere tudo do mesmo jeito. */
struct Source
{
    virtual ~Source() = default;
    virtual juce::Result fetchManifest (juce::String& json) = 0;
    /** progress(bytes lidos até agora) devolve false para cancelar. */
    virtual juce::Result fetchFile (const Entry&, juce::OutputStream&, const std::function<bool (juce::int64)>& progress) = 0;
};

std::unique_ptr<Source> githubSource();
std::unique_ptr<Source> folderSource (const juce::File& folder);

/** O endereço de um arquivo da release (o githubSource só pede endereços montados aqui). */
juce::String githubFileUrl (const Entry&);

struct Plan
{
    Manifest remote;
    std::vector<Entry> toDownload;     // mudou, é novo ou falta na pasta
    juce::int64 bytes = 0;
    juce::String blocked;              // não dá para instalar daqui (pasta sem permissão): o motivo e o que fazer
};

/** Uma atualização por pasta de cada vez (24/12): duas janelas abertas não baixam nem trocam juntas. A trava é do
    sistema (some sozinha se o app cair). waitMs = 0: não espera. */
class UpdateLock
{
public:
    UpdateLock (const juce::File& appFolder, int waitMs);
    ~UpdateLock();
    bool locked() const noexcept { return ok; }

private:
    juce::InterProcessLock lock;
    bool ok = false;
    JUCE_DECLARE_NON_COPYABLE (UpdateLock)
};

/** A pasta do app aceita criar e renomear arquivos? (Em Arquivos de Programas, sem administrador, não.) */
bool folderAcceptsWrites (const juce::File& appFolder);

/** Compara o local com o novo. Arquivo com o mesmo sha256 no manifesto local e o mesmo tamanho no disco fica.
    O que saiu do manifesto novo não é apagado: a release do CI vem sem o piano, e apagar levaria o piano de quem
    instalou o pacote com ele. */
Plan makePlan (const Manifest& local, const Manifest& remote, const juce::File& appFolder);

/** Baixa o que falta para .atualizacao/baixando/ e confere tamanho e SHA-256 de cada arquivo; no fim guarda lá o
    manifesto novo. Arquivo que falhou é apagado; nada da pasta do app muda aqui. progress(feito, total) devolve
    false para cancelar. Antes de baixar, confere o espaço livre; outra janela baixando = erro (UpdateLock). */
juce::Result download (const Plan&, Source&, const juce::File& appFolder,
                       const std::function<bool (juce::int64, juce::int64)>& progress = {});

/** Troca os arquivos: confere de novo o SHA-256 de tudo que foi baixado e grava o diário da troca
    (.atualizacao/troca.txt). Depois, 1) cada arquivo novo vai para o lado do seu lugar (<nome>.wnl-novo), 2) só
    renomeações: o antigo vai para .atualizacao/antigo-*, o novo entra no lugar, 3) o manifesto local, 4) o diário
    sai: é aí que a troca vale. Qualquer falha desfaz o que já trocou; se o PC desligar no meio, a próxima partida
    desfaz pelo diário (recoverInterrupted). Quem chama segura a UpdateLock. */
juce::Result install (const Plan&, const juce::File& appFolder);

/** O que o --instalar-atualizacao faz na partida, antes de carregar qualquer coisa (o app antigo já fechou e
    nenhum arquivo está aberto): com a trava da pasta, lê o manifesto baixado, refaz o plano e instala. Um
    manifesto baixado que não é mais novo que o instalado é jogado fora, sem trocar nada. */
juce::Result installStaged (const juce::File& appFolder);

/** Uma troca interrompida (o PC desligou, o app foi morto no meio): o diário ficou, e a versão de antes volta
    inteira, antes de qualquer arquivo da pasta abrir. exeChanged: o exe voltou a ser o antigo, e quem está rodando
    pode ser o novo que acabou de sair: Main.cpp abre o que voltou e sai. */
struct Recovery
{
    juce::String message;   // vazio = não havia nada a desfazer
    bool exeChanged = false;
};
Recovery recoverInterrupted (const juce::File& appFolder);

/** A versão nova que cai ao abrir (25/12). Depois de uma troca, .atualizacao/prova.txt guarda onde está a versão de
    antes até a nova se provar (tela pronta e alguns segundos de pé). Cada partida da janela conta como não provada;
    fechar pelo usuário desconta. Duas partidas que caíram seguidas: a próxima pergunta se volta à anterior. Nunca
    volta sem perguntar; só arquivos da release entram na volta. */
enum class TrialStart { none, counted, offerRollback };

/** Na partida da janela, antes do motor: conta esta partida, ou pede a pergunta (offerRollback, sem contar). */
TrialStart beginTrialStart (const juce::File& appFolder);
/** Fechou pelo usuário antes da prova: esta partida não foi queda. */
void endTrialStartCleanly (const juce::File& appFolder);
/** A versão nova se provou: solta a cópia de antes (o espaço volta). */
void confirmTrial (const juce::File& appFolder);
/** A pessoa disse que não quer voltar: zera as quedas, e a pergunta só volta depois de mais duas. */
void keepTrial (const juce::File& appFolder);
/** A pessoa disse que quer voltar: a versão de antes volta inteira e a nova fica anotada como recusada (a
    conferência não a oferece de novo; uma mais nova, sim). exeChanged como no recoverInterrupted. */
juce::Result rollbackTrial (const juce::File& appFolder, bool& exeChanged, int waitForOthersMs = 25000);

/** O que a pessoa lê quando a volta não deu: o motivo e onde baixar uma versão que abre. */
juce::String rollbackFailedText (const juce::Result& r);
/** A versão que caiu e foi desfeita (vazio = nenhuma). */
juce::String refusedVersion (const juce::File& appFolder);

/** Só o autoteste: chamado a cada passo da troca ("preparou <caminho>", "trocou <caminho>", "manifesto"); true
    para ali mesmo, sem desfazer nada, como se o PC tivesse desligado. */
std::function<bool (const juce::String& step)>& swapStepHookForTest();

/** (autoteste) Faz a troca guardar o antigo por cópia, como num disco sem hard link (pendrive exFAT). */
bool& noHardLinkForTest();

/** Recado da instalação na partida para o pé da janela (vazio = nada a dizer). Só na thread de mensagem. */
juce::String& startupNotice();

/** Linhas para o log da sessão, de antes de o log abrir (a partida que desfaz uma troca roda antes dele). */
juce::StringArray& startupLog();

/** Na partida: apaga as cópias antigas (o exe antigo já fechou). O que foi baixado e não instalou fica para a
    próxima vez (não baixa de novo o que já passou na conferência). Com um diário de troca pendente, não apaga nada:
    a cópia antiga é o que a recoverInterrupted põe de volta. */
void cleanup (const juce::File& appFolder);

/** O recado da troca que rodou de uma cópia do exe (.atualizacao/instalador) e não deu certo: ela abre o exe da
    pasta, que mostra o recado na partida. */
void saveNotice (const juce::File& appFolder, const juce::String& text);
juce::String takeSavedNotice (const juce::File& appFolder);

juce::String sha256Of (const juce::File&);

//==============================================================================
/** Conferir e baixar fora da thread de mensagem; as respostas chegam na thread de mensagem. */
class Checker
{
public:
    struct Found
    {
        bool ok = false;           // a conferência rodou (sem rede ou manifesto ruim = false)
        bool available = false;    // há versão nova
        juce::String localVersion, message;
        Plan plan;
    };

    Checker (juce::File appFolder, std::function<std::unique_ptr<Source>()> makeSource);
    ~Checker();

    void check (std::function<void (const Found&)> done);
    void download (Plan, std::function<void (float)> progress, std::function<void (juce::Result)> done);

    /** Abre uma cópia do exe (.atualizacao/instalador) com --instalar-atualizacao --pasta-app, que espera este
        processo fechar, troca os arquivos e abre o exe da pasta. Sem a cópia, o próprio exe da pasta. Quem chama sai
        do app logo depois (já perguntou do projeto não salvo). */
    bool restartToInstall() const;
    bool isBusy() const noexcept { return busy; }

private:
    void run (std::function<void()>);

    juce::File appFolder;
    std::function<std::unique_ptr<Source>()> makeSource;
    std::atomic<bool> busy { false };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    std::unique_ptr<juce::Thread> worker;
};

/** --atualizar-de <pasta>: confere, baixa e instala de uma release falsa numa pasta, sem abrir janela (o mesmo
    caminho do botão, menos a rede).
    Devolve 0 com a atualização instalada, 1 sem nada a fazer, 2 com erro (a pasta do app fica como estava). */
int runFromFolder (const juce::File& releaseFolder, const juce::File& appFolder);

} // namespace whynot::update
