#include "SampleBrowser.h"
#include "StemsUi.h"
#include "../engine/MidiPreview.h"
#include "Theme.h"
#include "../common/SettingsFolder.h"
#include "fx/FxWidgets.h"
#include "../app/AppController.h"
#include "../common/StopThread.h"

namespace whynot
{

namespace
{
    juce::var args (std::initializer_list<std::pair<const char*, juce::var>> kv)
    {
        auto o = new juce::DynamicObject();
        for (auto& [k, v] : kv) o->setProperty (k, v);
        return juce::var (o);
    }

    bool byName (const juce::File& a, const juce::File& b)
    {
        return a.getFileName().compareNatural (b.getFileName()) < 0;
    }
}

//==============================================================================
/** Lê o que tem numa pasta (as subpastas e os sons), fora da tela (23/12). Antes, abrir uma pasta e refazer a lista
    (cada letra da busca, cada estrela, cada BPM lido) liam o disco na thread da tela: com milhares de sons, trancos. */
class SampleBrowser::Lister : public juce::Thread
{
public:
    explicit Lister (juce::Component::SafePointer<SampleBrowser> ownerToNotify)
        : juce::Thread ("WHYNOT pastas de sons"), owner (ownerToNotify)
    {
    }

    void request (const juce::File& folder)
    {
        {
            const juce::ScopedLock sl (lock);
            queue.addIfNotAlreadyThere (folder);
        }

        notify();
    }

    void run() override
    {
        while (! threadShouldExit())
        {
            juce::File folder;

            {
                const juce::ScopedLock sl (lock);

                if (! queue.isEmpty())
                    folder = queue.removeAndReturn (0);
            }

            if (folder == juce::File())
            {
                wait (-1);
                continue;
            }

            juce::Array<juce::File> folders, files;

            // o "escondido" vem junto da leitura da pasta: nada de perguntar ao disco arquivo por arquivo
            for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*", juce::File::findDirectories))
                if (! entry.isHidden())
                    folders.add (entry.getFile());

            for (const auto& entry : juce::RangedDirectoryIterator (folder, false, treeWildcard, juce::File::findFiles))
            {
                if (threadShouldExit())
                    return;

                if (! entry.isHidden())
                    files.add (entry.getFile());
            }

            std::sort (folders.begin(), folders.end(), byName);
            std::sort (files.begin(), files.end(), byName);

            juce::MessageManager::callAsync ([target = owner, folder, folders = std::move (folders), files = std::move (files)]() mutable
            {
                if (target != nullptr)
                    target->listingReady (folder, std::move (folders), std::move (files));
            });
        }
    }

private:
    juce::Component::SafePointer<SampleBrowser> owner;
    juce::CriticalSection lock;
    juce::Array<juce::File> queue;
};

//==============================================================================
/** A pré-escuta decodifica fora da tela (achado N1, 23/12): um MP3 ou FLAC longo, ou um arquivo no OneDrive ou num
    disco lento, segurava a tela a cada clique ou seta na lista. Só o pedido mais novo vale: um clique em outro som
    interrompe a leitura do anterior entre um segundo e o próximo. */
class SampleBrowser::PreviewLoader : public juce::Thread
{
public:
    PreviewLoader (juce::AudioFormatManager& formatsToUse, juce::Component::SafePointer<SampleBrowser> ownerToNotify)
        : juce::Thread ("WHYNOT previa de sons"), formats (formatsToUse), owner (ownerToNotify)
    {
    }

    void request (const juce::File& file, double bpm, int generation)
    {
        {
            const juce::ScopedLock sl (lock);
            wanted = file;
            wantedBpm = bpm;
            wantedGeneration = generation;
        }

        notify();
    }

    void cancel (int generation)
    {
        const juce::ScopedLock sl (lock);
        wanted = juce::File();
        wantedGeneration = generation;
    }

    void run() override
    {
        while (! threadShouldExit())
        {
            juce::File file;
            double bpm = 140.0;
            int generation = 0;

            {
                const juce::ScopedLock sl (lock);
                file = std::exchange (wanted, juce::File());
                bpm = wantedBpm;
                generation = wantedGeneration;
            }

            if (file == juce::File())
            {
                wait (-1);
                continue;
            }

            juce::AudioBuffer<float> audio;
            double rate = 0.0;

            if (midipreview::isMidiFile (file))
            {
                rate = 48000.0;
                audio = midipreview::render (file, rate, bpm);   // as notas num timbre simples, no andamento do arquivo
            }
            else if (std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
                     reader != nullptr && reader->sampleRate > 0.0 && reader->lengthInSamples > 0)
            {
                rate = reader->sampleRate;
                const auto numFrames = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (maxSeconds * rate));
                const int channels = (int) juce::jlimit (1u, 2u, reader->numChannels);
                audio.setSize (channels, numFrames);
                const int chunk = (int) rate;   // um segundo por vez: entre um e outro, vê se veio um clique mais novo

                for (int pos = 0; pos < numFrames; pos += chunk)
                {
                    if (threadShouldExit() || superseded (generation))
                        break;

                    reader->read (&audio, pos, juce::jmin (chunk, numFrames - pos), pos, true, channels > 1);
                }
            }

            if (threadShouldExit())
                return;

            if (superseded (generation))
                continue;

            juce::MessageManager::callAsync ([target = owner, generation, file, audio = std::move (audio), rate]() mutable
            {
                if (target != nullptr)
                    target->previewDecoded (generation, file, std::move (audio), rate);
            });
        }
    }

private:
    bool superseded (int generation) const
    {
        const juce::ScopedLock sl (lock);
        return wantedGeneration != generation;
    }

    static constexpr double maxSeconds = 30.0;   // o mesmo teto do PreviewPlayer (ele também corta)

    juce::AudioFormatManager& formats;
    juce::Component::SafePointer<SampleBrowser> owner;
    juce::CriticalSection lock;
    juce::File wanted;
    double wantedBpm = 140.0;
    int wantedGeneration = 0;
};

//==============================================================================
/** Lê todas as pastas em segundo plano e devolve a lista de sons para a busca. Mandado parar, sai sem entregar: a
    tela não espera por ele (24/12, N10), e o resultado de um índice velho não entra (a geração). */
class SampleBrowser::Indexer : public juce::Thread
{
public:
    Indexer (juce::Array<juce::File> foldersToScan, juce::Array<juce::File> presetFiles, int generationToReport,
             juce::Component::SafePointer<SampleBrowser> ownerToNotify)
        : juce::Thread ("WHYNOT indice de sons"), folders (std::move (foldersToScan)), preset (std::move (presetFiles)),
          generation (generationToReport), owner (ownerToNotify)
    {
    }

    void run() override
    {
        // o autoteste: a lista já vem pronta, o resto é igual
        juce::Array<juce::File> found (std::move (preset));

        for (auto& folder : folders)
        {
            for (const auto& entry : juce::RangedDirectoryIterator (folder, true, audioWildcard, juce::File::findFiles))
            {
                if (threadShouldExit() || found.size() >= maxIndexed)
                    break;

                if (! entry.isHidden())
                    found.add (entry.getFile());
            }
        }

        if (threadShouldExit())
            return;

        // o nome, a chave do cache e o tipo de cada som (tags, 16/11): aqui, uma vez, e não a cada tecla da busca
        auto data = indexDataFor (std::move (found));

        if (threadShouldExit())
            return;

        juce::MessageManager::callAsync ([target = owner, generation = generation, data = std::move (data)]() mutable
        {
            if (auto* browser = target.getComponent())
                browser->indexReady (generation, std::move (data));
        });
    }

private:
    juce::Array<juce::File> folders, preset;
    int generation = 0;
    juce::Component::SafePointer<SampleBrowser> owner;
};

