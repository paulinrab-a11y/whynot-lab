#pragma once

#include <JuceHeader.h>
#include "../library/SoundTags.h"

#include "Controls.h"
#include "FavoriteStar.h"
#include "../engine/SoundInfo.h"

#include "Fluid.h"
#include <map>
#include <set>

namespace whynot
{

class AppController;

/** Navegador de sons (Alt+F8): o Kit WHYNOT, a Biblioteca (Músicas/WHYNOT LAB/Biblioteca, onde o
    usuário coloca drum kits, loops e one-shots) e as pastas extras que ele adicionar.

    Clique num som ouve a prévia; setas também. Arraste para o channel rack (canal novo, ou troca
    o sample se soltar no nome) ou para a playlist (clipe de áudio). Duplo clique ou Enter cria um canal.
    A busca procura em todas as pastas, num índice montado em segundo plano.
    A estrela no fim da linha marca o som ou a pasta (kit) como favorito; a estrela do cabeçalho mostra só os favoritos.
    Cada som mostra o BPM e o tom (ou a nota, num one-shot), pelo nome ou pela leitura do áudio em segundo plano
    (bloco 4b, 23/10). O filtro do cabeçalho mostra só os que combinam com o projeto: o tom, o BPM, loops ou one-shots.
*/
class SampleBrowser : public juce::Component,
                      private juce::ListBoxModel,
                      private juce::Timer,
                      private Favorites::Listener
{
public:
    explicit SampleBrowser (AppController&);
    ~SampleBrowser() override;

    std::function<void (const juce::String&, bool isError)> onStatus;

    /** Prefixo da descrição de arrasto: "sample:" + caminho completo do arquivo. */
    static constexpr const char* dragPrefix = "sample:";

    /** Extensões que o navegador mostra e que o rack e a playlist aceitam. */
    static constexpr const char* audioWildcard = "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3";
    static constexpr const char* treeWildcard = "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.mid;*.midi";   // a árvore mostra o MIDI (12/12)

    /** A pasta onde o usuário põe os sons dele (criada na primeira vez). */
    juce::File getLibraryFolder() const;

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

    /** Só os favoritos (a estrela do cabeçalho): as pastas marcadas e os sons marcados. */
    void setFavouritesOnly (bool);
    bool isFavouritesOnly() const noexcept   { return favouritesButton.getToggleState(); }

    /** O filtro (bloco 4b): o tom do projeto (ou também os vizinhos), o BPM perto do projeto, só loops ou só one-shots. */
    void setFilters (soundinfo::KeyFilter, soundinfo::BpmFilter, soundinfo::KindFilter);
    bool isFiltering() const noexcept;

    /** Sons parecidos (08/12): a lista mostra os sons mais perto deste (envelope, bandas e brilho), o mais parecido
        primeiro; soma com os outros filtros. Arquivo vazio = tira. Não fica salvo entre aberturas. */
    void showSimilarTo (const juce::File&);

    /** O filtro por tipo de som (tags dos sons, 16/11): kick, hat, 808... pelo nome e pela pasta, com a correção do
        usuário por cima. 0 = qualquer tipo. Soma com a busca, as #tags e o filtro de tom e BPM. */
    void setTypeFilter (soundtags::Mask);

    /** Para o autoteste: o texto da busca (palavras do nome e #tags), como se fosse digitado. */
    void setSearchForTest (const juce::String& text)   { search.setText (text, juce::dontSendNotification); rebuildRows(); }

    /** Para o autoteste: o índice da busca e do filtro, sem ler as pastas (as de verdade são as suas). */
    void setIndexForTest (juce::Array<juce::File>);

    /** Para o autoteste: a linha desse arquivo ou pasta (-1 = não está na lista) e a lista. */
    int rowOf (const juce::File&) const;

    /** Para o autoteste: a pré-escuta deste som, como um clique na linha (a decodificação corre fora da tela). */
    void previewFileForTest (const juce::File&);
    /** Para o autoteste: chamado quando a prévia terminou de decodificar (antes de ir para a placa). */
    std::function<void (const juce::File&, int samples, double sampleRate)> onPreviewDecodedForTest;

    /** Para o autoteste: a árvore mostra só esta pasta, aberta, como se a pessoa clicasse para abrir (nada vai para as
        configurações do usuário). Pasta vazia volta às pastas de verdade. */
    void showOnlyFolderForTest (const juce::File&);
    juce::ListBox& getList() noexcept        { return list; }

    /** Para o autoteste (24/12): o índice lido em segundo plano como o de verdade, mas desta lista (sem ler pastas). */
    void startIndexingForTest (juce::Array<juce::File> files);
    bool isIndexingForTest() const noexcept   { return indexing; }
    int indexSizeForTest() const noexcept     { return index.size(); }
    /** Para o autoteste: abrir ou fechar esta pasta da árvore, como o clique, e quantas vezes os ajustes foram ao disco. */
    void toggleFolderForTest (const juce::File&);
    int settingsWritesForTest() const noexcept   { return settingsWrites; }

private:
    enum class Kind { root, folder, file, hint, caption };

    struct Node
    {
        Kind kind = Kind::file;
        juce::File file;
        juce::String label, detail;
        int depth = 0;
        bool removable = false;   // pasta extra (sai da lista pelo menu)
    };

    struct Root
    {
        juce::File folder;
        juce::String label;
        bool removable = false;
    };

    class Indexer;

    /** O índice pronto para a busca e o filtro, montado na thread do Indexer (24/12, N7 e N8): o nome, a chave do
        cache de BPM e tom e o tipo de cada som. A tela só troca. */
    struct IndexData
    {
        juce::Array<juce::File> files;
        juce::StringArray names;
        std::vector<juce::String> keys;
        std::vector<soundtags::Tags> tags;
    };
    class Lister;
    class PreviewLoader;

    /** O que tem numa pasta aberta (23/12), lido fora da tela: refazer a lista não toca no disco. */
    struct Listing
    {
        juce::Array<juce::File> folders, files;   // já em ordem e sem os escondidos
        bool ready = false, stale = false, requested = false;
    };

    // juce::ListBoxModel
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void selectedRowsChanged (int lastRowSelected) override;
    void returnKeyPressed (int lastRowSelected) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>&) override;
    juce::String getTooltipForRow (int row) override;

