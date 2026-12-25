// Autoteste (24/12, fluidez N11 e N12): o F10 não varre os aparelhos de som na thread da tela, e a tela Projetos não
// grava o índice nem relê os arquivos de um combo a cada estrela e a cada letra da busca.

#include "SelfTestKit.h"
#include "../../library/ProjectLibrary.h"
#include "../../model/WnlFormat.h"
#include "../../record/RecordEngine.h"

namespace whynot::selftest
{

namespace
{
    /** Um driver com entrada e saída separadas, como o Windows Audio, que conta as varreduras. */
    struct CountingDriver final : juce::AudioIODeviceType
    {
        CountingDriver() : juce::AudioIODeviceType ("Driver de teste") {}

        void scanForDevices() override                                          { ++scans; }
        juce::StringArray getDeviceNames (bool) const override                  { return { "Microfone do notebook", "Microfone USB" }; }
        int getDefaultDeviceIndex (bool) const override                         { return 0; }
        int getIndexOfDevice (juce::AudioIODevice*, bool) const override        { return -1; }
        bool hasSeparateInputsAndOutputs() const override                       { return true; }
        juce::AudioIODevice* createDevice (const juce::String&, const juce::String&) override   { return nullptr; }

        int scans = 0;
    };
}

void runSettingsProjectsDiskSelfTest (SelfTestContext& ctx)
{
    using Library = library::ProjectLibrary;
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Ajustes e Projetos sem travar a tela (24/12, N11 e N12)"_t);

    {
        CountingDriver driver;
        const auto d = RecordEngine::inputsOf (driver);
        rep.check (d.separate && d.names.size() == 2 && d.defaultName == "Microfone do notebook" && driver.scans == 0,
                   "F10: a lista de microfones sai pronta do driver, sem varrer os aparelhos ("_t + juce::String (driver.scans) + " varreduras)");
    }

    const auto data = ctx.work.getChildFile ("indice-em-thread");
    const auto index = data.getChildFile ("biblioteca.json");
    const auto beat = ctx.work.getChildFile ("combo-sem-disco").getChildFile ("Beat.wnl");
    const auto beat2 = beat.getSiblingFile ("Beat_2.wnl");
    beat.getParentDirectory().createDirectory();
    beat.replaceWithText (wnl::toJson (ctx.model.get()));

    auto makeLibrary = [&app, &data]
    {
        return std::make_unique<Library> (Library::Host { app.getEngine(), app.getSampleCache(), &app.getPluginCatalog(), data, {}, {}, {}, nullptr });
    };

    auto lib = makeLibrary();
    lib->setFavorite (beat, true);
    lib->setColour (beat, "#FF751F");
    const bool onScreen = index.existsAsFile();

    for (int i = 0; i < 250 && ! index.existsAsFile(); ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);

    rep.check (! onScreen && index.existsAsFile(), "a estrela não grava o biblioteca.json na hora do clique, e ele sai logo depois"_t);

    lib->setStatus (beat, Library::Status::mix);
    lib = nullptr;   // fechou o app antes do prazo
    lib = makeLibrary();
    const auto m = lib->metaOf (beat);
    rep.check (m.favorite && m.colour == "#FF751F" && m.status == Library::Status::mix,
               "fechar logo depois de marcar não perde a marca"_t);

    // um combo com "a mais nova" de um projeto que não está na lista: abrir a vista lê a pasta; buscar e marcar, não
    rep.check (lib->createCombo ("Disco").wasOk() && lib->addToCombo ("Disco", beat, true).wasOk(), "combo com \"a mais nova\" do Beat"_t);
    Library::Filter f;
    f.view = Library::Filter::View::combo;
    f.combo = "Disco";
    lib->setFilter (f);
    auto shown = [&lib] { return lib->rows().size() == 1 ? lib->itemFor (lib->rows()[0]).entry.file : juce::File(); };
    const bool opened = shown() == beat;

    beat.copyFileTo (beat2);
    beat2.setLastModificationTime (beat.getLastModificationTime() + juce::RelativeTime::minutes (1.0));

    f.query = "nada-com-este-nome";
    lib->setFilter (f);
    const bool filtered = lib->rows().empty();
    f.query = "beat";
    lib->setFilter (f);
    const bool searchKept = shown() == beat;
    lib->setFavorite (beat, false);
    const bool starKept = shown() == beat;
    lib->unloadDeck (0);
    const bool deckKept = shown() == beat;
    lib->setFilter (f);   // a mesma vista pedida de novo: aí sim relê
    rep.check (opened && filtered && searchKept && starKept && deckKept && shown() == beat2,
               "num combo, a busca, a estrela e o deck não releem a pasta; pedir a vista de novo acha o Beat_2 ("_t
                   + juce::String (opened ? "" : "abrir ") + (filtered ? "" : "filtro ") + (searchKept ? "" : "busca ")
                   + (starKept ? "" : "estrela ") + (deckKept ? "" : "deck ") + shown().getFileName() + ")");
}

} // namespace whynot::selftest
