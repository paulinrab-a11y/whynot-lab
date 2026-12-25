#include "WnlFormat.h"
#include "../automation/AutomationTarget.h"
#include "../automation/Macros.h"
#include "../common/FolderHints.h"
#include "../common/SafeJson.h"
#include "NoteCurves.h"
#include "WnlPaths.h"
#include "../dsp/FxCatalog.h"
#include "../audio/PianoPresets.h"
#include "../synth/SynthParams.h"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <unordered_set>

namespace whynot::wnl
{

namespace
{
    const char* const formatName = "whynot-lab-project";

    juce::var obj()  { return juce::var (new juce::DynamicObject()); }

    void set (juce::var& o, const juce::Identifier& key, const juce::var& value)
    {
        o.getDynamicObject()->setProperty (key, value);
    }

    juce::var roundTo (double v, int decimals)
    {
        const double scale = std::pow (10.0, decimals);
        return std::round (v * scale) / scale;
    }

    // Leitura tolerante: valor ausente ou de tipo errado vira o padrão.
    juce::String getString (const juce::var& o, const char* key, const juce::String& fallback = {})
    {
        const auto& v = o[key];
        return v.isString() ? v.toString() : fallback;
    }

    double getDouble (const juce::var& o, const char* key, double fallback)
    {
        const auto& v = o[key];
        return (v.isDouble() || v.isInt() || v.isInt64()) ? (double) v : fallback;
    }

    int asInt (const juce::var& v, int fallback)
    {
        // número fora do int (arquivo corrompido) é limitado, em vez de virar comportamento indefinido
        if (v.isInt())
            return (int) v;

        if (v.isInt64())
            return (int) juce::jlimit ((juce::int64) std::numeric_limits<int>::min(), (juce::int64) std::numeric_limits<int>::max(), (juce::int64) v);

        if (v.isDouble())
        {
            const double d = v;
            return std::isfinite (d) ? (int) juce::jlimit ((double) std::numeric_limits<int>::min(), (double) std::numeric_limits<int>::max(), d)
                                     : fallback;
        }

        return fallback;
    }

    int getInt (const juce::var& o, const char* key, int fallback)   { return asInt (o[key], fallback); }

    bool getBool (const juce::var& o, const char* key, bool fallback)
    {
        const auto& v = o[key];
        return v.isBool() ? (bool) v : fallback;
    }

    /** Número do arquivo → float que cabe num float: 1e308 viraria infinito, que o toJson escreve como um
        texto que não é JSON (o projeto salvo não abriria mais). */
    float finiteFloat (double v)
    {
        constexpr double top = (double) std::numeric_limits<float>::max();
        return std::isfinite (v) ? (float) juce::jlimit (-top, top, v) : 0.0f;
    }

    int sanitiseRoll (int roll)
    {
        for (int allowed : { 1, 2, 3, 4, 6, 8 })
            if (roll == allowed)
                return roll;

        return 1;
    }

    const char* const noteNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

    int rootFromName (const juce::String& name)
    {
        for (int i = 0; i < 12; ++i)
            if (name.equalsIgnoreCase (noteNames[i]))
                return i;

        return 0;
    }

    juce::String relativeTo (const juce::File& f, const juce::File& folder)
    {
        return f.getRelativePathFrom (folder).replaceCharacter ('\\', '/');
    }

    juce::var pluginToJson (const PluginRef& r)
    {
        auto o = obj();
        set (o, "name", r.name);
        set (o, "manufacturer", r.manufacturer);
        set (o, "format", r.format);
        set (o, "file", r.file);
        set (o, "uid", r.uid);
        set (o, "instrument", r.instrument);
        set (o, "state", r.state);
        return o;
    }

    /** external: o arquivo veio de fora. Aí um plugin apontado para a rede fica sem caminho (aparece como
        plugin ausente): abrir o projeto de alguém não carrega código de um servidor. */
    PluginRef pluginFromJson (const juce::var& o, bool external)
    {
        PluginRef r;
        r.name = getString (o, "name");
        r.manufacturer = getString (o, "manufacturer");
        r.format = getString (o, "format", r.format);
        r.file = getString (o, "file");

        if (external && paths::classify (r.file.toStdString()) == paths::Kind::network)
        {
            juce::Logger::writeToLog ("Projeto: plugin com caminho de rede fica sem caminho ("_t + r.name.substring (0, 80) + ")");
            r.file = {};
        }

        r.uid = getString (o, "uid");
        r.instrument = getBool (o, "instrument", false);
        r.state = getString (o, "state");
        return r;
    }

    //==========================================================================
    // Recursos opcionais mais novos que o esquema (10/11). Até aqui, campo opcional novo entrava sem subir o
    // esquema, e um app do mesmo esquema que não conhecia o campo abria o arquivo, descartava o campo e o
    // apagava ao salvar, sem aviso. Daqui para frente: TODO campo opcional novo ganha uma linha aqui (o nome
    // e como saber se o projeto usa). O toJson grava em app.features os nomes que o projeto usa; um app que
    // não conhece algum deles abre o arquivo, avisa (LoadReport::unknownFeatures) e, ao salvar por cima,
    // guarda o original em history/ (keepOlderSchema). Projeto que não usa nada daqui sai sem "features":
    // o arquivo de hoje não muda. Os campos que já existiam em 10/11 (swing, bend, fades, stretch...) não
    // entram: todo app que lê "features" já conhece todos.
    struct Feature
    {
        const char* name;                  // curto, sem acento, fixo para sempre: "nome-do-recurso"
        bool (*used) (const Project&);     // o projeto tem algum valor desse campo que sai no arquivo?
    };

    const std::vector<Feature>& featureTable()
    {
        static const std::vector<Feature> table
        {
            // { "exemplo", [] (const Project& p) { return p.exemplo != 0; } },

            // bloco por canal (16/11): PlaylistItem::channel, o bloco de padrão que toca um canal só. Um app que não
            // conhece o campo tocaria o padrão inteiro em cada bloco (o arranjo soaria errado) e apagaria o campo ao salvar
            { "playlist.itemChannel", [] (const Project& p)
              {
                  auto has = [] (const std::vector<PlaylistItem>& items)
                  {
                      return std::any_of (items.begin(), items.end(), [] (const PlaylistItem& i) { return i.channel.isNotEmpty(); });
                  };

                  return has (p.playlistItems)
                      || std::any_of (p.arrangements.begin(), p.arrangements.end(), [&has] (const Arrangement& a) { return has (a.playlistItems); });
              } },

            // arranjos alternativos (08/12): Project::arrangements. Um app que não conhece o campo abriria só o ativo
            // e apagaria os outros ao salvar
            { "arrangements", [] (const Project& p) { return ! p.arrangements.empty(); } },

            // curva de ganho no bloco (10/12): PlaylistItem::gainCurve. Um app que não conhece o campo tocaria o bloco
            // sem a curva e a apagaria ao salvar
            // comping de MIDI (10/12): Pattern::midiTakes. Um app que não conhece o campo apagaria as voltas ao salvar
            { "pattern.midiTakes", [] (const Project& p)
              {
                  return std::any_of (p.patterns.begin(), p.patterns.end(), [] (const Pattern& pat)
                  {
                      return std::any_of (pat.midiTakes.begin(), pat.midiTakes.end(), [] (const auto& t) { return ! t.second.empty(); });
                  });
              } },

            { "playlist.gainCurve", [] (const Project& p)
              {
                  auto has = [] (const std::vector<PlaylistItem>& items)
                  {
                      return std::any_of (items.begin(), items.end(), [] (const PlaylistItem& i) { return ! i.gainCurve.empty(); });
                  };

                  return has (p.playlistItems)
                      || std::any_of (p.arrangements.begin(), p.arrangements.end(), [&has] (const Arrangement& a) { return has (a.playlistItems); });
              } },
        };

        return table;
    }

    /** Os nomes de app.features de um arquivo que este app não conhece (até 50, cada um com até 80 letras). */
    juce::StringArray unknownFeaturesOf (const juce::var& root)
    {
        juce::StringArray unknown;

        if (auto* list = root["app"]["features"].getArray())
        {
            for (auto& v : *list)
            {
                if (! v.isString() || unknown.size() >= 50)
                    continue;

                const auto name = v.toString().substring (0, 80);
                const auto& table = featureTable();

                if (name.isNotEmpty() && std::none_of (table.begin(), table.end(), [&name] (const Feature& f) { return name == f.name; }))
                    unknown.addIfNotAlreadyThere (name);
            }
        }

        return unknown;
    }

    juce::Result tooMany (const juce::String& what, int count, int limit)
    {
        return juce::Result::fail ("O projeto tem "_t + what + " demais para abrir ("_t + juce::String (count) + "; o limite é "_t
                                   + juce::String (limit) + "). O arquivo pode estar corrompido."_t);
    }

    juce::Result tooBig (juce::int64 bytes)
    {
        return juce::Result::fail ("O arquivo é grande demais para ser um projeto ("_t + juce::String (bytes / (1024 * 1024))
                                   + " MB; o limite é "_t + juce::String (limits::fileBytes / (1024 * 1024)) + " MB)."_t);
    }

