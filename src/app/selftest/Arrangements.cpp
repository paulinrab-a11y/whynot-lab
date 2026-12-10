// Autoteste dos arranjos alternativos (08/12; docs/fl-x-whynot-2026-12.md item 11):
// - um projeto começa com um arranjo só, sem a lista no .wnl (o arquivo de hoje não muda);
// - arrangement.add (vazio ou duplicando), select, rename e delete; cada um desfaz num passo;
// - cada arranjo tem os próprios blocos e marcadores, e o fim da música segue o arranjo ativo;
// - o .wnl leva os arranjos (os dois escritores iguais, o recurso "arrangements" em app.features) e volta igual;
// - o seletor na playlist mostra os arranjos e as ações, com captura sem janela (arranjos-playlist.png).

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"
#include "../../ui/Playlist.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

void runArrangementsSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Arranjos alternativos (pesquisa FL x WHYNOT, 08/12)"_t);

    app.run ("project.new");
    app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "length", 4 }, { "unit", "bars" } }));
    const auto& p = model.get();
    const int oneItem = (int) p.playlistItems.size();
    const auto plain = wnl::toJson (p);
    auto listed = app.run ("arrangement.list");
    rep.check (oneItem == 1 && p.arrangements.empty() && ! plain.contains ("\"arrangements\"") && listed.ok
                   && listed.value["arrangements"].size() == 1 && listed.value["arrangements"][0]["name"].toString() == "Arranjo 1",
               "projeto novo: um arranjo só (Arranjo 1), sem a lista no .wnl"_t);

    // duplicar: a versão estendida começa igual e ganha mais um bloco e um marcador
    auto r = app.run ("arrangement.add", args ({ { "name", "Estendida" }, { "clone", true } }));
    rep.check (r.ok && p.arrangements.size() == 2 && p.activeArrangement == 1 && (int) p.playlistItems.size() == oneItem,
               "duplicar: o arranjo novo (Estendida) começa com os mesmos blocos e passa a ser o ativo"_t);

    app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 4 }, { "length", 4 }, { "unit", "bars" } }));
    app.run ("playlist.addMarker", args ({ { "at", 4 }, { "unit", "bars" }, { "name", "Ponte" } }));
    const int extendedEnd = p.songEndTicks();

    r = app.run ("arrangement.select", args ({ { "index", 0 } }));
    rep.check (r.ok && p.activeArrangement == 0 && (int) p.playlistItems.size() == oneItem && p.markers.empty()
                   && p.songEndTicks() < extendedEnd,
               "trocar para o Arranjo 1: um bloco, sem a Ponte, e a música acaba antes ("_t
                   + juce::String (p.songEndTicks()) + " < " + juce::String (extendedEnd) + " ticks)");

    app.run ("edit.undo");
    rep.check (p.activeArrangement == 1 && p.playlistItems.size() == 2 && p.markers.size() == 1,
               "desfazer a troca volta para a Estendida, com os 2 blocos e a Ponte"_t);

    r = app.run ("arrangement.select", args ({ { "name", "arranjo 1" } }));
    rep.check (r.ok && p.activeArrangement == 0, "trocar pelo nome (sem diferença de maiúsculas)"_t);

    // vazio: as mesmas raias, sem blocos
    r = app.run ("arrangement.add", args ({ { "name", "Clipe" } }));
    rep.check (r.ok && p.arrangements.size() == 3 && p.activeArrangement == 2 && p.playlistItems.empty() && p.playlistTracks.size() >= 12,
               "novo arranjo vazio: as raias ficam, sem blocos"_t);

    r = app.run ("arrangement.rename", args ({ { "index", 2 }, { "to", "Versão do clipe"_t } }));
    rep.check (r.ok && p.arrangements[2].name == "Versão do clipe"_t && ! app.run ("arrangement.rename", args ({ { "to", "  " } })).ok,
               "renomear; nome vazio é recusado"_t);

    // o .wnl: os dois escritores iguais, o recurso marcado e a volta igual
    {
        const auto json = wnl::toJson (p);
        Project back;
        wnl::LoadReport report;
        const bool read = wnl::fromJson (json, back, &report).wasOk();
        rep.check (json == wnl::toJsonReference (p) && json.contains ("\"arrangements\"") && json.contains ("\"activeArrangement\"")
                       && json.contains ("\"features\"") && read && back.arrangements == p.arrangements
                       && back.activeArrangement == 2 && back.playlistItems == p.playlistItems && ! report.savedByNewerApp(),
                   "o .wnl leva os 3 arranjos (os dois escritores iguais, o recurso em app.features) e volta igual"_t);

        back.selectArrangement (1);
        rep.check (back.playlistItems.size() == 2 && back.markers.size() == 1 && back.markers[0].name == "Ponte",
                   "no projeto lido de volta, a Estendida tem os 2 blocos e a Ponte"_t);
    }

    // apagar: o ativo apagado passa para o vizinho; o último não sai
    r = app.run ("arrangement.delete");
    rep.check (r.ok && p.arrangements.size() == 2 && p.activeArrangement == 1 && p.playlistItems.size() == 2,
               "apagar o ativo (o do clipe) passa a tocar o vizinho (a Estendida)"_t);
    app.run ("arrangement.delete", args ({ { "index", 0 } }));
    rep.check (p.arrangements.size() == 1 && p.arrangements[0].name == "Estendida" && p.activeArrangement == 0
                   && p.playlistItems.size() == 2 && ! app.run ("arrangement.delete").ok,
               "sobrando um (a Estendida, com o nome dela), o último arranjo não pode ser apagado"_t);
    app.run ("arrangement.rename", args ({ { "to", "Arranjo 1" } }));
    rep.check (p.arrangements.empty() && ! wnl::toJson (p).contains ("\"arrangements\""),
               "um só com o nome de sempre: a lista some do .wnl (o arquivo de hoje não muda)"_t);

    // a tela: o seletor na playlist
    {
        app.run ("arrangement.add", args ({ { "name", "Curta" }, { "clone", true } }));
        theme::LookAndFeel laf;
        juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
        host.setLookAndFeel (&laf);
        host.setSize (1400, 420);
        Playlist playlist (app);
        host.addAndMakeVisible (playlist);
        playlist.setBounds (host.getLocalBounds());
        playlist.refresh (model.get());

        auto& box = playlist.getArrangementBox();
        rep.check (box.getNumItems() == 6 && box.getSelectedId() == 2 && box.getItemText (1) == "Curta"
                       && box.getItemText (0) == "Arranjo 1",
                   "o seletor da playlist mostra os 2 arranjos (o ativo escolhido) e as 4 ações"_t);

        box.setSelectedId (1, juce::sendNotificationSync);   // trocar pela tela
        rep.check (model.get().activeArrangement == 0, "escolher no seletor troca o arranjo"_t);

        playlist.refresh (model.get());
        const auto png = ctx.work.getChildFile ("arranjos-playlist.png");
        const auto image = juce::SoftwareImageType().convert (host.createComponentSnapshot (host.getLocalBounds(), true, 1.0f));
        png.deleteFile();
        bool saved = false;

        if (juce::FileOutputStream out (png); out.openedOk())
            saved = juce::PNGImageFormat().writeImageToStream (image, out);

        rep.check (saved, "captura da playlist com o seletor (arranjos-playlist.png)"_t);
        host.removeChildComponent (&playlist);
        host.setLookAndFeel (nullptr);
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
