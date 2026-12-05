// Autoteste dos grupos e pastas de faixas (pesquisa, item 22; 04/12). Dono: Grupos e pastas.
// - mixer.group: o grupo nasce com papel bus, as trilhas saem por ele (pelo id), desfazer volta tudo num passo;
//   grupo dentro de grupo; o mudo do grupo de fora cala o render; laço recusado; recolher esconde do mixer;
// - playlist.groupLanes: a pasta guarda as raias juntas, pasta dentro de pasta, o mudo e o solo da pasta valem
//   para quem está dentro (inclusive no render da música), recolher esconde e continua tocando;
// - .wnl: os campos vão e voltam, os dois escritores escrevem igual, projeto antigo abre e salva igual, e um
//   arquivo com laço (saída ou pasta) abre sem travar.

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"
#include "../../ui/MixerView.h"
#include "../../ui/Playlist.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    template <typename T>
    int countOf (juce::Component& c)
    {
        int n = dynamic_cast<T*> (&c) != nullptr && c.isVisible() ? 1 : 0;

        for (auto* child : c.getChildren())
            n += countOf<T> (*child);

        return n;
    }

    bool savePng (juce::Component& c, const juce::File& file)
    {
        const auto image = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
        file.deleteFile();

        if (juce::FileOutputStream out (file); out.openedOk())
        {
            juce::PNGImageFormat png;
            return png.writeImageToStream (image, out) && image.getWidth() > 0;
        }

        return false;
    }

    juce::String mixerOf (const Project& p, const juce::String& channelName)
    {
        const auto* ch = p.findChannel (channelId (p, channelName));
        return ch != nullptr ? ch->output : juce::String();
    }

    /** Só o kick toca: os outros canais do kit ficam sem passos. */
    void onlyKick (AppController& app)
    {
        const auto channels = app.getModel().get().channels;

        for (auto& c : channels)
            setGrid (app, c.id, c.name == "Kick" ? "x...x...x...x..." : "................");
    }

    float renderPeak (AppController& app, const juce::File& wav, const char* what)
    {
        app.run ("project.exportWav", args ({ { "path", wav.getFullPathName() }, { "loops", 1 }, { "what", what } }));
        return peakDb (readWav (wav));
    }

    juce::String db (float v)   { return juce::String (v, 1).replaceCharacter ('.', ','); }
}

void runGroupsSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    theme::LookAndFeel laf;   // o visual da casa, só neste pai (nada global)
    juce::Component host;
    host.setLookAndFeel (&laf);
    host.setSize (1400, 700);

    //--------------------------------------------------------------------------
    rep.section ("Grupos no mixer (04/12)"_t);
    {
        app.run ("project.new");
        const auto kick = mixerOf (model.get(), "Kick"), clap = mixerOf (model.get(), "Clap"), bass = mixerOf (model.get(), "808");
        const auto tracksBefore = model.get().mixer.size();

        const auto made = app.run ("mixer.group", args ({ { "tracks", juce::Array<juce::var> { kick, clap } }, { "name", "Bateria" } }));
        const auto bus = made.value["track"].toString();
        const auto* g = model.get().findMixer (bus);
        rep.check (made.ok && g != nullptr && g->name == "Bateria" && g->role == "bus" && model.get().findMixer (kick)->output == bus
                       && model.get().findMixer (clap)->output == bus && model.get().resolveOutput (g->output) == masterTrackId
                       && model.get().mixerGroupSize (bus) == 2,
                   "mixer.group: o grupo nasce com papel bus e o kick e o clap saem por ele (pelo id)"_t);

        app.run ("edit.undo");
        rep.check (model.get().mixer.size() == tracksBefore && model.get().findMixer (bus) == nullptr
                       && model.get().findMixer (kick)->output.isEmpty() && model.get().findMixer (clap)->output.isEmpty(),
                   "Ctrl+Z desfaz o grupo inteiro num passo só"_t);
        app.run ("edit.redo");
        rep.check (model.get().findMixer (bus) != nullptr && model.get().findMixer (kick)->output == bus, "refazer traz o grupo de volta"_t);

        const auto outer = app.run ("mixer.group", args ({ { "tracks", juce::Array<juce::var> { bus, bass } }, { "name", "Beat" } })).value["track"].toString();
        const auto groups = model.get().mixerGroups (kick);
        rep.check (outer.isNotEmpty() && model.get().findMixer (bus)->output == outer && model.get().findMixer (bass)->output == outer
                       && groups.size() == 2 && groups[0]->id == bus && groups[1]->id == outer,
                   "grupo dentro de grupo: kick → Bateria → Beat → master"_t);

        const auto loop = app.run ("mixer.setOutput", args ({ { "track", outer }, { "output", kick } }));
        const auto loop2 = app.run ("mixer.group", args ({ { "tracks", juce::Array<juce::var> { juce::String (masterTrackId) } } }));
        rep.check (! loop.ok && loop.error.contains ("laço"_t) && ! loop2.ok && model.get().findMixer (outer)->output.isEmpty(),
                   "laço recusado (o grupo não sai por quem está dentro dele) e o master não entra em grupo"_t);

        // o grupo é uma trilha de verdade: o mudo dele cala o som de dentro, o fader dele abaixa
        onlyKick (app);
        const auto wav = ctx.work.getChildFile ("grupos-mixer.wav");
        const float open = renderPeak (app, wav, "pattern");
        app.run ("mixer.setMute", args ({ { "track", outer }, { "on", true } }));
        const float mutedOuter = renderPeak (app, wav, "pattern");
        app.run ("mixer.setMute", args ({ { "track", outer }, { "on", false } }));
        app.run ("mixer.setMute", args ({ { "track", bus }, { "on", true } }));
        const float mutedInner = renderPeak (app, wav, "pattern");
        app.run ("mixer.setMute", args ({ { "track", bus }, { "on", false } }));
        app.run ("mixer.setVolume", args ({ { "track", outer }, { "db", -12.0 } }));
        const float quieter = renderPeak (app, wav, "pattern");
        app.run ("mixer.setVolume", args ({ { "track", outer }, { "db", 0.0 } }));
        rep.check (open > -30.0f && mutedOuter < -90.0f && mutedInner < -90.0f && std::abs ((open - quieter) - 12.0f) < 1.5f,
                   "render: o kick toca pelos dois grupos, o mudo de qualquer um cala e o fader do de fora abaixa 12 dB (pico "_t
                       + db (open) + "; " + db (mutedOuter) + "; " + db (mutedInner) + "; " + db (quieter) + " dB)");

        // recolher: as trilhas de dentro (e o grupo de dentro) somem do mixer, o grupo de fora fica
        MixerView mixer (app);
        host.addAndMakeVisible (mixer);
        mixer.setBounds (host.getLocalBounds());
        mixer.refresh (model.get());
        const int stripsOpen = countOf<MixerStrip> (mixer);
        const auto collapsed = app.run ("mixer.setCollapsed", args ({ { "track", outer }, { "on", true } }));
        mixer.refresh (model.get());
        const int stripsClosed = countOf<MixerStrip> (mixer);
        rep.check (collapsed.ok && model.get().mixerHidden (kick) && model.get().mixerHidden (bus) && ! model.get().mixerHidden (outer)
                       && stripsClosed == stripsOpen - 4,
                   "recolher o grupo Beat esconde Bateria, kick, clap e 808 ("_t + juce::String (stripsOpen) + " → " + juce::String (stripsClosed) + " trilhas)");
        rep.check (! app.run ("mixer.setCollapsed", args ({ { "track", kick } })).ok, "trilha sem ninguém dentro não recolhe"_t);
        app.run ("mixer.setCollapsed", args ({ { "track", outer }, { "on", false } }));
        app.run ("mixer.setCollapsed", args ({ { "track", bus }, { "on", true } }));
        mixer.refresh (model.get());
        rep.check (savePng (mixer, ctx.work.getChildFile ("grupos-mixer.png")), "captura do mixer com o grupo Bateria recolhido dentro do Beat"_t);
        host.removeChildComponent (&mixer);

        // .wnl: vai e volta, os dois escritores iguais
        const auto file = ctx.work.getChildFile ("grupos.wnl");
        app.run ("project.save", args ({ { "path", file.getFullPathName() } }));
        const auto mixerBefore = model.get().mixer;
        app.run ("project.new");
        app.run ("project.open", args ({ { "path", file.getFullPathName() } }));
        rep.check (model.get().findMixer (bus) != nullptr && model.get().findMixer (bus)->collapsed && model.get().findMixer (kick)->output == bus
                       && model.get().findMixer (bus)->output == outer && model.get().mixer == mixerBefore,
                   "salvar e abrir: grupos, saídas e o recolhido voltam iguais"_t);
        rep.check (wnl::toJson (model.get()) == wnl::toJsonReference (model.get()), "os dois escritores do .wnl escrevem os grupos igual"_t);

        // desfazer o grupo: quem saía por ele sai por onde ele saía
        const auto undone = app.run ("mixer.ungroup", args ({ { "track", bus } }));
        rep.check (undone.ok && model.get().findMixer (bus) == nullptr && model.get().findMixer (kick)->output == outer
                       && model.get().findMixer (clap)->output == outer && (int) undone.value["moved"] == 2,
                   "mixer.ungroup: o kick e o clap passam a sair pelo Beat"_t);
        app.run ("mixer.ungroup", args ({ { "track", outer } }));
        rep.check (model.get().findMixer (kick)->output.isEmpty() && model.get().findMixer (bass)->output.isEmpty(),
                   "desfazer o de fora: tudo volta ao master"_t);
    }

    //--------------------------------------------------------------------------
    rep.section ("Pastas na playlist (04/12)"_t);
    {
        app.run ("project.new");
        onlyKick (app);
        const auto lanes = model.get().playlistTracks;
        const auto l1 = lanes[0].id, l2 = lanes[1].id, l3 = lanes[2].id;
        app.run ("playlist.addItem", args ({ { "track", l2 }, { "start", 0 } }));
        const auto lanesBefore = model.get().playlistTracks.size();

        const auto made = app.run ("playlist.groupLanes", args ({ { "tracks", juce::Array<juce::var> { 1, 2 } }, { "name", "Bateria" } }));
        const auto inner = made.value["track"].toString();
        {
            const auto& pl = model.get().playlistTracks;
            rep.check (made.ok && pl.size() >= lanesBefore + 1 && pl[0].id == inner && pl[0].name == "Bateria" && pl[1].id == l1 && pl[2].id == l2
                           && pl[1].folder == inner && pl[2].folder == inner && pl[3].folder.isEmpty(),
                       "playlist.groupLanes: a pasta entra onde as raias estavam e guarda as duas"_t);
        }
        app.run ("edit.undo");
        rep.check (model.get().playlistTracks.size() == lanesBefore && model.get().findPlaylistTrack (inner) == nullptr
                       && model.get().findPlaylistTrack (l1)->folder.isEmpty(),
                   "Ctrl+Z desfaz a pasta num passo só"_t);
        app.run ("edit.redo");

        // pasta dentro de pasta, com a raia 3 que estava fora (ela vem para junto)
        const auto outer = app.run ("playlist.groupLanes", args ({ { "tracks", juce::Array<juce::var> { inner, l3 } }, { "name", "Beat" } })).value["track"].toString();
        juce::StringArray order;

        for (size_t i = 0; i < 5 && i < model.get().playlistTracks.size(); ++i)
            order.add (model.get().playlistTracks[i].id);

        rep.check (order == juce::StringArray { outer, inner, l1, l2, l3 } && model.get().findPlaylistTrack (inner)->folder == outer
                       && model.get().laneFolders (l2).size() == 2,
                   "pasta dentro de pasta: Beat > Bateria > raias 1 e 2, e a raia 3 no Beat"_t);
        rep.check (! app.run ("playlist.setLaneFolder", args ({ { "track", outer }, { "folder", inner } })).ok,
                   "uma pasta não entra numa pasta que está dentro dela"_t);

        // o mudo e o solo da pasta valem para quem está dentro
        const auto wav = ctx.work.getChildFile ("grupos-playlist.wav");
        app.run ("playlist.setTrack", args ({ { "track", outer }, { "muted", true } }));
        const bool mutedByFolder = ! model.get().laneSounds (l2);
        const float silent = renderPeak (app, wav, "song");
        app.run ("playlist.setTrack", args ({ { "track", outer }, { "muted", false } }));
        const float plays = renderPeak (app, wav, "song");
        app.run ("playlist.setTrack", args ({ { "track", inner }, { "solo", true } }));
        const bool soloInside = model.get().laneSounds (l2) && ! model.get().laneSounds (l3);
        app.run ("playlist.setTrack", args ({ { "track", inner }, { "solo", false } }));
        rep.check (mutedByFolder && soloInside && silent < -90.0f && plays > -30.0f,
                   "a pasta muda cala a raia de dentro (no render: "_t + db (silent) + " contra " + db (plays)
                       + " dB) e o solo da pasta faz tocar só quem está nela"_t);

        // recolher: some da tela e continua tocando
        app.run ("playlist.setLaneCollapsed", args ({ { "track", inner }, { "on", true } }));
        const float collapsedPlays = renderPeak (app, wav, "song");
        rep.check (model.get().laneHidden (l2) && ! model.get().laneHidden (inner) && model.get().laneSounds (l2) && collapsedPlays > -30.0f,
                   "pasta recolhida: as raias de dentro somem e continuam tocando"_t);

        Playlist playlist (app);
        host.addAndMakeVisible (playlist);
        playlist.setBounds (host.getLocalBounds());
        playlist.refresh (model.get());
        rep.check (savePng (playlist, ctx.work.getChildFile ("grupos-playlist.png")), "captura da playlist com a pasta Bateria recolhida dentro do Beat"_t);
        host.removeChildComponent (&playlist);

        // .wnl
        const auto file = ctx.work.getChildFile ("pastas.wnl");
        app.run ("project.save", args ({ { "path", file.getFullPathName() } }));
        const auto before = model.get().playlistTracks;
        app.run ("project.new");
        app.run ("project.open", args ({ { "path", file.getFullPathName() } }));
        rep.check (model.get().playlistTracks == before && wnl::toJson (model.get()) == wnl::toJsonReference (model.get()),
                   "salvar e abrir: as pastas voltam iguais, e os dois escritores escrevem igual"_t);

        // tirar da pasta e desfazer a pasta
        rep.check (app.run ("playlist.setLaneFolder", args ({ { "track", l3 }, { "folder", "" } })).ok
                       && model.get().findPlaylistTrack (l3)->folder.isEmpty(),
                   "tirar a raia 3 da pasta"_t);
        const auto undone = app.run ("playlist.ungroupLanes", args ({ { "track", inner } }));
        rep.check (undone.ok && (bool) undone.value["removed"] && model.get().findPlaylistTrack (inner) == nullptr
                       && model.get().findPlaylistTrack (l1)->folder == outer && model.get().findPlaylistTrack (l2)->folder == outer,
                   "desfazer a pasta Bateria: as raias sobem para o Beat e a pasta vazia sai"_t);
        rep.check (! app.run ("playlist.setLaneCollapsed", args ({ { "track", l1 } })).ok, "raia que não é pasta não recolhe"_t);
    }

    //--------------------------------------------------------------------------
    rep.section ("Grupos: projeto antigo abre igual (04/12)"_t);
    {
        // um projeto salvo antes dos grupos (o Demo desta rodada não tem nenhum): abrir e salvar dá o mesmo texto
        if (ctx.demoProject.existsAsFile())
        {
            const auto text = ctx.demoProject.loadFileAsString();
            Project p;
            const auto loaded = wnl::fromJson (text, p);
            rep.check (loaded.wasOk() && wnl::toJson (p) == text && ! text.contains ("\"collapsed\"") && ! text.contains ("\"folder\""),
                       "o Demo (sem grupos) abre e salva byte a byte igual, sem campo novo"_t);
        }
        else
        {
            rep.check (false, "sem o Demo: projeto antigo não testado"_t);
        }

        // um arquivo estranho: saída em laço (A por B, B por A) e pasta em laço; abre sem travar e desfaz os laços
        app.run ("project.new");
        Project odd = model.get();
        MixerTrack a, b;
        a.id = "mx_a"; a.name = "A"; a.output = "mx_b";
        b.id = "mx_b"; b.name = "B"; b.output = "mx_a";
        odd.mixer.insert (odd.mixer.begin(), { a, b });
        odd.playlistTracks[0].folder = odd.playlistTracks[1].id;
        odd.playlistTracks[1].folder = odd.playlistTracks[0].id;
        Project back;
        const auto reopened = wnl::fromJson (wnl::toJson (odd), back);
        const auto* ra = back.findMixer ("mx_a");
        const auto* rb = back.findMixer ("mx_b");
        rep.check (reopened.wasOk() && ra != nullptr && rb != nullptr
                       && (back.resolveOutput (ra->output) == masterTrackId || back.resolveOutput (rb->output) == masterTrackId)
                       && (back.playlistTracks[0].folder.isEmpty() || back.playlistTracks[1].folder.isEmpty()),
                   "arquivo com saída e pasta em laço: abre, e o laço vira master / raia solta"_t);
    }

    host.setLookAndFeel (nullptr);
}

} // namespace whynot::selftest