    /** O grafo do mixer (saída, envios e sidechain, as mesmas ligações do Project::successors) tem algum laço?
        Em índices, num passo só (ordenação de Kahn). O conserto de laços do normaliseMixing chama o
        Project::reaches para cada envio e cada sidechain, e cada chamada anda o grafo inteiro: num mixer grande
        isso leva minutos. Projeto são não tem laço (os comandos recusam), então a conta cara só roda no arquivo
        estragado. Id repetido conta como laço: cai no caminho antigo. */
    bool mixerHasCycle (const Project& p)
    {
        const int count = (int) p.mixer.size();
        std::map<juce::String, int> index;

        for (int i = 0; i < count; ++i)
            if (! index.emplace (p.mixer[(size_t) i].id, i).second)
                return true;

        std::vector<std::vector<int>> next ((size_t) count);
        std::vector<int> incoming ((size_t) count, 0);

        auto link = [&] (int from, int to)
        {
            next[(size_t) from].push_back (to);
            ++incoming[(size_t) to];
        };

        const auto master = index.find (masterTrackId);

        for (int i = 0; i < count; ++i)
        {
            const auto& m = p.mixer[(size_t) i];

            if (! m.isMaster())
            {
                // a saída vazia ou que não existe vai para o master (Project::resolveOutput)
                const auto to = m.output.isEmpty() ? master : index.find (m.output);

                if (to != index.end())              link (i, to->second);
                else if (master != index.end())     link (i, master->second);

                for (auto& s : m.sends)
                    if (const auto it = index.find (s.to); it != index.end())
                        link (i, it->second);
            }

            // sidechain: a trilha de onde vem o sinal precisa estar pronta antes desta
            for (auto& ins : m.inserts)
                if (const auto it = index.find (ins.sidechain); it != index.end() && ! p.mixer[(size_t) it->second].isMaster())
                    link (it->second, i);
        }

        std::vector<int> ready;

        for (int i = 0; i < count; ++i)
            if (incoming[(size_t) i] == 0)
                ready.push_back (i);

        int done = 0;

        while (! ready.empty())
        {
            const int i = ready.back();
            ready.pop_back();
            ++done;

            for (int to : next[(size_t) i])
                if (--incoming[(size_t) to] == 0)
                    ready.push_back (to);
        }

        return done != count;
    }
}

//==============================================================================
static void normaliseMixing (Project& p)
{
    std::set<juce::String> insertIds;

    for (auto& m : p.mixer)
    {
        if (m.role.isNotEmpty() && dsp::findRole (m.role.toStdString()) == nullptr)
            m.role = {};

        if ((int) m.inserts.size() > maxInserts)
            m.inserts.resize ((size_t) maxInserts);

        // (31/12, leva 40) o efeito com id repetido de outra trilha ganha id novo, e as ligações desta trilha (macros e
        // controladores) vão junto. Repetido na mesma trilha, as ligações ficam no primeiro, que é o que o motor acha.
        std::map<juce::String, juce::String> renamed;
        std::set<juce::String> here;

        for (auto& ins : m.inserts)
        {
            const auto old = ins.id;

            while (ins.id.isEmpty() || insertIds.count (ins.id) > 0)
                ins.id = makeId ("fx");

            if (ins.id != old && old.isNotEmpty() && here.count (old) == 0)
                renamed.emplace (old, ins.id);

            here.insert (old);
            insertIds.insert (ins.id);

            if (ins.kind.isEmpty())
                ins.kind = "whynot";

            if (ins.kind == "whynot")
            {
                // Tipo desconhecido (arquivo de uma versão mais nova) fica guardado, mas não toca.
                if (auto* info = dsp::findEffect (ins.type.toStdString()))
                {
                    std::map<juce::String, float> clean;

                    for (auto& param : info->params)
                        if (! param.hidden)
                            if (auto it = ins.params.find (param.id); it != ins.params.end())
                                clean[param.id] = param.clamp (it->second);

                    ins.params = std::move (clean);

                    if (ins.other)   // A/B (leva 51): o outro lado passa pela mesma limpeza
                    {
                        std::map<juce::String, float> cleanOther;

                        for (auto& param : info->params)
                            if (! param.hidden)
                                if (auto it = ins.other->find (param.id); it != ins.other->end())
                                    cleanOther[param.id] = param.clamp (it->second);

                        ins.other = std::move (cleanOther);
                    }
                }
            }

            if (ins.kind != "whynot" || ! ins.other)   // A/B só em efeito nativo
            {
                ins.other.reset();
                ins.otherPreset = {};
                ins.onB = false;
            }

            if (ins.sidechain == m.id || ins.sidechain == masterTrackId || p.findMixer (ins.sidechain) == nullptr)
                ins.sidechain = {};
        }

        relinkInserts (m, renamed);

        auto follow = [&] (const juce::String& track, juce::String& insert)   // automação e MIDI learn: trilha + efeito
        {
            if (track == m.id)
                if (auto it = renamed.find (insert); it != renamed.end())
                    insert = it->second;
        };

        for (auto& lane : p.automation)
            follow (lane.target.track, lane.target.insert);

        for (auto& link : p.midiMap)
            follow (link.track, link.insert);

        macros::tidy (m);   // o rack (bloco 4c): só links para efeitos nativos que ficaram

        std::vector<Send> sends;

        for (auto& s : m.sends)
        {
            const bool valid = ! m.isMaster() && s.to != m.id && s.to != masterTrackId && p.findMixer (s.to) != nullptr
                               && std::none_of (sends.begin(), sends.end(), [&s] (const Send& x) { return x.to == s.to; });

            if (valid)
                sends.push_back ({ s.to, juce::jlimit (-100.0f, 6.0f, s.levelDb), s.preFader });
        }

        m.sends = std::move (sends);
    }

    // Nada pode voltar para a própria trilha: envios e sidechains que fecham um laço saem.
    // (sem laço nenhum, que é o caso de todo projeto são, não há o que procurar: ver mixerHasCycle)
    for (bool changed = mixerHasCycle (p); changed;)
    {
        changed = false;

        for (auto& m : p.mixer)
        {
            for (auto it = m.sends.begin(); it != m.sends.end(); ++it)
            {
                if (p.reaches (it->to, m.id))
                {
                    m.sends.erase (it);
                    changed = true;
                    break;
                }
            }

            for (auto& ins : m.inserts)
            {
                if (ins.sidechain.isNotEmpty() && p.reaches (m.id, ins.sidechain))
                {
                    ins.sidechain = {};
                    changed = true;
                }
            }
        }
    }
}

static void normaliseActive (Project& p)
{
    if (p.findMixer (masterTrackId) == nullptr)
    {
        MixerTrack master;
        master.id = masterTrackId;
        master.name = "Master";
        master.colour = "#FFFFFF";
        p.mixer.push_back (master);
    }

    for (auto& m : p.mixer)
    {
        if (m.isMaster())
            m.output = {};
        else if (m.output == m.id || (m.output.isNotEmpty() && p.findMixer (m.output) == nullptr))
            m.output = masterTrackId;
    }

    // grupos (04/12): uma saída que volta para a própria trilha (A sai por B e B por A) vai para o master
    // (só pelas saídas: um envio que fecha laço continua saindo no normaliseMixing, como antes)
    for (auto& m : p.mixer)
    {
        int steps = 0;

        for (auto* next = p.findMixer (m.output); next != nullptr && ! next->isMaster() && steps++ <= (int) p.mixer.size();
             next = p.findMixer (next->output))
        {
            if (next->id == m.id)
            {
                m.output = masterTrackId;
                break;
            }
        }
    }

    for (auto& c : p.channels)
        if (p.findMixer (c.output) == nullptr)
            c.output = masterTrackId;

    normaliseMixing (p);

    if (p.patterns.empty())
    {
        Pattern pat;
        pat.id = makeId ("pt");
        pat.name = "Padrão 1"_t;
        p.patterns.push_back (pat);
    }

    // Os ids dos canais, uma vez: cada padrão tem uma raia por canal, e procurar o canal varrendo a lista em cada raia
    // custava 100 x 100 x 50 comparações num projeto de 100 canais e 50 padrões, ~5 ms em todo comando (carga, 12/12).
    std::set<juce::String> channelIds;

    for (auto& c : p.channels)
        channelIds.insert (c.id);

    const auto channelExists = [&channelIds] (const juce::String& id) { return channelIds.count (id) > 0; };

    for (auto& pat : p.patterns)
    {
        pat.lengthSteps = juce::jlimit (1, 256, pat.lengthSteps);

        // remove raias de canais que não existem mais
        for (auto it = pat.steps.begin(); it != pat.steps.end();)
            it = ! channelExists (it->first) ? pat.steps.erase (it) : std::next (it);

        // a grade em tercina (07/12): só de canais que existem e só os valores conhecidos; 1/16 é o padrão (sai do mapa)
        for (auto it = pat.stepGrid.begin(); it != pat.stepGrid.end();)
            it = ! channelExists (it->first) || ! Pattern::isStepGrid (it->second) || it->second == ticksPerStep
                   ? pat.stepGrid.erase (it) : std::next (it);

        for (auto& c : p.channels)
            pat.steps[c.id].resize ((size_t) pat.stepCountFor (c.id));

        // comping de MIDI (10/12): voltas só de canais de notas que existem, até 16, notas dentro do padrão
        for (auto it = pat.midiTakes.begin(); it != pat.midiTakes.end();)
        {
            const auto* ch = p.findChannel (it->first);

            if (ch == nullptr || ch->isAudio() || it->second.empty())
            {
                it = pat.midiTakes.erase (it);
                continue;
            }

            if ((int) it->second.size() > Pattern::maxMidiTakes)
                it->second.resize ((size_t) Pattern::maxMidiTakes);

            for (auto& take : it->second)
                for (auto& n : take)
                {
                    n.id = 0;
                    n.start = juce::jlimit (0, pat.lengthTicks() - 1, n.start);
                    n.length = juce::jlimit (1, pat.lengthTicks(), n.length);
                    n.key = juce::jlimit (0, 127, n.key);
                    n.velocity = juce::jlimit (1, 127, n.velocity);
                }

            ++it;
        }

        // notas: só de canais que existem, valores válidos, ordenadas, ids únicos na raia
        for (auto it = pat.notes.begin(); it != pat.notes.end();)
        {
            if (! channelExists (it->first) || it->second.empty())
            {
                it = pat.notes.erase (it);
                continue;
            }

            auto& notes = it->second;
            int maxId = 0;

            for (auto& n : notes)
            {
                n.start = juce::jlimit (0, maxTimelineTicks, n.start);
                n.length = juce::jlimit (1, 256 * ticksPerStep, n.length);
                n.key = juce::jlimit (0, 127, n.key);
                n.velocity = juce::jlimit (1, 127, n.velocity);
                curves::tidy (n.pitch, curves::Kind::pitch);   // pitch bend e mod wheel (26/10)
                curves::tidy (n.mod, curves::Kind::mod);
                maxId = juce::jmax (maxId, n.id);
            }

            std::stable_sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b)
                              { return a.start != b.start ? a.start < b.start : a.key < b.key; });

            std::unordered_set<int> seen;   // era uma lista varrida a cada nota: 100 mil notas numa raia travavam a abertura
            seen.reserve (notes.size());

            for (auto& n : notes)
            {
                if (n.id <= 0 || seen.count (n.id) > 0)
                {
                    if (maxId == std::numeric_limits<int>::max())   // id no teto do int (arquivo estragado): recomeça a contagem
                        maxId = 0;

                    while (seen.count (++maxId) > 0) {}

                    n.id = maxId;
                }

                seen.insert (n.id);
            }

            ++it;
        }
    }

    if (p.currentPatternPtr() == nullptr)
        p.currentPattern = p.patterns.front().id;

    p.keyRoot = ((p.keyRoot % 12) + 12) % 12;
    p.swing = std::isfinite (p.swing) ? std::round (juce::jlimit (0.0f, 100.0f, p.swing) * 10.0f) / 10.0f : 0.0f;   // swing global (29/10)

    // tag de produtor (item 31): limites, e nada de caminho de rede vindo de um .wnl de terceiros
    p.producerTag.everyBars = juce::jlimit (1, 64, p.producerTag.everyBars);
    p.producerTag.gainDb = std::isfinite (p.producerTag.gainDb) ? juce::jlimit (-24.0f, 6.0f, p.producerTag.gainDb) : -6.0f;

    if (p.producerTag.path.startsWith ("\\\\") || p.producerTag.path.startsWith ("//"))
        p.producerTag = {};

    if (! Project::scaleNames().contains (p.scale))
        p.scale = "minor";

    for (auto& c : p.channels)
    {
        if (c.kind != "audio" && c.kind != "plugin" && c.kind != "synth")
            c.kind = "sampler";

        // WHYNOT Synth: só parâmetros conhecidos, dentro da faixa, com 4 casas (o que o arquivo guarda).
        if (c.isSynth())
        {
            std::map<juce::String, float> clean;

            for (auto& [id, value] : c.synthParams)
                if (const int i = synth::indexOf (id.toStdString()); i >= 0 && ! synth::param (i).hidden && std::isfinite (value))
                    clean[id] = (float) (std::round (synth::param (i).clamp (value) * 10000.0) / 10000.0);

            c.synthParams = std::move (clean);
        }
        else
        {
            c.synthParams.clear();
            c.synthPreset = {};
        }

        // WHYNOT Piano: só no sampler, com um preset conhecido
        if (c.kind != "sampler" || c.instrument != "piano")
        {
            c.instrument = {};
            c.instrumentPreset = {};
        }
        else if (audio::findPianoPreset (c.instrumentPreset.toRawUTF8()) == nullptr)
        {
            c.instrumentPreset = "grand";
        }

        if (c.isPlugin() && c.plugin.isEmpty())   // instrumento sem referência não tem o que abrir
            c.kind = "sampler";

        c.glideMs = juce::jlimit (0.0f, 2000.0f, c.glideMs);
        c.bendRange = juce::jlimit (1, 24, c.bendRange);

        if (c.glideMode != "cc")   // glide em VST3 (item 5): valor estranho volta ao padrão
            c.glideMode = Channel {}.glideMode;
        c.chokeGroup = juce::jlimit (0, 8, c.chokeGroup);
        c.swing = std::isfinite (c.swing) ? juce::jlimit (0.0f, 100.0f, c.swing) : 0.0f;

        // groove das notas (29/10): de 0 a 100, com 1 casa (o que o arquivo guarda)
        auto percent = [] (float v) { return std::isfinite (v) ? std::round (juce::jlimit (0.0f, 100.0f, v) * 10.0f) / 10.0f : 0.0f; };
        c.noteSwing = percent (c.noteSwing);
        c.humanize = percent (c.humanize);

        // nomes de nota (12/12): teclas do MIDI, nome sem espaço nas pontas e sem vazio
        for (auto it = c.noteNames.begin(); it != c.noteNames.end();)
        {
            it->second = it->second.trim().substring (0, Channel::maxNoteNameLength).trim();
            it = (it->first < 0 || it->first > 127 || it->second.isEmpty()) ? c.noteNames.erase (it) : std::next (it);
        }

        // afinação nota a nota (27/10): só no canal de áudio; faixas, ordem e a precisão do arquivo
        if (! c.isAudio())
        {
            c.tunedNotes.clear();
            c.tuneFormantFollows = false;
        }

        notetune::normalise (c.tunedNotes);

        auto fix = [] (float& v, float fallback, float lo, float hi) { v = std::isfinite (v) ? juce::jlimit (lo, hi, v) : fallback; };
        const Channel defaults;
        fix (c.rootCents,   defaults.rootCents,   -50.0f, 50.0f);
        fix (c.tune,        defaults.tune,        -24.0f, 24.0f);
        fix (c.attackMs,    defaults.attackMs,    0.0f, 1000.0f);
        fix (c.releaseMs,   defaults.releaseMs,   1.0f, 5000.0f);
        fix (c.decayMs,     defaults.decayMs,     1.0f, 20000.0f);
        fix (c.sustain,     defaults.sustain,     0.0f, 1.0f);
        fix (c.pitchDrop,   defaults.pitchDrop,   -48.0f, 48.0f);
        fix (c.pitchDropMs, defaults.pitchDropMs, 1.0f, 5000.0f);
        fix (c.start,       defaults.start,       0.0f, 0.99f);
        fix (c.filterHz,    defaults.filterHz,    20.0f, 20000.0f);
        fix (c.filterReso,  defaults.filterReso,  0.0f, 1.0f);
        fix (c.lfoHz,       defaults.lfoHz,       0.05f, 20.0f);
        fix (c.lfoAmount,   defaults.lfoAmount,   0.0f, 1.0f);
        c.lfoTarget = juce::jlimit (0, 3, c.lfoTarget);
        c.lfoSync = juce::jlimit (0, 7, c.lfoSync);
        fix (c.loopStart,   defaults.loopStart,   0.0f, 1.0f);
        fix (c.loopEnd,     defaults.loopEnd,     0.0f, 1.0f);
        fix (c.loopXfadeMs, defaults.loopXfadeMs, 0.0f, 500.0f);

        if (c.loopEnd < c.loopStart)
            std::swap (c.loopStart, c.loopEnd);

        // Fatias: em ordem, dentro do sample, sem repetidas, a primeira no começo, até 128 teclas.
        if (c.kind != "sampler" || c.instrument.isNotEmpty())
            c.slices.clear();

        std::erase_if (c.slices, [] (float v) { return ! std::isfinite (v) || v < 0.0f || v >= 1.0f; });
        std::sort (c.slices.begin(), c.slices.end());
        c.slices.erase (std::unique (c.slices.begin(), c.slices.end()), c.slices.end());

        if (! c.slices.empty() && c.slices.front() != 0.0f)
            c.slices.insert (c.slices.begin(), 0.0f);

        if (c.slices.size() > 128)
            c.slices.resize (128);

        c.sliceKey = juce::jlimit (0, 128 - juce::jmax (1, (int) c.slices.size()), c.sliceKey);
        c.sliceBpm = std::isfinite (c.sliceBpm) && c.sliceBpm >= 20.0f ? juce::jmin (c.sliceBpm, 999.0f) : 0.0f;

        // Camadas por força (bloco 4f): só no sampler sem fatias (fatiado, cada tecla é uma fatia: fatiar tira as camadas,
        // e o desfazer devolve); com caminho, a força de 2 a 127, em ordem, uma por força
        if (c.kind != "sampler" || c.instrument.isNotEmpty() || ! c.slices.empty())
            c.layers.clear();

        std::erase_if (c.layers, [] (const SampleLayer& l) { return l.samplePath.trim().isEmpty(); });

        for (auto& l : c.layers)
            l.minVelocity = juce::jlimit (2, 127, l.minVelocity);

        std::stable_sort (c.layers.begin(), c.layers.end(), [] (const SampleLayer& a, const SampleLayer& b) { return a.minVelocity < b.minVelocity; });
        c.layers.erase (std::unique (c.layers.begin(), c.layers.end(),
                                     [] (const SampleLayer& a, const SampleLayer& b) { return a.minVelocity == b.minVelocity; }),
                        c.layers.end());

        if ((int) c.layers.size() > maxSampleLayers)
            c.layers.resize ((size_t) maxSampleLayers);

        if (c.isAudio())
            c.armed = false;   // gravação: o canal de áudio não recebe notas; o áudio arma a trilha do mixer
    }

    // Gravação: uma trilha armada por vez (a entrada de áudio é uma só), nunca o master; punch com tamanho.
    bool trackArmed = false;

    for (auto& m : p.mixer)
    {
        m.armed = m.armed && ! m.isMaster() && ! trackArmed;
        trackArmed = trackArmed || m.armed;
        m.frozen = m.frozen && ! m.isMaster();   // congelar (3.5): o master não congela

        if (m.isMaster() || (m.monitor != "off" && m.monitor != "on"))
            m.monitor = {};   // monitoração (gravar voz): só "off" e "on" saem no arquivo; o resto é o padrão
    }

    p.punchIn = juce::jlimit (0, maxTimelineTicks, p.punchIn);
    p.punchOut = juce::jlimit (p.punchIn + ticksPerStep, maxTimelineTicks + ticksPerStep, p.punchOut);

    // playlist: pelo menos 12 raias, com ids fixos e legíveis, e sempre uma vazia depois da última usada (26/10: a
    // playlist cresce sozinha, sem o teto de 12; até maxPlaylistTracks)
    if ((int) p.playlistTracks.size() > maxPlaylistTracks)
        p.playlistTracks.resize ((size_t) maxPlaylistTracks);

    auto addLane = [&p]
    {
        const int n = (int) p.playlistTracks.size() + 1;
        PlaylistTrack t;
        t.id = "pl_" + juce::String (n).paddedLeft ('0', 2);

        while (p.findPlaylistTrack (t.id) != nullptr)
            t.id += "b";

        t.name = "Raia " + juce::String (n);   // em português, como as raias que a gravação cria
        p.playlistTracks.push_back (t);
    };

    while ((int) p.playlistTracks.size() < 12)
        addLane();

    int lastUsed = -1;

    for (int i = 0; i < (int) p.playlistTracks.size(); ++i)
        for (auto& item : p.playlistItems)
            if (item.track == p.playlistTracks[(size_t) i].id)
                lastUsed = i;

    if (lastUsed == (int) p.playlistTracks.size() - 1 && (int) p.playlistTracks.size() < maxPlaylistTracks)
        addLane();

    // gravar voz: a raia só grava por uma trilha do mixer que existe (o master não)
    for (auto& t : p.playlistTracks)
        if (t.recordTrack == masterTrackId || p.findMixer (t.recordTrack) == nullptr)
            t.recordTrack = {};

    // pastas (04/12): a pasta tem de ser outra raia que existe, sem laço (A dentro de B e B dentro de A)
    for (auto& t : p.playlistTracks)
    {
        if (t.folder == t.id || (t.folder.isNotEmpty() && p.findPlaylistTrack (t.folder) == nullptr))
            t.folder = {};

        int steps = 0;

        for (auto* f = p.findPlaylistTrack (t.folder); f != nullptr && steps++ <= (int) p.playlistTracks.size();
             f = p.findPlaylistTrack (f->folder))
        {
            if (f->id == t.id)
            {
                t.folder = {};
                break;
            }
        }
    }

    // a cor da raia (bloco 4): só "#RRGGBB"; o resto vira sem cor
    for (auto& t : p.playlistTracks)
        if (t.colour.isNotEmpty() && ! (t.colour.length() == 7 && t.colour.startsWithChar ('#')
                                        && t.colour.substring (1).containsOnly ("0123456789abcdefABCDEF")))
            t.colour = {};

    std::erase_if (p.playlistItems, [&p] (const PlaylistItem& i)
    {
        const bool refOk = i.kind == "audio" ? (p.findChannel (i.ref) != nullptr && p.findChannel (i.ref)->isAudio())
                                             : p.findPattern (i.ref) != nullptr;
        // bloco por canal (16/11): o canal do bloco de padrão existe e não é de áudio. Sem o canal (apagado, ou um
        // arquivo editado à mão) o bloco sai, como o bloco de áudio sem o canal dele: tocar o padrão inteiro no lugar
        // de "só o kick" poria som onde a pessoa não pôs. O desfazer de channel.remove traz o canal e os blocos
        const auto* only = i.kind != "audio" && i.channel.isNotEmpty() ? p.findChannel (i.channel) : nullptr;
        const bool channelOk = i.kind == "audio" || i.channel.isEmpty() || (only != nullptr && ! only->isAudio());
        return ! refOk || ! channelOk || p.findPlaylistTrack (i.track) == nullptr;
    });

    for (auto& i : p.playlistItems)
    {
        if (i.kind != "audio")
            i.kind = "pattern";

        i.start = juce::jlimit (0, maxTimelineTicks, i.start);
        i.length = juce::jlimit (ticksPerStep, maxTimelineTicks, i.length);
        // o corte tem teto (um milhão de segundos, mais de 11 dias de arquivo): 1e308 vezes 1e6, no arredondamento,
        // dava infinito, que o toJson escreve como um texto que não é JSON (achado do fuzz, 10/11)
        i.offsetSeconds = std::isfinite (i.offsetSeconds) ? roundToMicroseconds (juce::jlimit (0.0, 1.0e6, i.offsetSeconds)) : 0.0;
        i.patternOffset = i.kind == "pattern" ? juce::jlimit (0, maxTimelineTicks, i.patternOffset) : 0;
        i.stretch = i.kind == "audio" ? clampStretch (i.stretch) : 1.0;
        i.tape = i.kind == "audio" && i.tape;

        // ganho e fades do bloco (gravar voz): só no áudio, e os fades cabem no bloco
        // (21/12, leva 44) o bloco dura o que o motor toca, pelo mapa de andamento: com o projeto em 120 e a curva em
        // 60, o bloco de 2 compassos dura 8 s, e o fade de 6 s encolhia para 4 (a curva de ganho, junto)
        const double blockSeconds = i.kind == "audio" ? automation::itemSeconds (p, i) : 0.0;
        i.gainDb = i.kind == "audio" ? clampClipGain (i.gainDb) : 0.0f;
        i.fadeIn = i.kind == "audio" && std::isfinite (i.fadeIn) ? roundToMicroseconds (juce::jlimit (0.0, blockSeconds, i.fadeIn)) : 0.0;
        i.fadeOut = i.kind == "audio" && std::isfinite (i.fadeOut) ? roundToMicroseconds (juce::jlimit (0.0, juce::jmax (0.0, blockSeconds - i.fadeIn), i.fadeOut)) : 0.0;
        // voz na playlist (27/10): a curva dos fades, o tom e o reverso, só no áudio
        i.fadeInCurve = i.kind == "audio" ? juce::jlimit ((int) fadeCurveLinear, (int) fadeCurveS, i.fadeInCurve) : 0;
        i.fadeOutCurve = i.kind == "audio" ? juce::jlimit ((int) fadeCurveLinear, (int) fadeCurveS, i.fadeOutCurve) : 0;
        i.pitch = i.kind == "audio" && std::isfinite (i.pitch) ? std::round (juce::jlimit (-maxClipPitch, maxClipPitch, i.pitch) * 100.0f) / 100.0f : 0.0f;
        i.reversed = i.kind == "audio" && i.reversed;
        // playlist fatia 6 (27/10, noite): o pan e o arquivo do bloco só no áudio; travar vale em qualquer bloco
        i.pan = i.kind == "audio" && std::isfinite (i.pan) ? std::round (juce::jlimit (-1.0f, 1.0f, i.pan) * 100.0f) / 100.0f : 0.0f;
        i.gainCurve = i.kind == "audio" ? tidyGainCurve (i.gainCurve, juce::roundToInt (blockSeconds * 1000.0)) : std::vector<CurvePoint>();
        i.file = i.kind == "audio" ? i.file.trim() : juce::String();

        if (i.kind == "audio")
            i.channel = {};   // bloco por canal (16/11): só no bloco de padrão

        if (i.kind != "audio" || i.takeGroup.isEmpty())
        {
            i.takeGroup = {};   // takes (gravar voz): só áudio, e o número só com o grupo
            i.take = 0;
        }
        else
        {
            i.take = juce::jlimit (1, 999, i.take);
        }
    }

    // Marcadores (bloco 1, 22/10): dentro da linha do tempo, com nome (até maxMarkerName letras), ids únicos,
    // ordenados por t. Um marcador com t inválido sai.
    std::erase_if (p.markers, [] (const Marker& m) { return m.t < 0 || m.t > maxTimelineTicks; });
    std::stable_sort (p.markers.begin(), p.markers.end(), [] (const Marker& a, const Marker& b) { return a.t < b.t; });
    std::set<juce::String> markerIds;

    for (auto& m : p.markers)
    {
        m.name = m.name.trim().substring (0, maxMarkerName).trim();

        if (m.name.isEmpty())
            m.name = "Marcador";

        while (m.id.isEmpty() || markerIds.count (m.id) > 0)
            m.id = makeId ("mk");

        markerIds.insert (m.id);
    }

    // Automação (3.5): uma curva por parâmetro, só de alvos que existem, com os pontos limpos (t entre 0
    // e o fim da linha do tempo, v entre 0 e 1, ordenados, um por t: o último vence). A curva de uma
    // trilha ou efeito que saiu vai junto, com aviso no log (o desfazer devolve os dois).
    std::vector<AutomationLane> lanes;
    std::set<juce::String> laneIds, laneTargets;

    for (auto& lane : p.automation)
    {
        const auto target = automation::tidy (lane.target);

        if (! automation::rangeFor (p, target).has_value())
        {
            juce::Logger::writeToLog ("Automação: curva "_t + lane.id + " sai, o alvo não existe mais ("_t + target.key() + ")");
            continue;
        }

        if (! laneTargets.insert (target.key()).second)   // uma curva por alvo: a primeira fica
            continue;

        std::vector<automation::Point> points;

        for (auto& pt : lane.points)
            points.push_back ({ pt.t, pt.v, pt.tension });

        AutomationLane clean;
        clean.id = lane.id;
        clean.target = target;

        // clips (22/12): o trecho tem ao menos meio passo; as cópias, dentro da música, sem cobrir a origem nem
        // umas às outras (até 256 por clip, 64 clips por curva). As cópias são reescritas a partir da origem.
        std::vector<automation::Clip> clips;

        for (auto& clip : lane.clips)
        {
            if (clips.size() >= 64 || clip.from < 0 || clip.to > maxTimelineTicks || clip.to - clip.from < ticksPerStep / 2)
                continue;   // (24/12) o to é conferido antes da conta: um to negativo enorme estourava o int

            const int length = clip.to - clip.from;
            AutomationClip kept { clip.from, clip.to, {} };
            auto starts = clip.copies;
            std::sort (starts.begin(), starts.end());

            for (const int s : starts)
            {
                // (24/12) a cópia que passa do fim da linha do tempo sai antes das somas: perto do INT_MAX, s + length
                // estourava, dava negativo, passava na conferência e a cópia ficava no arquivo para sempre
                if (s < 0 || s > maxTimelineTicks - length)
                    continue;

                const bool overlapsSource = s < clip.to && s + length > clip.from;
                const bool overlapsLast = ! kept.copies.empty() && s < kept.copies.back() + length;

                if (! overlapsSource && ! overlapsLast && kept.copies.size() < 256)
                    kept.copies.push_back (s);
            }

            if (! kept.copies.empty())
            {
                clips.push_back ({ kept.from, kept.to, kept.copies });
                clean.clips.push_back (std::move (kept));
            }
        }

        points = automation::applyClips (automation::cleanPoints (points, maxTimelineTicks), clips);

        // v com 4 casas e a tensão com 3, as mesmas do arquivo: o projeto reaberto soa igual ao que foi salvo.
        // A tensão do último ponto não dobra trecho nenhum: fica 0 (o arquivo não muda por ela).
        for (auto& pt : automation::cleanPoints (points, maxTimelineTicks))
            clean.points.push_back ({ pt.t, std::round (pt.v * 10000.0f) / 10000.0f, std::round (pt.tension * 1000.0f) / 1000.0f });

        if (! clean.points.empty())
            clean.points.back().tension = 0.0f;

        while (clean.id.isEmpty() || laneIds.count (clean.id) > 0)
            clean.id = makeId ("au");

        laneIds.insert (clean.id);
        lanes.push_back (std::move (clean));
    }

    p.automation = std::move (lanes);

    // MIDI learn (bloco 4d): só alvos que existem, o CC de 0 a 127 e o canal de 0 a 16, um alvo por CC e um CC por
    // alvo (o último vence). Tirar a trilha ou o efeito tira o link (o desfazer devolve os dois).
    std::vector<MidiLink> links;

    for (auto it = p.midiMap.rbegin(); it != p.midiMap.rend(); ++it)
    {
        auto link = *it;
        const auto* m = p.findMixer (link.track);
        bool valid = m != nullptr && link.cc >= 0 && link.cc <= 127 && link.channel >= 0 && link.channel <= 16;

        if (valid && link.kind == "mixer")
        {
            link.insert = {};
            valid = link.param == "volume" || link.param == "pan";
        }
        else if (valid && link.kind == "insert")
        {
            const auto* ins = m->findInsert (link.insert);
            const auto* info = ins != nullptr && ins->kind == "whynot" ? dsp::findEffect (ins->type.toStdString()) : nullptr;
            const int index = info != nullptr ? info->indexOf (link.param.toRawUTF8()) : -1;
            valid = index >= 0 && ! info->params[(size_t) index].hidden;
        }
        else if (valid && link.kind == "macro")
        {
            link.insert = {};
            valid = link.param.containsOnly ("0123456789") && link.param.getIntValue() >= 1 && link.param.getIntValue() <= maxMacros
                    && link.param == juce::String (link.param.getIntValue());
        }
        else
        {
            valid = false;
        }

        if (valid && (int) links.size() < maxMidiLinks
            && std::none_of (links.begin(), links.end(), [&link] (const MidiLink& l) { return l.sameControl (link) || l.sameTarget (link); }))
            links.push_back (link);
    }

    std::reverse (links.begin(), links.end());
    p.midiMap = std::move (links);
}

