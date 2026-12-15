// Autoteste do editor de eventos (20/12; docs/fl-x-whynot-2026-12.md, seção 3, Event editor):
// - a posição em compasso.tempo.tick vai e volta, em 4/4 e em 6/8, e o texto errado é recusado;
// - a tabela de uma curva de volume (fora da área de trabalho) mostra os pontos com o texto da raia; digitar a posição,
//   o valor em dB e a curva grava pela automation.setPoints; texto errado não muda nada; "Novo ponto", apagar e Ctrl+Z.

#include "SelfTestKit.h"
#include "../../ui/AutomationLanes.h"
#include "../../ui/EventList.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

void runEventEditorSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    rep.section ("Editor de eventos: os pontos da automação numa tabela (20/12)"_t);

    // a posição
    {
        const int bar4 = ticksPerBar4, beat4 = ticksPerBeat, beat8 = ticksPerBeat / 2, bar68 = 6 * beat8;
        const auto p1 = EventList::parsePosition ("2.2.240", bar4, beat4), p2 = EventList::parsePosition ("3", bar4, beat4);
        const auto p3 = EventList::parsePosition ("1:6", bar68, beat8);
        const bool text = EventList::positionText (0, bar4, beat4) == "1.1" && EventList::positionText (bar4 + beat4 + 240, bar4, beat4) == "2.2.240"
                          && EventList::positionText (5 * beat8, bar68, beat8) == "1.6";
        const bool parse = p1 == bar4 + beat4 + 240 && p2 == 2 * bar4 && p3 == 5 * beat8 && ! EventList::parsePosition ("0.1", bar4, beat4)
                           && ! EventList::parsePosition ("2.5", bar4, beat4) && ! EventList::parsePosition ("a", bar4, beat4)
                           && ! EventList::parsePosition ("1.1.960", bar4, beat4);
        rep.check (text && parse, "a posição: 2.2.240 vai e volta, 1.6 em 6/8, e 0.1, 2.5 (em 4/4), a e 1.1.960 são recusados"_t);
    }

    app.run ("project.new");
    app.run ("pattern.add");
    app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "length", 4 }, { "unit", "bars" } }));
    const auto track = model.get().mixer.empty() ? juce::String() : model.get().mixer.front().id;
    const auto laneId = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "mixer" }, { "track", track }, { "param", "volume" } }) } }))
                            .value["lane"].toString();
    app.run ("automation.setPoints", args ({ { "lane", laneId }, { "points", juce::Array<juce::var> {
                                                 juce::var (args ({ { "t", 0 }, { "v", 0.5 } })), juce::var (args ({ { "t", ticksPerBar4 }, { "v", 0.8 } })) } } }));
    auto points = [&]
    {
        juce::String out;

        if (const auto* lane = model.get().findLane (laneId))
            for (auto& pt : lane->points)
                out << pt.t << "/" << juce::String (pt.tension, 2) << " ";

        return out.trim();
    };

    theme::LookAndFeel laf;
    juce::Component parent;   // fora da área de trabalho: não rouba o foco de ninguém
    parent.setLookAndFeel (&laf);
    AutomationLanes lanes (app);
    parent.setSize (1100, 400);
    parent.addAndMakeVisible (lanes);
    lanes.refresh (model.get());
    auto list = lanes.makeEventList (laneId);

    if (list == nullptr)
    {
        rep.check (false, "a tabela abre pela raia da curva"_t);
        parent.setLookAndFeel (nullptr);
        return;
    }

    parent.addAndMakeVisible (*list);
    list->setBounds (0, 0, 360, 380);
    const int rows = list->getNumRows();
    const auto firstPos = list->cellText (0, EventList::position), secondPos = list->cellText (1, EventList::position);
    const auto firstValue = list->cellText (0, EventList::value);
    rep.check (rows == 2 && firstPos == "1.1" && secondPos == "2.1" && firstValue.endsWith ("dB"),
               "a tabela mostra os 2 pontos: "_t + firstPos + " e " + secondPos + ", valor " + firstValue);

    const bool moved = list->setCell (1, EventList::position, "3.1");
    const bool level = list->setCell (0, EventList::value, "-6 dB");
    const bool bent = list->setCell (0, EventList::tension, "0,5");
    const auto shownLevel = list->cellText (0, EventList::value);
    const auto afterEdits = points();
    const bool badPos = list->setCell (0, EventList::position, "x");
    const auto badStatus = list->getStatus();
    const bool badValue = list->setCell (0, EventList::value, "alto");
    rep.check (moved && level && bent && afterEdits == "0/0.50 7680/0.00" && shownLevel == "-6,0 dB" && ! badPos && ! badValue
                   && badStatus.isNotEmpty() && points() == afterEdits,
               "digitar grava: o 2º ponto vai para 3.1, o 1º para "_t + shownLevel + " com curva 0,5; texto errado não muda nada ("
                   + badStatus + ")");

    const bool added = list->addPoint();
    const auto afterAdd = points();
    juce::SparseSet<int> first;
    first.addRange ({ 0, 1 });
    const bool removed = list->removeRows (first);
    const auto afterRemove = points();
    app.run ("edit.undo");
    rep.check (added && afterAdd == "0/0.50 7680/0.00 8640/0.00" && removed && afterRemove == "7680/0.00 8640/0.00" && points() == afterAdd
                   && list->getNumRows() == 3,
               "Novo ponto entra um tempo depois do último; apagar a 1ª linha tira o ponto; Ctrl+Z volta ("_t + afterRemove + ")"_t);

    parent.removeChildComponent (list.get());
    list.reset();
    parent.removeChildComponent (&lanes);
    parent.setLookAndFeel (nullptr);
}

} // namespace whynot::selftest