    void timerCallback() override;
    void favoritesChanged() override;

    void loadSettings();
    void saveSettings();
    void saveSettingsSoon();   // abrir e fechar pastas: no máximo uma gravação por segundo, fora do clique (24/12, N2)
    void rebuildRoots();
    void rebuildRows();
    void appendChildren (const juce::File& folder, int depth);
    void requestListing (const juce::File& folder, Listing&);
    void listingReady (const juce::File& folder, juce::Array<juce::File> folders, juce::Array<juce::File> files);
    void previewFrame();
    void startPreview (const juce::File&);
    void previewDecoded (int generation, const juce::File&, juce::AudioBuffer<float>, double sampleRate);
    void toggle (int row);
    void preview (int row);
    void addToRack (const juce::File&);
    void sliceToRack (const juce::File&);
    void addKitToRack (const juce::File& folder);
    void showRowMenu (int row);
    void chooseFolderToAdd();
    void startIndexing (juce::Array<juce::File> presetFiles = {}, bool preset = false);
    void retireIndexer();   // manda parar e não espera: o resultado dele não entra mais
    void indexReady (int generation, IndexData);
    static IndexData indexDataFor (juce::Array<juce::File>);   // as tags pelas regras, sem o usuário; para no pedido de parada
    bool tagPasses (int indexPos, const juce::StringArray& labels) const;
    static void splitSearch (const juce::String& text, juce::StringArray& words, juce::StringArray& labels);
    juce::String typeCaption() const;
    void askNewTag (const juce::File&);
    bool isSearching() const;
    juce::Rectangle<int> searchArea() const;
    void appendFavourites();
    bool canStar (const Node&) const;
    bool isFavourite (const Node&) const;
    void toggleFavourite (const Node&);
    juce::Rectangle<int> starColumn (int width, int height) const;