//==============================================================================
// O toJson antigo, que monta a árvore de juce::var e deixa o juce::JSON escrever. Ficou como referência:
// o autoteste da fluidez compara a saída dele com a do toJson novo, byte a byte. Campo novo no .wnl entra
// nos dois (o autoteste acusa se faltar num deles).
void normalise (Project& p)
{
    normaliseActive (p);

    // arranjos alternativos (08/12): um só, com o nome de sempre, não precisa da lista (o arquivo de hoje não muda);
    // o ativo dentro dela; nomes não vazios e curtos. Cada playlist guardada passa pela mesma conferência (no lugar
    // da do projeto, que volta depois).
    if (p.arrangements.size() == 1 && (p.arrangements[0].name.trim().isEmpty() || p.arrangements[0].name == "Arranjo 1"_t))
        p.arrangements.clear();

    if ((int) p.arrangements.size() > maxArrangements)
        p.arrangements.resize ((size_t) maxArrangements);

    if (p.arrangements.empty())
    {
        p.activeArrangement = 0;
        return;
    }

    p.activeArrangement = juce::jlimit (0, (int) p.arrangements.size() - 1, p.activeArrangement);

    for (int i = 0; i < (int) p.arrangements.size(); ++i)
    {
        auto& a = p.arrangements[(size_t) i];
        a.name = a.name.trim().substring (0, maxArrangementName);

        if (a.name.isEmpty())
            a.name = "Arranjo "_t + juce::String (i + 1);

        if (i == p.activeArrangement)
        {
            a.playlistTracks.clear();   // o lugar do ativo só tem o nome
            a.playlistItems.clear();
            a.markers.clear();
            continue;
        }

        p.swapArrangement (a);
        normaliseActive (p);
        p.swapArrangement (a);
    }
}

/** A playlist (raias, blocos e marcadores) no .wnl: a do projeto e a de cada arranjo alternativo (08/12). */
static juce::var playlistVar (const std::vector<PlaylistTrack>& tracks, const std::vector<PlaylistItem>& items, const std::vector<Marker>& markers)
{
    juce::Array<juce::var> plTracks, plItems;

    for (auto& t : tracks)
    {
        auto to = obj();
        set (to, "id", t.id);
        set (to, "name", t.name);

        if (t.recordTrack.isNotEmpty())
            set (to, "recordTrack", t.recordTrack);

        if (t.colour.isNotEmpty())
            set (to, "colour", t.colour);

        if (t.muted)
            set (to, "muted", true);

        if (t.solo)
            set (to, "solo", true);

        if (t.folder.isNotEmpty())   // pastas (04/12): opcionais
            set (to, "folder", t.folder);

        if (t.collapsed)
            set (to, "collapsed", true);

        plTracks.add (to);
    }

    for (auto& i : items)
    {
        auto io = obj();
        set (io, "id", i.id);
        set (io, "kind", i.kind);
        set (io, "ref", i.ref);
        set (io, "track", i.track);
        set (io, "start", i.start);
        set (io, "length", i.length);

        if (i.offsetSeconds > 0.0)
            set (io, "offsetSeconds", roundTo (i.offsetSeconds, 6));

        // opcionais (21/10): só saem no arquivo quando diferentes do padrão
        if (i.patternOffset != 0)
            set (io, "patternOffset", i.patternOffset);

        if (i.muted)
            set (io, "muted", true);

        if (i.stretch != 1.0)
            set (io, "stretch", roundTo (i.stretch, 6));

        if (i.tape)
            set (io, "tape", true);

        if (i.takeGroup.isNotEmpty())
        {
            set (io, "takeGroup", i.takeGroup);
            set (io, "take", i.take);
        }

        if (i.gainDb != 0.0f)
            set (io, "gainDb", roundTo (i.gainDb, 1));

        if (i.fadeIn > 0.0)
            set (io, "fadeIn", roundTo (i.fadeIn, 6));

        if (i.fadeOut > 0.0)
            set (io, "fadeOut", roundTo (i.fadeOut, 6));

        // voz na playlist (27/10): opcionais, iguais no toJsonReference
        if (i.fadeInCurve != fadeCurveLinear)
            set (io, "fadeInCurve", fadeCurveName (i.fadeInCurve));

        if (i.fadeOutCurve != fadeCurveLinear)
            set (io, "fadeOutCurve", fadeCurveName (i.fadeOutCurve));

        if (i.pitch != 0.0f)
            set (io, "pitch", roundTo (i.pitch, 2));

        if (i.reversed)
            set (io, "reversed", true);

        // playlist fatia 6 (27/10, noite): opcionais, iguais no toJson
        if (i.pan != 0.0f)
            set (io, "pan", roundTo (i.pan, 2));

        if (! i.gainCurve.empty())   // curva de ganho (10/12): [{ t (ms), v (dB) }], igual no toJson
        {
            juce::Array<juce::var> pointList;

            for (auto& pt : i.gainCurve)
            {
                auto pointObj = obj();
                set (pointObj, "t", pt.t);
                set (pointObj, "v", roundTo (pt.v, 1));
                pointList.add (pointObj);
            }

            set (io, "gainCurve", pointList);
        }

        if (i.locked)
            set (io, "locked", true);

        if (i.file.isNotEmpty())
            set (io, "file", i.file);

        if (i.channel.isNotEmpty())   // bloco por canal (16/11); o recurso "playlist.itemChannel" de app.features
            set (io, "channel", i.channel);

        plItems.add (io);
    }

    auto playlist = obj();
    set (playlist, "tracks", plTracks);
    set (playlist, "items", plItems);

    // marcadores na régua (bloco 1, 22/10), opcionais: projeto sem marcador sai igual
    if (! markers.empty())
    {
        juce::Array<juce::var> marks;

        for (auto& m : markers)
        {
            auto mo = obj();
            set (mo, "id", m.id);
            set (mo, "t", m.t);
            set (mo, "name", m.name);
            marks.add (mo);
        }

        set (playlist, "markers", marks);
    }

    return playlist;
}

