// Grupos e pastas de faixas (pesquisa, item 22; 04/12).
// - Mixer: um grupo é uma trilha de mixer (papel "bus") por onde outras trilhas saem (MixerTrack::output, pelo id).
//   Tem fader, mudo, solo e efeitos próprios; grupo dentro de grupo vale. mixer.group cria o grupo e roteia as
//   trilhas; mixer.ungroup devolve as trilhas para a saída do grupo e apaga o grupo; mixer.setCollapsed recolhe.
// - Playlist: uma pasta é uma raia que guarda outras (PlaylistTrack::folder). O mudo e o solo da pasta valem para
//   as de dentro (Project::laneSounds); recolhida, as de dentro somem da tela e continuam tocando.
// Cada comando é um passo de desfazer. Os campos novos são opcionais no .wnl: projeto antigo abre igual.

#include "CommandRegistry.h"

namespace whynot
{

namespace
{
    using params::schema;

    juce::var object (std::initializer_list<std::pair<const char*, juce::var>> kv)
    {
        auto o = new juce::DynamicObject();

        for (auto& [k, v] : kv)
            o->setProperty (k, v);

        return juce::var (o);
    }

    /** Raia pelo id ou pelo número (1 = a primeira), como os outros comandos da playlist. */
    juce::String laneId (const Project& p, const juce::var& v)
    {
        if (v.isInt() || v.isDouble() || v.isInt64())
        {
            const int index = (int) v - 1;
            return juce::isPositiveAndBelow (index, (int) p.playlistTracks.size()) ? p.playlistTracks[(size_t) index].id : juce::String();
        }

        return p.findPlaylistTrack (v.toString()) != nullptr ? v.toString() : juce::String();
    }

    int laneIndex (const Project& p, const juce::String& id)
    {
        for (size_t i = 0; i < p.playlistTracks.size(); ++i)
            if (p.playlistTracks[i].id == id)
                return (int) i;

        return -1;
    }

    PlaylistTrack* lane (Project& p, const juce::String& id)
    {
        for (auto& t : p.playlistTracks)
            if (t.id == id)
                return &t;

        return nullptr;
    }

    /** `lane` está dentro de `folder`, direto ou por pastas no meio? */
    bool insideFolder (const Project& p, const juce::String& laneId, const juce::String& folder)
    {
        for (auto* f : p.laneFolders (laneId))
            if (f->id == folder)
                return true;

        return false;
    }