//==============================================================================
SampleBrowser::SampleBrowser (AppController& a) : app (a)
{
    juce::PropertiesFile::Options options;
    options.applicationName = "Navegador";
    options.filenameSuffix = ".settings";
    options.folderName = settingsFolderName();
    options.osxLibrarySubFolder = "Application Support";
    settings = std::make_unique<juce::PropertiesFile> (options);

    getLibraryFolder().createDirectory();
    loadSettings();

    openButton.setTooltip ("Abrir a Biblioteca no Explorer: coloque ali seus drum kits, loops e one-shots"_t);
    openButton.onClick = [this] { getLibraryFolder().startAsProcess(); };

    addButton.setTooltip ("Adicionar outra pasta de sons à lista"_t);
    addButton.onClick = [this] { chooseFolderToAdd(); };

    filterButton.setTooltip ("Filtrar pelo tom e pelo BPM do projeto, ou só loops ou só one-shots"_t);
    filterButton.setNeutralWhenOn (true);
    filterButton.onClick = [this] { showFilterMenu(); };
    updateFilterButton();

    // a leitura dos sons (BPM e tom) termina em segundo plano: a lista acende as etiquetas (ou refaz o filtro)
    if (auto* cache = app.soundInfo())
        cache->onAnalysed = [safe = juce::Component::SafePointer<SampleBrowser> (this)] { if (safe != nullptr) safe->soundsAnalysed(); };

    favouritesButton.setTooltip ("Só os favoritos: as pastas de kit e os sons marcados com a estrela do fim da linha"_t);
    favouritesButton.setClickingTogglesState (true);
    favouritesButton.onClick = [this] { setFavouritesOnly (favouritesButton.getToggleState()); };

    search.setTextToShowWhenEmpty ("Buscar som", theme::colour::textFaint);
    search.setFont (theme::font (theme::type::body));
    search.setIndents (32, 8);
    search.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    search.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    search.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    search.onTextChange = [this]
    {
        // numa biblioteca grande (dezenas de milhares de sons), a lista espera 150 ms sem tecla: digitar não engasga
        if (index.size() < 5000)
            return rebuildRows();

        juce::Timer::callAfterDelay (150, [safe = juce::Component::SafePointer<SampleBrowser> (this), generation = ++searchGeneration]
        {
            if (safe != nullptr && safe->searchGeneration == generation)
                safe->rebuildRows();
        });
    };
    search.onEscapeKey = [this] { search.clear(); rebuildRows(); };
    search.onReturnKey = [this]
    {
        // Enter na busca leva para a lista, já no primeiro som achado
        list.grabKeyboardFocus();

        for (int i = 0; i < (int) rows.size(); ++i)
            if (rows[(size_t) i].kind == Kind::file) { list.selectRow (i); break; }
    };

    list.setRowHeight (rowHeight);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    list.setMultipleSelectionEnabled (false);

    addAndMakeVisible (favouritesButton);
    addAndMakeVisible (filterButton);
    addAndMakeVisible (openButton);
    addAndMakeVisible (addButton);
    addAndMakeVisible (search);
    addAndMakeVisible (list);
    Favorites::get().addListener (this);

    rebuildRoots();
    rebuildRows();
}

SampleBrowser::~SampleBrowser()
{
    Favorites::get().removeListener (this);
    stopTimer();

    if (auto* cache = app.soundInfo())
        cache->onAnalysed = nullptr;

    if (settingsDirty)
        saveSettings();

    retireIndexer();

    for (auto& old : retiredIndexers)
        whynot::stopThreadWithoutKilling (*old, 3000);   // já mandados parar: saem no próximo arquivo

    if (lister != nullptr)
        whynot::stopThreadWithoutKilling (*lister, 3000);

    if (previewLoader != nullptr)
        whynot::stopThreadWithoutKilling (*previewLoader, 3000);

    list.setModel (nullptr);
}

juce::File SampleBrowser::getLibraryFolder() const
{
    return app.getDefaultProjectsFolder().getChildFile ("Biblioteca");
}

//==============================================================================
void SampleBrowser::loadSettings()
{
    extraFolders = juce::StringArray::fromLines (settings->getValue ("extraFolders"));
    extraFolders.removeEmptyStrings();
    keyFilter = (soundinfo::KeyFilter) juce::jlimit (0, 2, settings->getIntValue ("keyFilter", 0));
    bpmFilter = (soundinfo::BpmFilter) juce::jlimit (0, 1, settings->getIntValue ("bpmFilter", 0));
    kindFilter = (soundinfo::KindFilter) juce::jlimit (0, 2, settings->getIntValue ("kindFilter", 0));

    if (settings->containsKey ("expanded"))
    {
        for (auto& path : juce::StringArray::fromLines (settings->getValue ("expanded")))
            if (path.isNotEmpty())
                expanded.insert (path);
    }
    else
    {
        // primeira vez: kit e biblioteca já abertos
        expanded.insert (app.getKitFolder().getFullPathName());
        expanded.insert (getLibraryFolder().getFullPathName());
    }
}

void SampleBrowser::saveSettingsSoon()
{
    // (24/12, achado N2) cada pasta aberta ou fechada gravava o .settings no clique: com a pasta de dados no OneDrive ou
    // num disco lento, um tranco por clique. Agora uma gravação no máximo por segundo, e a última sai no destrutor.
    if (std::exchange (settingsDirty, true))
        return;

    juce::Timer::callAfterDelay (1000, [safe = juce::Component::SafePointer<SampleBrowser> (this)]
    {
        if (safe != nullptr && safe->settingsDirty)
            safe->saveSettings();
    });
}

void SampleBrowser::saveSettings()
{
    settingsDirty = false;
    ++settingsWrites;
    juce::StringArray open;
    for (auto& path : expanded)
        open.add (path);

    settings->setValue ("extraFolders", extraFolders.joinIntoString ("\n"));
    settings->setValue ("expanded", open.joinIntoString ("\n"));
    settings->setValue ("keyFilter", (int) keyFilter);
    settings->setValue ("bpmFilter", (int) bpmFilter);
    settings->setValue ("kindFilter", (int) kindFilter);
    settings->saveIfNeeded();
}

void SampleBrowser::rebuildRoots()
{
    roots.clear();

    if (const auto kit = app.getKitFolder(); kit.isDirectory())
        roots.push_back ({ kit, "Kit WHYNOT", false });

    roots.push_back ({ getLibraryFolder(), "Biblioteca", false });

    for (auto& path : extraFolders)
        if (const juce::File folder (path); folder.isDirectory())
            roots.push_back ({ folder, folder.getFileName(), true });
}

bool SampleBrowser::isSearching() const
{
    return search.getText().trim().isNotEmpty() || typeFilter != 0;
}