juce::String toJsonReference (const Project& p)
{
    auto root = obj();
    set (root, "format", formatName);
    set (root, "schemaVersion", currentSchemaVersion);

    auto app = obj();
    set (app, "name", "WHYNOT LAB");
    set (app, "version", ProjectInfo::versionString);

    if (const auto features = usedFeatures (p); ! features.isEmpty())   // só quando o projeto usa um recurso da tabela
    {
        juce::Array<juce::var> list;

        for (auto& f : features)
            list.add (f);

        set (app, "features", list);
    }

    set (root, "app", app);

    auto proj = obj();
    set (proj, "name", p.name);
    set (proj, "bpm", roundTo (p.bpm, 3));
    juce::Array<juce::var> ts { p.timeSigNum, p.timeSigDen };
    set (proj, "timeSignature", ts);
    auto key = obj();
    set (key, "root", noteNames[p.keyRoot]);
    set (key, "scale", p.scale);
    set (proj, "key", key);
    set (proj, "metronome", p.metronome);
    set (proj, "loop", p.loop);
    set (proj, "songMode", p.songMode);
    set (proj, "currentPattern", p.currentPattern);

    if (p.swing != 0.0f)   // swing global (29/10): opcional
        set (proj, "swing", roundTo (p.swing, 1));

    if (p.producerTag != ProducerTag())   // tag de produtor (item 31): opcional
    {
        auto tag = obj();
        set (tag, "on", p.producerTag.on);
        set (tag, "path", p.producerTag.path);
        set (tag, "everyBars", p.producerTag.everyBars);
        set (tag, "gainDb", roundTo (p.producerTag.gainDb, 1));
        set (proj, "producerTag", tag);
    }

    if (p.punchOn || p.punchIn != 0 || p.punchOut != ticksPerBar4)   // opcional (3.5): projeto sem punch sai igual
    {
        auto punch = obj();
        set (punch, "on", p.punchOn);
        set (punch, "in", p.punchIn);
        set (punch, "out", p.punchOut);
        set (proj, "punch", punch);
    }

    set (root, "project", proj);

    juce::Array<juce::var> channels;

    for (auto& c : p.channels)
    {
        auto ch = obj();
        set (ch, "id", c.id);
        set (ch, "name", c.name);
        set (ch, "kind", c.kind);
        set (ch, "color", c.colour);

        auto sample = obj();
        set (sample, "path", c.samplePath);
        set (sample, "originalPath", c.originalPath);
        set (ch, "sample", sample);

        auto sampler = obj();
        set (sampler, "rootKey", c.rootKey);
        set (sampler, "oneShot", c.oneShot);
        set (sampler, "cutItself", c.cutItself);
        set (sampler, "mono", c.mono);
        set (sampler, "glideMs", roundTo (c.glideMs, 1));
        set (sampler, "rootCents", roundTo (c.rootCents, 6));   // (29/12) 6 casas, as do JSON: com menos, salvar e reabrir mudava o som (o start 0,123456 voltava 0,1235)
        set (sampler, "tune", roundTo (c.tune, 6));
        set (sampler, "attackMs", roundTo (c.attackMs, 6));

        if (c.releaseMs != Channel {}.releaseMs)   // opcional: um canal com o release de sempre sai igual ao de antes
            set (sampler, "releaseMs", roundTo (c.releaseMs, 1));

        if (c.bendRange != Channel {}.bendRange)   // pitch bend (26/10): opcional, como o releaseMs
            set (sampler, "bendRange", c.bendRange);

        if (c.glideMode != Channel {}.glideMode)   // glide em VST3 (item 5): opcional
            set (sampler, "glideMode", c.glideMode);

        if (c.porta)   // porta (10/12): opcional
            set (sampler, "porta", true);
        set (sampler, "decayMs", roundTo (c.decayMs, 6));
        set (sampler, "sustain", roundTo (c.sustain, 6));
        set (sampler, "pitchDrop", roundTo (c.pitchDrop, 6));
        set (sampler, "pitchDropMs", roundTo (c.pitchDropMs, 6));
        set (sampler, "start", roundTo (c.start, 6));

        if (c.filterHz != Channel {}.filterHz || c.filterReso != Channel {}.filterReso)   // filtro (10/12): opcional
        {
            set (sampler, "filterHz", roundTo (c.filterHz, 1));
            set (sampler, "filterReso", roundTo (c.filterReso, 3));
        }

        if (c.lfoTarget != 0 || c.lfoHz != Channel {}.lfoHz || c.lfoAmount != Channel {}.lfoAmount)   // LFO (10/12): opcional
        {
            set (sampler, "lfoTarget", c.lfoTarget);
            set (sampler, "lfoHz", roundTo (c.lfoHz, 2));
            set (sampler, "lfoAmount", roundTo (c.lfoAmount, 3));
        }

        if (c.lfoSync != 0)   // LFO no tempo (10/12): opcional
            set (sampler, "lfoSync", c.lfoSync);

        // Laço: só grava se foi mexido, para um canal sem laço sair igual ao de antes. As pontas vão em
        // milionésimos inteiros: o JSON do .wnl guarda só 4 casas, e 0,0001 de um 808 de 2 s já são 10
        // amostras (o laço sairia de fase ao reabrir).
        if (const Channel plain; c.loop || c.loopStart != plain.loopStart || c.loopEnd != plain.loopEnd || c.loopXfadeMs != plain.loopXfadeMs)
        {
            set (sampler, "loop", c.loop);
            set (sampler, "loopStartPpm", juce::roundToInt ((double) c.loopStart * 1.0e6));
            set (sampler, "loopEndPpm", juce::roundToInt ((double) c.loopEnd * 1.0e6));
            set (sampler, "loopXfadeMs", roundTo (c.loopXfadeMs, 1));
        }

        if (! c.slices.empty())   // fatiador: só grava num canal fatiado; os começos em milionésimos, como o laço
        {
            juce::Array<juce::var> starts;

            for (float v : c.slices)
                starts.add (juce::roundToInt ((double) v * 1.0e6));

            set (sampler, "slicesPpm", starts);
            set (sampler, "sliceKey", c.sliceKey);
            set (sampler, "sliceBpm", roundTo (c.sliceBpm, 3));
        }

        if (! c.layers.empty())   // camadas por força (bloco 4f): só quando há
        {
            juce::Array<juce::var> layers;

            for (auto& l : c.layers)
            {
                auto lo = obj();
                set (lo, "path", l.samplePath);
                set (lo, "minVelocity", l.minVelocity);
                layers.add (lo);
            }

            set (sampler, "layers", layers);
        }

        set (ch, "sampler", sampler);

        if (c.isPlugin())
            set (ch, "plugin", pluginToJson (c.plugin));

        if (c.chokeGroup != 0)
            set (ch, "choke", c.chokeGroup);

        if (c.swing != 0.0f)
            set (ch, "swing", roundTo (c.swing, 1));

        if (c.noteSwing != 0.0f)   // groove das notas (29/10): opcionais, iguais ao toJsonReference
            set (ch, "noteSwing", roundTo (c.noteSwing, 1));

        if (c.humanize != 0.0f)
            set (ch, "humanize", roundTo (c.humanize, 1));

        if (! c.noteNames.empty())   // nomes de nota (12/12): opcional, igual ao toJsonReference
        {
            auto names = obj();

            for (auto& [note, name] : c.noteNames)
                set (names, juce::String (note).toRawUTF8(), name);

            set (ch, "noteNames", names);
        }

        if (! c.tunedNotes.empty())   // afinação nota a nota (27/10): opcional, igual ao toJsonReference
        {
            auto tune = obj();

            if (c.tuneFormantFollows)
                set (tune, "formantFollows", true);

            juce::Array<juce::var> notes;

            for (auto& n : c.tunedNotes)
            {
                auto no = obj();
                set (no, "start10us", (int) std::llround (n.start * 1.0e5));
                set (no, "end10us", (int) std::llround (n.end * 1.0e5));
                set (no, "sourceCents", juce::roundToInt (n.sourceMidi * 100.0));

                if (n.shift != 0.0f)        set (no, "shiftCents", juce::roundToInt (n.shift * 100.0));
                if (n.center != 0.0f)       set (no, "centerPct", juce::roundToInt (n.center * 100.0));
                if (n.flatten != 0.0f)      set (no, "flattenPct", juce::roundToInt (n.flatten * 100.0));
                if (n.formant != 0.0f)      set (no, "formantCents", juce::roundToInt (n.formant * 100.0));
                if (n.transitionMs != TunedNote {}.transitionMs) set (no, "transitionMs", juce::roundToInt (n.transitionMs));

                notes.add (no);
            }

            set (tune, "notes", notes);
            set (ch, "noteTune", tune);
        }
        if (c.isSynth())
        {
            // Campo opcional: arquivos sem ele abrem iguais. O núcleo sobe o esquema para 4 no merge do synth.
            auto synthObj = obj();

            if (c.synthPreset.isNotEmpty())
                set (synthObj, "preset", c.synthPreset);

            auto params = obj();

            for (auto& prm : synth::allParams())   // na ordem do synth: diff estável
                if (auto it = c.synthParams.find (prm.id); it != c.synthParams.end())
                    set (params, juce::Identifier (prm.id), roundTo (it->second, 4));

            set (synthObj, "params", params);
            set (ch, "synth", synthObj);
        }

        if (c.isPiano())
        {
            // Campo opcional, como o patternOffset: arquivos sem ele abrem iguais.
            auto inst = obj();
            set (inst, "type", c.instrument);
            set (inst, "preset", c.instrumentPreset);
            set (ch, "instrument", inst);
        }

        set (ch, "mute", c.mute);
        set (ch, "output", c.output);

        if (c.armed)
            set (ch, "armed", true);

        channels.add (ch);
    }

    set (root, "channels", channels);

    juce::Array<juce::var> patterns;

    for (auto& pat : p.patterns)
    {
        auto po = obj();
        set (po, "id", pat.id);
        set (po, "name", pat.name);
        set (po, "lengthSteps", pat.lengthSteps);

        auto lanes = obj();

        for (auto& c : p.channels)   // ordem dos canais, não do mapa: diff estável
        {
            juce::Array<juce::var> on, notes;

            if (auto it = pat.steps.find (c.id); it != pat.steps.end())
            {
                for (size_t i = 0; i < it->second.size(); ++i)
                {
                    const auto& s = it->second[i];

                    if (! s.on)
                        continue;

                    auto so = obj();
                    set (so, "i", (int) i);
                    set (so, "vel", s.velocity);

                    if (s.roll != 1)
                        set (so, "roll", s.roll);

                    if (s.chance != 100)
                        set (so, "chance", s.chance);

                    if (s.pitch != 0)
                        set (so, "pitch", s.pitch);

                    if (s.pan != 0)
                        set (so, "pan", s.pan);

                    if (s.shift != 0)   // atraso do passo (10/12): opcional
                        set (so, "shift", s.shift);

                    if (s.fine != 0)    // ajuste fino do passo (11/12): opcional
                        set (so, "fine", s.fine);

                    if (s.mod != 0)     // mod do passo (11/12): opcional
                        set (so, "mod", s.mod);

                    if (s.gate != 0)    // duração do passo (11/12): opcional
                        set (so, "gate", s.gate);

                    on.add (so);
                }
            }

            if (auto* list = pat.notesFor (c.id))
            {
                for (auto& n : *list)
                {
                    auto no = obj();
                    set (no, "id", n.id);
                    set (no, "t", n.start);
                    set (no, "len", n.length);
                    set (no, "key", n.key);
                    set (no, "vel", n.velocity);

                    if (n.slide)
                        set (no, "slide", true);

                    if (n.muted)   // nota muda (bloco 1, 22/10): opcional
                        set (no, "muted", true);

                    if (n.repeat > 0)   // note repeat (12/12): opcional
                        set (no, "repeat", n.repeat);

                    if (n.pan != 0)   // pan da nota (12/12): opcional
                        set (no, "pan", n.pan);

                    if (n.release > 0)   // release da nota (12/12): opcional
                        set (no, "release", n.release);

                    // pitch bend e mod wheel desenhados (26/10): opcionais, só quando há curva
                    for (auto [curveKey, kind] : { std::pair { "pitch", curves::Kind::pitch }, std::pair { "mod", curves::Kind::mod } })
                    {
                        const auto& pts = curves::of (n, kind);

                        if (pts.empty())
                            continue;

                        juce::Array<juce::var> pointList;

                        for (auto& pt : pts)
                        {
                            auto pointObj = obj();
                            set (pointObj, "t", pt.t);
                            set (pointObj, "v", roundTo (pt.v, kind == curves::Kind::pitch ? 2 : 3));
                            pointList.add (pointObj);
                        }

                        set (no, curveKey, pointList);
                    }

                    notes.add (no);
                }
            }

            const int grid = pat.stepTicksFor (c.id);   // tercina (07/12): opcional, só fora do 1/16

            const auto takesIt = pat.midiTakes.find (c.id);   // comping de MIDI (10/12): opcional
            const bool hasTakes = takesIt != pat.midiTakes.end() && ! takesIt->second.empty();

            if (on.isEmpty() && notes.isEmpty() && grid == ticksPerStep && ! hasTakes)
                continue;

            auto lane = obj();

            if (grid != ticksPerStep) set (lane, "grid", grid);
            if (! on.isEmpty())    set (lane, "steps", on);
            if (! notes.isEmpty()) set (lane, "notes", notes);

            if (hasTakes)
            {
                juce::Array<juce::var> takeList;

                for (auto& take : takesIt->second)
                {
                    juce::Array<juce::var> takeNotes;

                    for (auto& n : take)
                    {
                        auto no = obj();
                        set (no, "t", n.start);
                        set (no, "len", n.length);
                        set (no, "key", n.key);
                        set (no, "vel", n.velocity);
                        takeNotes.add (no);
                    }

                    takeList.add (takeNotes);
                }

                set (lane, "takes", takeList);
            }

            set (lanes, juce::Identifier (c.id), lane);
        }

        set (po, "lanes", lanes);
        patterns.add (po);
    }

    set (root, "patterns", patterns);

    set (root, "playlist", playlistVar (p.playlistTracks, p.playlistItems, p.markers));

    // arranjos alternativos (08/12), opcionais: o ativo só com o nome (a playlist dele é a de cima)
    if (! p.arrangements.empty())
    {
        juce::Array<juce::var> list;

        for (int i = 0; i < (int) p.arrangements.size(); ++i)
        {
            const auto& a = p.arrangements[(size_t) i];
            auto ao = obj();
            set (ao, "name", a.name);

            if (i != p.activeArrangement)
                set (ao, "playlist", playlistVar (a.playlistTracks, a.playlistItems, a.markers));

            list.add (ao);
        }

        set (root, "arrangements", list);
        set (root, "activeArrangement", p.activeArrangement);
    }

    // Automação (3.5), opcional: projeto sem curvas sai igual. v = posição do knob, 0 a 1.
    if (! p.automation.empty())
    {
        juce::Array<juce::var> lanes;

        for (auto& lane : p.automation)
        {
            auto lo = obj();
            set (lo, "id", lane.id);

            auto target = obj();
            set (target, "kind", lane.target.kind);

            if (lane.target.track.isNotEmpty())    set (target, "track", lane.target.track);
            if (lane.target.channel.isNotEmpty())  set (target, "channel", lane.target.channel);
            if (lane.target.insert.isNotEmpty())   set (target, "insert", lane.target.insert);

            set (target, "param", lane.target.param);
            set (lo, "target", target);

            juce::Array<juce::var> points;

            for (auto& pt : lane.points)
            {
                auto po = obj();
                set (po, "t", pt.t);
                set (po, "v", roundTo (pt.v, 4));

                if (pt.tension != 0.0f)   // (26/10) opcional: a curva reta sai igual
                    set (po, "tension", roundTo (pt.tension, 3));

                points.add (po);
            }

            set (lo, "points", points);

            if (! lane.clips.empty())   // (22/12) opcional: curva sem clip sai igual
            {
                juce::Array<juce::var> clips;

                for (auto& clip : lane.clips)
                {
                    auto co = obj();
                    set (co, "from", clip.from);
                    set (co, "to", clip.to);
                    juce::Array<juce::var> copies;

                    for (const int c : clip.copies)
                        copies.add (c);

                    set (co, "copies", copies);
                    clips.add (co);
                }

                set (lo, "clips", clips);
            }

            lanes.add (lo);
        }

        set (root, "automation", lanes);
    }

    // MIDI learn (bloco 4d), opcional: projeto sem controlador ligado sai igual.
    if (! p.midiMap.empty())
    {
        juce::Array<juce::var> links;

        for (auto& link : p.midiMap)
        {
            auto lo = obj();
            set (lo, "cc", link.cc);

            if (link.channel > 0)
                set (lo, "channel", link.channel);

            set (lo, "kind", link.kind);
            set (lo, "track", link.track);

            if (link.insert.isNotEmpty())
                set (lo, "insert", link.insert);

            set (lo, "param", link.param);
            links.add (lo);
        }

        set (root, "midiMap", links);
    }

    juce::Array<juce::var> tracks;

    for (auto& m : p.mixer)
    {
        auto mo = obj();
        set (mo, "id", m.id);
        set (mo, "name", m.name);
        set (mo, "color", m.colour);
        set (mo, "volumeDb", roundTo (m.volumeDb, 2));
        set (mo, "pan", roundTo (m.pan, 3));
        set (mo, "mute", m.mute);
        set (mo, "solo", m.solo);
        set (mo, "output", m.isMaster() ? juce::String ("device") : m.output);

        if (m.autoFor.isNotEmpty())
            set (mo, "autoFor", m.autoFor);

        if (m.role.isNotEmpty())
            set (mo, "role", m.role);

        if (m.armed)
            set (mo, "armed", true);

        if (m.frozen)
            set (mo, "frozen", true);

        if (m.monitor.isNotEmpty())
            set (mo, "monitor", m.monitor);

        if (m.collapsed)   // grupos (04/12): opcional
            set (mo, "collapsed", true);

        juce::Array<juce::var> inserts, sends;

        for (auto& ins : m.inserts)
        {
            auto io = obj();
            set (io, "id", ins.id);
            set (io, "kind", ins.kind);
            set (io, "type", ins.type);
            set (io, "bypass", ins.bypass);

            if (ins.preset.isNotEmpty())
                set (io, "preset", ins.preset);

            if (ins.sidechain.isNotEmpty())
                set (io, "sidechain", ins.sidechain);

            if (ins.formula.isNotEmpty())   // controlador de fórmula (20/12): opcional, igual ao toJsonReference
                set (io, "formula", ins.formula);

            if (! ins.targets.empty())   // controlador de pico (12/12): opcional, igual ao toJsonReference
            {
                juce::Array<juce::var> targets;

                for (auto& link : ins.targets)
                {
                    auto lo = obj();
                    set (lo, "insert", link.insert);
                    set (lo, "param", link.param);
                    set (lo, "min", roundTo (link.min, 4));
                    set (lo, "max", roundTo (link.max, 4));
                    targets.add (lo);
                }

                set (io, "targets", targets);
            }

            if (ins.kind == "vst3")
                set (io, "plugin", pluginToJson (ins.plugin));

            // Parâmetros na ordem do efeito (diff estável); desconhecidos, em ordem alfabética.
            auto params = obj();
            std::set<juce::String> written;

            if (auto* info = dsp::findEffect (ins.type.toStdString()))
                for (auto& param : info->params)
                    if (auto it = ins.params.find (param.id); it != ins.params.end())
                    {
                        set (params, juce::Identifier (param.id), roundTo (it->second, 4));
                        written.insert (it->first);
                    }

            for (auto& [id, value] : ins.params)
                if (written.count (id) == 0)
                    set (params, juce::Identifier (id), roundTo (value, 4));

            set (io, "params", params);

            if (ins.other)   // A/B (leva 51): opcional, igual ao toJsonReference
            {
                auto ab = obj(), other = obj();
                set (ab, "side", juce::String (ins.onB ? "B" : "A"));

                if (ins.otherPreset.isNotEmpty())
                    set (ab, "preset", ins.otherPreset);

                for (auto& [id, value] : *ins.other)
                    set (other, juce::Identifier (id), roundTo (value, 4));

                set (ab, "other", other);
                set (io, "ab", ab);
            }

            inserts.add (io);
        }

        for (auto& snd : m.sends)
        {
            auto so = obj();
            set (so, "to", snd.to);
            set (so, "db", roundTo (snd.levelDb, 2));

            if (snd.preFader)
                set (so, "pre", true);

            sends.add (so);
        }

        set (mo, "inserts", inserts);
        set (mo, "sends", sends);

        if (! m.macros.empty())   // o rack (bloco 4c): opcional, igual ao toJson
        {
            juce::Array<juce::var> macroList;

            for (auto& mac : m.macros)
            {
                auto ao = obj();

                if (mac.name.isNotEmpty())
                    set (ao, "name", mac.name);

                set (ao, "value", roundTo (mac.value, 4));
                juce::Array<juce::var> links;

                for (auto& link : mac.links)
                {
                    auto lo = obj();
                    set (lo, "insert", link.insert);
                    set (lo, "param", link.param);
                    set (lo, "min", roundTo (link.min, 4));
                    set (lo, "max", roundTo (link.max, 4));
                    links.add (lo);
                }

                set (ao, "links", links);
                macroList.add (ao);
            }

            set (mo, "macros", macroList);
        }

        tracks.add (mo);
    }

    auto mixer = obj();
    set (mixer, "tracks", tracks);
    set (root, "mixer", mixer);

    // O JUCE usa \r\n no Windows; o arquivo é sempre \n (igual em qualquer sistema e no git).
    // Seis casas (gravar voz, 21/10): o corte do áudio e o esticar são arredondados no microssegundo
    // (roundToMicroseconds, roundTo 6); com quatro, o take reaberto andava até 50 µs (2 amostras).
    return juce::JSON::toString (root, juce::JSON::FormatOptions{}
                                         .withSpacing (juce::JSON::Spacing::multiLine)
                                         .withMaxDecimalPlaces (6))
             .replace ("\r\n", "\n");
}

//==============================================================================
namespace
{
    /** Escreve o JSON direto no texto, no formato do juce::JSON::toString com Spacing::multiLine e 6 casas:
        2 espaços por nível, "chave": valor, objeto vazio como "{\n<recuo>}", lista vazia como "[]".
        O caminho antigo levava 1,6 s num projeto de 154 KB (medido no autoteste da fluidez): o .replace
        das quebras de linha do juce::String refaz o texto inteiro a cada linha (quadrático), e a árvore de
        juce::var monta um objeto por passo e por nota. Cada comando guarda o projeto duas vezes para o
        desfazer, e o clique esperava por isso (pedido do usuário de 21/10 à noite). */
    class JsonWriter
    {
    public:
        JsonWriter()   { out.preallocate (256 * 1024); }

        void beginObject()   { out.writeByte ('{'); open.push_back ({ false, true }); }
        void endObject()     { close ('}', true); }
        void beginArray()    { out.writeByte ('['); open.push_back ({ true, true }); }
        void endArray()      { close (']', false); }

        /** Próximo membro do objeto aberto: depois dele vem um valor, um objeto ou uma lista. */
        JsonWriter& key (const char* k)            { newItem(); writeQuoted (k, std::strlen (k)); out.write (": ", 2); return *this; }
        JsonWriter& key (const juce::String& k)    { newItem(); writeQuoted (k); out.write (": ", 2); return *this; }

        /** Próximo elemento da lista aberta. */
        JsonWriter& item()   { newItem(); return *this; }

        void value (int v)
        {
            char buffer[16];
            const auto r = std::to_chars (buffer, buffer + sizeof (buffer), v);
            out.write (buffer, (size_t) (r.ptr - buffer));
        }

        void value (bool v)                  { if (v) out.write ("true", 4); else out.write ("false", 5); }
        void value (const char* v)           { writeQuoted (v, std::strlen (v)); }
        void value (const juce::String& v)   { writeQuoted (v); }

        /** Número com casas: o mesmo texto do juce::JSON (ele decide entre "140.0", "0.3333" e notação científica). */
        void value (double v)                { juce::JSON::writeToStream (out, juce::var (v), numberFormat); }

        void member (const char* k, int v)                   { key (k).value (v); }
        void member (const char* k, bool v)                  { key (k).value (v); }
        void member (const char* k, double v)                { key (k).value (v); }
        void member (const char* k, const char* v)           { key (k).value (v); }
        void member (const char* k, const juce::String& v)   { key (k).value (v); }

        juce::String toString()   { return out.toUTF8(); }

        // o texto de um padrão, para guardar e escrever de novo igual (PatternJsonCache)
        size_t position() const   { return out.getDataSize(); }
        std::string bytesFrom (size_t start) const   { return std::string (static_cast<const char*> (out.getData()) + start, out.getDataSize() - start); }
        void raw (const std::string& text)   { out.write (text.data(), text.size()); }

    private:
        struct Level { bool array; bool empty; };

        void newItem()
        {
            jassert (! open.empty());
            auto& level = open.back();
            if (level.empty)
                out.writeByte ('\n');
            else
                out.write (",\n", 2);

            level.empty = false;
            out.writeRepeatedByte (' ', open.size() * 2);
        }

        void close (char bracket, bool isObject)
        {
            jassert (! open.empty() && open.back().array != isObject);
            const bool wasEmpty = open.back().empty;
            open.pop_back();

            // o JUCE quebra a linha até no objeto vazio ("{\n}"), mas não na lista vazia ("[]")
            if (isObject || ! wasEmpty)
            {
                out.writeByte ('\n');
                out.writeRepeatedByte (' ', open.size() * 2);
            }

            out.writeByte (bracket);
        }

        void writeQuoted (const juce::String& s)
        {
            const auto* utf8 = s.toRawUTF8();
            writeQuoted (utf8, std::strlen (utf8));
        }

        void writeQuoted (const char* utf8, size_t length)
        {
            out.writeByte ('"');
            bool plain = true;

            for (size_t i = 0; i < length && plain; ++i)
            {
                const auto c = (unsigned char) utf8[i];
                plain = c >= 0x20 && c < 0x80 && c != '"' && c != '\\';
            }

            if (plain)
                out.write (utf8, length);
            else
                writeEscaped (utf8);

            out.writeByte ('"');
        }

        /** O caminho lento, igual ao do juce::JSON: caractere por caractere (acentos, aspas, controles). */
        void writeEscaped (const char* utf8)
        {
            juce::CharPointer_UTF8 t (utf8);

            for (;;)
            {
                const auto c = t.getAndAdvance();

                switch (c)
                {
                    case 0:    return;
                    case '\"': out.write ("\\\"", 2); break;
                    case '\\': out.write ("\\\\", 2); break;
                    case '\b': out.write ("\\b", 2);  break;
                    case '\f': out.write ("\\f", 2);  break;
                    case '\t': out.write ("\\t", 2);  break;
                    case '\r': out.write ("\\r", 2);  break;
                    case '\n': out.write ("\\n", 2);  break;

                    default:
                        if (juce::CharacterFunctions::isAsciiControlCharacter (c))
                            out << "\\u" << juce::String::toHexString ((int) (unsigned short) c).paddedLeft ('0', 4);
                        else
                            out << juce::String::charToString (c);

                        break;
                }
            }
        }

