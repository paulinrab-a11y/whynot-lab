// Fatiador (pedidos de 21/10 à tarde, frente C): fatiar um beat ou um sample por ataque ou pela
// grade, uma tecla por fatia (da grave para a aguda, como o fatiador do FL), as fatias para o
// piano roll e o "picotar" do clipe de áudio da playlist por ataque. Dono: Sampler.
//
// As fatias são campos opcionais de um canal do sampler (Channel::slices): sem kind novo, o .wnl
// fica no esquema 4. O som sai do WhynotSampler, que toca cada fatia no tom original até a seguinte.

#include "BackgroundRerun.h"
#include "CommandRegistry.h"
#include <map>
#include <mutex>
#include "../model/PlaylistEdit.h"
#include "../record/BlockFile.h"
#include "../record/ReversedAudio.h"
#include "../engine/SampleAnalysis.h"

namespace whynot
{

namespace
{
    using params::schema;

    // Fluidez (N6, 24/12): o que a thread de fundo já decodificou, para o comando rodar de novo na tela sem decodificar.
    // shortcut: sem limite; são uns poucos KB por som. Limitar se uma sessão passar de milhares de sons.
    std::mutex knownLock;
    std::map<juce::String, SampleProfile> knownProfiles;
    std::map<juce::String, SliceResult> knownSlices;

    juce::String fileKey (const juce::File& f)
    {
        return f.getFullPathName() + "|" + juce::String (f.getSize()) + "|" + juce::String (f.getLastModificationTime().toMilliseconds());
    }

    SampleProfile profileOf (const juce::File& f)
    {
        const auto key = fileKey (f);

        {
            const std::lock_guard<std::mutex> sl (knownLock);

            if (const auto found = knownProfiles.find (key); found != knownProfiles.end())
                return found->second;
        }

        const auto profile = analyseSample (f);

        if (profile.valid)   // (revisão da #247) a leitura que falhou (arquivo preso, só na nuvem) não fica guardada
        {
            const std::lock_guard<std::mutex> sl (knownLock);
            knownProfiles[key] = profile;
        }

        return profile;
    }

    SliceResult sliceOf (const juce::File& f, SliceMode mode, audio::Sensitivity s, double division, double bpm, double projectBpm)
    {
        const auto key = fileKey (f) + "|" + juce::String ((int) mode) + "|" + juce::String ((int) s) + "|" + juce::String (division)
                         + "|" + juce::String (bpm) + "|" + juce::String (projectBpm);

        {
            const std::lock_guard<std::mutex> sl (knownLock);

            if (const auto found = knownSlices.find (key); found != knownSlices.end())
                return found->second;
        }

        auto result = sliceFile (f, mode, s, division, bpm, projectBpm);

        if (result.ok)   // (revisão da #247) a falha não fica guardada: liberado o arquivo, a próxima tentativa lê de novo
        {
            const std::lock_guard<std::mutex> sl (knownLock);
            knownSlices[key] = result;
        }

        return result;
    }

    /** background: a decodificação (`warm`, que enche o cache acima) vai para a thread de fundo e o comando volta na hora
        com pending; no fim, o mesmo comando roda de novo na tela, já sem decodificar, num passo de desfazer só dele, e o
        aviso sai com `told`. false = não há thread aqui (testes do controle): rode na hora. */
    // (revisão 2 da #289) o que só a volta do fundo diz ao comando fica aqui, fora dos argumentos: um cliente de IA
    // não consegue mandar "rerun", o lote nem a lista do kit
    bool backgroundRerun = false;

    bool rerunInBackground (CommandContext& c, const juce::String& command, const juce::var& a, const juce::String& title,
                            std::function<void (const std::function<bool()>&)> warm,
                            std::function<juce::String (const CommandResult&)> told,
                            std::function<bool()> stale = {})
    {
        if (c.app.commandRegistry() == nullptr || a.getDynamicObject() == nullptr)
            return false;

        auto again = a.clone();
        again.getDynamicObject()->removeProperty ("background");
        auto& app = c.app;

        return app.inBackground ([warm] (const std::function<bool()>& stop) { warm (stop); return juce::var(); },
                                 [&app, command, a, again, title, told, stale] (const juce::var&)
                                 {
                                     auto* registry = app.commandRegistry();

                                     // (revisão 24/12) o que a leitura usou mudou (o BPM): ler de novo no fundo, não na tela
                                     if (stale && stale())
                                     {
                                         // (revisão da #247) a releitura que falha avisa: senão a barra ficava no "Fatiando..."
                                         if (const auto reread = registry->run (command, a); ! reread.ok)
                                             app.notice (reread.error, true);

                                         return;
                                     }

                                     CommandResult result;
                                     // a volta do fundo: o que sumiu no meio não é erro de quem pediu (isBackgroundRerun)
                                     backgroundRerun = true;
                                     registry->runAsStep (-1, title, [&] { result = registry->run (command, again); return result; });
                                     backgroundRerun = false;
                                     app.notice (result.ok ? told (result) : result.error, ! result.ok);

                                     if (result.ok)
                                         app.backgroundDone (command, result.value);   // a tela seleciona o que chegou
                                 });
    }

    // (fluidez no Mac, 25/12) O kit que volta do fundo entrava inteiro numa volta da tela: os 24 canais, as fotos do
    // desfazer e o sync do projetor juntos passavam de 50 ms no Mac (147). Agora entra em lotes de 4, uma volta da tela
    // por lote (cada próximo pela fila do fundo, que espera gesto, lote e leitura de projeto e larga tudo se outro
    // projeto entrar), todos no mesmo passo de desfazer. (Revisão da #289) Um kit de cada vez: o segundo espera o
    // primeiro acabar; o primeiro lote guarda a lista já ordenada (KitLots::plan) e os outros usam ela, sem reler a
    // pasta; um Ctrl+Z entre dois lotes para o kit e descarta os kits na fila; outra ação no meio (um fader) não corta:
    // o resto vira um passo próprio. A lista e o lote ficam no KitLots (lotRunning), nunca nos argumentos do comando.
    constexpr int kitLot = 4;

