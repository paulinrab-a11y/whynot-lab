// Autoteste do desfazer do Edit do Tracktion (25/12, achado da maratona): o app não usa esse histórico (o Ctrl+Z é o do
// registry de comandos), mas o Tracktion guardava nele cada trilha e plugin que o Projector monta e desmonta. Sem limpar
// ao abrir, criar e recuperar projeto, uns 45 MB ficavam presos depois de 300 projetos. O teste abre e cria projetos e
// exige que o histórico não acumule; e confere que o Ctrl+Z do app continua igual depois de abrir.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runDesfazerEditSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };

    rep.section ("Desfazer do Edit do Tracktion: não acumula ao trocar de projeto, e o Ctrl+Z do app continua igual"_t);

    const auto folder = ctx.work.getChildFile ("desfazer-edit");
    folder.deleteRecursively();
    folder.createDirectory();
    const auto file = folder.getChildFile ("projeto.wnl");

    app.run ("project.new");
    const auto bass = channelId (model.get(), "808");
    addNotes (app, bass, { noteVar (0, 1, 36, false), noteVar (1, 1, 38, false) });
    rep.check (app.run ("project.save", args ({ { "path", file.getFullPathName() } })).ok, "projeto salvo"_t);

    auto& undo = app.getEdit().getUndoManager();
    auto openUnits = [&]
    {
        app.run ("project.open", args ({ { "path", file.getFullPathName() } }));
        pump (50);
        return undo.getNumberOfUnitsTakenUpByStoredCommands();
    };
    auto newUnits = [&]
    {
        app.run ("project.new");
        pump (50);
        return undo.getNumberOfUnitsTakenUpByStoredCommands();
    };

    // cada abrir e cada novo monta e desmonta trilhas e plugins: sem limpar, o histórico cresce volta a volta (dezenas
    // de milhares de unidades por projeto); limpando, o 13º fica onde o 1º ficou
    const auto afterFirstOpen = openUnits();
    int afterManyOpens = 0;

    for (int i = 0; i < 12; ++i)
        afterManyOpens = openUnits();

    rep.check (afterManyOpens <= afterFirstOpen + 20000,
               "abrir 13 vezes não acumula o desfazer do Edit: "_t + juce::String (afterFirstOpen) + " unidades depois do 1º, "
                   + juce::String (afterManyOpens) + " depois do 13º");

    const auto afterFirstNew = newUnits();
    int afterManyNews = 0;

    for (int i = 0; i < 8; ++i)
        afterManyNews = newUnits();

    rep.check (afterManyNews <= afterFirstNew + 20000,
               "projeto novo 9 vezes não acumula o desfazer do Edit: "_t + juce::String (afterFirstNew) + " unidades depois do 1º, "
                   + juce::String (afterManyNews) + " depois do 9º");

    // o Ctrl+Z do app: depois de abrir não há o que desfazer; uma nota nova sai com o desfazer e volta com o refazer
    app.run ("project.open", args ({ { "path", file.getFullPathName() } }));
    pump (50);
    const auto notesNow = [&]
    {
        const auto& p = model.get();
        const auto* pattern = p.currentPatternPtr();
        const auto* n = pattern != nullptr ? pattern->notesFor (channelId (p, "808")) : nullptr;
        return n == nullptr ? 0 : (int) n->size();
    };
    const int opened = notesNow();
    rep.check (opened == 2, "o projeto abriu com as 2 notas do 808 ("_t + juce::String (opened) + ")");
    rep.check (! app.getCommands().canUndo(), "logo depois de abrir, o Ctrl+Z do app não tem o que desfazer"_t);

    addNotes (app, channelId (model.get(), "808"), { noteVar (2, 1, 41, false) });
    const int added = notesNow();
    const bool undid = app.run ("edit.undo").ok;
    const int afterUndo = notesNow();
    const bool redid = app.run ("edit.redo").ok;
    const int afterRedo = notesNow();
    rep.check (added == 3 && undid && afterUndo == 2 && redid && afterRedo == 3,
               "Ctrl+Z e Ctrl+Y do app depois de abrir: notas "_t + juce::String (added) + " -> " + juce::String (afterUndo) + " -> "
                   + juce::String (afterRedo) + " (espera 3 -> 2 -> 3)");

    app.run ("project.new");
}

} // namespace whynot::selftest