        juce::MemoryOutputStream out;
        std::vector<Level> open;
        // seis casas, como o toJsonReference (gravar voz, 21/10: o corte do take reaberto não anda)
        const juce::JSON::FormatOptions numberFormat = juce::JSON::FormatOptions{}.withSpacing (juce::JSON::Spacing::multiLine)
                                                                                    .withMaxDecimalPlaces (6);
    };

    /** O mesmo arredondamento do roundTo, sem passar por juce::var. */
    double rounded (double v, int decimals)
    {
        const double scale = std::pow (10.0, decimals);
        return std::round (v * scale) / scale;
    }

    void writePlugin (JsonWriter& w, const PluginRef& r)
    {
        w.beginObject();
        w.member ("name", r.name);
        w.member ("manufacturer", r.manufacturer);
        w.member ("format", r.format);
        w.member ("file", r.file);
        w.member ("uid", r.uid);
        w.member ("instrument", r.instrument);
        w.member ("state", r.state);
        w.endObject();
    }
}

/** O mesmo do playlistVar, no escritor rápido: o texto sai igual. */
static void writePlaylist (JsonWriter& w, const std::vector<PlaylistTrack>& tracks, const std::vector<PlaylistItem>& items, const std::vector<Marker>& markers)
{
    w.beginObject();
    w.key ("tracks").beginArray();

    for (auto& t : tracks)
    {
        w.item().beginObject();
        w.member ("id", t.id);
        w.member ("name", t.name);

        if (t.recordTrack.isNotEmpty())
            w.member ("recordTrack", t.recordTrack);

        if (t.colour.isNotEmpty())
            w.member ("colour", t.colour);

        if (t.muted)
            w.member ("muted", true);

        if (t.solo)
            w.member ("solo", true);

        if (t.folder.isNotEmpty())   // pastas (04/12): opcionais, igual ao toJsonReference
            w.member ("folder", t.folder);

        if (t.collapsed)
            w.member ("collapsed", true);

        w.endObject();
    }

    w.endArray();
    w.key ("items").beginArray();

    for (auto& i : items)
    {
        w.item().beginObject();
        w.member ("id", i.id);
        w.member ("kind", i.kind);
        w.member ("ref", i.ref);
        w.member ("track", i.track);
        w.member ("start", i.start);
        w.member ("length", i.length);

        if (i.offsetSeconds > 0.0)
            w.member ("offsetSeconds", rounded (i.offsetSeconds, 6));

        // opcionais (21/10): só saem no arquivo quando diferentes do padrão
        if (i.patternOffset != 0)
            w.member ("patternOffset", i.patternOffset);

        if (i.muted)
            w.member ("muted", true);

        if (i.stretch != 1.0)
            w.member ("stretch", rounded (i.stretch, 6));

        if (i.tape)
            w.member ("tape", true);

        if (i.takeGroup.isNotEmpty())
        {
            w.member ("takeGroup", i.takeGroup);
            w.member ("take", i.take);
        }

        if (i.gainDb != 0.0f)
            w.member ("gainDb", rounded (i.gainDb, 1));

        if (i.fadeIn > 0.0)
            w.member ("fadeIn", rounded (i.fadeIn, 6));

        if (i.fadeOut > 0.0)
            w.member ("fadeOut", rounded (i.fadeOut, 6));

        // voz na playlist (27/10): opcionais, iguais no toJson
        if (i.fadeInCurve != fadeCurveLinear)
            w.member ("fadeInCurve", fadeCurveName (i.fadeInCurve));

        if (i.fadeOutCurve != fadeCurveLinear)
            w.member ("fadeOutCurve", fadeCurveName (i.fadeOutCurve));

        if (i.pitch != 0.0f)
            w.member ("pitch", rounded (i.pitch, 2));

        if (i.reversed)
            w.member ("reversed", true);

        // playlist fatia 6 (27/10, noite): opcionais, iguais no toJsonReference
        if (i.pan != 0.0f)
            w.member ("pan", rounded (i.pan, 2));

        if (! i.gainCurve.empty())   // curva de ganho (10/12), igual no toJsonReference
        {
            w.key ("gainCurve").beginArray();

            for (auto& pt : i.gainCurve)
            {
                w.item().beginObject();
                w.member ("t", pt.t);
                w.member ("v", rounded (pt.v, 1));
                w.endObject();
            }

            w.endArray();
        }

        if (i.locked)
            w.member ("locked", true);

        if (i.file.isNotEmpty())
            w.member ("file", i.file);

        if (i.channel.isNotEmpty())   // bloco por canal (16/11), igual no toJsonReference
            w.member ("channel", i.channel);

        w.endObject();
    }

    w.endArray();

    // marcadores na régua (bloco 1, 22/10), opcionais: igual ao toJsonReference
    if (! markers.empty())
    {
        w.key ("markers").beginArray();

        for (auto& m : markers)
        {
            w.item().beginObject();
            w.member ("id", m.id);
            w.member ("t", m.t);
            w.member ("name", m.name);
            w.endObject();
        }

        w.endArray();
    }

    w.endObject();
}

juce::String toJson (const Project& p)
{
    return toJson (p, nullptr);
}

juce::String toJson (const Project& p, PatternJsonCache* cache)
{
    // Mesma ordem de chaves e mesmos campos opcionais do toJsonReference (acima): o texto sai igual.
    JsonWriter w;
    w.beginObject();
    w.member ("format", formatName);
    w.member ("schemaVersion", currentSchemaVersion);

    w.key ("app").beginObject();
    w.member ("name", "WHYNOT LAB");
    w.member ("version", ProjectInfo::versionString);

    if (const auto features = usedFeatures (p); ! features.isEmpty())   // só quando o projeto usa um recurso da tabela
    {
        w.key ("features").beginArray();

        for (auto& f : features)
            w.item().value (f);

        w.endArray();
    }

    w.endObject();

    w.key ("project").beginObject();
    w.member ("name", p.name);
    w.member ("bpm", rounded (p.bpm, 3));
    w.key ("timeSignature").beginArray();
    w.item().value (p.timeSigNum);
    w.item().value (p.timeSigDen);
    w.endArray();
    w.key ("key").beginObject();
    w.member ("root", noteNames[p.keyRoot]);
    w.member ("scale", p.scale);
    w.endObject();
    w.member ("metronome", p.metronome);
    w.member ("loop", p.loop);
    w.member ("songMode", p.songMode);
    w.member ("currentPattern", p.currentPattern);

    if (p.swing != 0.0f)   // swing global (29/10): opcional
        w.member ("swing", rounded (p.swing, 1));

    if (p.producerTag != ProducerTag())   // tag de produtor (item 31): opcional
    {
        w.key ("producerTag").beginObject();
        w.member ("on", p.producerTag.on);
        w.member ("path", p.producerTag.path);
        w.member ("everyBars", p.producerTag.everyBars);
        w.member ("gainDb", rounded (p.producerTag.gainDb, 1));
        w.endObject();
    }

    if (p.punchOn || p.punchIn != 0 || p.punchOut != ticksPerBar4)   // opcional (3.5): projeto sem punch sai igual
    {
        w.key ("punch").beginObject();
        w.member ("on", p.punchOn);
        w.member ("in", p.punchIn);
        w.member ("out", p.punchOut);
        w.endObject();
    }

    w.endObject();

    w.key ("channels").beginArray();
    std::set<juce::String> writtenChannels;

    for (auto& c : p.channels)
    {
        w.item();
        std::size_t channelStart = 0;

        // (31/12) o texto de um canal só depende dele: igual ao guardado, sai do guardado
        if (cache != nullptr)
        {
            writtenChannels.insert (c.id);

            if (const auto it = cache->channels.find (c.id); it != cache->channels.end() && it->second.first == c)
            {
                w.raw (it->second.second);
                ++cache->channelHits;
                continue;
            }

            channelStart = w.position();
        }

        w.beginObject();
        w.member ("id", c.id);
        w.member ("name", c.name);
        w.member ("kind", c.kind);
        w.member ("color", c.colour);

        w.key ("sample").beginObject();
        w.member ("path", c.samplePath);
        w.member ("originalPath", c.originalPath);
        w.endObject();

        w.key ("sampler").beginObject();
        w.member ("rootKey", c.rootKey);
        w.member ("oneShot", c.oneShot);
        w.member ("cutItself", c.cutItself);
        w.member ("mono", c.mono);
        w.member ("glideMs", rounded (c.glideMs, 1));
        w.member ("rootCents", rounded (c.rootCents, 6));   // (29/12) 6 casas, as do JSON: com menos, salvar e reabrir mudava o som (o start 0,123456 voltava 0,1235)
        w.member ("tune", rounded (c.tune, 6));
        w.member ("attackMs", rounded (c.attackMs, 6));

        if (c.releaseMs != Channel {}.releaseMs)   // opcional (Fatiar e 808): o release de sempre sai igual ao de antes
            w.member ("releaseMs", rounded (c.releaseMs, 1));

        if (c.bendRange != Channel {}.bendRange)   // pitch bend (26/10): opcional, igual ao toJsonReference
            w.member ("bendRange", c.bendRange);

        if (c.glideMode != Channel {}.glideMode)   // glide em VST3 (item 5): opcional, igual ao toJsonReference
            w.member ("glideMode", c.glideMode);

        if (c.porta)   // porta (10/12): opcional, igual ao toJsonReference
            w.member ("porta", true);

        w.member ("decayMs", rounded (c.decayMs, 6));
        w.member ("sustain", rounded (c.sustain, 6));
        w.member ("pitchDrop", rounded (c.pitchDrop, 6));
        w.member ("pitchDropMs", rounded (c.pitchDropMs, 6));
        w.member ("start", rounded (c.start, 6));

        if (c.filterHz != Channel {}.filterHz || c.filterReso != Channel {}.filterReso)   // filtro (10/12): opcional, igual ao toJsonReference
        {
            w.member ("filterHz", rounded (c.filterHz, 1));
            w.member ("filterReso", rounded (c.filterReso, 3));
        }

        if (c.lfoTarget != 0 || c.lfoHz != Channel {}.lfoHz || c.lfoAmount != Channel {}.lfoAmount)   // LFO (10/12): opcional, igual ao toJsonReference
        {
            w.member ("lfoTarget", c.lfoTarget);
            w.member ("lfoHz", rounded (c.lfoHz, 2));
            w.member ("lfoAmount", rounded (c.lfoAmount, 3));
        }

        if (c.lfoSync != 0)   // LFO no tempo (10/12): opcional, igual ao toJsonReference
            w.member ("lfoSync", c.lfoSync);

        // laço (Fatiar e 808): só quando foi mexido; as pontas em milionésimos inteiros
        if (const Channel plain; c.loop || c.loopStart != plain.loopStart || c.loopEnd != plain.loopEnd || c.loopXfadeMs != plain.loopXfadeMs)
        {
            w.member ("loop", c.loop);
            w.member ("loopStartPpm", juce::roundToInt ((double) c.loopStart * 1.0e6));
            w.member ("loopEndPpm", juce::roundToInt ((double) c.loopEnd * 1.0e6));
            w.member ("loopXfadeMs", rounded (c.loopXfadeMs, 1));
        }

        if (! c.slices.empty())   // fatiador (Fatiar e 808): só num canal fatiado; os começos em milionésimos
        {
            w.key ("slicesPpm").beginArray();

            for (float v : c.slices)
                w.item().value (juce::roundToInt ((double) v * 1.0e6));

            w.endArray();
            w.member ("sliceKey", c.sliceKey);
            w.member ("sliceBpm", rounded (c.sliceBpm, 3));
        }

        if (! c.layers.empty())   // camadas por força (bloco 4f), igual ao toJsonReference
        {
            w.key ("layers").beginArray();

            for (auto& l : c.layers)
            {
                w.item().beginObject();
                w.member ("path", l.samplePath);
                w.member ("minVelocity", l.minVelocity);
                w.endObject();
            }

            w.endArray();
        }

        w.endObject();

        if (c.isPlugin())
        {
            w.key ("plugin");
            writePlugin (w, c.plugin);
        }

        if (c.chokeGroup != 0)
            w.member ("choke", c.chokeGroup);

        if (c.swing != 0.0f)
            w.member ("swing", rounded (c.swing, 1));

        if (c.noteSwing != 0.0f)   // groove das notas (29/10): opcionais, iguais ao toJson
            w.member ("noteSwing", rounded (c.noteSwing, 1));

        if (c.humanize != 0.0f)
            w.member ("humanize", rounded (c.humanize, 1));

        if (! c.noteNames.empty())   // nomes de nota (12/12): opcional, igual ao toJson
        {
            w.key ("noteNames").beginObject();

            for (auto& [key, name] : c.noteNames)
                w.member (juce::String (key).toRawUTF8(), name);

            w.endObject();
        }

        if (! c.tunedNotes.empty())   // afinação nota a nota (27/10): opcional, igual ao toJson
        {
            w.key ("noteTune").beginObject();

            if (c.tuneFormantFollows)
                w.member ("formantFollows", true);

            w.key ("notes").beginArray();

            for (auto& n : c.tunedNotes)
            {
                w.item().beginObject();
                w.member ("start10us", (int) std::llround (n.start * 1.0e5));
                w.member ("end10us", (int) std::llround (n.end * 1.0e5));
                w.member ("sourceCents", juce::roundToInt (n.sourceMidi * 100.0));

                if (n.shift != 0.0f)        w.member ("shiftCents", juce::roundToInt (n.shift * 100.0));
                if (n.center != 0.0f)       w.member ("centerPct", juce::roundToInt (n.center * 100.0));
                if (n.flatten != 0.0f)      w.member ("flattenPct", juce::roundToInt (n.flatten * 100.0));
                if (n.formant != 0.0f)      w.member ("formantCents", juce::roundToInt (n.formant * 100.0));
                if (n.transitionMs != TunedNote {}.transitionMs) w.member ("transitionMs", juce::roundToInt (n.transitionMs));

                w.endObject();
            }

            w.endArray();
            w.endObject();
        }

        if (c.isSynth())
        {
            w.key ("synth").beginObject();

            if (c.synthPreset.isNotEmpty())
                w.member ("preset", c.synthPreset);

            w.key ("params").beginObject();

            for (auto& prm : synth::allParams())   // na ordem do synth: diff estável
                if (auto it = c.synthParams.find (prm.id); it != c.synthParams.end())
                    w.member (prm.id, rounded (it->second, 4));

            w.endObject();
            w.endObject();
        }

        if (c.isPiano())
        {
            w.key ("instrument").beginObject();
            w.member ("type", c.instrument);
            w.member ("preset", c.instrumentPreset);
            w.endObject();
        }

        w.member ("mute", c.mute);
        w.member ("output", c.output);

        if (c.armed)
            w.member ("armed", true);

        w.endObject();

        if (cache != nullptr)
        {
            cache->channels[c.id] = { c, w.bytesFrom (channelStart) };
            ++cache->channelMisses;
        }
    }

    if (cache != nullptr)   // canal apagado: o texto dele sai da memória
        for (auto it = cache->channels.begin(); it != cache->channels.end();)
            it = writtenChannels.count (it->first) == 0 ? cache->channels.erase (it) : std::next (it);

    w.endArray();

    w.key ("patterns").beginArray();
    std::vector<const juce::String*> writtenLanes;

    auto writePattern = [&] (const Pattern& pat)
    {
        w.beginObject();
        w.member ("id", pat.id);
        w.member ("name", pat.name);
        w.member ("lengthSteps", pat.lengthSteps);

        w.key ("lanes").beginObject();
        writtenLanes.clear();

        for (auto& c : p.channels)   // ordem dos canais, não do mapa: diff estável
        {
            const auto stepsIt = pat.steps.find (c.id);
            const auto* stepList = stepsIt != pat.steps.end() ? &stepsIt->second : nullptr;
            const auto* noteList = pat.notesFor (c.id);
            const bool anyStep = stepList != nullptr && std::any_of (stepList->begin(), stepList->end(), [] (const Step& s) { return s.on; });

            const int grid = pat.stepTicksFor (c.id);   // tercina (07/12): opcional, só fora do 1/16, igual ao toJsonReference

            const auto takesIt = pat.midiTakes.find (c.id);   // comping de MIDI (10/12), igual ao toJsonReference
            const bool hasTakes = takesIt != pat.midiTakes.end() && ! takesIt->second.empty();

            if (! anyStep && noteList == nullptr && grid == ticksPerStep && ! hasTakes)
                continue;

            // dois canais com o mesmo id davam a mesma raia, e o objeto do JUCE guardava uma só, no primeiro lugar
            if (std::any_of (writtenLanes.begin(), writtenLanes.end(), [&] (const juce::String* id) { return *id == c.id; }))
                continue;

            writtenLanes.push_back (&c.id);
            w.key (c.id).beginObject();

            if (grid != ticksPerStep)
                w.member ("grid", grid);

            if (anyStep)
            {
                w.key ("steps").beginArray();

                for (size_t i = 0; i < stepList->size(); ++i)
                {
                    const auto& s = (*stepList)[i];

                    if (! s.on)
                        continue;

                    w.item().beginObject();
                    w.member ("i", (int) i);
                    w.member ("vel", s.velocity);

                    if (s.roll != 1)
                        w.member ("roll", s.roll);

                    if (s.chance != 100)
                        w.member ("chance", s.chance);

                    if (s.pitch != 0)
                        w.member ("pitch", s.pitch);

                    if (s.pan != 0)
                        w.member ("pan", s.pan);

                    if (s.shift != 0)   // atraso do passo (10/12): opcional, igual ao toJsonReference
                        w.member ("shift", s.shift);

                    if (s.fine != 0)    // ajuste fino do passo (11/12): opcional, igual ao toJsonReference
                        w.member ("fine", s.fine);

                    if (s.mod != 0)     // mod do passo (11/12): opcional, igual ao toJsonReference
                        w.member ("mod", s.mod);

                    if (s.gate != 0)    // duração do passo (11/12): opcional, igual ao toJsonReference
                        w.member ("gate", s.gate);

                    w.endObject();
                }

                w.endArray();
            }

            if (noteList != nullptr)
            {
                w.key ("notes").beginArray();

                for (auto& n : *noteList)
                {
                    w.item().beginObject();
                    w.member ("id", n.id);
                    w.member ("t", n.start);
                    w.member ("len", n.length);
                    w.member ("key", n.key);
                    w.member ("vel", n.velocity);

                    if (n.slide)
                        w.member ("slide", true);

                    if (n.muted)   // nota muda (bloco 1, 22/10): opcional, igual ao toJsonReference
                        w.member ("muted", true);

                    if (n.repeat > 0)   // note repeat (12/12): opcional, igual ao toJsonReference
                        w.member ("repeat", n.repeat);

                    if (n.pan != 0)   // pan da nota (12/12): opcional, igual ao toJsonReference
                        w.member ("pan", n.pan);

                    if (n.release > 0)   // release da nota (12/12): opcional, igual ao toJsonReference
                        w.member ("release", n.release);

                    // pitch bend e mod wheel desenhados (26/10): opcionais, igual ao toJsonReference
                    for (auto [curveKey, kind] : { std::pair { "pitch", curves::Kind::pitch }, std::pair { "mod", curves::Kind::mod } })
                    {
                        const auto& pts = curves::of (n, kind);

                        if (pts.empty())
                            continue;

                        w.key (curveKey).beginArray();

                        for (auto& pt : pts)
                        {
                            w.item().beginObject();
                            w.member ("t", pt.t);
                            w.member ("v", rounded (pt.v, kind == curves::Kind::pitch ? 2 : 3));
                            w.endObject();
                        }

                        w.endArray();
                    }

                    w.endObject();
                }

                w.endArray();
            }

            if (hasTakes)
            {
                w.key ("takes").beginArray();

                for (auto& take : takesIt->second)
                {
                    w.item().beginArray();

                    for (auto& n : take)
                    {
                        w.item().beginObject();
                        w.member ("t", n.start);
                        w.member ("len", n.length);
                        w.member ("key", n.key);
                        w.member ("vel", n.velocity);
                        w.endObject();
                    }

                    w.endArray();
                }

                w.endArray();
            }

            w.endObject();
        }

        w.endObject();
        w.endObject();
    };

    if (cache != nullptr)
    {
        std::vector<juce::String> ids;
        ids.reserve (p.channels.size());

        for (auto& c : p.channels)
            ids.push_back (c.id);

        if (ids != cache->channelIds)   // as raias saem na ordem dos canais: outro rack, outro texto
        {
            cache->patterns.clear();
            cache->channelIds = std::move (ids);
        }
    }

    std::set<juce::String> written;

    for (auto& pat : p.patterns)
    {
        w.item();

        if (cache == nullptr)
        {
            writePattern (pat);
            continue;
        }

        written.insert (pat.id);
        const auto it = cache->patterns.find (pat.id);

        if (it != cache->patterns.end() && it->second.first == pat)
        {
            w.raw (it->second.second);
            ++cache->hits;
            continue;
        }

        const auto start = w.position();
        writePattern (pat);
        cache->patterns[pat.id] = { pat, w.bytesFrom (start) };
        ++cache->misses;
    }

    if (cache != nullptr)   // padrão apagado: o texto dele sai da memória
        for (auto it = cache->patterns.begin(); it != cache->patterns.end();)
            it = written.count (it->first) == 0 ? cache->patterns.erase (it) : std::next (it);

    w.endArray();

    w.key ("playlist");
    writePlaylist (w, p.playlistTracks, p.playlistItems, p.markers);

    if (! p.arrangements.empty())   // arranjos alternativos (08/12): igual ao toJsonReference
    {
        w.key ("arrangements").beginArray();

        for (int i = 0; i < (int) p.arrangements.size(); ++i)
        {
            const auto& a = p.arrangements[(size_t) i];
            w.item().beginObject();
            w.member ("name", a.name);

            if (i != p.activeArrangement)
            {
                w.key ("playlist");
                writePlaylist (w, a.playlistTracks, a.playlistItems, a.markers);
            }

            w.endObject();
        }

        w.endArray();
        w.member ("activeArrangement", p.activeArrangement);
    }

    // Automação (3.5), opcional: projeto sem curvas sai igual. v = posição do knob, 0 a 1.
    if (! p.automation.empty())
    {
        w.key ("automation").beginArray();

        for (auto& lane : p.automation)
        {
            w.item().beginObject();
            w.member ("id", lane.id);

            w.key ("target").beginObject();
            w.member ("kind", lane.target.kind);

            if (lane.target.track.isNotEmpty())    w.member ("track", lane.target.track);
            if (lane.target.channel.isNotEmpty())  w.member ("channel", lane.target.channel);
            if (lane.target.insert.isNotEmpty())   w.member ("insert", lane.target.insert);

            w.member ("param", lane.target.param);
            w.endObject();

            w.key ("points").beginArray();

            for (auto& pt : lane.points)
            {
                w.item().beginObject();
                w.member ("t", pt.t);
                w.member ("v", rounded (pt.v, 4));

                if (pt.tension != 0.0f)   // (26/10) opcional: a curva reta sai igual
                    w.member ("tension", rounded (pt.tension, 3));

                w.endObject();
            }

            w.endArray();

            if (! lane.clips.empty())   // (22/12) opcional, na mesma ordem do toJsonReference
            {
                w.key ("clips").beginArray();

                for (auto& clip : lane.clips)
                {
                    w.item().beginObject();
                    w.member ("from", clip.from);
                    w.member ("to", clip.to);
                    w.key ("copies").beginArray();

                    for (const int c : clip.copies)
                        w.item().value (c);

                    w.endArray();
                    w.endObject();
                }

                w.endArray();
            }

            w.endObject();
        }

        w.endArray();
    }

    // MIDI learn (bloco 4d), opcional, igual ao toJsonReference
    if (! p.midiMap.empty())
    {
        w.key ("midiMap").beginArray();

        for (auto& link : p.midiMap)
        {
            w.item().beginObject();
            w.member ("cc", link.cc);

            if (link.channel > 0)
                w.member ("channel", link.channel);

            w.member ("kind", link.kind);
            w.member ("track", link.track);

            if (link.insert.isNotEmpty())
                w.member ("insert", link.insert);

            w.member ("param", link.param);
            w.endObject();
        }

        w.endArray();
    }

    w.key ("mixer").beginObject();
    w.key ("tracks").beginArray();

    for (auto& m : p.mixer)
    {
        w.item().beginObject();
        w.member ("id", m.id);
        w.member ("name", m.name);
        w.member ("color", m.colour);
        w.member ("volumeDb", rounded (m.volumeDb, 2));
        w.member ("pan", rounded (m.pan, 3));
        w.member ("mute", m.mute);
        w.member ("solo", m.solo);
        w.member ("output", m.isMaster() ? juce::String ("device") : m.output);

        if (m.autoFor.isNotEmpty())
            w.member ("autoFor", m.autoFor);

        if (m.role.isNotEmpty())
            w.member ("role", m.role);

        if (m.armed)
            w.member ("armed", true);

        if (m.frozen)
            w.member ("frozen", true);

        if (m.monitor.isNotEmpty())
            w.member ("monitor", m.monitor);

        if (m.collapsed)   // grupos (04/12): opcional, igual ao toJsonReference
            w.member ("collapsed", true);

        w.key ("inserts").beginArray();

        for (auto& ins : m.inserts)
        {
            w.item().beginObject();
            w.member ("id", ins.id);
            w.member ("kind", ins.kind);
            w.member ("type", ins.type);
            w.member ("bypass", ins.bypass);

            if (ins.preset.isNotEmpty())
                w.member ("preset", ins.preset);

            if (ins.sidechain.isNotEmpty())
                w.member ("sidechain", ins.sidechain);

            if (ins.formula.isNotEmpty())   // controlador de fórmula (20/12): opcional, igual ao toJson
                w.member ("formula", ins.formula);

            if (! ins.targets.empty())   // controlador de pico (12/12): opcional, igual ao toJson
            {
                w.key ("targets").beginArray();

                for (auto& link : ins.targets)
                {
                    w.item().beginObject();
                    w.member ("insert", link.insert);
                    w.member ("param", link.param);
                    w.member ("min", rounded (link.min, 4));
                    w.member ("max", rounded (link.max, 4));
                    w.endObject();
                }

                w.endArray();
            }

            if (ins.kind == "vst3")
            {
                w.key ("plugin");
                writePlugin (w, ins.plugin);
            }

            // Parâmetros na ordem do efeito (diff estável); desconhecidos, em ordem alfabética.
            w.key ("params").beginObject();
            std::vector<const juce::String*> paramsDone;

            if (auto* info = dsp::findEffect (ins.type.toStdString()))
                for (auto& param : info->params)
                    if (auto it = ins.params.find (param.id); it != ins.params.end())
                        if (std::find (paramsDone.begin(), paramsDone.end(), &it->first) == paramsDone.end())
                        {
                            w.member (param.id, rounded (it->second, 4));
                            paramsDone.push_back (&it->first);
                        }

            for (auto& [id, value] : ins.params)
                if (std::find (paramsDone.begin(), paramsDone.end(), &id) == paramsDone.end())
                    w.key (id).value (rounded (value, 4));

            w.endObject();

            if (ins.other)   // A/B (leva 51): opcional, igual ao toJson
            {
                w.key ("ab").beginObject();
                w.member ("side", juce::String (ins.onB ? "B" : "A"));

                if (ins.otherPreset.isNotEmpty())
                    w.member ("preset", ins.otherPreset);

                w.key ("other").beginObject();

                for (auto& [id, value] : *ins.other)
                    w.key (id).value (rounded (value, 4));

                w.endObject();
                w.endObject();
            }

            w.endObject();
        }

        w.endArray();
        w.key ("sends").beginArray();

        for (auto& snd : m.sends)
        {
            w.item().beginObject();
            w.member ("to", snd.to);
            w.member ("db", rounded (snd.levelDb, 2));

            if (snd.preFader)   // envio pré-fader (revisão do mixer, 22/10): opcional, igual ao toJsonReference
                w.member ("pre", true);

            w.endObject();
        }

        w.endArray();

        if (! m.macros.empty())   // o rack (bloco 4c): opcional, igual ao toJsonReference
        {
            w.key ("macros").beginArray();

            for (auto& mac : m.macros)
            {
                w.item().beginObject();

                if (mac.name.isNotEmpty())
                    w.member ("name", mac.name);

                w.member ("value", rounded (mac.value, 4));
                w.key ("links").beginArray();

                for (auto& link : mac.links)
                {
                    w.item().beginObject();
                    w.member ("insert", link.insert);
                    w.member ("param", link.param);
                    w.member ("min", rounded (link.min, 4));
                    w.member ("max", rounded (link.max, 4));
                    w.endObject();
                }

                w.endArray();
                w.endObject();
            }

            w.endArray();
        }

        w.endObject();
    }

    w.endArray();
    w.endObject();
    w.endObject();
    return w.toString();
}