    struct KitLots
    {
        AppServices& app;
        juce::var args;   // o comando sem "background"
        juce::String name;
        std::function<juce::String (const CommandResult&)> told;
        juce::Array<juce::var> channels, roles;
        juce::Array<juce::var> plan;   // { path, role } de cada som, na ordem da bateria (o primeiro lote enche)
        int next = 0, total = 0, skipped = 0, missing = 0, joinMark = -1;
        bool over = false;
    };

    std::weak_ptr<KitLots> activeKit;               // o kit entrando agora (só a thread da tela)
    std::vector<std::weak_ptr<KitLots>> kitQueue;   // os kits pedidos que ainda não acabaram (o ativo e os que esperam)
    juce::StringArray kitLotTimes;                  // "comando+passo" em ms de cada lote, para o autoteste
    KitLots* lotRunning = nullptr;                  // o lote que o channel.addKit está pondo agora (nextKitLot)

    /** Descarta os kits que ainda esperam a vez (o Ctrl+Z no kit anterior, o cancelar): " Os kits A e B não entraram." */
    juce::String dropWaitingKits (const KitLots* except)
    {
        juce::StringArray names;

        for (auto& w : kitQueue)
            if (const auto k = w.lock(); k != nullptr && k.get() != except && ! k->over)
            {
                k->over = true;
                names.add (k->name);
            }

        kitQueue.clear();

        if (names.isEmpty())
            return {};

        return names.size() == 1 ? " O kit "_t + names[0] + " na fila não entrou."_t
                                 : " Os kits "_t + names.joinIntoString (", ") + " na fila não entraram."_t;
    }

    juce::var kitResult (const KitLots& k)
    {
        auto o = new juce::DynamicObject();
        o->setProperty ("channels", k.channels);
        o->setProperty ("roles", k.roles);
        o->setProperty ("skipped", k.skipped);
        return juce::var (o);
    }

    /** O fim do kit: inteiro (why vazio) ou parado no meio (why diz por quê, e o aviso conta quantos entraram).
        `after` vai no fim do aviso (os kits da fila que não entraram). */
    void finishKit (KitLots& k, const juce::String& why, bool undone = false, const juce::String& after = {})
    {
        k.over = true;
        activeKit.reset();

        if (why.isEmpty() && k.missing == 0)
            k.app.notice (k.told (CommandResult::success (kitResult (k))) + after, false);
        else if (undone)
            k.app.notice ("Kit "_t + k.name + ": parou no Ctrl+Z; o resto não entrou."_t + after, false);
        else
            k.app.notice ("Kit "_t + k.name + ": entraram " + juce::String (k.channels.size()) + " de "
                              + juce::String (juce::jmax (k.total, k.channels.size())) + " sons ("
                              + (why.isNotEmpty() ? why : juce::String (k.missing) + " sumiram da pasta no meio"_t) + ")" + after, true);

        if (! undone && ! k.channels.isEmpty())
            k.app.backgroundDone ("channel.addKit", kitResult (k));
    }

    void nextKitLot (const std::shared_ptr<KitLots>& k)
    {
        auto* registry = k->app.commandRegistry();

        if (k->over)
            return;

        // um Ctrl+Z depois de um lote (o histórico andou e há o que refazer): o começo saiu, o resto não entra
        // (revisão 2) e os kits que esperavam também não entram: o refazer fica
        if (k->next > 0 && registry->historyMark() != k->joinMark && registry->canRedo())
            return finishKit (*k, "Ctrl+Z", true, dropWaitingKits (k.get()));

        CommandResult result;
        double commandMs = 0.0;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        lotRunning = k.get();
        registry->runAsStep (k->joinMark, "Adicionar kit"_t, [&]
        {
            const auto c0 = juce::Time::getMillisecondCounterHiRes();
            result = registry->run ("channel.addKit", k->args);
            commandMs = juce::Time::getMillisecondCounterHiRes() - c0;
            return result;
        });
        lotRunning = nullptr;
        // (Mac, 25/12) quanto cada lote custa: o comando e o passo de desfazer em volta; o autoteste mostra
        kitLotTimes.add (juce::String (commandMs, 1) + "+" + juce::String (juce::Time::getMillisecondCounterHiRes() - t0 - commandMs, 1));

        if (! result.ok)
            return finishKit (*k, result.error);

        if (k->next == 0)
        {
            k->total = (int) result.value["total"];
            k->skipped = (int) result.value["skipped"];
        }

        for (auto& v : *result.value["channels"].getArray())   k->channels.add (v);
        for (auto& v : *result.value["roles"].getArray())      k->roles.add (v);
        k->next += kitLot;

        if (k->next >= k->total)
            return finishKit (*k, {});

        k->joinMark = registry->historyMark();

        if (! k->app.inBackground ([] (const std::function<bool()>&) { return juce::var(); }, [k] (const juce::var&) { nextKitLot (k); }))
            nextKitLot (k);   // sem a fila do fundo: o resto entra agora mesmo
    }

    /** Começa a pôr o kit, ou espera (pela fila do fundo) o outro kit que está entrando acabar. Se o trabalho de fundo
        for cancelado, os lambdas somem com o KitLots e o activeKit se solta sozinho. */
    void startKitLots (const std::shared_ptr<KitLots>& k)
    {
        if (k->over)
            return;   // descartado na fila (Ctrl+Z no kit anterior, cancelar)

        if (const auto other = activeKit.lock(); other != nullptr && other != k && ! other->over)
        {
            if (k->app.inBackground ([] (const std::function<bool()>&) { juce::Thread::sleep (10); return juce::var(); },
                                     [k] (const juce::var&) { startKitLots (k); }))
                return;
        }

        activeKit = k;
        nextKitLot (k);
    }

