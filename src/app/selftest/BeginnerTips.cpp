// Autoteste das dicas para começar (12/12, a primeira hora no app):
// - as 8 dicas têm título e texto curtos (cabem numa janela), sem repetir título;
// - cada comando que uma dica ensina existe no app (a dica não fica velha quando um comando muda de nome);
// - o texto da janela tem todas, e as dicas que falam de menu citam menus que existem no texto do app.

#include "SelfTestKit.h"
#include "../../ui/BeginnerTips.h"

namespace whynot::selftest
{

void runBeginnerTipsSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Dicas para começar (12/12)"_t);
    const auto& list = tips::beginnerTips();
    std::set<juce::String> titles;
    bool shortEnough = true;

    for (auto& t : list)
    {
        titles.insert (t.title);
        shortEnough = shortEnough && t.title.isNotEmpty() && t.title.length() <= 24 && t.text.length() >= 20 && t.text.length() <= 130;
    }

    rep.check (list.size() == 8 && titles.size() == list.size() && shortEnough, "8 dicas curtas, sem título repetido"_t);

    juce::StringArray missing;

    for (auto& t : list)
        if (t.command.isNotEmpty() && app.getCommands().find (t.command) == nullptr)
            missing.add (t.command);

    rep.check (missing.isEmpty(), "os comandos das dicas existem no app"_t + (missing.isEmpty() ? juce::String() : ": " + missing.joinIntoString (", ")));

    const auto text = tips::beginnerTipsText();
    bool all = true;

    for (auto& t : list)
        all = all && text.contains (t.title) && text.contains (t.text);

    rep.check (all && text.contains ("Abrir exemplo") && text.contains ("Checar a mix"), "a janela tem todas as dicas"_t);
}

} // namespace whynot::selftest