void SampleBrowser::rebuildRows()
{
    // a linha escolhida segue o arquivo: a lista do filtro cresce enquanto a leitura corre
    const int selectedRow = list.getSelectedRow();
    const auto selectedFile = juce::isPositiveAndBelow (selectedRow, (int) rows.size()) ? rows[(size_t) selectedRow].file : juce::File();

    rows.clear();
    filterPending = filterMatched = 0;

    if (isFiltering() && ! isFavouritesOnly())
    {
        // o filtro do tom e do BPM: todas as pastas (e as palavras da busca, se houver); o que ainda não foi lido entra
        // na fila, na ordem do índice, e aparece quando a leitura disser que combina
        juce::StringArray words, labels;   // as palavras do nome e as #tags do usuário
        splitSearch (search.getText(), words, labels);
        auto* cache = app.soundInfo();
        std::vector<juce::File> wanted;

        // (24/12, achados N7 e N8) só pergunta ao cache pelos sons que ainda podem mudar (não lidos ou não conferidos),
        // pelas chaves prontas do índice: com a biblioteca lida, refazer a lista não copia 50 mil leituras nem põe
        // 50 mil caminhos em minúsculas a cada aviso da leitura
        if (cache != nullptr)
        {
            // um som já lido mudou no disco e foi lido de novo (o browser.find, o browser.info): a leitura guardada aqui
            // ficou velha, e o filtro seguiria com o BPM, o tom e o tipo antigos
            if (const int rereads = cache->rereadCount(); rereads != seenRereads)
            {
                seenRereads = rereads;
                std::fill (indexSettled.begin(), indexSettled.end(), (char) 0);
            }

            std::vector<int> ask;
            std::vector<juce::String> keys;

            for (int i = 0; i < index.size(); ++i)
            {
                const auto& known = indexInfo[(size_t) i];

                if (! indexSettled[(size_t) i] || ! known.has_value() || ! known->analysed)
                {
                    ask.push_back (i);
                    keys.push_back (indexKeys[(size_t) i]);
                }
            }

            auto status = cache->statusOf (keys);   // uma trava só

            for (size_t k = 0; k < ask.size(); ++k)
            {
                indexInfo[(size_t) ask[k]] = std::move (status[k].info);
                indexSettled[(size_t) ask[k]] = status[k].settled ? 1 : 0;
            }
        }

        // sons parecidos (08/12): sem a impressão da referência ainda, a lista espera a leitura dela
        std::vector<float> refPrint;
        std::vector<std::pair<float, Node>> ranked;

        if (similarTo != juce::File() && cache != nullptr)
            if (auto ref = cache->find (similarTo); ref.has_value() && ref->analysed)
                refPrint = ref->print;

        const bool waitingForReference = similarTo != juce::File() && refPrint.empty();
        // (25/12) os graus da escala do projeto uma vez por lista, não um vetor novo por som (50 mil por aviso da leitura)
        const auto degrees = Project::scaleDegrees (app.getModel().get().scale);

        for (int i = 0; i < index.size() && cache != nullptr; ++i)
        {
            const auto& f = index.getReference (i);
            const auto& info = indexInfo[(size_t) i];
            bool matches = true;

            if (! words.isEmpty())
            {
                const auto& name = indexNames.getReference (i);

                for (auto& w : words)
                    if (! name.containsIgnoreCase (w)) { matches = false; break; }
            }

            if (! matches || ! tagPasses (i, labels))
                continue;

            const bool read = info.has_value() && info->analysed;

            if (! read || indexSettled[(size_t) i] == 0)
            {
                if ((int) wanted.size() < SoundInfoCache::maxQueue)
                    wanted.push_back (f);

                if (! read)
                {
                    ++filterPending;
                    continue;
                }
            }

            if (! filterPasses (*info, degrees))
                continue;

            if (similarTo != juce::File())
            {
                if (! waitingForReference && f != similarTo && ! info->print.empty())
                {
                    ++filterMatched;
                    ranked.push_back ({ soundinfo::distance (refPrint, info->print),
                                        Node { Kind::file, f, f.getFileNameWithoutExtension(), f.getParentDirectory().getFileName(), 0 } });
                }

                continue;
            }

            if (++filterMatched <= maxResults)
                rows.push_back ({ Kind::file, f, f.getFileNameWithoutExtension(), f.getParentDirectory().getFileName(), 0 });
        }

        std::stable_sort (ranked.begin(), ranked.end(), [] (const auto& x, const auto& y) { return x.first < y.first; });

        for (size_t i = 0; i < ranked.size() && (int) i < maxResults; ++i)
            rows.push_back (ranked[i].second);

        if (cache != nullptr)
            cache->requestMany (wanted);   // o resto entra quando a fila esvaziar (o aviso refaz a lista)

        juce::String caption = filterMatched == 0 ? (indexing || filterPending > 0 || waitingForReference ? "Lendo os sons..."_t : "Nada combina com o filtro"_t)
                                                  : juce::String (filterMatched) + (filterMatched == 1 ? " som combina" : " sons combinam");
        caption << ": " << filterCaption();

        if (filterPending > 0)
            caption << " (lendo mais " << juce::String (filterPending) << ")";

        rows.insert (rows.begin(), Node { Kind::caption, {}, caption });
    }
    else if (isSearching())
    {
        juce::StringArray words, labels;   // as palavras do nome e as #tags do usuário
        splitSearch (search.getText(), words, labels);
        int found = 0;

        // só os favoritos: um conjunto (o índice pode ter 50 mil sons), em minúsculas como o Windows compara
        const bool onlyFavourites = isFavouritesOnly();
        std::set<juce::String> favourites;

        for (auto& path : Favorites::get().list (Favorites::Kind::sample))
            favourites.insert (path.toLowerCase());

        for (int i = 0; i < index.size(); ++i)
        {
            const auto& f = index.getReference (i);

            if (onlyFavourites && favourites.count (indexKeys[(size_t) i]) == 0)   // a chave já é o caminho em minúsculas
                continue;

            const auto& name = indexNames.getReference (i);
            bool matches = true;

            for (auto& w : words)
                if (! name.containsIgnoreCase (w)) { matches = false; break; }

            if (! matches || ! tagPasses (i, labels))
                continue;

            if (++found <= maxResults)
                rows.push_back ({ Kind::file, f, name, f.getParentDirectory().getFileName(), 0 });
        }

        juce::String caption;
        if (found == 0)               caption = indexing ? "Lendo as pastas..."_t : (typeFilter != 0 || ! labels.isEmpty() ? "Nada com esse tipo ou tag"_t : "Nada com esse nome"_t);
        else if (found > maxResults)  caption = juce::String (found) + " sons (mostrando " + juce::String (maxResults) + ")";
        else                          caption = juce::String (found) + (found == 1 ? " som" : " sons");

        if (typeFilter != 0)
            caption << " · tipo: " << typeCaption();

        rows.insert (rows.begin(), Node { Kind::caption, {}, caption });
    }
    else if (isFavouritesOnly())
    {
        appendFavourites();
    }
    else
    {
        for (auto& r : roots)
        {
            rows.push_back ({ Kind::root, r.folder, r.label, {}, 0, r.removable });

            if (expanded.count (r.folder.getFullPathName()) > 0)
                appendChildren (r.folder, 1);
        }
    }

    list.updateContent();

    if (selectedFile != juce::File())
    {
        const juce::ScopedValueSetter<bool> quiet (restoringSelection, true);   // sem tocar a prévia de novo
        const int now = rowOf (selectedFile);

        if (now >= 0 && now != selectedRow)
            list.selectRow (now, true);
        else if (now < 0)
            list.deselectAllRows();
    }

    list.repaint();
}

void SampleBrowser::appendChildren (const juce::File& folder, int depth)
{
    // o conteúdo vem da leitura fora da tela; na primeira vez a linha avisa, e a lista se refaz quando ele chega.
    // Uma pasta lida de novo (aberta outra vez, o painel reaberto) mostra a leitura de antes enquanto isso.
    auto& listing = listings[folder.getFullPathName()];   // as referências do std::map sobrevivem às pastas de dentro

    if (! listing.ready || listing.stale)
        requestListing (folder, listing);

    if (! listing.ready)
    {
        rows.push_back ({ Kind::hint, {}, "Lendo a pasta..."_t, {}, depth });
        return;
    }

    const auto& folders = listing.folders;
    const auto& files = listing.files;

    if (folders.isEmpty() && files.isEmpty())
    {
        rows.push_back ({ Kind::hint, {}, folder == getLibraryFolder()
                                              ? "Pasta vazia. Abra com o botão da pasta, lá em cima, e coloque seus kits aqui."_t
                                              : "Nenhum som nesta pasta"_t, {}, depth });
        return;
    }

    for (auto& f : folders)
    {
        rows.push_back ({ Kind::folder, f, f.getFileName(), {}, depth });

        if (depth < 12 && expanded.count (f.getFullPathName()) > 0)
            appendChildren (f, depth + 1);
    }

    for (auto& f : files)
        rows.push_back ({ Kind::file, f, f.getFileNameWithoutExtension(), f.getFileExtension().substring (1).toUpperCase(), depth });
}

void SampleBrowser::requestListing (const juce::File& folder, Listing& listing)
{
    if (listing.requested)
        return;

    listing.requested = true;

    if (lister == nullptr)
    {
        lister = std::make_unique<Lister> (juce::Component::SafePointer<SampleBrowser> (this));
        lister->startThread (juce::Thread::Priority::normal);
    }

    lister->request (folder);
}

void SampleBrowser::listingReady (const juce::File& folder, juce::Array<juce::File> folders, juce::Array<juce::File> files)
{
    auto& listing = listings[folder.getFullPathName()];
    const bool same = listing.ready && listing.folders == folders && listing.files == files;
    listing.folders = std::move (folders);
    listing.files = std::move (files);
    listing.ready = true;
    listing.stale = listing.requested = false;

    if (! same)
        rebuildRows();
}

void SampleBrowser::appendFavourites()
{
    // Pastas (kits) primeiro, abrindo como na árvore; depois os sons, com a pasta de cada um à direita.
    // O que foi apagado ou desconectado do disco não aparece, mas continua marcado (pode voltar).
    auto& favourites = Favorites::get();
    juce::Array<juce::File> folders, files;

    for (auto& path : favourites.list (Favorites::Kind::folder))
        if (const juce::File f (path); f.isDirectory())
            folders.add (f);

    for (auto& path : favourites.list (Favorites::Kind::sample))
        if (const juce::File f (path); f.existsAsFile())
            files.add (f);

    if (folders.isEmpty() && files.isEmpty())
    {
        rows.push_back ({ Kind::hint, {}, "Nenhum favorito ainda. Passe o mouse num som ou numa pasta e clique na estrela do fim da linha."_t,
                          {}, 0 });
        return;
    }

    std::sort (folders.begin(), folders.end(), byName);
    std::sort (files.begin(), files.end(), byName);

    if (! folders.isEmpty())
    {
        rows.push_back (Node { Kind::caption, {}, "Pastas" });

        for (auto& f : folders)
        {
            rows.push_back ({ Kind::folder, f, f.getFileName(), f.getParentDirectory().getFileName(), 0 });

            if (expanded.count (f.getFullPathName()) > 0)
                appendChildren (f, 1);
        }
    }

    if (! files.isEmpty())
    {
        rows.push_back (Node { Kind::caption, {}, "Sons" });

        for (auto& f : files)
            rows.push_back ({ Kind::file, f, f.getFileNameWithoutExtension(), f.getParentDirectory().getFileName(), 0 });
    }
}