    CommandResult pendingResult()
    {
        auto o = new juce::DynamicObject();
        o->setProperty ("pending", true);
        return CommandResult::success (juce::var (o));
    }

    audio::Sensitivity sensitivityOf (const juce::var& a)
    {
        const auto s = params::string (a, "sensitivity", "medium");
        return s == "dull" ? audio::Sensitivity::dull : s == "sharp" ? audio::Sensitivity::sharp : audio::Sensitivity::medium;
    }

    /** "1/4" (um tempo), "1/8", "1/16", "1/32", "beat" ou "bar", em tempos. */
    double divisionBeats (const juce::var& a)
    {
        const auto d = params::string (a, "division", "1/8");
        return d == "bar" ? 4.0 : d == "beat" || d == "1/4" ? 1.0 : d == "1/16" ? 0.25 : d == "1/32" ? 0.125 : 0.5;
    }

    juce::Result checkMode (const juce::var& a, SliceMode& mode)
    {
        const auto m = params::string (a, "mode", "attack");
        mode = m == "grid" ? SliceMode::grid : m == "none" ? SliceMode::none : SliceMode::attack;
        return m == "attack" || m == "grid" || m == "none" ? juce::Result::ok()
                                                           : juce::Result::fail ("Modo de fatiar desconhecido: use attack, grid ou none."_t);
    }

    /** Fatia o sample do canal e guarda as fatias nele. */
    juce::Result sliceChannel (CommandContext& c, Channel& ch, const juce::var& a, SliceResult& result)
    {
        SliceMode mode = SliceMode::attack;

        if (auto mr = checkMode (a, mode); mr.failed())
            return mr;

        if (ch.kind != "sampler" || ch.samplePath.isEmpty() || ch.instrument.isNotEmpty())
            return juce::Result::fail ("Só um canal do sampler com sample pode ser fatiado."_t);

        const double bpm = params::number (a, "bpm", 0.0);
        result = sliceOf (c.model.resolveSample (ch.samplePath), mode, sensitivityOf (a), divisionBeats (a),
                          std::isfinite (bpm) ? bpm : 0.0, c.model.get().bpm);

        if (! result.ok)
            return juce::Result::fail (result.error);

        // A fatia toca inteira e só uma vez por nota: one-shot, sem mono, sem laço.
        ch.slices = result.starts;
        ch.sliceBpm = mode == SliceMode::none ? 0.0f : (float) (std::round (result.bpm * 1000.0) / 1000.0);

        for (auto& v : ch.slices)   // as mesmas 6 casas do .wnl: salvar e reabrir dá as mesmas fatias
            v = (float) (std::round ((double) v * 1.0e6) / 1.0e6);

        const double key = params::number (a, "key", ch.sliceKey);
        ch.sliceKey = juce::jlimit (0, 128 - juce::jmax (1, (int) ch.slices.size()), std::isfinite (key) ? juce::roundToInt (key) : 60);

        if (! ch.slices.empty())
        {
            ch.oneShot = true;
            ch.mono = false;
            ch.loop = false;

            // A fatia começa num cruzamento de zero: sem a rampa de 1 ms de fábrica, o ataque da
            // batida sai inteiro (um chimbal de 15 ms perdia o estalo). Um ataque mexido fica.
            if (ch.attackMs == Channel {}.attackMs)
                ch.attackMs = 0.0f;
        }

        return juce::Result::ok();
    }

    /** Uma nota por fatia no padrão, no tempo em que ela soa no beat (no andamento dele). */
    juce::Result dumpToPianoRoll (Project& p, const Channel& ch, Pattern& pat, double seconds)
    {
        if (ch.slices.empty())
            return juce::Result::fail ("O canal não tem fatias."_t);

        const double bpm = ch.sliceBpm > 0.0f ? (double) ch.sliceBpm : p.bpm;
        const double beatTicks = seconds * bpm / 60.0 * ticksPerBeat;   // o sample inteiro, em ticks do beat
        auto& notes = pat.notes[ch.id];
        notes.clear();

        for (size_t i = 0; i < ch.slices.size(); ++i)
        {
            const double from = ch.slices[i];
            const double to = i + 1 < ch.slices.size() ? ch.slices[i + 1] : 1.0;
            Note n;
            n.id = (int) i + 1;
            n.start = juce::roundToInt (from * beatTicks);
            n.length = juce::jmax (1, juce::roundToInt (to * beatTicks) - n.start);
            n.key = ch.sliceKey + (int) i;
            n.velocity = 100;
            notes.push_back (n);
        }

        // O padrão cresce, de compasso em compasso, até caber o beat (até 256 passos).
        const int stepsNeeded = juce::roundToInt (std::ceil (beatTicks / ticksPerStep - 1.0e-6));

        if (stepsNeeded > pat.lengthSteps)
            pat.lengthSteps = juce::jmin (256, ((stepsNeeded + 15) / 16) * 16);

        return juce::Result::ok();
    }

    juce::var sliceInfo (const Channel& ch, const SliceResult& r)
    {
        auto o = new juce::DynamicObject();
        o->setProperty ("channel", ch.id);
        o->setProperty ("slices", (int) ch.slices.size());
        o->setProperty ("firstKey", ch.sliceKey);
        o->setProperty ("lastKey", ch.sliceKey + juce::jmax (0, (int) ch.slices.size() - 1));
        o->setProperty ("bpm", std::round (r.bpm * 100.0) / 100.0);
        o->setProperty ("seconds", std::round (r.seconds * 1000.0) / 1000.0);
        o->setProperty ("truncated", r.truncated);
        return juce::var (o);
    }

    void insertBeforeMaster (Project& p, MixerTrack t)
    {
        auto it = std::find_if (p.mixer.begin(), p.mixer.end(), [] (const MixerTrack& m) { return m.isMaster(); });
        p.mixer.insert (it, std::move (t));
    }