//==============================================================================
juce::StringArray usedFeatures (const Project& p)
{
    juce::StringArray names;

    for (auto& f : featureTable())
        if (f.used (p))
            names.add (f.name);

    return names;
}

/** A leitura. external: o texto veio de um arquivo (tetos, caminhos conferidos e o relatório); senão é o
    texto que o próprio app escreveu nesta sessão (o desfazer), lido como está. */
/** (28/12) O que o normalise vai trocar pelo padrão sem avisar: valores de enumeração que este app não conhece
    (de um app mais novo, ou de um arquivo editado à mão). Antes do normalise, que já não deixa ver o valor original. */
static juce::StringArray unknownValuesOf (const Project& p)
{
    juce::StringArray found;
    auto add = [&found] (const juce::String& where, const juce::String& what, const juce::String& value)
    {
        if (found.size() < 20)
            found.add (where + ": " + what + " \"" + value.substring (0, 40) + "\"");
    };

    if (! Project::scaleNames().contains (p.scale))
        add ("projeto"_t, "escala"_t, p.scale);

    for (auto& c : p.channels)
    {
        const auto where = "canal \""_t + c.name.substring (0, 40) + "\"";

        if (c.kind != "sampler" && c.kind != "audio" && c.kind != "plugin" && c.kind != "synth")
            add (where, "tipo"_t, c.kind);

        if (c.glideMode != "bend" && c.glideMode != "cc")
            add (where, "glide"_t, c.glideMode);
    }

    for (auto& m : p.mixer)
        if (m.role.isNotEmpty() && dsp::findRole (m.role.toStdString()) == nullptr)
            add ("trilha \""_t + m.name.substring (0, 40) + "\"", "papel"_t, m.role);

    for (auto& i : p.playlistItems)
        if (i.kind != "audio" && i.kind != "pattern")
            add ("playlist"_t, "tipo de bloco"_t, i.kind);

    return found;
}