void SampleBrowser::setFavouritesOnly (bool on)
{
    favouritesButton.setToggleState (on, juce::dontSendNotification);
    favouritesButton.setIcon (on ? Icon::starFilled : Icon::star);
    rebuildRows();
    repaint();
}

void SampleBrowser::favoritesChanged()
{
    // Só o filtro muda de linhas; na árvore nada sai do lugar ao marcar.
    if (isFavouritesOnly())
        rebuildRows();
    else
        list.repaint();

    repaint (getLocalBounds().removeFromBottom (footerHeight));
}

bool SampleBrowser::canStar (const Node& n) const
{
    // as raízes fixas (Kit WHYNOT, Biblioteca) já estão sempre ali; pasta extra e subpastas são kits
    return n.kind == Kind::file || n.kind == Kind::folder || (n.kind == Kind::root && n.removable);
}

bool SampleBrowser::isFavourite (const Node& n) const
{
    return canStar (n) && Favorites::get().contains (n.kind == Kind::file ? Favorites::Kind::sample : Favorites::Kind::folder,
                                                     n.file.getFullPathName());
}

void SampleBrowser::toggleFavourite (const Node& n)
{
    if (! canStar (n))
        return;

    const auto kind = n.kind == Kind::file ? Favorites::Kind::sample : Favorites::Kind::folder;
    const auto path = n.file.getFullPathName();
    const bool on = Favorites::get().toggle (kind, path);

    if (onStatus)
        onStatus (juce::File (path).getFileName() + (on ? " nos favoritos" : " saiu dos favoritos"), false);
}

juce::Rectangle<int> SampleBrowser::starColumn (int width, int height) const
{
    // os 26 px da estrela e a margem da direita (a linha tem 16 px de recuo), para o clique não exigir mira
    return { width - 16 - favui::starColumn, 0, 16 + favui::starColumn, height };
}

int SampleBrowser::rowOf (const juce::File& f) const
{
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].kind != Kind::caption && rows[i].kind != Kind::hint && rows[i].file == f)
            return (int) i;

    return -1;
}

void SampleBrowser::showOnlyFolderForTest (const juce::File& folder)
{
    if (folder == juce::File())
    {
        if (! roots.empty())
            expanded.erase (roots.front().folder.getFullPathName());

        rebuildRoots();
        rebuildRows();
        return;
    }

    roots = { { folder, folder.getFileName(), false } };
    expanded.insert (folder.getFullPathName());
    rebuildRows();
}

void SampleBrowser::toggle (int row)
{
    const auto key = rows[(size_t) row].file.getFullPathName();

    if (expanded.count (key) > 0)
    {
        expanded.erase (key);
    }
    else
    {
        expanded.insert (key);

        if (auto it = listings.find (key); it != listings.end())
            it->second.stale = true;   // abriu de novo: lê outra vez (mostrando a de antes enquanto isso)
    }

    saveSettingsSoon();
    rebuildRows();
}

void SampleBrowser::toggleFolderForTest (const juce::File& folder)
{
    if (const int row = rowOf (folder); row >= 0)
        toggle (row);
}

//==============================================================================
void SampleBrowser::retireIndexer()
{
    // (24/12, achado N10) antes, a tela esperava o índice velho sair (abrir e fechar o painel Sons durante a leitura,
    // trocar de pasta): no meio das tags de 50 mil sons, ou numa pasta de rede, segundos. Agora ele só é avisado; o
    // que ele entregar depois tem a geração velha e fica de fora.
    if (indexer != nullptr)
    {
        indexer->signalThreadShouldExit();
        retiredIndexers.push_back (std::move (indexer));
    }

    retiredIndexers.erase (std::remove_if (retiredIndexers.begin(), retiredIndexers.end(),
                                           [] (const auto& old) { return ! old->isThreadRunning(); }),
                           retiredIndexers.end());
    ++indexGeneration;
}

void SampleBrowser::startIndexing (juce::Array<juce::File> presetFiles, bool preset)
{
    retireIndexer();

    juce::Array<juce::File> folders;
    for (auto& r : roots)
        if (! preset)
            folders.add (r.folder);

    indexing = true;
    indexer = std::make_unique<Indexer> (folders, std::move (presetFiles), indexGeneration,
                                         juce::Component::SafePointer<SampleBrowser> (this));
    indexer->startThread (juce::Thread::Priority::low);
    repaint();
}

void SampleBrowser::startIndexingForTest (juce::Array<juce::File> files)
{
    startIndexing (std::move (files), true);
}

SampleBrowser::IndexData SampleBrowser::indexDataFor (juce::Array<juce::File> files)
{
    IndexData d;
    const auto n = (size_t) files.size();
    d.names.ensureStorageAllocated ((int) n);
    d.keys.reserve (n);
    d.tags.reserve (n);
    auto* self = juce::Thread::getCurrentThread();   // nulo na thread da tela (o autoteste): aí não há quem peça parada

    for (auto& f : files)
    {
        if ((d.keys.size() & 1023) == 0 && self != nullptr && self->threadShouldExit())
            return {};

        const auto path = f.getFullPathName();
        d.tags.push_back (soundtags::tagsForPath (std::string_view (path.toRawUTF8(), path.getNumBytesAsUTF8())));
        d.names.add (f.getFileNameWithoutExtension());
        d.keys.push_back (SoundInfoCache::keyOf (f));
    }

    d.files = std::move (files);
    return d;
}

void SampleBrowser::splitSearch (const juce::String& text, juce::StringArray& words, juce::StringArray& labels)
{
    // "kick #escuro": "kick" procura no nome; "#escuro" é uma tag sua
    for (auto& token : juce::StringArray::fromTokens (text.trim(), true))
    {
        if (token.startsWithChar ('#'))
        {
            if (const auto label = token.substring (1).trim(); label.isNotEmpty())
                labels.add (label);
        }
        else
        {
            words.add (token);
        }
    }
}

bool SampleBrowser::tagPasses (int i, const juce::StringArray& labels) const
{
    if (typeFilter == 0 && labels.isEmpty())
        return true;

    const auto user = soundtags::Store::get().of (index.getReference (i));

    if (typeFilter != 0)
    {
        auto tags = juce::isPositiveAndBelow (i, (int) indexTags.size()) ? indexTags[(size_t) i] : soundtags::Tags();
        tags = soundtags::withOverride (tags, user.hasTypes, user.types);

        if ((tags.types & typeFilter) == 0)
            return false;
    }

    for (auto& label : labels)
        if (! user.labels.contains (label, true))
            return false;

    return true;
}

juce::String SampleBrowser::typeCaption() const
{
    juce::StringArray names;

    for (int t = 0; t < soundtags::numTypes; ++t)
        if ((typeFilter & soundtags::bit ((soundtags::Type) t)) != 0)
            names.add (juce::String::fromUTF8 (soundtags::typeLabel ((soundtags::Type) t)));

    return names.joinIntoString (", ");
}

void SampleBrowser::setTypeFilter (soundtags::Mask types)
{
    typeFilter = types;
    updateFilterButton();

    if (typeFilter != 0 && index.isEmpty() && ! indexing)
        startIndexing();   // o tipo procura em todas as pastas

    rebuildRows();
    repaint();
}