    Pattern* targetPattern (Project& p, const juce::var& a)
    {
        const auto id = params::string (a, "pattern");
        return id.isEmpty() ? p.currentPatternPtr() : p.findPattern (id);
    }

    /** A ordem dos papéis num kit: a bateria primeiro, como o produtor monta o rack. */
    int roleOrder (SampleRole r)
    {
        switch (r)
        {
            case SampleRole::kick:    return 0;
            case SampleRole::snare:   return 1;
            case SampleRole::clap:    return 2;
            case SampleRole::hat:     return 3;
            case SampleRole::openHat: return 4;
            case SampleRole::perc:    return 5;
            case SampleRole::cymbal:  return 6;
            case SampleRole::bass:    return 7;
            case SampleRole::fx:      return 8;
            case SampleRole::vocal:   return 9;
            case SampleRole::loop:    return 10;
            case SampleRole::unknown: break;
        }

        return 11;
    }

    /** O papel pelo nome do arquivo e das pastas dele até o kit (a pasta do kit não conta:
        "Trap 808 Kit" não faz de todo som um 808). */
    SampleRole roleInKit (const juce::File& file, const juce::File& kit)
    {
        if (const auto role = roleFromName (file.getFileNameWithoutExtension()); role != SampleRole::unknown)
            return role;

        for (auto folder = file.getParentDirectory(); folder.isAChildOf (kit); folder = folder.getParentDirectory())
            if (const auto role = roleFromName (folder.getFileName()); role != SampleRole::unknown)
                return role;

        return SampleRole::unknown;
    }