    // o filtro por tom e BPM (bloco 4b)
    void showFilterMenu();
    void soundsAnalysed();
    bool filterPasses (const SoundInfo&, const std::vector<int>& degrees) const;   // degrees: Project::scaleDegrees do projeto
    juce::String filterCaption() const;
    void updateFilterButton();

    AppController& app;
    std::unique_ptr<juce::PropertiesFile> settings;
    std::vector<Root> roots;
    juce::StringArray extraFolders;
    std::set<juce::String> expanded;
    std::vector<Node> rows;
    std::map<juce::String, Listing> listings;   // pelo caminho da pasta
    std::unique_ptr<Lister> lister;

    juce::Array<juce::File> index;
    juce::StringArray indexNames;               // o nome de cada som do índice, sem a extensão (a busca não recalcula a cada tecla)
    std::vector<juce::String> indexKeys;        // a chave de cada som no cache de BPM e tom (N7: nada de minúsculas a cada tecla)
    std::vector<std::optional<SoundInfo>> indexInfo;   // o que o cache já leu de cada som: o filtro só pergunta pelos outros (N8)
    std::vector<char> indexSettled;             // e se o cache já conferiu o som nesta sessão
    int seenRereads = -1;                       // o rereadCount do cache da última consulta: mudou, pergunta tudo de novo
    int searchGeneration = 0;                   // a busca espera a digitação parar numa biblioteca grande
    std::vector<soundtags::Tags> indexTags;     // o tipo, o BPM e o tom de cada som do índice, pelo nome e pela pasta
    soundtags::Mask typeFilter = 0;             // 0 = qualquer tipo
    std::unique_ptr<juce::AlertWindow> tagDialog;
    std::unique_ptr<Indexer> indexer;
    std::vector<std::unique_ptr<Indexer>> retiredIndexers;   // os que foram mandados parar: a tela não espera (N10)
    int indexGeneration = 0;                    // só o índice do pedido mais novo entra
    bool indexing = false;
    bool settingsDirty = false;
    int settingsWrites = 0;

    juce::String previewPath;
    bool previewing = false;
    bool previewLoading = false;   // decodificando fora da tela: a linha já acende
    int previewGeneration = 0;     // o clique mais novo: o que chega de um anterior é jogado fora
    std::unique_ptr<PreviewLoader> previewLoader;
    juce::uint32 lastSelectionChange = 0;

    IconButton favouritesButton { "Favoritos", Icon::star };
    IconButton filterButton { "Filtrar por tom e BPM", Icon::note };
    soundinfo::KeyFilter keyFilter = soundinfo::KeyFilter::any;
    soundinfo::BpmFilter bpmFilter = soundinfo::BpmFilter::any;
    soundinfo::KindFilter kindFilter = soundinfo::KindFilter::any;
    juce::File similarTo;                      // sons parecidos com este (08/12); vazio = sem
    int filterPending = 0, filterMatched = 0;
    bool rebuildQueued = false;   // com o filtro, a lista se refaz no máximo a cada 250 ms (1 s numa biblioteca grande) enquanto os sons são lidos
    bool restoringSelection = false;   // a lista refeita devolve a seleção ao mesmo arquivo, sem tocar a prévia
    IconButton openButton { "Abrir pasta", Icon::folder };
    IconButton addButton { "Adicionar pasta", Icon::plus };
    juce::TextEditor search;
    juce::ListBox list { "sons", this };
    favui::RowHover hover { list };
    std::unique_ptr<juce::FileChooser> chooser;

    // o fim da prévia apaga o laranja do som no próximo quadro da tela (o Timer de 15 Hz fica de reserva, sem janela)
    fluid::FrameClock frames { *this, [this] (double, double) { previewFrame(); } };

    static constexpr int headerHeight = theme::metric::toolbar, footerHeight = 66, rowHeight = 28, indent = 14;
    static constexpr int maxResults = 500, maxIndexed = 50000;
};

} // namespace whynot