void SampleBrowser::askNewTag (const juce::File& file)
{
    tagDialog = std::make_unique<juce::AlertWindow> ("Nova tag"_t,
        "Uma palavra sua para achar o som depois (\"meu kick\", \"escuro\", \"já usei\"). Na busca, escreva #tag."_t,
        juce::MessageBoxIconType::NoIcon, this);
    tagDialog->addTextEditor ("tag", {}, "Tag"_t);
    tagDialog->addButton ("Marcar", 1, juce::KeyPress (juce::KeyPress::returnKey));
    tagDialog->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<SampleBrowser> safe (this);
    tagDialog->enterModalState (true, juce::ModalCallbackFunction::create ([safe, file] (int choice)
    {
        if (safe == nullptr)
            return;

        const auto tag = safe->tagDialog != nullptr ? safe->tagDialog->getTextEditorContents ("tag").trim().removeCharacters ("#") : juce::String();
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->tagDialog.reset(); });   // fora do aviso dele

        if (choice == 1 && tag.isNotEmpty())
        {
            soundtags::Store::get().change ({ file }, juce::StringArray (tag), {});
            safe->rebuildRows();

            if (safe->onStatus)
                safe->onStatus ("Tag \""_t + tag + "\" em " + file.getFileName() + ". Na busca: #"_t + tag, false);
        }
    }), false);
}

void SampleBrowser::indexReady (int generation, IndexData data)
{
    if (generation != indexGeneration)
        return;   // um índice velho, mandado parar depois de pronto

    index = std::move (data.files);
    indexNames = std::move (data.names);
    indexKeys = std::move (data.keys);
    indexTags = std::move (data.tags);
    indexInfo.assign ((size_t) index.size(), std::nullopt);
    indexSettled.assign ((size_t) index.size(), 0);
    indexing = false;

    if (isSearching() || isFiltering())   // com o filtro salvo ligado, a lista vem do índice
        rebuildRows();

    repaint();
}

//==============================================================================
// O filtro por tom e BPM (bloco 4b, 23/10)
bool SampleBrowser::isFiltering() const noexcept
{
    return keyFilter != soundinfo::KeyFilter::any || bpmFilter != soundinfo::BpmFilter::any || kindFilter != soundinfo::KindFilter::any
        || similarTo != juce::File();
}

void SampleBrowser::showSimilarTo (const juce::File& file)
{
    similarTo = file;
    updateFilterButton();

    if (auto* cache = app.soundInfo(); cache != nullptr && file != juce::File())
        cache->requestMany ({ file });   // a referência vai na frente da fila

    if (isFiltering() && index.isEmpty() && ! indexing)
        startIndexing();

    rebuildRows();
    repaint();
}

bool SampleBrowser::filterPasses (const SoundInfo& info, const std::vector<int>& degrees) const
{
    const auto& p = app.getModel().get();
    return soundinfo::keyFits (info, p.keyRoot, degrees, keyFilter) && soundinfo::bpmFits (info.bpm, p.bpm, bpmFilter)
        && soundinfo::kindFits (info, kindFilter);   // com a escala do projeto (dórico, frígio...); na cromática, todo tom
}

namespace
{
    juce::String keyLabel (int root, bool major)
    {
        SoundInfo k;
        k.keyRoot = ((root % 12) + 12) % 12;
        k.keyMajor = major;
        return k.keyText();
    }
}

juce::String SampleBrowser::filterCaption() const
{
    const auto& p = app.getModel().get();
    juce::StringArray parts;

    if (keyFilter != soundinfo::KeyFilter::any)
        parts.add ((keyFilter == soundinfo::KeyFilter::project ? "no tom "_t : "combina com "_t) + soundinfo::projectKeyText (p.keyRoot, p.scale));

    if (bpmFilter != soundinfo::BpmFilter::any)
        parts.add ("perto de "_t + juce::String (juce::roundToInt (p.bpm)) + " BPM");

    if (kindFilter != soundinfo::KindFilter::any)
        parts.add (kindFilter == soundinfo::KindFilter::loops ? "só loops"_t : "só one-shots"_t);

    if (similarTo != juce::File())
        parts.add ("parecidos com "_t + similarTo.getFileNameWithoutExtension());

    return parts.joinIntoString (", ");
}

void SampleBrowser::updateFilterButton()
{
    filterButton.setToggleState (isFiltering() || typeFilter != 0, juce::dontSendNotification);
    filterButton.setTooltip (isFiltering() || typeFilter != 0
                                 ? "Filtro: "_t + filterCaption() + (typeFilter != 0 ? (isFiltering() ? "; tipo: "_t : "tipo: "_t) + typeCaption() : juce::String())
                                       + ". Clique para mudar ou tirar."_t
                                           : juce::String ("Filtrar pelo tom e pelo BPM do projeto, ou só loops ou só one-shots"_t));
}

void SampleBrowser::setIndexForTest (juce::Array<juce::File> files)
{
    retireIndexer();   // o índice das pastas de verdade não chega por cima
    indexReady (indexGeneration, indexDataFor (std::move (files)));
    rebuildRows();
}

void SampleBrowser::setFilters (soundinfo::KeyFilter key, soundinfo::BpmFilter bpm, soundinfo::KindFilter kind)
{
    keyFilter = key;
    bpmFilter = bpm;
    kindFilter = kind;
    saveSettingsSoon();
    updateFilterButton();

    if (isFiltering() && index.isEmpty() && ! indexing)
        startIndexing();   // o filtro procura em todas as pastas

    rebuildRows();
    repaint();
}

void SampleBrowser::soundsAnalysed()
{
    // com o filtro, os sons que acabaram de ser lidos podem entrar na lista (no máximo a cada 250 ms, para a lista
    // não pular enquanto a leitura corre); sem ele, só as etiquetas acendem
    if (isFiltering() && ! isFavouritesOnly())
    {
        if (! rebuildQueued)
        {
            rebuildQueued = true;
            juce::Timer::callAfterDelay (index.size() > 5000 ? 1000 : 250, [safe = juce::Component::SafePointer<SampleBrowser> (this)]
            {
                if (safe == nullptr)
                    return;

                safe->rebuildQueued = false;
                safe->rebuildRows();
                safe->repaint (safe->getLocalBounds().removeFromBottom (footerHeight));
            });
        }

        return;
    }

    list.repaint();
    repaint (getLocalBounds().removeFromBottom (footerHeight));
}

void SampleBrowser::showFilterMenu()
{
    const auto& p = app.getModel().get();
    const bool chromatic = p.scale == "chromatic";
    const auto degrees = Project::scaleDegrees (p.scale);
    const auto projectKey = soundinfo::projectKeyText (p.keyRoot, p.scale);
    const int bpm = juce::roundToInt (p.bpm);

    // os tons que passam em cada filtro, pela escala do projeto (Ré dórico: Dó maior e Lá menor)
    auto names = [] (const std::vector<std::pair<int, bool>>& keys, const std::vector<std::pair<int, bool>>& skip)
    {
        juce::StringArray out;

        for (auto& k : keys)
            if (std::find (skip.begin(), skip.end(), k) == skip.end())
                out.add (keyLabel (k.first, k.second));

        return out.joinIntoString (", ");
    };
    const auto same = soundinfo::keysThatFit (p.keyRoot, degrees, soundinfo::KeyFilter::project);
    const auto neighbours = soundinfo::keysThatFit (p.keyRoot, degrees, soundinfo::KeyFilter::compatible);

    juce::PopupMenu menu;
    menu.addSectionHeader (chromatic ? "Tom (o projeto está na escala cromática: todo tom serve)"_t : "Tom (o do projeto: "_t + projectKey + ")");
    menu.addItem (1, "Qualquer tom"_t, true, keyFilter == soundinfo::KeyFilter::any);
    menu.addItem (2, "As mesmas notas do projeto ("_t + names (same, {}) + ")", ! chromatic, keyFilter == soundinfo::KeyFilter::project);
    menu.addItem (3, "Combina: também os vizinhos ("_t + names (neighbours, same) + ")", ! chromatic, keyFilter == soundinfo::KeyFilter::compatible);
    menu.addSectionHeader ("Andamento"_t);
    menu.addItem (10, "Qualquer BPM"_t, true, bpmFilter == soundinfo::BpmFilter::any);
    menu.addItem (11, "Perto do projeto: "_t + juce::String (bpm) + " BPM (4% para mais ou para menos, ou "_t
                      + juce::String (juce::roundToInt (p.bpm / 2.0)) + " e " + juce::String (bpm * 2) + ")",
                  true, bpmFilter == soundinfo::BpmFilter::project);
    menu.addSectionHeader ("Tipo"_t);
    menu.addItem (20, "Loops e one-shots"_t, true, kindFilter == soundinfo::KindFilter::any);
    menu.addItem (21, "Só loops"_t, true, kindFilter == soundinfo::KindFilter::loops);
    menu.addItem (22, "Só one-shots"_t, true, kindFilter == soundinfo::KindFilter::oneShots);
    menu.addSectionHeader ("Tipo de som (pelo nome e pela pasta; marque vários)"_t);
    menu.addItem (39, "Qualquer tipo"_t, true, typeFilter == 0);

    for (auto t : { soundtags::Type::kick, soundtags::Type::snare, soundtags::Type::clap, soundtags::Type::hat,
                    soundtags::Type::openHat, soundtags::Type::perc, soundtags::Type::s808, soundtags::Type::bass,
                    soundtags::Type::loop, soundtags::Type::melody, soundtags::Type::fx, soundtags::Type::vocal })
        menu.addItem (40 + (int) t, juce::String::fromUTF8 (soundtags::typeLabel (t)), true, (typeFilter & soundtags::bit (t)) != 0);

    menu.addSeparator();
    menu.addItem (30, "Tirar os filtros"_t, isFiltering() || typeFilter != 0);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&filterButton),
                        [safe = juce::Component::SafePointer<SampleBrowser> (this)] (int choice)
    {
        if (safe == nullptr || choice == 0)
            return;

        auto key = safe->keyFilter;
        auto bpm = safe->bpmFilter;
        auto kind = safe->kindFilter;

        if (choice >= 1 && choice <= 3)    key = (soundinfo::KeyFilter) (choice - 1);
        if (choice == 10 || choice == 11)  bpm = (soundinfo::BpmFilter) (choice - 10);
        if (choice >= 20 && choice <= 22)  kind = (soundinfo::KindFilter) (choice - 20);

        if (choice == 39 || choice == 30)
            safe->typeFilter = 0;
        else if (choice >= 40 && choice < 40 + soundtags::numTypes)
            safe->typeFilter ^= soundtags::bit ((soundtags::Type) (choice - 40));

        if (choice == 30)
        {
            safe->similarTo = juce::File();
            key = soundinfo::KeyFilter::any;
            bpm = soundinfo::BpmFilter::any;
            kind = soundinfo::KindFilter::any;
        }

        safe->setFilters (key, bpm, kind);

        if (safe->typeFilter != 0 && safe->index.isEmpty() && ! safe->indexing)
            safe->startIndexing();
    });
}