static juce::Result readProject (const juce::String& json, Project& out, LoadReport* report, bool external)
{
    if (external && (juce::int64) json.getNumBytesAsUTF8() > limits::fileBytes)
        return tooBig ((juce::int64) json.getNumBytesAsUTF8());

    juce::var root;
    const auto parsed = parseJsonSafely (json, root);   // recusa aninhamento demais antes do parser recursivo

    if (parsed.failed())
        return juce::Result::fail (parsed.getErrorMessage().contains ("aninhamento"_t) ? parsed.getErrorMessage()
                                                                                      : "O arquivo não é um JSON válido: "_t + parsed.getErrorMessage());

    if (getString (root, "format") != formatName)
        return juce::Result::fail ("Este arquivo não é um projeto da WHYNOT LAB."_t);

    const int version = getInt (root, "schemaVersion", 0);

    if (version < 1)
        return juce::Result::fail ("Versão do projeto ausente ou inválida."_t);

    if (version > currentSchemaVersion)
        return juce::Result::fail ("Este projeto foi salvo por uma versão mais nova da WHYNOT LAB (esquema "_t
                                   + juce::String (version) + "). Atualize o app para abrir.");

    // Esquema 1 → 2 só acrescentou campos opcionais (inserts, envios, papel): nada a converter.
    // Esquema 2 → 3: o corte do clipe de áudio era em ticks e virou segundos do arquivo (ver os itens da playlist).

    LoadReport localReport;
    auto& rep = report != nullptr ? *report : localReport;
    rep = {};

    if (external)
        rep.unknownFeatures = unknownFeaturesOf (root);

    if (rep.savedByNewerApp())
        juce::Logger::writeToLog ("Projeto: salvo por um app mais novo; recursos que este não conhece: "_t + rep.unknownFeatures.joinIntoString (", "));

    // Os tetos (wnl::limits): só no arquivo de fora. O primeiro que estoura vira a mensagem de erro.
    auto problem = juce::Result::ok();
    auto fits = [&problem, external] (const juce::Array<juce::var>* list, int limit, const juce::String& what)
    {
        if (! external || list == nullptr || list->size() <= limit)
            return true;

        problem = tooMany (what, list->size(), limit);
        return false;
    };

    // Id e nome: no arquivo de fora, id enorme é como id vazio (o item não entra) e nome enorme é cortado.
    auto readId = [external] (const juce::var& o)
    {
        const auto id = getString (o, "id");
        return external && id.length() > limits::idLength ? juce::String() : id;
    };

    auto readName = [external] (const juce::var& o, const juce::String& fallback)
    {
        const auto name = getString (o, "name", fallback);
        return external ? name.substring (0, limits::nameLength) : name;
    };

    // Caminho de arquivo (sample, camada, áudio do bloco): no arquivo de fora, o que é de rede, sai da pasta do
    // projeto ou é inválido vira só o nome do arquivo (src/model/WnlPaths.h). O app procura por esse nome na
    // pasta do projeto e, sem achar, mostra o sample como ausente; nada toca a rede.
    auto readPath = [&rep, external] (const juce::var& o, const char* key)
    {
        auto raw = getString (o, key);

        if (! external)
            return raw;

        raw = raw.trim();   // antes de conferir: o normalise tira os espaços das pontas, e o que sobra tem de ser o conferido
        const auto text = raw.toStdString();
        const auto kind = paths::classify (text);

        if (paths::isUsable (kind))
            return raw;

        if (++rep.refusedPathCount <= 50)
        {
            rep.refusedPaths.add (raw.substring (0, 300));
            juce::Logger::writeToLog ("Projeto: caminho recusado ("_t + juce::String::fromUTF8 (paths::describe (kind)) + "): " + raw.substring (0, 300));
        }

        const auto name = paths::safeFileName (text);
        return juce::String::fromUTF8 (name.data(), (int) name.size());
    };

    Project p;
    const auto& proj = root["project"];
    p.name = readName (proj, p.name);
    p.bpm = juce::jlimit (20.0, 999.0, getDouble (proj, "bpm", p.bpm));

    if (auto* ts = proj["timeSignature"].getArray(); ts != nullptr && ts->size() == 2)
    {
        p.timeSigNum = juce::jlimit (1, 32, (int) (*ts)[0]);
        p.timeSigDen = juce::jlimit (1, 32, (int) (*ts)[1]);
    }

    p.keyRoot = rootFromName (getString (proj["key"], "root", "C"));
    p.scale = getString (proj["key"], "scale", p.scale);
    p.metronome = getBool (proj, "metronome", p.metronome);
    p.loop = getBool (proj, "loop", p.loop);
    p.songMode = getBool (proj, "songMode", p.songMode);
    p.currentPattern = getString (proj, "currentPattern");
    p.swing = (float) getDouble (proj, "swing", 0.0);   // swing global (29/10): opcional
    p.punchOn = getBool (proj["punch"], "on", p.punchOn);
    p.punchIn = getInt (proj["punch"], "in", p.punchIn);
    p.punchOut = getInt (proj["punch"], "out", p.punchOut);
    p.producerTag.on = getBool (proj["producerTag"], "on", false);   // tag de produtor (item 31): opcional
    p.producerTag.path = getString (proj["producerTag"], "path");
    p.producerTag.everyBars = getInt (proj["producerTag"], "everyBars", 8);
    p.producerTag.gainDb = (float) getDouble (proj["producerTag"], "gainDb", -6.0);

    if (auto* channels = root["channels"].getArray())
    {
        if (! fits (channels, limits::channels, "canais"))
            return problem;

        for (auto& co : *channels)
        {
            Channel c;
            c.id = readId (co);

            if (c.id.isEmpty() || p.findChannel (c.id) != nullptr)
                continue;

            c.name = readName (co, "Canal");
            c.colour = getString (co, "color", c.colour);
            c.samplePath = readPath (co["sample"], "path");
            c.originalPath = getString (co["sample"], "originalPath");

            // o caminho de origem é só uma pista para achar o sample que sumiu: o que não é usável sai, sem aviso
            if (external && ! paths::isUsable (paths::classify (c.originalPath.toStdString())))
                c.originalPath = {};

            c.rootKey = juce::jlimit (0, 127, getInt (co["sampler"], "rootKey", c.rootKey));
            c.oneShot = getBool (co["sampler"], "oneShot", c.oneShot);
            c.cutItself = getBool (co["sampler"], "cutItself", c.cutItself);
            c.kind = getString (co, "kind", c.kind);
            c.mono = getBool (co["sampler"], "mono", c.mono);
            c.glideMs = (float) getDouble (co["sampler"], "glideMs", c.glideMs);
            c.rootCents = (float) getDouble (co["sampler"], "rootCents", c.rootCents);   // forma da nota: campos opcionais
            c.tune = (float) getDouble (co["sampler"], "tune", c.tune);
            c.attackMs = (float) getDouble (co["sampler"], "attackMs", c.attackMs);
            c.releaseMs = (float) getDouble (co["sampler"], "releaseMs", c.releaseMs);
            c.bendRange = getInt (co["sampler"], "bendRange", c.bendRange);   // pitch bend (26/10): opcional
            c.glideMode = getString (co["sampler"], "glideMode", c.glideMode);   // glide em VST3 (item 5): opcional
            c.porta = getBool (co["sampler"], "porta", c.porta);   // porta (10/12): opcional
            c.decayMs = (float) getDouble (co["sampler"], "decayMs", c.decayMs);
            c.sustain = (float) getDouble (co["sampler"], "sustain", c.sustain);
            c.pitchDrop = (float) getDouble (co["sampler"], "pitchDrop", c.pitchDrop);
            c.pitchDropMs = (float) getDouble (co["sampler"], "pitchDropMs", c.pitchDropMs);
            c.start = (float) getDouble (co["sampler"], "start", c.start);
            c.filterHz = (float) getDouble (co["sampler"], "filterHz", c.filterHz);       // filtro (10/12): opcional
            c.filterReso = (float) getDouble (co["sampler"], "filterReso", c.filterReso);
            c.lfoTarget = getInt (co["sampler"], "lfoTarget", c.lfoTarget);                // LFO (10/12): opcional
            c.lfoHz = (float) getDouble (co["sampler"], "lfoHz", c.lfoHz);
            c.lfoAmount = (float) getDouble (co["sampler"], "lfoAmount", c.lfoAmount);
            c.lfoSync = getInt (co["sampler"], "lfoSync", c.lfoSync);                      // LFO no tempo (10/12): opcional
            c.loop = getBool (co["sampler"], "loop", c.loop);                          // laço: campos opcionais
            c.loopStart = (float) (getDouble (co["sampler"], "loopStartPpm", (double) c.loopStart * 1.0e6) / 1.0e6);
            c.loopEnd = (float) (getDouble (co["sampler"], "loopEndPpm", (double) c.loopEnd * 1.0e6) / 1.0e6);
            c.loopXfadeMs = (float) getDouble (co["sampler"], "loopXfadeMs", c.loopXfadeMs);

            if (auto* starts = co["sampler"]["slicesPpm"].getArray())   // fatiador: campos opcionais
            {
                if (! fits (starts, limits::smallList, "fatias num canal"))
                    return problem;

                for (auto& v : *starts)
                    if (v.isDouble() || v.isInt() || v.isInt64())
                        c.slices.push_back ((float) ((double) v / 1.0e6));
            }

            c.sliceKey = getInt (co["sampler"], "sliceKey", c.sliceKey);
            c.sliceBpm = (float) getDouble (co["sampler"], "sliceBpm", c.sliceBpm);

            if (auto* layers = co["sampler"]["layers"].getArray())   // camadas por força (bloco 4f); o normalise confere
            {
                if (! fits (layers, limits::smallList, "camadas num canal"))
                    return problem;

                for (auto& lo : *layers)
                    c.layers.push_back ({ readPath (lo, "path"), getInt (lo, "minVelocity", 100) });
            }

            c.plugin = pluginFromJson (co["plugin"], external);
            c.synthPreset = getString (co["synth"], "preset");

            if (auto* sp = co["synth"]["params"].getDynamicObject())
                for (auto& prop : sp->getProperties())
                    if (prop.value.isDouble() || prop.value.isInt() || prop.value.isInt64() || prop.value.isBool())
                        c.synthParams[prop.name.toString()] = (float) (double) prop.value;

            c.mute = getBool (co, "mute", c.mute);
            c.chokeGroup = getInt (co, "choke", 0);        // opcionais: o esquema continua 3
            c.swing = (float) getDouble (co, "swing", 0.0);
            c.noteSwing = (float) getDouble (co, "noteSwing", 0.0);   // groove das notas (29/10): opcionais
            c.humanize = (float) getDouble (co, "humanize", 0.0);

            if (auto* names = co["noteNames"].getDynamicObject())   // nomes de nota (12/12): opcional; o normalise confere
                for (auto& nv : names->getProperties())
                    if (nv.name.toString().containsOnly ("0123456789") && nv.value.isString() && nv.name.toString().length() <= 3)
                        c.noteNames[nv.name.toString().getIntValue()] = nv.value.toString();

            if (auto* notes = co["noteTune"]["notes"].getArray())   // afinação nota a nota (27/10): opcional; o normalise confere
            {
                if (! fits (notes, limits::tunedNotes, "notas afinadas num canal"))
                    return problem;

                c.tuneFormantFollows = getBool (co["noteTune"], "formantFollows", false);

                for (auto& no : *notes)
                {
                    TunedNote n;
                    n.start = getDouble (no, "start10us", 0.0) / 1.0e5;
                    n.end = getDouble (no, "end10us", 0.0) / 1.0e5;
                    n.sourceMidi = (float) (getDouble (no, "sourceCents", 6000.0) / 100.0);
                    n.shift = (float) (getDouble (no, "shiftCents", 0.0) / 100.0);
                    n.center = (float) (getDouble (no, "centerPct", 0.0) / 100.0);
                    n.flatten = (float) (getDouble (no, "flattenPct", 0.0) / 100.0);
                    n.formant = (float) (getDouble (no, "formantCents", 0.0) / 100.0);
                    n.transitionMs = (float) getDouble (no, "transitionMs", n.transitionMs);
                    c.tunedNotes.push_back (n);
                }
            }
            c.output = getString (co, "output");
            c.armed = getBool (co, "armed", false);
            c.instrument = getString (co["instrument"], "type");        // opcional: o WHYNOT Piano
            c.instrumentPreset = getString (co["instrument"], "preset");
            p.channels.push_back (c);
        }
    }

    if (auto* tracks = root["mixer"]["tracks"].getArray())
    {
        if (! fits (tracks, limits::mixerTracks, "trilhas no mixer"))
            return problem;

        for (auto& mo : *tracks)
        {
            MixerTrack m;
            m.id = readId (mo);

            if (m.id.isEmpty() || p.findMixer (m.id) != nullptr)
                continue;

            m.name = readName (mo, "Mixer");
            m.colour = getString (mo, "color", m.colour);
            m.volumeDb = (float) juce::jlimit (-100.0, 12.0, getDouble (mo, "volumeDb", 0.0));
            m.pan = (float) juce::jlimit (-1.0, 1.0, getDouble (mo, "pan", 0.0));
            m.mute = getBool (mo, "mute", false);
            m.solo = getBool (mo, "solo", false);
            m.output = m.isMaster() ? juce::String() : getString (mo, "output");
            m.autoFor = getString (mo, "autoFor");
            m.role = getString (mo, "role");
            m.armed = getBool (mo, "armed", false);
            m.frozen = getBool (mo, "frozen", false);
            m.monitor = getString (mo, "monitor");
            m.collapsed = getBool (mo, "collapsed", false);   // grupos (04/12): opcional

            if (auto* inserts = mo["inserts"].getArray())
            {
                for (auto& io : *inserts)
                {
                    if (external && (int) m.inserts.size() >= maxInserts)   // o normalise fica com os primeiros maxInserts
                        break;

                    Insert ins;
                    ins.id = getString (io, "id");
                    ins.kind = getString (io, "kind", "whynot");
                    ins.type = getString (io, "type");
                    ins.bypass = getBool (io, "bypass", false);
                    ins.preset = getString (io, "preset");
                    ins.sidechain = getString (io, "sidechain");
                    ins.formula = getString (io, "formula");   // controlador de fórmula (20/12); o normalise confere

                    if (auto* targets = io["targets"].getArray())   // controlador de pico (12/12); o normalise confere
                    {
                        if (! fits (targets, limits::smallList, "ligações num controlador"))
                            return problem;

                        for (auto& lo : *targets)
                            ins.targets.push_back ({ getString (lo, "insert"), getString (lo, "param"),
                                                     (float) getDouble (lo, "min", 0.0), (float) getDouble (lo, "max", 1.0) });
                    }
                    ins.plugin = pluginFromJson (io["plugin"], external);

                    if (auto* params = io["params"].getDynamicObject())
                        for (auto& prop : params->getProperties())
                            if (prop.value.isDouble() || prop.value.isInt() || prop.value.isInt64() || prop.value.isBool())
                                ins.params[prop.name.toString()] = finiteFloat ((double) prop.value);   // efeito desconhecido e VST3 guardam o valor como veio

                    if (auto* ab = io["ab"].getDynamicObject())   // A/B (leva 51); o normalise confere
                    {
                        std::map<juce::String, float> other;

                        if (auto* values = ab->getProperty ("other").getDynamicObject())
                            for (auto& prop : values->getProperties())
                                if (prop.value.isDouble() || prop.value.isInt() || prop.value.isInt64() || prop.value.isBool())
                                    other[prop.name.toString()] = finiteFloat ((double) prop.value);

                        ins.other = std::move (other);
                        ins.otherPreset = getString (io["ab"], "preset");
                        ins.onB = ab->getProperty ("side").toString() == "B";
                    }

                    if (ins.type.isNotEmpty())
                        m.inserts.push_back (ins);
                }
            }

            if (auto* sends = mo["sends"].getArray())
            {
                if (! fits (sends, limits::sends, "envios numa trilha do mixer"))
                    return problem;

                for (auto& so : *sends)
                    m.sends.push_back ({ getString (so, "to"), (float) getDouble (so, "db", -12.0), getBool (so, "pre", false) });
            }

            if (auto* macroList = mo["macros"].getArray())   // o rack (bloco 4c); o normalise confere os links
            {
                for (auto& ao : *macroList)
                {
                    if ((int) m.macros.size() >= maxMacros)
                        break;

                    Macro mac;
                    mac.name = readName (ao, {});
                    mac.value = (float) getDouble (ao, "value", 0.0);

                    if (auto* links = ao["links"].getArray())
                    {
                        if (! fits (links, limits::smallList, "links num macro"))
                            return problem;

                        for (auto& lo : *links)
                            mac.links.push_back ({ getString (lo, "insert"), getString (lo, "param"),
                                                   (float) getDouble (lo, "min", 0.0), (float) getDouble (lo, "max", 1.0) });
                    }

                    m.macros.push_back (mac);
                }
            }

            p.mixer.push_back (m);
        }
    }

    if (auto* patterns = root["patterns"].getArray())
    {
        if (! fits (patterns, limits::patterns, "padrões"_t))
            return problem;

        // Cada padrão ganha no normalise uma raia de passos por canal: canais x padrões é o que pesa na memória.
        // A conta vem antes de ler os padrões (ids vazios ou repetidos não entram, então ela é o teto).
        const auto laneCount = (juce::int64) p.channels.size() * (juce::int64) juce::jmax (1, patterns->size());

        if (external && laneCount > limits::lanes)
            return tooMany ("raias (canais x padrões)"_t, (int) laneCount, limits::lanes);

        juce::int64 noteCount = 0, stepCells = 0;

        for (auto& po : *patterns)
        {
            Pattern pat;
            pat.id = readId (po);

            if (pat.id.isEmpty() || p.findPattern (pat.id) != nullptr)
                continue;

            pat.name = readName (po, "Padrão"_t);
            pat.lengthSteps = juce::jlimit (1, 256, getInt (po, "lengthSteps", 16));
            stepCells += (juce::int64) pat.lengthSteps * (juce::int64) p.channels.size();

            if (external && stepCells > limits::stepCells)
                return tooMany ("passos (canais x padrões x tamanho)"_t, (int) stepCells, limits::stepCells);

            if (auto* lanes = po["lanes"].getDynamicObject())
            {
                for (auto& lane : lanes->getProperties())
                {
                    const auto channelId = lane.name.toString();

                    if (p.findChannel (channelId) == nullptr)
                        continue;

                    // a grade da raia vem antes dos passos: ela diz quantos passos o canal tem
                    if (const int grid = getInt (lane.value, "grid", ticksPerStep); Pattern::isStepGrid (grid) && grid != ticksPerStep)
                        pat.stepGrid[channelId] = grid;

                    auto& steps = pat.steps[channelId];
                    steps.resize ((size_t) pat.stepCountFor (channelId));

                    if (auto* on = lane.value["steps"].getArray())
                    {
                        for (auto& so : *on)
                        {
                            const int i = getInt (so, "i", -1);

                            if (i < 0 || i >= (int) steps.size())
                                continue;

                            auto& s = steps[(size_t) i];
                            s.on = true;
                            s.velocity = juce::jlimit (1, 127, getInt (so, "vel", 100));
                            s.roll = sanitiseRoll (getInt (so, "roll", 1));
                            s.chance = juce::jlimit (1, 100, getInt (so, "chance", 100));
                            s.pitch = juce::jlimit (-24, 24, getInt (so, "pitch", 0));
                            s.pan = juce::jlimit (-100, 100, getInt (so, "pan", 0));
                            s.shift = juce::jlimit (-50, 50, getInt (so, "shift", 0));   // atraso do passo (10/12)
                            s.fine = juce::jlimit (-100, 100, getInt (so, "fine", 0));    // ajuste fino do passo (11/12)
                            s.mod = juce::jlimit (0, 100, getInt (so, "mod", 0));          // mod do passo (11/12)
                            s.gate = juce::jlimit (0, 100, getInt (so, "gate", 0));        // duração do passo (11/12)
                        }
                    }

                    if (auto* list = lane.value["notes"].getArray())
                    {
                        noteCount += list->size();

                        if (external && noteCount > limits::notes)
                            return tooMany ("notas", (int) noteCount, limits::notes);

                        auto& notes = pat.notes[channelId];

                        for (auto& no : *list)
                        {
                            Note n;
                            n.id = getInt (no, "id", 0);
                            n.start = getInt (no, "t", 0);
                            n.length = getInt (no, "len", ticksPerStep);
                            n.key = getInt (no, "key", 60);
                            n.velocity = getInt (no, "vel", 100);
                            n.slide = getBool (no, "slide", false);
                            n.muted = getBool (no, "muted", false);
                            n.repeat = juce::jlimit (0, ticksPerBeat * 4, getInt (no, "repeat", 0));   // note repeat (12/12)
                            n.pan = juce::jlimit (-100, 100, getInt (no, "pan", 0));                   // pan da nota (12/12)
                            n.release = juce::jlimit (0, 5000, getInt (no, "release", 0));             // release da nota (12/12)

                            // pitch bend e mod wheel (26/10): opcionais; o normalise arruma os pontos
                            for (auto [curveKey, kind] : { std::pair { "pitch", curves::Kind::pitch }, std::pair { "mod", curves::Kind::mod } })
                                if (auto* pts = no[curveKey].getArray())
                                    for (auto& pt : *pts)
                                        if (pt.isObject() && curves::of (n, kind).size() < (size_t) curves::maxPoints * 4)
                                            curves::of (n, kind).push_back ({ getInt (pt, "t", 0), (float) getDouble (pt, "v", 0.0) });
                            notes.push_back (n);
                        }
                    }

                    // comping de MIDI (10/12): as voltas do loop, opcionais; até 16, dentro do padrão
                    if (auto* takeList = lane.value["takes"].getArray())
                    {
                        auto& takes = pat.midiTakes[channelId];

                        for (auto& take : *takeList)
                        {
                            if ((int) takes.size() >= Pattern::maxMidiTakes || ! take.isArray())
                                break;

                            noteCount += take.getArray()->size();

                            if (external && noteCount > limits::notes)
                                return tooMany ("notas", (int) noteCount, limits::notes);

                            auto& notes = takes.emplace_back();

                            for (auto& no : *take.getArray())
                            {
                                Note n;
                                n.start = juce::jlimit (0, pat.lengthTicks() - 1, getInt (no, "t", 0));
                                n.length = juce::jlimit (1, pat.lengthTicks(), getInt (no, "len", ticksPerStep));
                                n.key = juce::jlimit (0, 127, getInt (no, "key", 60));
                                n.velocity = juce::jlimit (1, 127, getInt (no, "vel", 100));
                                notes.push_back (n);
                            }
                        }
                    }
                }
            }

            p.patterns.push_back (pat);
        }
    }

    // a playlist (raias, blocos e marcadores): a do projeto e a de cada arranjo alternativo (08/12)
    auto readPlaylist = [&] (const juce::var& pl, std::vector<PlaylistTrack>& tracks, std::vector<PlaylistItem>& items, std::vector<Marker>& markers)
    {
        if (auto* list = pl["tracks"].getArray())
        {
            for (auto& to : *list)
            {
                if (external && (int) tracks.size() >= maxPlaylistTracks)   // o normalise fica com as primeiras
                    break;

                PlaylistTrack t;
                t.id = readId (to);
                t.name = readName (to, "Raia");
                t.recordTrack = getString (to, "recordTrack");   // gravar voz (21/10); o normalise confere
                t.colour = getString (to, "colour");             // bloco 4 (23/10): cor, mudo e solo da raia; opcionais
                t.muted = getBool (to, "muted", false);
                t.solo = getBool (to, "solo", false);
                t.folder = getString (to, "folder");             // pastas (04/12): opcionais; o normalise confere
                t.collapsed = getBool (to, "collapsed", false);

                if (t.id.isNotEmpty() && std::none_of (tracks.begin(), tracks.end(), [&t] (const PlaylistTrack& x) { return x.id == t.id; }))
                    tracks.push_back (t);
            }
        }

        if (auto* list = pl["items"].getArray())
        {
            if (! fits (list, limits::playlistItems, "blocos na playlist"))
                return false;

            std::set<juce::String> itemIds;   // o findItem a cada bloco era quadrático: 50 mil blocos levavam segundos

            for (auto& io : *list)
            {
                PlaylistItem i;
                i.id = readId (io);
                i.kind = getString (io, "kind", "pattern");
                i.ref = getString (io, "ref");
                i.track = getString (io, "track");
                i.start = getInt (io, "start", 0);
                i.length = getInt (io, "length", ticksPerBar4);
                // Até o esquema 2 o corte era em ticks, que o app convertia no BPM do projeto: a mesma
                // conversão aqui faz o projeto antigo abrir tocando o mesmo trecho.
                i.offsetSeconds = version >= 3 ? getDouble (io, "offsetSeconds", 0.0)
                                               : ticksToSeconds (getInt (io, "offset", 0), p.bpm);
                i.patternOffset = getInt (io, "patternOffset", 0);
                i.muted = getBool (io, "muted", false);
                i.stretch = getDouble (io, "stretch", 1.0);   // opcionais do esticar (21/10); o normalise limita
                i.tape = getBool (io, "tape", false);
                i.takeGroup = getString (io, "takeGroup");   // takes e comping (gravar voz, 21/10); o normalise confere
                i.take = getInt (io, "take", 0);
                i.gainDb = (float) getDouble (io, "gainDb", 0.0);   // ganho e fades do bloco (gravar voz); o normalise limita
                i.fadeIn = getDouble (io, "fadeIn", 0.0);
                i.fadeOut = getDouble (io, "fadeOut", 0.0);
                i.fadeInCurve = fadeCurveFromName (getString (io, "fadeInCurve"));   // voz na playlist (27/10); o normalise limita
                i.fadeOutCurve = fadeCurveFromName (getString (io, "fadeOutCurve"));
                i.pitch = (float) getDouble (io, "pitch", 0.0);
                i.reversed = getBool (io, "reversed", false);
                i.pan = (float) getDouble (io, "pan", 0.0);   // playlist fatia 6 (27/10, noite); o normalise limita

                if (auto* pts = io["gainCurve"].getArray())   // curva de ganho (10/12); o normalise arruma
                    for (auto& pt : *pts)
                        if (pt.isObject() && i.gainCurve.size() < (size_t) maxGainCurvePoints * 4)
                            i.gainCurve.push_back ({ getInt (pt, "t", 0), (float) getDouble (pt, "v", 0.0) });
                i.locked = getBool (io, "locked", false);
                i.file = readPath (io, "file");
                i.channel = getString (io, "channel");   // bloco por canal (16/11); o normalise confere o canal

                if (i.id.isNotEmpty() && itemIds.insert (i.id).second)
                    items.push_back (i);
            }
        }

        if (auto* marks = pl["markers"].getArray())   // marcadores (bloco 1, 22/10); o normalise confere
        {
            if (! fits (marks, limits::markers, "marcadores"))
                return false;

            for (auto& mo : *marks)
            {
                const double tick = getDouble (mo, "t", -1.0);
                markers.push_back ({ getString (mo, "id"), std::isfinite (tick) && tick >= 0.0 && tick <= 1.0e9 ? (int) tick : -1,
                                       getString (mo, "name") });
            }
        }

        return true;
    };

    if (! readPlaylist (root["playlist"], p.playlistTracks, p.playlistItems, p.markers))
        return problem;

    if (auto* list = root["arrangements"].getArray())   // arranjos alternativos (08/12); o normalise confere
    {
        p.activeArrangement = getInt (root, "activeArrangement", 0);

        for (int i = 0; i < list->size() && i < maxArrangements; ++i)
        {
            const auto& ao = list->getReference (i);
            Arrangement a;
            a.name = getString (ao, "name");

            if (i != p.activeArrangement && ! readPlaylist (ao["playlist"], a.playlistTracks, a.playlistItems, a.markers))
                return problem;

            p.arrangements.push_back (std::move (a));
        }

        // (24/12) ativo fora da lista (arquivo estragado): todos os arranjos guardados foram lidos e o da raiz
        // ganha um lugar novo no fim. Antes o normalise puxava o número para dentro e apagava o arranjo daquele lugar.
        const int stored = (int) p.arrangements.size();

        if (stored > 0 && (p.activeArrangement < 0 || p.activeArrangement >= stored))
        {
            if (stored < maxArrangements)
            {
                p.arrangements.push_back ({});
                p.activeArrangement = stored;
            }
            else
            {
                // lista cheia e nenhum lugar para a raiz: melhor recusar do que apagar um arranjo
                return juce::Result::fail ("O arquivo aponta para um arranjo que não existe e já tem "_t + juce::String (maxArrangements)
                                           + " arranjos. Ele pode estar estragado."_t);
            }
        }
    }

    if (auto* lanes = root["automation"].getArray())
    {
        if (! fits (lanes, limits::automationLanes, "curvas de automação"_t))
            return problem;

        for (auto& lo : *lanes)
        {
            AutomationLane lane;
            lane.id = getString (lo, "id");
            const auto& to = lo["target"];
            lane.target.kind = getString (to, "kind");
            lane.target.track = getString (to, "track");
            lane.target.channel = getString (to, "channel");
            lane.target.insert = getString (to, "insert");
            lane.target.param = getString (to, "param");

            if (auto* points = lo["points"].getArray())
            {
                if (! fits (points, limits::automationPoints, "pontos numa curva de automação"_t))
                    return problem;

                for (auto& pt : *points)
                {
                    const double tick = getDouble (pt, "t", -1.0), value = getDouble (pt, "v", 0.0);
                    const double tension = getDouble (pt, "tension", 0.0);   // (26/10) opcional; o normalise limita

                    if (std::isfinite (tick) && std::isfinite (value))   // tick absurdo vira -1 e o normalise tira
                        lane.points.push_back ({ tick >= 0.0 && tick <= 1.0e9 ? (int) tick : -1, (float) value,
                                                 std::isfinite (tension) ? (float) tension : 0.0f });
                }
            }

            if (auto* clips = lo["clips"].getArray())   // (22/12) opcional; o normalise confere
            {
                for (int ci = 0; ci < juce::jmin (clips->size(), 64); ++ci)
                {
                    const auto& co = clips->getReference (ci);
                    AutomationClip clip { getInt (co, "from", 0), getInt (co, "to", 0), {} };

                    if (auto* copies = co["copies"].getArray())
                        for (int k = 0; k < juce::jmin (copies->size(), 256); ++k)
                            clip.copies.push_back (asInt (copies->getReference (k), -1));   // -1: o normalise tira

                    lane.clips.push_back (std::move (clip));
                }
            }

            p.automation.push_back (lane);
        }
    }

    if (auto* links = root["midiMap"].getArray())   // MIDI learn (bloco 4d); o normalise confere os alvos
    {
        if (! fits (links, limits::midiLinks, "links de MIDI"))
            return problem;

        for (auto& lo : *links)
            p.midiMap.push_back ({ getInt (lo, "channel", 0), getInt (lo, "cc", -1), getString (lo, "kind"), getString (lo, "track"),
                                   getString (lo, "insert"), getString (lo, "param") });
    }

    if (external)
        rep.unknownValues = unknownValuesOf (p);

    normalise (p);
    out = std::move (p);
    return juce::Result::ok();
}

