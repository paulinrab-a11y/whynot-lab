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
};

/** Lê e confere o manifesto inteiro (formato, versão, caminhos, hashes, tamanhos). Qualquer coisa fora do
    combinado recusa o manifesto todo. */
juce::Result parseManifest (const juce::String& json, Manifest& out);
juce::String toJson (const Manifest&);

bool isSafePath (const juce::String& relativePath);
bool isValidTag (const juce::String& tag);

/** O manifesto da cópia instalada (manifesto.json ao lado do exe). Sem ele, a cópia é de desenvolvimento e a
    atualização automática fica desligada. */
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
};

/** Compara o local com o novo. Arquivo com o mesmo sha256 no manifesto local e o mesmo tamanho no disco fica.
    O que saiu do manifesto novo não é apagado: a release do CI vem sem o piano, e apagar levaria o piano de quem
    instalou o pacote com ele. */
Plan makePlan (const Manifest& local, const Manifest& remote, const juce::File& appFolder);

/** Baixa o que falta para .atualizacao/baixando/ e confere tamanho e SHA-256 de cada arquivo; no fim guarda lá o
    manifesto novo. Arquivo que falhou é apagado; nada da pasta do app muda aqui. progress(feito, total) devolve
    false para cancelar. */
juce::Result download (const Plan&, Source&, const juce::File& appFolder,
                       const std::function<bool (juce::int64, juce::int64)>& progress = {});

/** Troca os arquivos: confere de novo o SHA-256 de tudo que foi baixado, o antigo vai para .atualizacao/antigo-*,
    o novo entra no lugar, o manifesto local por último. Qualquer falha desfaz o que já trocou e a pasta fica como
    estava. */
juce::Result install (const Plan&, const juce::File& appFolder);

/** O que o --instalar-atualizacao faz na partida, antes de carregar qualquer coisa (o app antigo já fechou e
    nenhum arquivo está aberto): lê o manifesto baixado, refaz o plano e instala. */
juce::Result installStaged (const juce::File& appFolder);

/** Recado da instalação na partida para o pé da janela (vazio = nada a dizer). Só na thread de mensagem. */
juce::String& startupNotice();

/** Na partida: apaga as cópias antigas (o exe antigo já fechou). O que foi baixado e não instalou fica para a
    próxima vez (não baixa de novo o que já passou na conferência). */
void cleanup (const juce::File& appFolder);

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
        bool devCopy = false;      // sem manifesto local: cópia de desenvolvimento
        juce::String localVersion, message;
        Plan plan;
    };

    Checker (juce::File appFolder, std::function<std::unique_ptr<Source>()> makeSource);
    ~Checker();

    void check (std::function<void (const Found&)> done);
    void download (Plan, std::function<void (float)> progress, std::function<void (juce::Result)> done);

    /** Reabre o exe desta pasta com --instalar-atualizacao, que espera este processo fechar. Quem chama sai do app
        logo depois (já perguntou do projeto não salvo). */
    bool restartToInstall() const;
    bool isBusy() const noexcept { return busy; }

    const juce::File& getAppFolder() const noexcept { return appFolder; }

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