//==============================================================================
void SampleBrowser::preview (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size()) || rows[(size_t) row].kind != Kind::file)
        return;

    startPreview (rows[(size_t) row].file);
}

void SampleBrowser::previewFileForTest (const juce::File& file)
{
    startPreview (file);
}

void SampleBrowser::startPreview (const juce::File& file)
{
    // a tela só faz o pedido: a linha acende na hora, o som de antes para, e o novo começa quando a leitura acabar
    if (previewing)
    {
        app.stopPreview();
        previewing = false;
    }

    previewPath = file.getFullPathName();
    previewLoading = true;

    if (previewLoader == nullptr)
    {
        previewLoader = std::make_unique<PreviewLoader> (app.getEngine().getAudioFileFormatManager().readFormatManager,
                                                         juce::Component::SafePointer<SampleBrowser> (this));
        previewLoader->startThread (juce::Thread::Priority::high);
    }

    previewLoader->request (file, app.getModel().get().bpm, ++previewGeneration);
    list.repaint();
}

void SampleBrowser::previewDecoded (int generation, const juce::File& file, juce::AudioBuffer<float> audio, double sampleRate)
{
    if (generation != previewGeneration)
        return;   // um clique mais novo já pediu outro som

    previewLoading = false;

    if (onPreviewDecodedForTest)
        onPreviewDecodedForTest (file, audio.getNumSamples(), sampleRate);

    if (audio.getNumSamples() > 0 && app.previewBuffer (std::move (audio), sampleRate))
    {
        previewing = true;

        if (! frames.isActive())
            startTimerHz (15);   // sem quadros da tela (fora da janela, autoteste)
    }
    else if (onStatus)
    {
        onStatus ("Não deu para abrir "_t + file.getFileName(), true);
    }

    list.repaint();
}

void SampleBrowser::previewFrame()
{
    if (previewing)
        timerCallback();
}

void SampleBrowser::timerCallback()
{
    // o fim da prévia é detectado na thread de áudio: aqui só se lê o estado
    const bool now = app.isPreviewing();

    if (now != previewing)
    {
        previewing = now;
        list.repaint();
    }

    if (! previewing)
        stopTimer();
}

void SampleBrowser::addToRack (const juce::File& file)
{
    // .mid (12/12): um canal synth novo com as notas do arquivo no padrão atual
    if (midipreview::isMidiFile (file))
    {
        CommandRegistry::ScopedGesture gesture (app.getCommands(), "Abrir MIDI"_t);   // um Ctrl+Z desfaz tudo
        const auto ch = app.run ("channel.addSynth");
        const auto id = ch.value["channel"].toString();
        const auto imported = ch.ok ? app.run ("pianoroll.importMidi", args ({ { "channel", id }, { "path", file.getFullPathName() } }))
                                    : ch;

        if (imported.ok)
            app.run ("channel.rename", args ({ { "channel", id }, { "name", file.getFileNameWithoutExtension() } }));

        if (onStatus)
            onStatus (imported.ok ? file.getFileNameWithoutExtension() + " num canal synth novo, no piano roll"_t : imported.error, ! imported.ok);

        return;
    }

    // (fluidez, 25/12) a leitura do som (nota e papel) vai para a thread de fundo; o aviso sai na barra quando ele chega
    const auto result = app.run ("channel.addSampler", args ({ { "path", file.getFullPathName() }, { "background", true } }));

    if (result.ok && (bool) result.value["pending"])
    {
        if (onStatus) onStatus ("Lendo "_t + file.getFileName() + "...", false);
        return;
    }

    const bool is808 = result.ok && result.value["role"].toString() == "808";

    if (onStatus)
        onStatus (result.ok ? file.getFileNameWithoutExtension() + (is808 ? " no channel rack como 808: mono, com glide e respeitando a nota"_t
                                                                          : juce::String (" no channel rack"))
                            : result.error,
                  ! result.ok);
}

void SampleBrowser::addKitToRack (const juce::File& folder)
{
    const auto result = app.run ("channel.addKit", args ({ { "folder", folder.getFullPathName() }, { "background", true } }));

    if (result.ok && (bool) result.value["pending"])   // (N6) os sons são lidos numa thread; o fim avisa na barra
    {
        if (onStatus) onStatus ("Lendo o kit "_t + folder.getFileName() + "...", false);
        return;
    }

    if (onStatus)
        onStatus (result.ok ? "Kit "_t + folder.getFileName() + ": " + juce::String (result.value["channels"].size()) + " canais no channel rack"
                            : result.error,
                  ! result.ok);
}

void SampleBrowser::sliceToRack (const juce::File& file)
{
    const auto result = app.run ("channel.addSlicer", args ({ { "path", file.getFullPathName() }, { "background", true } }));

    if (result.ok && (bool) result.value["pending"])   // (N6) lido numa thread; o fim avisa na barra
    {
        if (onStatus) onStatus ("Fatiando "_t + file.getFileNameWithoutExtension() + "...", false);
        return;
    }

    if (onStatus)
        onStatus (result.ok ? file.getFileNameWithoutExtension() + ": "_t + juce::String ((int) result.value["slices"])
                                  + " fatias no channel rack, com as notas no piano roll"_t
                            : result.error,
                  ! result.ok);
}

void SampleBrowser::chooseFolderToAdd()
{
    chooser = std::make_unique<juce::FileChooser> ("Escolha uma pasta de sons"_t,
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory));

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto folder = fc.getResult();

                              if (! folder.isDirectory())
                                  return;

                              for (auto& r : roots)
                              {
                                  if (r.folder == folder)
                                  {
                                      if (onStatus) onStatus ("Essa pasta já está na lista"_t, false);
                                      return;
                                  }
                              }

                              extraFolders.addIfNotAlreadyThere (folder.getFullPathName());
                              expanded.insert (folder.getFullPathName());
                              saveSettings();
                              rebuildRoots();
                              rebuildRows();
                              startIndexing();

                              if (onStatus) onStatus (folder.getFileName() + " entrou nos Sons", false);
                          });
}