    /** Põe a raia (com as de dentro dela) logo depois da última raia da pasta, para a pasta ficar junta na tela. */
    void moveIntoFolderBlock (Project& p, const juce::String& id, const juce::String& folder)
    {
        juce::StringArray movingIds;
        std::vector<PlaylistTrack> moving;

        for (auto& t : p.playlistTracks)
            if (t.id == id || insideFolder (p, t.id, id))
            {
                movingIds.add (t.id);
                moving.push_back (t);
            }

        std::erase_if (p.playlistTracks, [&] (const PlaylistTrack& t) { return movingIds.contains (t.id); });

        int at = laneIndex (p, folder) + 1;

        if (at <= 0)
            at = (int) p.playlistTracks.size();

        while (at < (int) p.playlistTracks.size() && insideFolder (p, p.playlistTracks[(size_t) at].id, folder))
            ++at;

        p.playlistTracks.insert (p.playlistTracks.begin() + at, moving.begin(), moving.end());
    }
}

void registerGroupCommands (CommandRegistry& r)
{
    //==========================================================================
    // Mixer
    r.add ({ "mixer.group", "Agrupar trilhas"_t,
             schema ({ { "tracks", "array", true, "Ids das trilhas de mixer que vão sair pelo grupo (um grupo pode entrar em outro)"_t },
                       { "name", "string", false, "Nome do grupo; ausente = \"Grupo\""_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 juce::StringArray ids;

                 if (auto* list = a["tracks"].getArray())
                     for (auto& v : *list)
                         ids.addIfNotAlreadyThere (v.toString());

                 if (ids.isEmpty())
                     return CommandResult::fail ("Diga quais trilhas entram no grupo (tracks)."_t);

                 for (auto& id : ids)
                     if (p.findMixer (id) == nullptr || id == masterTrackId)
                         return CommandResult::fail ("Trilha de mixer não encontrada (o master não entra em grupo): "_t + id);

                 // o grupo sai por onde as trilhas saíam, se todas iam para o mesmo lugar; senão, pelo master
                 auto out = p.resolveOutput (p.findMixer (ids[0])->output);

                 for (auto& id : ids)
                     if (p.resolveOutput (p.findMixer (id)->output) != out || ids.contains (out))
                         out = masterTrackId;

                 const auto name = params::string (a, "name").trim().substring (0, 40);
                 MixerTrack g;

                 do
                     g.id = makeId ("mx");
                 while (p.findMixer (g.id) != nullptr);

                 g.name = name.isNotEmpty() ? name : juce::String ("Grupo");
                 g.colour = p.findMixer (ids[0])->colour;
                 g.role = "bus";
                 g.output = out == masterTrackId ? juce::String() : out;

                 // na frente da primeira trilha do grupo
                 auto at = std::find_if (p.mixer.begin(), p.mixer.end(), [&] (const MixerTrack& m) { return ids.contains (m.id) || m.isMaster(); });
                 p.mixer.insert (at, g);

                 for (auto& id : ids)
                 {
                     p.findMixer (id)->output = g.id;

                     // um envio ou sidechain que volta do grupo para a trilha fecharia um laço (o comando falha
                     // inteiro: o registro desfaz o que já mudou)
                     if (p.reaches (g.id, id))
                         return CommandResult::fail ("Esse grupo criaria um laço: o som voltaria para a própria trilha."_t);
                 }

                 return CommandResult::success (object ({ { "track", g.id }, { "output", p.resolveOutput (g.output) } }));
             } });

    r.add ({ "mixer.ungroup", "Desfazer grupo"_t,
             schema ({ { "track", "string", true, "Id do grupo: as trilhas e os canais que saem por ele passam a sair por onde ele saía, e ele sai"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 const auto id = params::string (a, "track");
                 const auto* g = p.findMixer (id);

                 if (g == nullptr || g->isMaster())
                     return CommandResult::fail ("Grupo não encontrado (o master não sai)."_t);

                 const auto out = g->output;
                 int moved = 0;

                 for (auto& ch : p.channels)
                     if (ch.output == id)
                     {
                         ch.output = out.isEmpty() ? juce::String (masterTrackId) : out;
                         ++moved;
                     }

                 for (auto& m : p.mixer)
                 {
                     if (m.output == id)
                     {
                         m.output = out;
                         ++moved;
                     }

                     std::erase_if (m.sends, [&id] (const Send& s) { return s.to == id; });

                     for (auto& ins : m.inserts)
                         if (ins.sidechain == id)
                             ins.sidechain = {};
                 }

                 std::erase_if (p.mixer, [&id] (const MixerTrack& m) { return m.id == id; });
                 return CommandResult::success (object ({ { "moved", moved }, { "output", p.resolveOutput (out) } }));
             } });

    r.add ({ "mixer.setCollapsed", "Recolher grupo"_t,
             schema ({ { "track", "string", true, "Id do grupo" },
                       { "on", "boolean", false, "true = recolhe (as trilhas do grupo somem do mixer e continuam tocando); ausente = alterna"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 auto* g = p.findMixer (params::string (a, "track"));

                 if (g == nullptr || g->isMaster())
                     return CommandResult::fail ("Grupo não encontrado."_t);

                 if (p.mixerGroupSize (g->id) == 0 && ! g->collapsed)
                     return CommandResult::fail ("Nenhuma trilha sai por \""_t + g->name + "\": não há o que recolher."_t);

                 g->collapsed = params::boolean (a, "on", ! g->collapsed);
                 return CommandResult::success (object ({ { "collapsed", g->collapsed }, { "tracks", p.mixerGroupSize (g->id) } }));
             } });

    //==========================================================================
    // Playlist
    r.add ({ "playlist.groupLanes", "Nova pasta de raias"_t,
             schema ({ { "tracks", "array", true, "Raias (id ou número, 1 = a primeira) que entram na pasta; uma pasta pode entrar em outra"_t },
                       { "name", "string", false, "Nome da pasta; ausente = \"Pasta\""_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 juce::StringArray ids;

                 if (auto* list = a["tracks"].getArray())
                     for (auto& v : *list)
                     {
                         const auto id = laneId (p, v);

                         if (id.isEmpty())
                             return CommandResult::fail ("Raia não encontrada: "_t + v.toString());

                         ids.addIfNotAlreadyThere (id);
                     }

                 if (ids.isEmpty())
                     return CommandResult::fail ("Diga quais raias entram na pasta (tracks)."_t);

                 if ((int) p.playlistTracks.size() >= maxPlaylistTracks)
                     return CommandResult::fail ("A playlist já está no máximo de raias."_t);

                 // quem está dentro de outra raia escolhida vai junto com ela, sem mudar de pasta
                 juce::StringArray direct;

                 for (auto& id : ids)
                     if (! std::any_of (ids.begin(), ids.end(), [&] (const juce::String& other) { return other != id && insideFolder (p, id, other); }))
                         direct.add (id);

                 // a pasta nova fica onde as raias estavam: dentro da mesma pasta, se todas estavam na mesma
                 auto parent = p.findPlaylistTrack (direct[0])->folder;

                 for (auto& id : direct)
                     if (p.findPlaylistTrack (id)->folder != parent)
                         parent = {};

                 PlaylistTrack folder;

                 do
                     folder.id = makeId ("pl");
                 while (p.findPlaylistTrack (folder.id) != nullptr);

                 const auto name = params::string (a, "name").trim().substring (0, 40);
                 folder.name = name.isNotEmpty() ? name : juce::String ("Pasta");
                 folder.folder = parent;
                 folder.colour = p.findPlaylistTrack (direct[0])->colour;

                 int first = (int) p.playlistTracks.size();

                 for (auto& id : direct)
                     first = juce::jmin (first, laneIndex (p, id));

                 p.playlistTracks.insert (p.playlistTracks.begin() + first, folder);

                 // as raias entram na ordem em que estavam na playlist
                 juce::StringArray ordered;

                 for (auto& t : p.playlistTracks)
                     if (direct.contains (t.id))
                         ordered.add (t.id);

                 for (auto& id : ordered)
                 {
                     lane (p, id)->folder = folder.id;
                     moveIntoFolderBlock (p, id, folder.id);
                 }

                 return CommandResult::success (object ({ { "track", folder.id }, { "position", laneIndex (p, folder.id) + 1 } }));
             } });

    r.add ({ "playlist.setLaneFolder", "Pôr raia na pasta"_t,
             schema ({ { "track", "string", true, "Raia: id ou número (1 = a primeira)"_t },
                       { "folder", "string", true, "A pasta (id ou número); vazio = tira da pasta"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 const auto id = laneId (p, a["track"]);
                 const bool out = a["folder"].toString().isEmpty();
                 const auto folder = out ? juce::String() : laneId (p, a["folder"]);

                 if (id.isEmpty())
                     return CommandResult::fail ("Raia não encontrada."_t);

                 if (! out && folder.isEmpty())
                     return CommandResult::fail ("Pasta não encontrada."_t);

                 if (! out && (folder == id || insideFolder (p, folder, id)))
                     return CommandResult::fail ("Uma pasta não entra nela mesma nem numa pasta que está dentro dela."_t);

                 lane (p, id)->folder = folder;

                 if (! out)
                     moveIntoFolderBlock (p, id, folder);

                 return CommandResult::success (object ({ { "track", id }, { "folder", folder }, { "position", laneIndex (p, id) + 1 } }));
             } });

    r.add ({ "playlist.ungroupLanes", "Desfazer pasta"_t,
             schema ({ { "track", "string", true, "A pasta (id ou número): as raias de dentro voltam para fora; a pasta some se não tiver blocos"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 const auto id = laneId (p, a["track"]);

                 if (id.isEmpty() || ! p.laneIsFolder (id))
                     return CommandResult::fail ("Essa raia não é uma pasta."_t);

                 const auto parent = p.findPlaylistTrack (id)->folder;

                 for (auto& t : p.playlistTracks)
                     if (t.folder == id)
                         t.folder = parent;

                 // a pasta com blocos vira uma raia comum: os blocos dela não somem
                 const bool hasBlocks = std::any_of (p.playlistItems.begin(), p.playlistItems.end(), [&] (const PlaylistItem& i) { return i.track == id; });

                 if (hasBlocks)
                     lane (p, id)->collapsed = false;
                 else
                     std::erase_if (p.playlistTracks, [&id] (const PlaylistTrack& t) { return t.id == id; });

                 return CommandResult::success (object ({ { "removed", ! hasBlocks } }));
             } });

    r.add ({ "playlist.setLaneCollapsed", "Recolher pasta"_t,
             schema ({ { "track", "string", true, "A pasta (id ou número)"_t },
                       { "on", "boolean", false, "true = recolhe (as raias de dentro somem da tela e continuam tocando); ausente = alterna"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 const auto id = laneId (p, a["track"]);

                 if (id.isEmpty() || ! p.laneIsFolder (id))
                     return CommandResult::fail ("Essa raia não é uma pasta."_t);

                 auto* t = lane (p, id);
                 t->collapsed = params::boolean (a, "on", ! t->collapsed);
                 return CommandResult::success (object ({ { "collapsed", t->collapsed } }));
             } });
}

} // namespace whynot