    // Os sons de uma pasta de kit (nas subpastas também), sem os ocultos.
    juce::Array<juce::File> kitFiles (const juce::File& kit)
    {
        auto files = kit.findChildFiles (juce::File::findFiles, true, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3", juce::File::FollowSymlinks::no);
        files.removeIf ([] (const juce::File& f) { return f.isHidden() || f.getFileName().startsWithChar ('.'); });
        return files;
    }

    /** A nota só importa onde ela é tocada (808, melodia, voz): a bateria fica em C4, como no FL. */
    bool pitchedRole (SampleRole r)
    {
        return r == SampleRole::bass || r == SampleRole::unknown || r == SampleRole::vocal || r == SampleRole::fx || r == SampleRole::loop;
    }

    // Os campos de fatiar, iguais no channel.slice e no channel.addSlicer.
    #define WHYNOT_SLICE_FIELDS \
        { "mode", "string", false, "attack (padrão: pelas batidas), grid (fatias iguais) ou none (tira as fatias)"_t }, \
        { "sensitivity", "string", false, "Por ataque: dull (só as batidas fortes), medium (padrão) ou sharp (até as fracas)"_t }, \
        { "division", "string", false, "Pela grade: 1/4, 1/8 (padrão), 1/16, 1/32, beat ou bar"_t }, \
        { "bpm", "number", false, "Andamento do beat; ausente = o do nome do arquivo, o do tamanho ou o do projeto"_t }, \
        { "key", "integer", false, "Tecla da primeira fatia (padrão 60, C4)"_t }
}

SampleProfile cachedSampleProfile (const juce::File& f)   { return profileOf (f); }
bool isBackgroundRerun()                                   { return backgroundRerun; }
juce::String takeKitLotTimes()                             { const auto s = kitLotTimes.joinIntoString (", "); kitLotTimes.clear(); return s; }

bool stopKitInLots()
{
    // o audio.cancelBackground: o kit que estava entrando em lotes para aqui e diz quantos sons entraram
    // (revisão 2) e os kits que esperavam a vez saem no mesmo aviso
    if (const auto k = activeKit.lock(); k != nullptr && ! k->over)
    {
        finishKit (*k, "cancelado"_t, false, dropWaitingKits (k.get()));
        return true;
    }

    // nenhum entrando ainda (todos lendo a pasta): o aviso diz quais não vão entrar
    for (auto& w : kitQueue)
        if (const auto k = w.lock(); k != nullptr && ! k->over)
        {
            auto& app = k->app;
            app.notice ("Trabalho de fundo cancelado."_t + dropWaitingKits (nullptr), false);
            return true;
        }

    return false;
}

CommandResult backgroundPendingResult()                    { return pendingResult(); }

bool rerunCommandInBackground (CommandContext& c, const juce::String& command, const juce::var& args, const juce::String& title,
                               std::function<void (const std::function<bool()>&)> warm,
                               std::function<juce::String (const CommandResult&)> told,
                               std::function<bool()> stale)
{
    return rerunInBackground (c, command, args, title, std::move (warm), std::move (told), std::move (stale));
}

void registerSliceCommands (CommandRegistry& r)
{
    r.add ({ "channel.slice", "Fatiar o sample",
             schema ({ { "channel", "string", true, "Id do canal (sampler)" },
                       WHYNOT_SLICE_FIELDS,
                       { "toPianoRoll", "boolean", false, "Também põe uma nota por fatia no piano roll (padrão false)"_t },
                       { "pattern", "string", false, "Padrão das notas; padrão = atual"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 auto* ch = p.findChannel (params::string (a, "channel"));

                 if (ch == nullptr)
                     return CommandResult::fail ("Canal não encontrado."_t);

                 SliceResult result;

                 if (auto sr = sliceChannel (c, *ch, a, result); sr.failed())
                     return CommandResult::fail (sr.getErrorMessage());

                 if (params::boolean (a, "toPianoRoll", false) && ! ch->slices.empty())
                 {
                     auto* pat = targetPattern (p, a);

                     if (pat == nullptr)
                         return CommandResult::fail ("Padrão não encontrado."_t);

                     if (auto dr = dumpToPianoRoll (p, *ch, *pat, result.seconds); dr.failed())
                         return CommandResult::fail (dr.getErrorMessage());
                 }

                 return CommandResult::success (sliceInfo (*ch, result));
             } });

    r.add ({ "channel.slicesToPianoRoll", "Fatias para o piano roll",
             schema ({ { "channel", "string", true, "Id do canal fatiado" },
                       { "pattern", "string", false, "Padrão; padrão = atual"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 auto* ch = p.findChannel (params::string (a, "channel"));
                 auto* pat = targetPattern (p, a);

                 if (ch == nullptr || pat == nullptr)
                     return CommandResult::fail ("Canal ou padrão não encontrado."_t);

                 // O tamanho do sample vem do arquivo (o .wnl não guarda): uma leitura rápida do cabeçalho.
                 const auto file = c.model.resolveSample (ch->samplePath);
                 juce::AudioFormatManager formats;
                 formats.registerBasicFormats();
                 std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

                 if (reader == nullptr || reader->sampleRate <= 0.0)
                     return CommandResult::fail ("Não deu para ler o sample do canal."_t);

                 const double seconds = (double) (reader->lengthInSamples - juce::jmax (0, mp3PrimingFrames (file))) / reader->sampleRate;   // o que toca

                 if (auto dr = dumpToPianoRoll (p, *ch, *pat, seconds); dr.failed())
                     return CommandResult::fail (dr.getErrorMessage());

                 auto o = new juce::DynamicObject();
                 o->setProperty ("notes", (int) ch->slices.size());
                 o->setProperty ("steps", pat->lengthSteps);
                 return CommandResult::success (juce::var (o));
             } });

    r.add ({ "channel.addSlicer", "Fatiar um beat",
             schema ({ { "path", "string", true, "Arquivo de áudio do beat ou do sample (WAV, AIFF, FLAC, OGG, MP3)"_t },
                       { "name", "string", false, "Nome do canal; padrão = nome do arquivo"_t },
                       WHYNOT_SLICE_FIELDS,
                       { "toPianoRoll", "boolean", false, "Põe uma nota por fatia no piano roll do padrão atual (padrão true)"_t },
                       { "pattern", "string", false, "Id do padrão que recebe as notas (padrão = o atual)"_t },
                       { "background", "boolean", false, "true = a leitura do beat roda numa thread e o comando volta na hora (pending); o canal "
                                                         "entra quando ela acaba, num passo de desfazer. O audio.cancelBackground cancela"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 const juce::File file (params::string (a, "path"));

                 if (! file.existsAsFile())
                     return CommandResult::fail ("Arquivo não encontrado: "_t + file.getFullPathName());

                 // Fluidez (N6, 24/12): fatiar lê até 60 s do beat. Em segundo plano a tela não para; no fim, o mesmo comando
                 // roda de novo, já com as fatias guardadas.
                 if (params::boolean (a, "background", false))
                 {
                     SliceMode mode = SliceMode::attack;

                     if (auto mr = checkMode (a, mode); mr.failed())
                         return CommandResult::fail (mr.getErrorMessage());

                     const double bpm = params::number (a, "bpm", 0.0), division = divisionBeats (a), projectBpm = c.model.get().bpm;
                     const auto sensitivity = sensitivityOf (a);
                     const auto name = file.getFileNameWithoutExtension();

                     // (revisão 24/12) as notas vão para o padrão de quando a pessoa pediu, não para o atual no fim da leitura
                     auto request = a.clone();

                     if (! request.hasProperty ("pattern"))
                         request.getDynamicObject()->setProperty ("pattern", c.model.get().currentPattern);

                     auto& model = c.model;

                     if (rerunInBackground (c, "channel.addSlicer", request, "Fatiar um beat"_t,
                                            [file, mode, sensitivity, division, bpm, projectBpm] (const std::function<bool()>&)
                                            { sliceOf (file, mode, sensitivity, division, std::isfinite (bpm) ? bpm : 0.0, projectBpm); },
                                            [name] (const CommandResult& r)
                                            {
                                                // (revisão da #247) o padrão pedido sumiu durante a leitura: o canal entra sem notas
                                                return name + ": "_t + juce::String ((int) r.value["slices"]) + " fatias no channel rack"_t
                                                       + ((bool) r.value["notes"] ? ", com as notas no piano roll"_t
                                                                                  : ", sem notas (o padrão do pedido não existe mais)"_t);
                                            },
                                            [&model, projectBpm] { return std::abs (model.get().bpm - projectBpm) > 1.0e-9; }))
                         return pendingResult();
                 }

                 auto& p = c.model.data();
                 const bool wantNotes = params::boolean (a, "toPianoRoll", true);
                 auto* target = a.hasProperty ("pattern") ? p.findPattern (params::string (a, "pattern")) : p.currentPatternPtr();

                 // (revisão da #247) quem pede um padrão que não existe recebe a falha; a volta do fundo (rerun) entra sem notas
                 if (wantNotes && target == nullptr && a.hasProperty ("pattern") && ! isBackgroundRerun())
                     return CommandResult::fail ("O padrão "_t + params::string (a, "pattern") + " não existe."_t);

                 Channel ch;
                 ch.id = makeId ("ch");
                 ch.name = params::string (a, "name", file.getFileNameWithoutExtension()).trim();
                 ch.colour = channelColourForIndex ((int) p.channels.size());
                 ch.samplePath = file.getFullPathName().replaceCharacter ('\\', '/');

                 SliceResult result;

                 if (auto sr = sliceChannel (c, ch, a, result); sr.failed())
                     return CommandResult::fail (sr.getErrorMessage());

                 MixerTrack mx;
                 mx.id = makeId ("mx");
                 mx.name = ch.name;
                 mx.colour = ch.colour;
                 mx.autoFor = ch.id;
                 mx.volumeDb = -6.0f;   // o mesmo headroom de um canal novo
                 ch.output = mx.id;

                 p.channels.push_back (ch);
                 insertBeforeMaster (p, mx);

                 const bool notes = wantNotes && ! ch.slices.empty() && target != nullptr
                                    && dumpToPianoRoll (p, p.channels.back(), *target, result.seconds).wasOk();

                 auto info = sliceInfo (p.channels.back(), result);
                 info.getDynamicObject()->setProperty ("mixerTrack", mx.id);
                 info.getDynamicObject()->setProperty ("notes", notes);
                 return CommandResult::success (info);
             } });

    // Uma pasta de kit inteira no channel rack: um canal por som, na ordem da bateria, cada um com
    // o papel adivinhado (o 808 mono e com glide, os chimbais no mesmo grupo de corte).
    r.add ({ "channel.addKit", "Adicionar kit",
             schema ({ { "folder", "string", true, "Pasta do kit: um canal por som (WAV, AIFF, FLAC, OGG, MP3), nas subpastas também"_t },
                       { "max", "integer", false, "Quantos sons no máximo (padrão 64, até 128)"_t },
                       { "background", "boolean", false, "true = a leitura dos sons roda numa thread e o comando volta na hora (pending); os "
                                                         "canais entram quando ela acaba, num passo de desfazer. O audio.cancelBackground cancela"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 const juce::File kit (params::string (a, "folder"));
                 // a lista do primeiro lote (os lotes de fundo): a pasta não é relida. Nunca dos argumentos (revisão 2 da #289)
                 const auto* plan = lotRunning != nullptr && ! lotRunning->plan.isEmpty() ? &lotRunning->plan : nullptr;

                 if (! kit.isDirectory() && plan == nullptr)
                     return CommandResult::fail ("Pasta não encontrada: "_t + kit.getFullPathName());

                 const double maxValue = params::number (a, "max", 64.0);
                 const int max = std::isfinite (maxValue) ? juce::jlimit (1, 128, (int) maxValue) : 64;

                 // Fluidez (N6, 24/12): ler os sons sem nome que diga e os com nota travava a tela. Em segundo plano, a
                 // thread lê e guarda; no fim, o mesmo comando roda de novo sem decodificar.
                 // A pasta é listada uma vez na tela (o primeiro lote); os outros lotes usam a lista dele ("plan").
                 if (params::boolean (a, "background", false))
                 {
                     const auto name = kit.getFileName();

                     std::function<juce::String (const CommandResult&)> told = [name, max] (const CommandResult& r)
                                            {
                                                int bass = 0, hats = 0;

                                                if (auto* list = r.value["roles"].getArray())
                                                    for (auto& role : *list)
                                                        bass += role.toString() == "808" ? 1 : 0, hats += role.toString() == "hat" || role.toString() == "openHat" ? 1 : 0;

                                                return "Kit "_t + name + ": " + juce::String (r.value["channels"].size()) + " canais"
                                                       + (bass > 0 ? ", " + juce::String (bass) + " 808 mono com glide"_t : juce::String())
                                                       + (hats > 0 ? ", chimbais no grupo de corte 1"_t : juce::String())
                                                       + ((int) r.value["skipped"] > 0 ? " (" + juce::String ((int) r.value["skipped"]) + " sons ficaram de fora: o limite é "_t
                                                                                            + juce::String (max) + ")" : juce::String());
                                            };
                     auto again = a.clone();
                     again.getDynamicObject()->removeProperty ("background");
                     auto& app = c.app;

                     // a thread lê os sons com nota (o resto só pelo nome); a tela põe os canais em lotes (nextKitLot)
                     auto warm = [kit] (const std::function<bool()>& stop)
                     {
                         for (auto& f : kitFiles (kit))
                         {
                             if (stop && stop())
                                 break;

                             if (pitchedRole (roleInKit (f, kit)))
                                 profileOf (f);
                         }

                         return juce::var();
                     };

                     auto kitLots = std::make_shared<KitLots> (KitLots { app, again, name, told });

                     if (app.commandRegistry() != nullptr
                         && app.inBackground (warm, [kitLots] (const juce::var&) { startKitLots (kitLots); }))
                     {
                         kitQueue.erase (std::remove_if (kitQueue.begin(), kitQueue.end(), [] (auto& w) { auto k = w.lock(); return k == nullptr || k->over; }),
                                         kitQueue.end());
                         kitQueue.push_back (kitLots);
                         return pendingResult();
                     }
                 }

                 struct Sound
                 {
                     juce::File file;
                     SampleRole role = SampleRole::unknown;
                     SampleProfile profile;
                     bool analysed = false;
                 };

                 std::vector<Sound> sounds;
                 int skipped = 0;

                 if (plan != nullptr)
                 {
                     for (auto& item : *plan)
                         sounds.push_back ({ juce::File (item["path"].toString()),
                                             (SampleRole) juce::jlimit ((int) SampleRole::unknown, (int) SampleRole::loop, (int) item["role"]), {}, false });
                 }
                 else
                 {
                     for (auto& f : kitFiles (kit))
                     {
                         // O nome decide rápido; só o som sem nome que diga passa pela análise (o 808 sem "808").
                         Sound s { f, roleInKit (f, kit), {}, false };

                         if (s.role == SampleRole::unknown)
                         {
                             s.profile = profileOf (f);
                             s.analysed = true;
                             s.role = soundsLikeBass (s.profile) ? SampleRole::bass : SampleRole::unknown;
                         }

                         sounds.push_back (std::move (s));
                     }

                     std::stable_sort (sounds.begin(), sounds.end(), [] (const Sound& x, const Sound& y)
                     {
                         if (roleOrder (x.role) != roleOrder (y.role))
                             return roleOrder (x.role) < roleOrder (y.role);

                         return x.file.getFullPathName().compareNatural (y.file.getFullPathName()) < 0;
                     });

                     skipped = juce::jmax (0, (int) sounds.size() - max);

                     if ((int) sounds.size() > max)
                         sounds.resize ((size_t) max);
                 }

                 if (sounds.empty())
                     return CommandResult::fail ("A pasta não tem sons (WAV, AIFF, FLAC, OGG ou MP3)."_t);

                 auto has = [&sounds] (SampleRole r) { return std::any_of (sounds.begin(), sounds.end(), [r] (const Sound& s) { return s.role == r; }); };
                 const bool hats = has (SampleRole::hat) && has (SampleRole::openHat);

                 auto& p = c.model.data();
                 juce::Array<juce::var> channels, roles;

                 // (fluidez no Mac) a volta do fundo põe o kit em lotes: só os sons [lotFrom, lotFrom + lotCount) da lista inteira
                 const int total = (int) sounds.size();
                 const int lotFrom = lotRunning != nullptr ? juce::jlimit (0, total, lotRunning->next) : 0;
                 const int lotEnd = lotRunning != nullptr ? juce::jmin (total, lotFrom + kitLot) : total;

                 for (auto& s : std::vector<Sound> (sounds.begin() + lotFrom, sounds.begin() + lotEnd))
                 {
                     if (plan != nullptr && ! s.file.existsAsFile())
                     {
                         ++lotRunning->missing;   // (revisão da #289) o som sumiu da pasta entre dois lotes: o aviso conta
                         continue;
                     }

                     Channel ch;
                     ch.id = makeId ("ch");
                     ch.name = s.file.getFileNameWithoutExtension();
                     ch.colour = channelColourForIndex ((int) p.channels.size());
                     ch.samplePath = s.file.getFullPathName().replaceCharacter ('\\', '/');

                     if (pitchedRole (s.role))
                     {
                         if (! s.analysed)
                             s.profile = profileOf (s.file);

                         if (rootIsReliable (s.profile.pitch))
                         {
                             ch.rootKey = s.profile.pitch.key;
                             ch.rootCents = (float) s.profile.pitch.cents;
                         }
                     }

                     ch.mono = s.role == SampleRole::bass;
                     ch.oneShot = s.role != SampleRole::bass;
                     ch.cutItself = s.role == SampleRole::openHat;
                     ch.attackMs = isDrumRole (s.role) ? 0.0f : ch.attackMs;   // o clique do kick é o ataque dele
                     ch.chokeGroup = hats && (s.role == SampleRole::hat || s.role == SampleRole::openHat) ? 1 : 0;

                     MixerTrack mx;
                     mx.id = makeId ("mx");
                     mx.name = ch.name;
                     mx.colour = ch.colour;
                     mx.autoFor = ch.id;
                     mx.volumeDb = -6.0f;
                     ch.output = mx.id;

                     p.channels.push_back (ch);
                     insertBeforeMaster (p, mx);
                     channels.add (ch.id);
                     roles.add (juce::String (roleId (s.role)));
                 }

                 auto o = new juce::DynamicObject();
                 o->setProperty ("channels", channels);
                 o->setProperty ("roles", roles);
                 o->setProperty ("skipped", skipped);
                 o->setProperty ("total", total);

                 if (lotRunning != nullptr && plan == nullptr)   // o primeiro lote guarda a lista para os outros
                     for (auto& s : sounds)
                     {
                         auto item = new juce::DynamicObject();
                         item->setProperty ("path", s.file.getFullPathName());
                         item->setProperty ("role", (int) s.role);
                         lotRunning->plan.add (juce::var (item));
                     }

                 return CommandResult::success (juce::var (o));
             } });

    // O "picotar" do clipe de áudio: o bloco vira um bloco por batida, cada um começando no ataque,
    // como o corte da ferramenta Cortar (o da direita continua de onde o anterior parou).
    r.add ({ "playlist.chopItem", "Picotar o clipe",
             schema ({ { "item", "string", true, "Id do bloco de áudio" },
                       { "mode", "string", false, "attack (padrão: nas batidas), beat (a cada tempo) ou bar (a cada compasso)"_t },
                       { "sensitivity", "string", false, "Por ataque: dull, medium (padrão) ou sharp"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 const auto itemId = params::string (a, "item");
                 const auto* item = p.findItem (itemId);

                 if (item == nullptr)
                     return CommandResult::fail ("Bloco da playlist não encontrado."_t);

                 if (item->kind != "audio")
                     return CommandResult::fail ("Só um clipe de áudio pode ser picotado."_t);

                 const auto mode = params::string (a, "mode", "attack");
                 std::vector<int> cuts;   // ticks da playlist

                 if (mode == "attack")
                 {
                     const auto* ch = p.findChannel (item->ref);

                     if (ch == nullptr)
                         return CommandResult::fail ("Canal do clipe não encontrado."_t);

                     // (21/12, leva 45) pelo mapa de andamento, como o motor toca: com a curva em 60 e o projeto em 120, o
                     // ataque no segundo 1 do arquivo caía no tick de 2 s, e a segunda metade do bloco nem era procurada
                     const auto map = automation::tempoMap (p);
                     const double clipSeconds = automation::itemSeconds (p, *item);
                     const double from = item->offsetSeconds, to = from + item->fileSeconds (clipSeconds);
                     const double startSeconds = automation::songSeconds (map, p.bpm, item->start);

                     for (double at : onsetsIn (blockfile::playedOf (c.model, *ch, *item), from, to, sensitivityOf (a)))
                         cuts.push_back (juce::roundToInt (automation::songTick (map, p.bpm, startSeconds + (at - from) * item->stretch)));
                 }
                 else if (mode == "beat" || mode == "bar")
                 {
                     const int grid = mode == "bar" ? ticksPerBar4 : ticksPerBeat;

                     for (int at = (item->start / grid + 1) * grid; at < item->end(); at += grid)
                         cuts.push_back (at);
                 }
                 else
                 {
                     return CommandResult::fail ("Modo desconhecido: use attack, beat ou bar."_t);
                 }

                 // Cortes dentro do bloco e com pelo menos meio passo entre eles.
                 juce::Array<juce::var> ids { juce::var (itemId) };
                 auto currentId = itemId;
                 int previous = item->start;

                 for (int at : cuts)
                 {
                     auto* cur = p.findItem (currentId);

                     if (cur == nullptr || at - previous < ticksPerStep / 2 || at >= cur->end() - ticksPerStep / 2)
                         continue;

                     auto right = playlistedit::splitAt (p, *cur, at);   // os fades ficam nas pontas de fora
                     right.id = makeId ("it");
                     p.playlistItems.push_back (right);   // cur pode mudar de endereço daqui em diante
                     currentId = right.id;
                     ids.add (right.id);
                     previous = at;
                 }

                 auto o = new juce::DynamicObject();
                 o->setProperty ("items", ids);
                 return CommandResult::success (juce::var (o));
             } });

    // Quantizar áudio (10/12, pesquisa da comunidade item 11): picota nos ataques e puxa cada pedaço para a linha
    // mais perto da grade; o pedaço de antes vai até o seguinte, mas nunca além do trecho dele no arquivo (senão
    // tocaria de novo o ataque seguinte): sobra um silêncio curto. O primeiro pedaço não sai do lugar.
    r.add ({ "audio.quantize", "Quantizar o áudio"_t,
             schema ({ { "item", "string", true, "Id do bloco de áudio"_t },
                       { "grid", "string", false, "1/4, 1/8, 1/16 (padrão) ou 1/32"_t },
                       { "strength", "number", false, "0 a 100 (padrão 100): quanto do caminho até a grade cada ataque anda"_t },
                       { "sensitivity", "string", false, "Ataques: dull, medium (padrão) ou sharp"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 const auto itemId = params::string (a, "item");
                 const auto* item = p.findItem (itemId);

                 if (item == nullptr || item->kind != "audio")
                     return CommandResult::fail ("Bloco de áudio não encontrado."_t);

                 if (item->locked)
                     return CommandResult::fail ("O bloco está travado."_t);

                 const auto gridName = params::string (a, "grid", "1/16");
                 const int grid = gridName == "1/4" ? ticksPerBeat : gridName == "1/8" ? ticksPerBeat / 2
                                : gridName == "1/16" ? ticksPerStep : gridName == "1/32" ? ticksPerStep / 2 : 0;

                 if (grid <= 0)
                     return CommandResult::fail ("Grade desconhecida: use 1/4, 1/8, 1/16 ou 1/32."_t);

                 const double strength = juce::jlimit (0.0, 100.0, params::number (a, "strength", 100.0)) / 100.0;
                 const auto* ch = p.findChannel (item->ref);

                 if (ch == nullptr)
                     return CommandResult::fail ("Canal do clipe não encontrado."_t);

                 const auto map = automation::tempoMap (p);   // (21/12, leva 45) pelo mapa de andamento, como acima
                 const double clipSeconds = automation::itemSeconds (p, *item);
                 const double from = item->offsetSeconds, to = from + item->fileSeconds (clipSeconds);
                 const double startSeconds = automation::songSeconds (map, p.bpm, item->start);
                 std::vector<int> cuts;

                 for (double at : onsetsIn (blockfile::playedOf (c.model, *ch, *item), from, to, sensitivityOf (a)))
                     cuts.push_back (juce::roundToInt (automation::songTick (map, p.bpm, startSeconds + (at - from) * item->stretch)));

                 // picota (como o playlist.chopItem), guardando os pedaços em ordem
                 std::vector<juce::String> pieces { itemId };
                 int previous = item->start;

                 for (int at : cuts)
                 {
                     auto* cur = p.findItem (pieces.back());

                     if (cur == nullptr || at - previous < ticksPerStep / 2 || at >= cur->end() - ticksPerStep / 2)
                         continue;

                     auto right = playlistedit::splitAt (p, *cur, at);
                     right.id = makeId ("it");
                     p.playlistItems.push_back (right);
                     pieces.push_back (right.id);
                     previous = at;
                 }

                 // puxa cada ataque para a grade; o pedaço de antes acompanha. Um ataque não passa o vizinho
                 // (sobra pelo menos meio passo de cada lado) e o último pedaço termina onde terminava.
                 const int end = p.findItem (pieces.back())->end();
                 std::vector<int> fullLength;   // o trecho de cada pedaço no arquivo, em ticks: o teto do comprimento

                 for (auto& id : pieces)
                     fullLength.push_back (p.findItem (id)->length);

                 int moved = 0;

                 for (size_t k = 1; k < pieces.size(); ++k)
                 {
                     auto* cur = p.findItem (pieces[k]);
                     auto* before = p.findItem (pieces[k - 1]);
                     const int target = juce::roundToInt (cur->start / (double) grid) * grid;
                     int dest = cur->start + juce::roundToInt ((target - cur->start) * strength);
                     const int next = k + 1 < pieces.size() ? p.findItem (pieces[k + 1])->start : end;
                     dest = juce::jlimit (before->start + ticksPerStep / 2, next - ticksPerStep / 2, dest);

                     if (dest != cur->start)
                         ++moved;

                     cur->length = juce::jmin (fullLength[k], (k + 1 < pieces.size() ? next : end) - dest);
                     cur->start = dest;
                     before->length = juce::jmin (fullLength[k - 1], dest - before->start);
                     before->fadeOut = 0.004;   // sem clique no corte (4 ms antes do ataque seguinte)
                 }

                 juce::Array<juce::var> ids;

                 for (auto& id : pieces)
                     ids.add (id);

                 auto o = new juce::DynamicObject();
                 o->setProperty ("items", ids);
                 o->setProperty ("moved", moved);
                 return CommandResult::success (juce::var (o));
             } });
}

#undef WHYNOT_SLICE_FIELDS

} // namespace whynot