void SampleBrowser::showRowMenu (int row)
{
    const auto node = rows[(size_t) row];
    juce::PopupMenu menu;

    if (node.kind == Kind::file && midipreview::isMidiFile (node.file))
    {
        menu.addItem (1, "Ouvir");
        menu.addItem (2, "Abrir num canal synth novo (piano roll)"_t);
        menu.addItem (3, "Mostrar no Explorer");
    }
    else if (node.kind == Kind::file)
    {
        menu.addItem (1, "Ouvir");
        menu.addItem (2, "Adicionar ao channel rack");
        menu.addItem (6, "Fatiar no channel rack (uma fatia por tecla)"_t);
        menu.addItem (9, "Separar stems (voz, bateria, baixo e o resto)"_t);   // 06/12, IA local
        menu.addItem (10, "Sons parecidos com este"_t);   // 08/12
        menu.addSeparator();
        menu.addItem (8, isFavourite (node) ? "Tirar dos favoritos" : "Marcar como favorito");   // o 6 é o fatiar

        // tags dos sons (16/11): as suas, uma nova e a correção do tipo
        const auto user = soundtags::Store::get().of (node.file);
        const auto labels = soundtags::Store::get().allLabels();
        const auto current = soundtags::Store::get().tagsFor (node.file);
        juce::PopupMenu tagsMenu, typeMenu;

        for (int i = 0; i < juce::jmin (99, labels.size()); ++i)
            tagsMenu.addItem (100 + i, labels[i], true, user.labels.contains (labels[i], true));

        if (! labels.isEmpty())
            tagsMenu.addSeparator();

        tagsMenu.addItem (200, "Nova tag..."_t);
        typeMenu.addItem (399, "Automático (pelo nome e pela pasta)"_t, true, ! user.hasTypes);
        typeMenu.addSeparator();

        for (int t = 0; t < soundtags::numTypes; ++t)
            typeMenu.addItem (300 + t, juce::String::fromUTF8 (soundtags::typeLabel ((soundtags::Type) t)), true,
                              current.has ((soundtags::Type) t));

        tagsMenu.addSubMenu ("Tipo"_t, typeMenu);
        menu.addSubMenu ("Tags"_t, tagsMenu);
        menu.addItem (3, "Mostrar no Explorer");
    }
    else if (node.kind == Kind::root || node.kind == Kind::folder)
    {
        menu.addItem (7, "Adicionar o kit ao channel rack (um canal por som)"_t);

        if (canStar (node))
            menu.addItem (8, isFavourite (node) ? "Tirar dos favoritos" : "Marcar como favorito (kit)");

        menu.addItem (4, "Abrir no Explorer");

        if (node.removable)
            menu.addItem (5, "Tirar da lista");
    }
    else
    {
        return;
    }

    juce::Component::SafePointer<SampleBrowser> safe (this);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&list), [safe, node, row] (int choice)
    {
        if (safe == nullptr || choice == 0)
            return;

        switch (choice)
        {
            case 1: safe->preview (safe->rowOf (node.file)); break;   // a linha pode ter mudado com o filtro lendo
            case 2: safe->addToRack (node.file); break;
            case 6: safe->sliceToRack (node.file); break;
            case 7: safe->addKitToRack (node.file); break;
            case 3: node.file.revealToUser(); break;
            case 4: node.file.startAsProcess(); break;
            case 5:
                safe->extraFolders.removeString (node.file.getFullPathName());
                safe->saveSettings();
                safe->rebuildRoots();
                safe->rebuildRows();
                safe->startIndexing();
                break;
            case 8: safe->toggleFavourite (node); break;
            case 10: safe->showSimilarTo (node.file); break;
            case 9:
            {
                auto* o = new juce::DynamicObject();
                o->setProperty ("path", node.file.getFullPathName());
                stemsui::start (safe->app, juce::var (o), safe->onStatus);
                break;
            }
            default:
            {
                // tags dos sons (16/11)
                auto& store = soundtags::Store::get();

                if (choice >= 100 && choice < 200)
                {
                    const auto labels = store.allLabels();
                    const auto label = labels[choice - 100];
                    const bool has = store.of (node.file).labels.contains (label, true);
                    store.change ({ node.file }, has ? juce::StringArray() : juce::StringArray (label),
                                  has ? juce::StringArray (label) : juce::StringArray());
                }
                else if (choice == 200)
                {
                    safe->askNewTag (node.file);
                    return;
                }
                else if (choice == 399)
                {
                    store.setTypes ({ node.file }, 0, true);
                }
                else if (choice >= 300 && choice < 300 + soundtags::numTypes)
                {
                    const auto types = store.tagsFor (node.file).types ^ soundtags::bit ((soundtags::Type) (choice - 300));
                    store.setTypes ({ node.file }, types, false);
                }

                safe->rebuildRows();
                break;
            }
        }
    });
}

//==============================================================================
int SampleBrowser::getNumRows()
{
    return (int) rows.size();
}

void SampleBrowser::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    using namespace theme;

    if (! juce::isPositiveAndBelow (row, (int) rows.size()))
        return;

    const auto& n = rows[(size_t) row];
    auto area = juce::Rectangle<int> (0, 0, width, height).reduced (8, 0);

    if (n.kind == Kind::caption)
    {
        g.setColour (colour::textFaint);
        g.setFont (captionFont());
        g.drawText (fxui::caps (n.label), area.withTrimmedTop (6), juce::Justification::centredLeft);   // "LÁ MENOR", com o acento
        return;
    }

    if (n.kind == Kind::hint)
    {
        g.setColour (colour::textFaint);
        g.setFont (font (type::body));
        g.drawFittedText (n.label, area.withTrimmedLeft (8 + n.depth * indent + 18), juce::Justification::centredLeft, 2, 0.9f);
        return;
    }

    if (selected)
    {
        g.setColour (colour::raisedHigh);
        g.fillRoundedRectangle (area.toFloat().reduced (0.0f, 1.0f), metric::radius);
    }

    area.reduce (8, 0);

    // estrela no fim da linha (som, pasta de kit): cheia se é favorito; o contorno aparece com o mouse na linha
    const auto starBox = area.removeFromRight (favui::starColumn).withTrimmedLeft (6);

    if (canStar (n))
        favui::drawStar (g, starBox.toFloat(), isFavourite (n), selected || hover.getRow() == row,
                         hover.isOver (row, starColumn (width, height)));

    area.removeFromLeft (n.depth * indent);

    const bool isFolder = n.kind == Kind::root || n.kind == Kind::folder;
    const auto chevron = area.removeFromLeft (14).toFloat();

    if (isFolder)
        icons::draw (g, expanded.count (n.file.getFullPathName()) > 0 ? Icon::chevronDown : Icon::chevronRight,
                     chevron.withSizeKeepingCentre (12.0f, 12.0f), colour::textFaint);

    area.removeFromLeft (4);

    // o som que está tocando na prévia acende em laranja
    const bool sounding = n.kind == Kind::file && (previewing || previewLoading) && n.file.getFullPathName() == previewPath;
    const auto ink = sounding ? colour::signal : (selected ? colour::text : colour::textDim);
    icons::draw (g, isFolder ? Icon::folder : midipreview::isMidiFile (n.file) ? Icon::note : Icon::wave, area.removeFromLeft (16).toFloat().withSizeKeepingCentre (16.0f, 16.0f), ink);
    area.removeFromLeft (8);

    // o BPM e o tom (bloco 4b), pelo nome ou pela leitura em segundo plano; sem eles, a extensão ou a pasta
    auto detail = n.detail;

    if (n.kind == Kind::file && ! midipreview::isMidiFile (n.file))   // o .mid não passa pela leitura de BPM e tom
    {
        if (auto* cache = app.soundInfo())
        {
            const auto info = cache->get (n.file);

            if (! cache->isSettled (n.file))
                cache->request (n.file);   // o que está na tela é lido primeiro

            if (const auto tags = info.tags(); tags.isNotEmpty())
                detail = tags;
        }
    }

    if (detail.isNotEmpty())
    {
        const auto detailFont = font (type::small);
        const int w = juce::jmin (area.getWidth() / 2, juce::roundToInt (juce::GlyphArrangement::getStringWidth (detailFont, detail)) + 4);
        g.setColour (colour::textFaint);
        g.setFont (detailFont);
        g.drawText (detail, area.removeFromRight (w), juce::Justification::centredRight, true);
        area.removeFromRight (8);
    }

    g.setColour (sounding ? colour::signal : colour::text);
    g.setFont (font (type::body, n.kind == Kind::root ? Weight::semibold : Weight::medium));
    g.drawText (n.label, area, juce::Justification::centredLeft, true);
}