juce::Result fromJson (const juce::String& json, Project& out, LoadReport* report)
{
    return readProject (json, out, report, true);
}

juce::Result fromSnapshot (const juce::String& json, Project& out)
{
    return readProject (json, out, nullptr, false);
}

//==============================================================================
juce::File keepOlderSchema (const juce::File& file, juce::String* error)
{
    // (27/12) a cópia era necessária e não saiu: quem grava por cima precisa saber (save() desiste)
    auto failed = [&] (const juce::File& target)
    {
        if (error != nullptr)
            *error = "Não consegui guardar o original em "_t + target.getFullPathName()
                     + " antes de gravar por cima dele. Nada foi gravado; salve com outro nome."_t;

        return juce::File();
    };

    if (! file.existsAsFile())
        return {};

    // O .wnl que este app grava começa sempre com "format" e "schemaVersion" (o toJson escreve nessa ordem):
    // se o começo já diz o esquema atual, não há o que guardar, e salvar não precisa ler e montar o arquivo
    // inteiro de novo (fluidez, 21/10). Qualquer outro começo cai na leitura completa, como antes.
    {
        juce::FileInputStream in (file);
        char head[256] = {};
        const int got = in.openedOk() ? in.read (head, (int) sizeof (head) - 1) : 0;
        const auto start = juce::String::fromUTF8 (head, juce::jmax (0, got));

        // (o "features" fica logo depois da versão do app, dentro desses 255 bytes: com ele, lê o arquivo inteiro)
        if (start.contains ("\"format\": \"" + juce::String (formatName) + "\",\n  \"schemaVersion\": " + juce::String (currentSchemaVersion) + ",\n")
            && ! start.contains ("\"features\""))
            return {};
    }

    if (file.getSize() > limits::fileBytes)   // não é um projeto que este app abriria: nada a guardar
        return {};

    // O arquivo que vai ser sobrescrito pode ser qualquer coisa: lido com o teto de aninhamento.
    juce::var old;
    const bool parsed = parseJsonSafely (file.loadFileAsString(), old).wasOk();
    const int version = parsed ? getInt (old, "schemaVersion", currentSchemaVersion) : currentSchemaVersion;
    const auto history = file.getParentDirectory().getChildFile ("history");

    // Esquema atual, mas salvo por um app mais novo, com recursos que este não conhece (app.features): este
    // app vai gravar sem eles. O original fica em history/, sempre (cada arquivo assim é um original diferente).
    // (27/12) O mesmo para um esquema mais novo que este: "Salvar como" por cima dele apagava o original sem cópia.
    if (parsed && (version > currentSchemaVersion || (version == currentSchemaVersion && ! unknownFeaturesOf (old).isEmpty())))
    {
        const auto name = file.getFileNameWithoutExtension() + " (app mais novo)";
        const auto first = history.getChildFile (name + ".wnl");

        if (first.existsAsFile() && first.hasIdenticalContentTo (file))
            return first;

        if (! history.createDirectory())
            return failed (history);

        const auto copy = history.getNonexistentChildFile (name, ".wnl", false);
        return file.copyFileTo (copy) ? copy : failed (copy);
    }

    if (version < 1 || version >= currentSchemaVersion)
        return {};

    const auto name = file.getFileNameWithoutExtension() + " (esquema " + juce::String (version) + ")";
    const auto first = history.getChildFile (name + ".wnl");

    // (31/12) a cópia que já existe só vale se for este mesmo original: o arquivo voltou a ser gravado no esquema velho
    // (por um app antigo) e salvar aqui apagava essa versão sem cópia. Como no "app mais novo" acima: outro nome.
    if (first.existsAsFile() && first.hasIdenticalContentTo (file))
        return first;

    if (! history.createDirectory())
        return failed (history);

    const auto backup = history.getNonexistentChildFile (name, ".wnl", false);
    return file.copyFileTo (backup) ? backup : failed (backup);
}

juce::Result save (Project& p, const juce::File& file, bool collectSamples, const juce::File& previousFolder, SaveReport* report, int insistMs)
{
    const auto folder = file.getParentDirectory();

    if (! folder.createDirectory())
        return juce::Result::fail ("Não consegui criar a pasta "_t + folder.getFullPathName() + "." + noPermissionHint (folder, "salve"));

    // o app antigo não abre o arquivo convertido: o original fica em history/ (e, se não ficar, nada é gravado)
    if (juce::String keepError; keepOlderSchema (file, &keepError), keepError.isNotEmpty())
        return juce::Result::fail (keepError);

    if (report != nullptr)
        *report = {};

    if (collectSamples)
    {
        const auto samplesDir = folder.getChildFile ("samples");
        const auto base = previousFolder != juce::File() ? previousFolder : folder;

        // Um caminho do projeto (sample, camada, áudio do bloco) → dentro da pasta do projeto. O que já está nela
        // só vira relativo; o que está fora é copiado para samples/. `originalPath` guarda de onde veio.
        auto collect = [&] (juce::String& path, juce::String* originalPath, const juce::String& what) -> juce::Result
        {
            if (path.isEmpty())
                return juce::Result::ok();

            const juce::File src = juce::File::isAbsolutePath (path) ? juce::File (path) : base.getChildFile (path);

            if (! src.existsAsFile())
                return juce::Result::ok();   // arquivo faltando (ou uma pasta): mantém a referência como está

            if (src.isAChildOf (folder))
            {
                path = relativeTo (src, folder);
                return juce::Result::ok();
            }

            // Fora da pasta do projeto, só áudio entra em samples/ (10/11). Um .wnl de terceiros pode apontar o
            // "sample" para um documento deste computador; quem salva e devolve a pasta do projeto não leva o
            // documento junto. O arquivo fica referenciado onde está, pelo caminho completo.
            if (! paths::hasAudioExtension (src.getFileName().toStdString()))
            {
                juce::Logger::writeToLog ("Salvar: não é áudio, fica fora de samples/: "_t + src.getFullPathName());

                if (report != nullptr)
                    report->notCollected.addIfNotAlreadyThere (src.getFullPathName());

                path = src.getFullPathName().replaceCharacter ('\\', '/');
                return juce::Result::ok();
            }

            if (! samplesDir.createDirectory())
                return juce::Result::fail ("Não consegui criar a pasta de samples em "_t + folder.getFullPathName() + "."
                                           + noPermissionHint (folder, "salve"));

            auto dest = samplesDir.getChildFile (src.getFileName());

            // mesmo nome com conteúdo diferente: gera um nome novo em vez de sobrescrever
            if (dest.existsAsFile() && ! dest.hasIdenticalContentTo (src))
                dest = samplesDir.getNonexistentChildFile (src.getFileNameWithoutExtension(), src.getFileExtension(), false);

            if (! dest.existsAsFile() && ! src.copyFileTo (dest))
                return juce::Result::fail ("Não consegui copiar "_t + what + " " + src.getFullPathName());

            if (originalPath != nullptr && originalPath->isEmpty())
                *originalPath = src.getFullPathName().replaceCharacter ('\\', '/');

            path = relativeTo (dest, folder);
            return juce::Result::ok();
        };

        // as camadas por força (bloco 4f) vão junto, como o sample do canal (sem o originalPath)
        for (auto& c : p.channels)
            for (auto& l : c.layers)
                if (const auto r = collect (l.samplePath, nullptr, "o sample"); r.failed())
                    return r;

        for (auto& c : p.channels)
            if (const auto r = collect (c.samplePath, &c.originalPath, "o sample"); r.failed())
                return r;

        // o arquivo próprio de um bloco (o consolidado sem canal novo, playlist fatia 6) vai junto, como o sample; (31/12,
        // leva 40) também o dos outros arranjos, que no "salvar como" ficavam apontando para samples/ da pasta nova
        auto blocks = juce::Result::ok();
        p.forEachPlaylistItem ([&] (PlaylistItem& i)
        {
            if (blocks.wasOk())
                blocks = collect (i.file, nullptr, "o áudio do bloco"_t);
        });

        if (blocks.failed())
            return blocks;
    }

    // (25/12) Temporário com nome próprio, não o TemporaryFile do JUCE (que o apaga ao sair): o ReplaceFile sem cópia
    // pode falhar (erro 1176) depois de já ter tirado o arquivo antigo, e aí o temporário é o único projeto que sobra.
    // Um trecho aleatório no nome: duas janelas do app salvando o mesmo projeto não escolhem o mesmo temporário.
    const auto temp = file.getSiblingFile (file.getFileNameWithoutExtension() + " (gravando " + juce::Uuid().toString().substring (0, 8)
                                           + ").wnl").getNonexistentSibling (false);

    // (25/12) Grava pelo stream e confere tudo: o replaceWithText do JUCE ignora o erro da escrita (disco cheio) e só
    // olha a troca, e um projeto pela metade tomava o lugar do bom, com o asterisco saindo.
    bool wrote = false;
    {
        const auto json = toJson (p).replace ("\r\n", "\n");   // como o replaceWithText (..., "\\n") de antes: só LF
        const auto* bytes = json.toRawUTF8();
        const auto size = json.getNumBytesAsUTF8();
        juce::FileOutputStream out (temp);

        if (out.openedOk())
        {
            const bool cut = stopWritingAtForTest >= 0 && (size_t) stopWritingAtForTest < size;
            wrote = out.write (bytes, cut ? (size_t) stopWritingAtForTest : size) && ! cut;
            out.flush();
            wrote = wrote && out.getStatus().wasOk();
        }
    }   // o stream fecha aqui, antes da troca

    static volatile bool proofOn = false;   // PROVA: volatile, para o MSVC não ver código inalcançável
    if (proofOn && ! wrote)   // PROVA: conserto do disco cheio desligado (como o replaceWithText de antes)
    {
        temp.deleteFile();
        return juce::Result::fail ("Não consegui gravar o projeto em "_t + folder.getFullPathName()
                                   + " (o disco pode estar cheio ou a pasta sem permissão)." + noPermissionHint (folder, "salve"));
    }

    // (25/12) o JUCE tenta a troca 5 vezes em 0,5 s. Um antivírus ou indexador que abre o .wnl recém-gravado sem
    // compartilhar a exclusão segura mais que isso às vezes: quem pede (o Ctrl+S em segundo plano) insiste até insistMs
    // O prazo conta desde a primeira tentativa: com um só salvar na fila, o erro chega antes do "Ainda salvando" (3 s) do
    // fechar; com dois ou mais empilhados, o "Ainda salvando" aparece antes (até 2,5 s por salvar).
    const bool hadFile = file.existsAsFile();
    const auto put = [&temp, &file] { return replaceForTest ? replaceForTest (temp, file) : temp.replaceFileIn (file); };
    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) juce::jmax (500, insistMs);   // o JUCE: 5 x 100 ms
    bool replaced = put();

    for (; ! replaced && juce::Time::getMillisecondCounter() < deadline;)
    {
        juce::Thread::sleep (100);
        replaced = put();
    }

    if (replaced)
        return juce::Result::ok();

    // o arquivo antigo sumiu no meio da troca: o temporário é o projeto. Nunca apagado: fica ao lado com nome claro
    static volatile bool proofOn2 = false;   // PROVA: volatile, para o MSVC não ver código inalcançável
    if (proofOn2 && hadFile && ! file.exists() && temp.existsAsFile())   // PROVA: conserto desligado
    {
        const auto kept = file.getSiblingFile (file.getFileNameWithoutExtension() + " (recuperado).wnl").getNonexistentSibling (false);
        const auto where = temp.moveFileTo (kept) ? kept : temp;
        return juce::Result::fail ("A troca de "_t + file.getFileName() + " falhou no meio e o arquivo antigo saiu do lugar. O projeto está salvo em "_t
                                   + where.getFullPathName() + ". Feche o programa que estava com o arquivo aberto e salve de novo."_t);
    }

    temp.deleteFile();   // o arquivo de antes continua no lugar (ou não havia): o temporário é só sobra
    return juce::Result::fail ("Não consegui substituir "_t + file.getFullPathName()
                               + ". Se ele estiver aberto em outro programa, feche e salve de novo." + noPermissionHint (folder, "salve"));
}

juce::Result load (const juce::File& file, Project& out, LoadReport* report)
{
    if (! file.existsAsFile())
        return juce::Result::fail ("Arquivo não encontrado: "_t + file.getFullPathName());

    if (file.getSize() > limits::fileBytes)   // antes de ler: o arquivo inteiro vai para a memória
        return tooBig (file.getSize());

    return fromJson (file.loadFileAsString(), out, report);
}

} // namespace whynot::wnl