void SampleBrowser::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size()))
        return;

    if (e.mods.isPopupMenu())
    {
        showRowMenu (row);
        return;
    }

    const auto n = rows[(size_t) row];

    // clique na estrela: marca ou desmarca, sem abrir a pasta nem tocar o som
    if (canStar (n) && starColumn (list.getVisibleRowWidth(), list.getRowHeight()).contains (e.getPosition()))
    {
        toggleFavourite (n);
        return;
    }

    if ((n.kind == Kind::root || n.kind == Kind::folder) && e.getNumberOfClicks() == 1)
        toggle (row);
    else if (n.kind == Kind::file && juce::Time::getMillisecondCounter() - lastSelectionChange > 120)
        preview (row);   // clicar de novo no mesmo som repete a prévia
}

void SampleBrowser::selectedRowsChanged (int lastRowSelected)
{
    // clique ou setas num som: ouve (o botão direito só abre o menu)
    lastSelectionChange = juce::Time::getMillisecondCounter();

    // a ListBox escolhe a linha antes de avisar o clique: na estrela, só marca (não toca)
    if (hover.isPressingIn (lastRowSelected, starColumn (list.getVisibleRowWidth(), list.getRowHeight())))
        return;

    if (! juce::ModifierKeys::currentModifiers.isPopupMenu() && ! restoringSelection)
        preview (lastRowSelected);
}

void SampleBrowser::listBoxItemDoubleClicked (int row, const juce::MouseEvent& e)
{
    // dois cliques rápidos na estrela marcam e desmarcam: não criam canal
    if (starColumn (list.getVisibleRowWidth(), list.getRowHeight()).contains (e.getPosition()))
        return;

    if (juce::isPositiveAndBelow (row, (int) rows.size()) && rows[(size_t) row].kind == Kind::file)
        addToRack (rows[(size_t) row].file);
}

void SampleBrowser::returnKeyPressed (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size()))
        return;

    const auto kind = rows[(size_t) row].kind;

    if (kind == Kind::file)
        addToRack (rows[(size_t) row].file);
    else if (kind == Kind::root || kind == Kind::folder)
        toggle (row);
}

juce::var SampleBrowser::getDragSourceDescription (const juce::SparseSet<int>& selectedRows)
{
    if (selectedRows.size() != 1)
        return {};

    const int row = selectedRows[0];

    // um som, ou uma pasta (o kit inteiro vai para o channel rack)
    if (! juce::isPositiveAndBelow (row, (int) rows.size())
        || (rows[(size_t) row].kind != Kind::file && rows[(size_t) row].kind != Kind::folder)
        || midipreview::isMidiFile (rows[(size_t) row].file))   // o .mid abre com Enter ou duplo clique, não arrastando
        return {};

    return juce::String (dragPrefix) + rows[(size_t) row].file.getFullPathName();
}

juce::String SampleBrowser::getTooltipForRow (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size()))
        return {};

    const auto& n = rows[(size_t) row];

    switch (n.kind)
    {
        case Kind::file:
        {
            // a pasta e o que se sabe do som (o BPM e o tom: de onde vieram)
            juce::String about;

            if (midipreview::isMidiFile (n.file))
                about << "MIDI: clique para ouvir; Enter ou duplo clique abre num canal novo"_t << "\n";
            else if (auto* cache = app.soundInfo())
            {
                const auto info = cache->get (n.file);

                if (info.bpm > 0.0)
                    about << juce::String (info.bpm, 1).replace (".", ",") << " BPM (" << (info.bpmSource == "nome" ? "pelo nome"_t : "pela leitura do áudio"_t) << ")\n";

                if (info.hasKey())
                    about << (info.isNote ? "Nota "_t : "Tom "_t) << info.keyText() << " (" << (info.keySource == "nome" ? "pelo nome"_t : "pela leitura do áudio"_t) << ")\n";

                if (info.seconds > 0.0)
                    about << juce::String (info.seconds, 2).replace (".", ",") << " s" << (info.isLoop() ? ", loop" : ", one-shot") << "\n";
            }

            return n.file.getFileName() + "  (" + n.file.getParentDirectory().getFileName() + ")\n" + about
                   + "Clique ouve. Arraste para o rack ou a playlist; duplo clique cria um canal."_t
                   + "\n" + "A estrela no fim da linha marca como favorito."_t;
        }

        case Kind::root:
        case Kind::folder:
            return n.file.getFullPathName() + (n.removable ? "\nBotão direito: tirar da lista"_t : juce::String())
                   + (canStar (n) ? "\n" + "A estrela no fim da linha marca o kit como favorito."_t : juce::String());

        case Kind::hint:
        case Kind::caption:
            break;
    }

    return {};
}

//==============================================================================
juce::Rectangle<int> SampleBrowser::searchArea() const
{
    return { theme::metric::pad, headerHeight, getWidth() - 2 * theme::metric::pad, theme::metric::control };
}

void SampleBrowser::paint (juce::Graphics& g)
{
    using namespace theme;
    g.fillAll (colour::panel);

    g.setColour (colour::text);
    g.setFont (font (type::title, Weight::semibold));
    g.drawText ("Sons", getLocalBounds().removeFromTop (headerHeight).reduced (metric::pad, 0), juce::Justification::centredLeft);

    // busca: fundo de controle com a lupa à esquerda (o TextEditor fica transparente por cima)
    const auto box = searchArea().toFloat();
    g.setColour (colour::raised);
    g.fillRoundedRectangle (box, metric::radius);
    icons::draw (g, Icon::search, box.withWidth (32.0f).withSizeKeepingCentre (16.0f, 16.0f), colour::textDim);

    // rodapé: quantos sons há e como usar
    auto footer = getLocalBounds().removeFromBottom (footerHeight).reduced (metric::pad, 0);
    g.setColour (colour::line);
    g.fillRect (footer.removeFromTop (1));
    footer.removeFromTop (6);

    g.setColour (colour::textDim);
    g.setFont (font (type::small, Weight::medium));
    const int favourites = Favorites::get().list (Favorites::Kind::sample).size() + Favorites::get().list (Favorites::Kind::folder).size();
    g.drawText (isFavouritesOnly() ? juce::String (favourites) + (favourites == 1 ? " favorito" : " favoritos")
                : isFiltering() ? juce::String (filterMatched) + (filterMatched == 1 ? " som combina" : " sons combinam")
                                      + (filterPending > 0 ? " · lendo mais "_t + juce::String (filterPending) : juce::String())
                : indexing ? "Lendo as pastas..."_t
                           : juce::String (index.size()) + (index.size() == 1 ? " som nas pastas" : " sons nas pastas"),
                footer.removeFromTop (18), juce::Justification::centredLeft, true);

    g.setColour (colour::textFaint);
    g.setFont (font (type::body));
    g.drawFittedText ("Clique ouve. Arraste para o rack ou a playlist; duplo clique cria um canal."_t,
                      footer, juce::Justification::topLeft, 2, 0.9f);
}

void SampleBrowser::resized()
{
    using namespace theme;
    auto r = getLocalBounds();
    auto header = r.removeFromTop (headerHeight).reduced (metric::pad - 4, (headerHeight - metric::control) / 2);
    addButton.setBounds (header.removeFromRight (metric::control));
    header.removeFromRight (2);
    openButton.setBounds (header.removeFromRight (metric::control));
    header.removeFromRight (2);
    favouritesButton.setBounds (header.removeFromRight (metric::control));
    header.removeFromRight (2);
    filterButton.setBounds (header.removeFromRight (metric::control));

    search.setBounds (searchArea());
    r.removeFromBottom (footerHeight);
    r.removeFromTop (metric::control + metric::gap);
    list.setBounds (r.reduced (metric::gap - 4, 0));
}

void SampleBrowser::visibilityChanged()
{
    if (isVisible())
    {
        // a pasta pode ter mudado enquanto o painel estava fechado: tudo é lido de novo, fora da tela
        for (auto& [path, listing] : listings)
            listing.stale = true;

        rebuildRoots();
        rebuildRows();
        startIndexing();
    }
    else
    {
        if (previewLoader != nullptr)
            previewLoader->cancel (++previewGeneration);   // o painel fechou: a prévia que lia não toca mais

        previewLoading = false;

        if (previewing)
        {
            app.stopPreview();
            previewing = false;
        }
    }
}

} // namespace whynot
