#include "CommandRegistry.h"
#include "BackgroundRerun.h"
#include "../model/WnlFormat.h"
#include "../model/StepTools.h"
#include "../engine/SampleAnalysis.h"
#include "../ui/NoteNames.h"

namespace whynot
{

namespace
{
    /** ". Nota do sample: Fá#1 +12 cents" do resultado de um comando que achou a nota (rootDetected), ou vazio. */
    juce::String sampleNoteText (const juce::var& v)
    {
        if (! (bool) v["rootDetected"])
            return {};

        const int cents = juce::roundToInt ((double) v["rootCents"]);
        return ". Nota do sample: "_t + noteNamePt ((int) v["rootKey"])
               + (cents != 0 ? (cents > 0 ? " +" : " ") + juce::String (cents) + " cents" : juce::String());
    }

    using params::schema;

    // Resolve o padrão alvo: o informado, ou o atual.
    Pattern* targetPattern (Project& p, const juce::var& args)
    {
        const auto id = params::string (args, "pattern");
        return id.isEmpty() ? p.currentPatternPtr() : p.findPattern (id);
    }

    int clampRoll (int roll)
    {
        int best = 1;

        for (int allowed : { 1, 2, 3, 4, 6, 8 })
            if (roll >= allowed)
                best = allowed;

        return best;
    }

    /** true se rotear `from` para `to` criaria um laço (to já chega em from, por saída,
        envio ou sidechain). */
    bool wouldLoop (const Project& p, const juce::String& from, const juce::String& to)
    {
        return to == from || p.reaches (to, from);
    }

    juce::var object (std::initializer_list<std::pair<const char*, juce::var>> kv)
    {
        auto o = new juce::DynamicObject();

        for (auto& [k, v] : kv)
            o->setProperty (k, v);

        return juce::var (o);
    }

    juce::var idResult (const char* key, const juce::String& id)
    {
        auto o = new juce::DynamicObject();
        o->setProperty (key, id);
        return juce::var (o);
    }

    void insertBeforeMaster (Project& p, MixerTrack t)
    {
        auto it = std::find_if (p.mixer.begin(), p.mixer.end(), [] (const MixerTrack& m) { return m.isMaster(); });
        p.mixer.insert (it, std::move (t));
    }
}

void registerCoreCommands (CommandRegistry& r)
{
    //==========================================================================
    // Transporte
    r.add ({ "transport.play", "Tocar", schema ({}), false,
             [] (CommandContext& c, const juce::var&) { c.app.play(); return CommandResult::success(); } });

    r.add ({ "transport.stop", "Parar", schema ({}), false,
             [] (CommandContext& c, const juce::var&) { c.app.stop(); return CommandResult::success(); } });

    r.add ({ "transport.togglePlay", "Tocar ou parar", schema ({}), false,
             [] (CommandContext& c, const juce::var&)
             {
                 if (c.app.isPlaying()) c.app.stop(); else c.app.play();
                 return CommandResult::success();
             } });

    r.add ({ "transport.togglePause", "Tocar ou pausar", schema ({}), false,
             [] (CommandContext& c, const juce::var&) { c.app.togglePause(); return CommandResult::success(); } });

    r.add ({ "transport.setBpm", "Mudar BPM",
             schema ({ { "bpm", "number", true, "Andamento entre 20 e 999" } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 const double bpm = params::number (a, "bpm", 0.0);

                 if (bpm < 20.0 || bpm > 999.0)
                     return CommandResult::fail ("BPM precisa estar entre 20 e 999.");

                 c.model.data().bpm = bpm;
                 return CommandResult::success();
             } });

    r.add ({ "transport.setTimeSignature", "Mudar compasso",
             schema ({ { "numerator", "integer", true, "Tempos por compasso (1 a 32)" },
                       { "denominator", "integer", true, "Figura do tempo: 2, 4, 8 ou 16" } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 const int num = (int) params::number (a, "numerator", 0);
                 const int den = (int) params::number (a, "denominator", 0);

                 if (num < 1 || num > 32 || (den != 2 && den != 4 && den != 8 && den != 16))
                     return CommandResult::fail ("Compasso inválido. Use numerador de 1 a 32 e denominador 2, 4, 8 ou 16."_t);

                 c.model.data().timeSigNum = num;
                 c.model.data().timeSigDen = den;
                 return CommandResult::success();
             } });

    r.add ({ "transport.setMetronome", "Metrônomo"_t,
             schema ({ { "on", "boolean", true, "Liga ou desliga o metrônomo"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 c.model.data().metronome = params::boolean (a, "on", ! c.model.get().metronome);
                 return CommandResult::success();
             } });

    r.add ({ "transport.setLoop", "Loop",
             schema ({ { "on", "boolean", true, "Liga ou desliga o loop do padrão"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 c.model.data().loop = params::boolean (a, "on", ! c.model.get().loop);
                 return CommandResult::success();
             } });

    //==========================================================================
    // Projeto e arquivos
    r.add ({ "project.new", "Novo projeto", schema ({}), false,
             [] (CommandContext& c, const juce::var&)
             {
                 auto res = c.app.newProject();
                 return res.wasOk() ? CommandResult::success() : CommandResult::fail (res.getErrorMessage());
             } });

    r.add ({ "project.open", "Abrir projeto",
             schema ({ { "path", "string", true, "Caminho do arquivo .wnl" } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto res = c.app.openProject (juce::File (params::string (a, "path")));
                 return res.wasOk() ? CommandResult::success() : CommandResult::fail (res.getErrorMessage());
             } });

    r.add ({ "project.save", "Salvar projeto",
             schema ({ { "path", "string", false, "Caminho do .wnl; vazio = arquivo atual" } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 const auto path = params::string (a, "path");
                 auto res = c.app.saveProject (path.isEmpty() ? juce::File() : juce::File (path));
                 return res.wasOk() ? CommandResult::success() : CommandResult::fail (res.getErrorMessage());
             } });

    r.add ({ "project.exportWav", "Exportar WAV",
             schema ({ { "path", "string", true, "Arquivo .wav de saída"_t },
                       { "loops", "integer", false, "Padrão: quantas vezes repetir (padrão 4)"_t },
                       { "what", "string", false, "pattern (padrão atual) ou song (playlist inteira); padrão = o modo PAT/SONG atual"_t },
                       { "background", "boolean", false, "true = começa e volta na hora; o andamento sai no export.status"_t },
                       { "from", "number", false, "Só um trecho da música (SONG): início em ticks; precisa de background"_t },
                       { "to", "number", false, "Fim do trecho, em ticks"_t },
                       { "sampleRate", "number", false, "44100, 48000 (padrão), 88200 ou 96000; precisa de background"_t },
                       { "bitDepth", "integer", false, "16 (com dither), 24 (padrão) ou 32 (float); precisa de background"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 const int loops = juce::jlimit (1, 64, (int) params::number (a, "loops", 4));
                 const auto what = params::string (a, "what", c.model.get().songMode ? "song" : "pattern");
                 const double rate = params::number (a, "sampleRate", 48000.0);
                 const int bits = (int) params::number (a, "bitDepth", 24);

                 if (rate != 44100.0 && rate != 48000.0 && rate != 88200.0 && rate != 96000.0)
                     return CommandResult::fail ("Taxa de amostragem inválida: use 44100, 48000, 88200 ou 96000."_t);

                 if (bits != 16 && bits != 24 && bits != 32)
                     return CommandResult::fail ("Bits inválidos: use 16, 24 ou 32."_t);

                 if (params::boolean (a, "background", false))
                 {
                     AppServices::BackgroundExport request;
                     request.kind = "wav";
                     request.sampleRate = rate;
                     request.bitDepth = bits;
                     request.target = juce::File (params::string (a, "path")).withFileExtension ("wav");
                     request.loops = loops;
                     request.song = what == "song";
                     request.fromTicks = juce::jmax (0, (int) params::number (a, "from", 0));
                     request.toTicks = juce::jmax (0, (int) params::number (a, "to", 0));

                     // (24/12) só o from, ou o to antes do from, exportava a música inteira calado
                     if ((params::has (a, "from") || params::has (a, "to"))
                         && (! params::has (a, "from") || ! params::has (a, "to") || request.toTicks <= request.fromTicks))
                         return CommandResult::fail ("Um trecho precisa de \"from\" e \"to\", com o to depois do from (em ticks)."_t);

                     const auto r = c.app.startBackgroundExport (request);
                     return r.wasOk() ? CommandResult::success (c.app.backgroundExportStatus()) : CommandResult::fail (r.getErrorMessage());
                 }

                 if (params::has (a, "from") || params::has (a, "to"))
                     return CommandResult::fail ("Exportar um trecho precisa de \"background\": true."_t);

                 auto res = c.app.exportWav (juce::File (params::string (a, "path")), loops, what == "song");

                 if (res.failed())
                     return CommandResult::fail (res.getErrorMessage());

                 // (31/12) o aviso do clipe, como no export.status do de fundo
                 auto* o = new juce::DynamicObject();

                 if (const auto warning = c.app.takeExportWarning(); warning.isNotEmpty())
                     o->setProperty ("warning", warning);

                 return CommandResult::success (juce::var (o));
             } });

    r.add ({ "project.rename", "Renomear projeto",
             schema ({ { "name", "string", true, "Nome novo" } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 const auto name = params::string (a, "name").trim();

                 if (name.isEmpty())
                     return CommandResult::fail ("O nome não pode ficar vazio."_t);

                 c.model.data().name = name;
                 return CommandResult::success();
             } });

    // Limpar o projeto (07/12, docs/pesquisa-comunidade-2026-12.md): tira o que não toca nem é usado.
    // Canal sem passo ligado, sem nota, sem bloco na playlist e sem curva; padrão vazio fora da playlist
    // (o atual fica); trilha de mixer sem nada entrando nela e sem efeito. Tudo num passo de desfazer.
    r.add ({ "project.cleanup", "Limpar o projeto"_t,
             schema ({ { "dryRun", "boolean", false, "Só listar o que sairia, sem tirar nada (padrão false)"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 const bool dryRun = params::boolean (a, "dryRun", false);
                 Project p = c.model.get();   // trabalha numa cópia: a prévia não mexe no projeto
                 juce::Array<juce::var> channels, patterns, tracks;
                 juce::StringArray gone;
                 auto entry = [] (const juce::String& id, const juce::String& name) { return object ({ { "id", id }, { "name", name } }); };
                 auto anyOn = [] (const std::vector<Step>& v) { return std::any_of (v.begin(), v.end(), [] (const Step& s) { return s.on; }); };

                 for (auto& ch : p.channels)
                 {
                     const auto& id = ch.id;
                     const bool used = ch.armed
                         || std::any_of (p.patterns.begin(), p.patterns.end(), [&] (const Pattern& pat)
                            {
                                const auto st = pat.steps.find (id);
                                return pat.notesFor (id) != nullptr || (st != pat.steps.end() && anyOn (st->second));
                            })
                         || std::any_of (p.playlistItems.begin(), p.playlistItems.end(), [&id] (auto& i) { return i.kind == "audio" && i.ref == id; })
                         || std::any_of (p.automation.begin(), p.automation.end(), [&id] (auto& l) { return l.target.channel == id; });

                     if (! used)
                     {
                         channels.add (entry (id, ch.name));
                         gone.add (id);
                     }
                 }

                 std::erase_if (p.channels, [&gone] (const Channel& ch) { return gone.contains (ch.id); });

                 for (auto& pat : p.patterns)
                 {
                     std::erase_if (pat.steps, [&gone] (auto& kv) { return gone.contains (kv.first); });
                     std::erase_if (pat.notes, [&gone] (auto& kv) { return gone.contains (kv.first); });
                 }

                 gone.clear();

                 for (auto& pat : p.patterns)
                 {
                     const bool empty = std::none_of (pat.notes.begin(), pat.notes.end(), [] (auto& kv) { return ! kv.second.empty(); })
                                     && std::none_of (pat.steps.begin(), pat.steps.end(), [&anyOn] (auto& kv) { return anyOn (kv.second); });
                     const bool placed = std::any_of (p.playlistItems.begin(), p.playlistItems.end(), [&pat] (auto& i) { return i.kind == "pattern" && i.ref == pat.id; });

                     if (empty && ! placed && pat.id != p.currentPattern)
                     {
                         patterns.add (entry (pat.id, pat.name));
                         gone.add (pat.id);
                     }
                 }

                 std::erase_if (p.patterns, [&gone] (const Pattern& x) { return gone.contains (x.id); });

                 // Trilhas: tirar uma pode deixar outra sem entrada (a que só recebia dela); repete até parar.
                 auto trackUsed = [&p] (const MixerTrack& m)
                 {
                     if (m.isMaster() || m.armed || m.frozen || m.monitor == "on" || ! m.inserts.empty())
                         return true;

                     const auto& id = m.id;
                     return std::any_of (p.channels.begin(), p.channels.end(), [&id] (auto& ch) { return ch.output == id; })
                         || std::any_of (p.mixer.begin(), p.mixer.end(), [&id] (auto& o)
                            {
                                return o.output == id
                                    || std::any_of (o.sends.begin(), o.sends.end(), [&id] (auto& s) { return s.to == id; })
                                    || std::any_of (o.inserts.begin(), o.inserts.end(), [&id] (auto& i) { return i.sidechain == id; });
                            })
                         || std::any_of (p.playlistTracks.begin(), p.playlistTracks.end(), [&id] (auto& t) { return t.recordTrack == id; })
                         || std::any_of (p.automation.begin(), p.automation.end(), [&id] (auto& l) { return l.target.track == id; })
                         || std::any_of (p.midiMap.begin(), p.midiMap.end(), [&id] (auto& l) { return l.track == id; });
                 };

                 for (auto it = std::find_if_not (p.mixer.begin(), p.mixer.end(), trackUsed); it != p.mixer.end();
                      it = std::find_if_not (p.mixer.begin(), p.mixer.end(), trackUsed))
                 {
                     tracks.add (entry (it->id, it->name));
                     p.mixer.erase (it);
                 }

                 const int total = channels.size() + patterns.size() + tracks.size();

                 if (! dryRun && total > 0)
                     c.model.data() = std::move (p);

                 return CommandResult::success (object ({ { "channels", channels }, { "patterns", patterns }, { "mixerTracks", tracks },
                                                          { "total", total }, { "dryRun", dryRun } }));
             } });

    //==========================================================================
    // Canais
    r.add ({ "channel.addSampler", "Adicionar canal",
             schema ({ { "path", "string", true, "Arquivo de áudio (WAV, AIFF, FLAC, OGG, MP3)"_t },
                       { "name", "string", false, "Nome do canal; padrão = nome do arquivo"_t },
                       { "rootKey", "integer", false, "Nota em que o sample soa no tom original; ausente = detectada no arquivo (ou 60)"_t },
                       { "detectRoot", "boolean", false, "Achar a nota do sample sozinho quando rootKey não vem (padrão true)"_t },
                       { "oneShot", "boolean", false, "Toca o sample inteiro (padrão true; false no 808)"_t },
                       { "cutItself", "boolean", false, "Nota nova corta a anterior do mesmo canal (padrão false)"_t },
                       { "mono", "boolean", false, "Uma nota por vez; notas com slide deslizam (padrão false; true no 808)"_t },
                       { "detectRole", "boolean", false, "Pelo nome e pelo som, o 808 e o baixo nascem mono, com glide e respeitando a duração da nota (padrão true)"_t },
                       { "background", "boolean", false, "true = a leitura do som (nota e papel) roda numa thread e o comando volta na hora (pending); o "
                                                         "canal entra quando ela acaba, num passo de desfazer. O audio.cancelBackground cancela"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 const juce::File file (params::string (a, "path"));

                 if (! file.existsAsFile())
                     return CommandResult::fail ("Arquivo não encontrado: "_t + file.getFullPathName());

                 auto& p = c.model.data();
                 Channel ch;
                 ch.id = makeId ("ch");
                 ch.name = params::string (a, "name", file.getFileNameWithoutExtension()).trim();
                 ch.colour = channelColourForIndex ((int) p.channels.size());
                 ch.samplePath = file.getFullPathName().replaceCharacter ('\\', '/');
                 ch.rootKey = juce::jlimit (0, 127, (int) params::number (a, "rootKey", 60));
                 bool rootDetected = false;

                 // Uma leitura só do arquivo serve à nota e ao papel (808 ou não), guardada por arquivo (N6): a leitura feita no fundo serve aqui
                 const bool wantRoot = ! params::has (a, "rootKey") && params::boolean (a, "detectRoot", true);
                 const bool wantRole = params::boolean (a, "detectRole", true);

                 // Fluidez (25/12): soltar um som no rack lia e analisava o arquivo na tela (51 de 52 ms no CI). Em segundo
                 // plano, a thread lê e guarda a análise; no fim, o mesmo comando roda de novo na tela, sem ler o disco.
                 if ((wantRoot || wantRole) && params::boolean (a, "background", false))
                 {
                     const auto name = ch.name;

                     if (rerunCommandInBackground (c, "channel.addSampler", a, "Adicionar canal"_t,
                                                   [file] (const std::function<bool()>&) { (void) cachedSampleProfile (file); },
                                                   [name] (const CommandResult& r)
                                                   {
                                                       // a nota achada, como o soltar na hora dizia na barra
                                                       const auto note = sampleNoteText (r.value);
                                                       return name + (r.value["role"].toString() == "808"
                                                                          ? " no channel rack como 808: mono, com glide e respeitando a nota"_t
                                                                          : " no channel rack"_t)
                                                              + note;
                                                   }))
                         return backgroundPendingResult();
                 }

                 const auto profile = wantRoot || wantRole ? cachedSampleProfile (file) : SampleProfile {};

                 if (wantRoot && rootIsReliable (profile.pitch))
                 {
                     ch.rootKey = profile.pitch.key;
                     ch.rootCents = (float) profile.pitch.cents;
                     rootDetected = true;
                 }

                 // O 808 de um kit nasce como o nativo: mono, glide e a nota inteira manda.
                 const auto role = wantRole ? guessSampleRole (file, profile, params::string (a, "name")) : SampleRole::unknown;
                 const bool bass = role == SampleRole::bass;
                 ch.oneShot = params::boolean (a, "oneShot", ! bass);
                 ch.cutItself = params::boolean (a, "cutItself", false);
                 ch.mono = params::boolean (a, "mono", bass);

                 // Bateria sem a rampa de 1 ms de fábrica: o clique do kick é o ataque dele (revisão de 22/10).
                 if (isDrumRole (role))
                     ch.attackMs = 0.0f;

                 // Regra de roteamento: todo canal novo ganha a própria trilha de mixer.
                 MixerTrack mx;
                 mx.id = makeId ("mx");
                 mx.name = ch.name;
                 mx.colour = ch.colour;
                 mx.autoFor = ch.id;
                 mx.volumeDb = -6.0f;   // headroom: kick e 808 juntos não clipam o master
                 ch.output = mx.id;

                 p.channels.push_back (ch);
                 insertBeforeMaster (p, mx);

                 auto o = new juce::DynamicObject();
                 o->setProperty ("channel", ch.id);
                 o->setProperty ("mixerTrack", mx.id);
                 o->setProperty ("rootKey", ch.rootKey);
                 o->setProperty ("rootCents", ch.rootCents);
                 o->setProperty ("rootDetected", rootDetected);
                 o->setProperty ("role", juce::String (roleId (role)));
                 o->setProperty ("mono", ch.mono);
                 o->setProperty ("oneShot", ch.oneShot);
                 return CommandResult::success (juce::var (o));
             } });

    r.add ({ "channel.remove", "Remover canal",
             schema ({ { "channel", "string", true, "Id do canal" } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 const auto id = params::string (a, "channel");
                 auto* ch = p.findChannel (id);

                 if (ch == nullptr)
                     return CommandResult::fail ("Canal não encontrado: "_t + id);

                 const auto output = ch->output;
                 std::erase_if (p.channels, [&] (const Channel& x) { return x.id == id; });

                 // A trilha criada para este canal sai junto, se mais nada mandar som para ela.
                 if (auto* mx = p.findMixer (output); mx != nullptr && mx->autoFor == id)
                 {
                     const bool usedByChannel = std::any_of (p.channels.begin(), p.channels.end(), [&] (auto& x) { return x.output == output; });
                     const bool usedByMixer = std::any_of (p.mixer.begin(), p.mixer.end(), [&] (auto& m) { return m.output == output; });

                     if (! usedByChannel && ! usedByMixer)
                         std::erase_if (p.mixer, [&] (const MixerTrack& m) { return m.id == output; });
                 }

                 return CommandResult::success();
             } });

    // duplicar canal (12/12): o hat com os mesmos passos para fazer a variação, o 808 com o mesmo som numa outra linha
    r.add ({ "channel.duplicate", "Duplicar canal"_t,
             schema ({ { "channel", "string", true, "Id do canal" },
                       { "name", "string", false, "Nome da cópia; padrão = o nome com \" 2\""_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 const auto sourceId = params::string (a, "channel");
                 const auto* source = p.findChannel (sourceId);

                 if (source == nullptr)
                     return CommandResult::fail ("Canal não encontrado: "_t + sourceId);

                 Channel copy = *source;   // som, sampler, plugin, camadas, swing, choke...
                 copy.id = makeId ("ch");
                 copy.name = params::string (a, "name", source->name + " 2").trim();

                 // a trilha própria do original vira uma trilha própria da cópia, com os efeitos (ids novos; os macros seguem)
                 juce::String mixerId;

                 if (const auto* track = p.findMixer (source->output); track != nullptr && track->autoFor == sourceId)
                 {
                     MixerTrack mx = *track;
                     mx.id = makeId ("mx");
                     mx.name = copy.name;
                     mx.autoFor = copy.id;
                     renewInsertIds (mx);   // (31/12) os controladores de pico e de fórmula seguem também

                     copy.output = mixerId = mx.id;
                     insertBeforeMaster (p, mx);
                 }

                 // os passos, as notas e a grade do original, em todos os padrões (não os takes do comping)
                 for (auto& pat : p.patterns)
                 {
                     if (auto it = pat.steps.find (sourceId); it != pat.steps.end())   pat.steps[copy.id] = it->second;
                     if (auto it = pat.notes.find (sourceId); it != pat.notes.end())   pat.notes[copy.id] = it->second;
                     if (auto it = pat.stepGrid.find (sourceId); it != pat.stepGrid.end()) pat.stepGrid[copy.id] = it->second;
                 }

                 const auto at = std::find_if (p.channels.begin(), p.channels.end(), [&] (const Channel& x) { return x.id == sourceId; });
                 p.channels.insert (std::next (at), copy);   // logo abaixo do original
                 return CommandResult::success (object ({ { "channel", copy.id }, { "mixerTrack", mixerId } }));
             } });

    r.add ({ "channel.rename", "Renomear canal",
             schema ({ { "channel", "string", true, "Id do canal" }, { "name", "string", true, "Nome novo" } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 auto* ch = p.findChannel (params::string (a, "channel"));
                 const auto name = params::string (a, "name").trim();

                 if (ch == nullptr)
                     return CommandResult::fail ("Canal não encontrado."_t);

                 if (name.isEmpty())
                     return CommandResult::fail ("O nome não pode ficar vazio."_t);

                 // A trilha automática acompanha o nome do canal.
                 if (auto* mx = p.findMixer (ch->output); mx != nullptr && mx->autoFor == ch->id && mx->name == ch->name)
                     mx->name = name;

                 ch->name = name;
                 return CommandResult::success();
             } });

    // Cor do canal (07/12, docs/pesquisa-comunidade-2026-12.md): a borda da placa, os blocos e a trilha automática dele.
    r.add ({ "channel.setNoteName", "Nome de nota"_t,   // nomes de nota (12/12): "Kick" na tecla 36 do canal de bateria
             schema ({ { "channel", "string", true, "Id do canal" },
                       { "key", "integer", true, "Tecla MIDI, de 0 a 127 (60 = Dó4)"_t },
                       { "name", "string", true, "Nome que aparece no teclado e nas notas do piano roll (até 32 letras; vazio = volta ao nome da nota)"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto* ch = c.model.data().findChannel (params::string (a, "channel"));

                 if (ch == nullptr)
                     return CommandResult::fail ("Canal não encontrado."_t);

                 if (ch->isAudio())
                     return CommandResult::fail ("Canal de áudio não tem teclas para nomear."_t);

                 const int key = params::integer (a, "key", -1);

                 if (key < 0 || key > 127)
                     return CommandResult::fail ("Tecla inválida: use de 0 a 127."_t);

                 const auto name = params::string (a, "name").trim().substring (0, Channel::maxNoteNameLength).trim();

                 if (name.isEmpty())
                     ch->noteNames.erase (key);
                 else
                     ch->noteNames[key] = name;

                 auto o = new juce::DynamicObject();
                 o->setProperty ("key", key);
                 o->setProperty ("name", name);
                 o->setProperty ("names", (int) ch->noteNames.size());
                 return CommandResult::success (juce::var (o));
             } });

    r.add ({ "channel.setColour", "Cor do canal"_t,
             schema ({ { "channel", "string", true, "Id do canal" },
                       { "colour", "string", true, "\"#RRGGBB\", ou \"auto\" para a cor da paleta pela posição do canal"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 const auto id = params::string (a, "channel");
                 auto* ch = p.findChannel (id);

                 if (ch == nullptr)
                     return CommandResult::fail ("Canal não encontrado: "_t + id);

                 auto colour = params::string (a, "colour").trim();

                 if (colour == "auto")
                 {
                     const auto at = std::find_if (p.channels.begin(), p.channels.end(), [&id] (const Channel& x) { return x.id == id; });
                     colour = channelColourForIndex ((int) std::distance (p.channels.begin(), at));
                 }

                 if (! (colour.length() == 7 && colour.startsWithChar ('#') && colour.substring (1).containsOnly ("0123456789abcdefABCDEF")))
                     return CommandResult::fail ("A cor vai como \"#RRGGBB\" (ou \"auto\")."_t);

                 colour = colour.toUpperCase();

                 // a trilha criada para o canal acompanha, se ainda estava com a cor dele (como o nome no channel.rename)
                 if (auto* mx = p.findMixer (ch->output); mx != nullptr && mx->autoFor == ch->id && mx->colour.equalsIgnoreCase (ch->colour))
                     mx->colour = colour;

                 ch->colour = colour;
                 return CommandResult::success (idResult ("colour", colour));
             } });

    r.add ({ "channel.setSample", "Trocar sample",
             schema ({ { "channel", "string", true, "Id do canal" }, { "path", "string", true, "Arquivo de áudio"_t },
                       { "detectRoot", "boolean", false, "Achar a nota do sample novo sozinho (padrão true)"_t },
                       { "background", "boolean", false, "true = a nota do sample novo é achada numa thread e o comando volta na hora (pending); a "
                                                         "troca entra quando ela acaba, num passo de desfazer. O audio.cancelBackground cancela"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto* ch = c.model.data().findChannel (params::string (a, "channel"));
                 const juce::File file (params::string (a, "path"));

                 if (ch == nullptr)
                     return CommandResult::fail (params::boolean (a, "rerun", false) ? "O canal foi apagado enquanto o sample era lido: nada mudou."_t
                                                                               : "Canal não encontrado."_t);

                 if (! file.existsAsFile())
                     return CommandResult::fail ("Arquivo não encontrado: "_t + file.getFullPathName());

                 // Fluidez (25/12): achar a nota do sample novo levava ~70 ms na tela (som de 4 s, CI). Em segundo plano, a
                 // thread lê e guarda a análise; no fim, o mesmo comando roda de novo na tela, sem ler o disco. Se o canal
                 // sumir no meio, a volta falha com o aviso acima e nada muda.
                 if (params::boolean (a, "detectRoot", true) && params::boolean (a, "background", false))
                 {
                     const auto name = file.getFileNameWithoutExtension();

                     if (rerunCommandInBackground (c, "channel.setSample", a, "Trocar sample"_t,
                                                   [file] (const std::function<bool()>&) { (void) cachedSampleProfile (file); },
                                                   [name] (const CommandResult& r) { return "Sample trocado para "_t + name + sampleNoteText (r.value); }))
                         return backgroundPendingResult();
                 }

                 ch->samplePath = file.getFullPathName().replaceCharacter ('\\', '/');
                 ch->originalPath = {};
                 ch->instrument = {};   // um sample no canal do WHYNOT Piano: ele volta a ser sampler
                 ch->tunedNotes.clear();   // afinação nota a nota (27/10): as notas eram do áudio antigo
                 ch->tuneFormantFollows = false;
                 ch->instrumentPreset = {};
                 ch->slices.clear();   // as fatias eram pontos do áudio antigo: no novo, as notas tocariam trechos errados
                 ch->sliceBpm = 0.0f;

                 // O desvio em cents era do sample antigo. Sem nota no novo (bateria), a raiz fica.
                 ch->rootCents = 0.0f;
                 bool rootDetected = false;

                 if (params::boolean (a, "detectRoot", true))
                 {
                     if (const auto e = cachedSampleProfile (file).pitch; rootIsReliable (e))   // a mesma nota do detectRootOf, guardada por arquivo
                     {
                         ch->rootKey = e.key;
                         ch->rootCents = (float) e.cents;
                         rootDetected = true;
                     }
                 }

                 auto o = new juce::DynamicObject();
                 o->setProperty ("rootKey", ch->rootKey);
                 o->setProperty ("rootCents", ch->rootCents);
                 o->setProperty ("rootDetected", rootDetected);
                 return CommandResult::success (juce::var (o));
             } });

    r.add ({ "channel.setMute", "Silenciar canal",
             schema ({ { "channel", "string", true, "Id do canal" }, { "on", "boolean", false, "true = mudo; ausente = alterna" } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto* ch = c.model.data().findChannel (params::string (a, "channel"));

                 if (ch == nullptr)
                     return CommandResult::fail ("Canal não encontrado."_t);

                 ch->mute = params::boolean (a, "on", ! ch->mute);
                 return CommandResult::success();
             } });

    r.add ({ "channel.setCutItself", "Cortar a si mesmo",
             schema ({ { "channel", "string", true, "Id do canal" }, { "on", "boolean", false, "true = nota nova corta a anterior; ausente = alterna" } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto* ch = c.model.data().findChannel (params::string (a, "channel"));

                 if (ch == nullptr)
                     return CommandResult::fail ("Canal não encontrado."_t);

                 ch->cutItself = params::boolean (a, "on", ! ch->cutItself);
                 return CommandResult::success();
             } });

    r.add ({ "channel.setOutput", "Mudar saída do canal"_t,
             schema ({ { "channel", "string", true, "Id do canal" }, { "track", "string", true, "Id da trilha de mixer" } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 auto* ch = p.findChannel (params::string (a, "channel"));
                 const auto track = params::string (a, "track");

                 if (ch == nullptr)
                     return CommandResult::fail ("Canal não encontrado."_t);

                 if (p.findMixer (track) == nullptr)
                     return CommandResult::fail ("Trilha de mixer não encontrada: "_t + track);

                 ch->output = track;
                 return CommandResult::success();
             } });

    //==========================================================================
    // Padrões
    r.add ({ "pattern.add", "Novo padrão"_t,
             schema ({ { "name", "string", false, "Nome do padrão"_t }, { "steps", "integer", false, "Número de passos (padrão 16)"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 Pattern pat;
                 pat.id = makeId ("pt");
                 pat.name = params::string (a, "name", "Padrão "_t + juce::String ((int) p.patterns.size() + 1));
                 pat.lengthSteps = juce::jlimit (1, 256, (int) params::number (a, "steps", 16));
                 p.patterns.push_back (pat);
                 p.currentPattern = pat.id;
                 return CommandResult::success (idResult ("pattern", pat.id));
             } });

    // Fluidez (21/10): o beat de 1 minuto vive de copiar o padrão e mudar um detalhe (a virada, o refrão)
    r.add ({ "pattern.clone", "Clonar padrão"_t,
             schema ({ { "pattern", "string", false, "Id do padrão; padrão = atual"_t },
                       { "name", "string", false, "Nome do clone; padrão = o nome com \"(cópia)\""_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 const auto* source = targetPattern (p, a);

                 if (source == nullptr)
                     return CommandResult::fail ("Padrão não encontrado."_t);

                 Pattern copy = *source;   // passos, notas e tamanho
                 copy.id = makeId ("pt");
                 copy.name = params::string (a, "name", source->name + " (cópia)"_t);

                 const auto at = std::find_if (p.patterns.begin(), p.patterns.end(), [&] (const Pattern& q) { return q.id == source->id; });
                 p.patterns.insert (at == p.patterns.end() ? p.patterns.end() : std::next (at), copy);   // logo depois do original
                 p.currentPattern = copy.id;
                 return CommandResult::success (idResult ("pattern", copy.id));
             } });

    r.add ({ "pattern.select", "Escolher padrão"_t,
             schema ({ { "pattern", "string", true, "Id do padrão"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 const auto id = params::string (a, "pattern");

                 if (p.findPattern (id) == nullptr)
                     return CommandResult::fail ("Padrão não encontrado: "_t + id);

                 p.currentPattern = id;
                 return CommandResult::success();
             } });

    r.add ({ "pattern.rename", "Renomear padrão"_t,
             schema ({ { "pattern", "string", false, "Id do padrão; padrão = atual"_t }, { "name", "string", true, "Nome novo" } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto* pat = targetPattern (c.model.data(), a);
                 const auto name = params::string (a, "name").trim();

                 if (pat == nullptr)
                     return CommandResult::fail ("Padrão não encontrado."_t);

                 if (name.isEmpty())
                     return CommandResult::fail ("O nome não pode ficar vazio."_t);

                 pat->name = name;
                 return CommandResult::success();
             } });

    r.add ({ "pattern.setLength", "Tamanho do padrão"_t,
             schema ({ { "pattern", "string", false, "Id do padrão; padrão = atual"_t }, { "steps", "integer", true, "Passos: 16 = 1 compasso em 4/4" },
                       { "repeat", "boolean", false, "Ao aumentar, repetir o que já tem (passos e notas) até o fim, em vez de deixar vazio "
                                                     "(o loop de 1 compasso vira 2 para variar a segunda metade); padrão false"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto* pat = targetPattern (c.model.data(), a);
                 const int steps = (int) params::number (a, "steps", 0);

                 if (pat == nullptr)
                     return CommandResult::fail ("Padrão não encontrado."_t);

                 if (steps < 1 || steps > 256)
                     return CommandResult::fail ("O padrão precisa ter de 1 a 256 passos."_t);

                 const int oldTicks = pat->lengthTicks();
                 pat->lengthSteps = steps;   // normalise() ajusta o tamanho das raias

                 // dobrar repetindo (12/12): os passos e as notas do trecho antigo se repetem até o tamanho novo
                 if (params::boolean (a, "repeat", false) && pat->lengthTicks() > oldTicks)
                 {
                     for (auto& [channel, lane] : pat->steps)
                     {
                         const int oldCount = juce::jmax (1, oldTicks / pat->stepTicksFor (channel));
                         lane.resize ((size_t) juce::jmin ((int) lane.size(), oldCount));

                         if (lane.empty())
                             continue;

                         const size_t source = lane.size();
                         lane.resize ((size_t) pat->stepCountFor (channel));

                         for (size_t i = source; i < lane.size(); ++i)
                             lane[i] = lane[i % source];
                     }

                     for (auto& [channel, lane] : pat->notes)
                     {
                         int nextId = 0;

                         for (auto& n : lane)
                             nextId = juce::jmax (nextId, n.id + 1);

                         const auto original = lane;

                         for (int offset = oldTicks; offset < pat->lengthTicks(); offset += oldTicks)
                             for (auto n : original)
                                 if (n.start < oldTicks && n.start + offset < pat->lengthTicks())
                                 {
                                     n.start += offset;
                                     n.id = nextId++;
                                     lane.push_back (n);
                                 }

                         std::stable_sort (lane.begin(), lane.end(), [] (const Note& x, const Note& y) { return x.start < y.start; });
                     }
                 }

                 return CommandResult::success();
             } });

    //==========================================================================
    // Passos
    r.add ({ "steps.set", "Editar passo",
             schema ({ { "channel", "string", true, "Id do canal" },
                       { "index", "integer", true, "Passo, a partir de 0" },
                       { "on", "boolean", false, "Liga ou desliga; ausente = mantém"_t },
                       { "velocity", "integer", false, "1 a 127" },
                       { "roll", "integer", false, "Repetições dentro do passo: 1, 2, 3, 4, 6 ou 8"_t },
                       { "chance", "integer", false, "Chance de tocar em cada volta, 1 a 100 (%)"_t },
                       { "pitch", "integer", false, "Tom do passo em semitons, -24 a 24, sobre a nota do canal"_t },
                       { "pan", "integer", false, "Pan do passo, -100 (esquerda) a 100 (direita); só em canal de sample"_t },
                       { "shift", "integer", false, "Atraso do passo em % do passo, -50 (adiantado) a 50 (atrasado); 0 = na grade. "
                                                    "O micro-timing do hat e do snare atrás do tempo"_t },
                       { "fine", "integer", false, "Ajuste fino do tom do passo em cents, -100 a 100 (o hat um pouco mais agudo, "
                                                   "o 808 que encaixa no tom); 0 = sem ajuste"_t },
                       { "mod", "integer", false, "Roda de mod (CC1) do passo, 0 a 100 %: o synth e os plugins que leem a roda "
                                                  "(filtro, vibrato) mudam só naquele passo; 0 = sem"_t },
                       { "gate", "integer", false, "Duração do passo, 1 a 100 % do passo (o baixo curto e seco, o pad que respira); "
                                                   "0 = automática (até o próximo passo)"_t },
                       { "pattern", "string", false, "Id do padrão; padrão = atual"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 auto* pat = targetPattern (p, a);
                 const auto channel = params::string (a, "channel");
                 const int index = (int) params::number (a, "index", -1);

                 if (pat == nullptr)
                     return CommandResult::fail ("Padrão não encontrado."_t);

                 if (p.findChannel (channel) == nullptr)
                     return CommandResult::fail ("Canal não encontrado: "_t + channel);

                 if (index < 0 || index >= pat->stepCountFor (channel))
                     return CommandResult::fail ("Passo fora do padrão: "_t + juce::String (index));

                 if (params::has (a, "pan") && p.findChannel (channel)->kind != "sampler")
                     return CommandResult::fail ("O pan do passo vale só nos canais de sample (bateria e one-shots)."_t);

                 auto& steps = pat->steps[channel];
                 steps.resize ((size_t) pat->stepCountFor (channel));
                 auto& s = steps[(size_t) index];

                 if (params::has (a, "on"))        s.on = params::boolean (a, "on", s.on);
                 if (params::has (a, "velocity"))  s.velocity = juce::jlimit (1, 127, (int) params::number (a, "velocity", s.velocity));
                 if (params::has (a, "roll"))      s.roll = clampRoll ((int) params::number (a, "roll", s.roll));
                 if (params::has (a, "chance"))    s.chance = juce::jlimit (1, 100, (int) params::number (a, "chance", s.chance));
                 if (params::has (a, "pitch"))     s.pitch = juce::jlimit (-24, 24, (int) params::number (a, "pitch", s.pitch));
                 if (params::has (a, "pan"))       s.pan = juce::jlimit (-100, 100, (int) params::number (a, "pan", s.pan));
                 if (params::has (a, "shift"))     s.shift = juce::jlimit (-50, 50, (int) params::number (a, "shift", s.shift));
                 if (params::has (a, "fine"))      s.fine = juce::jlimit (-100, 100, (int) params::number (a, "fine", s.fine));
                 if (params::has (a, "mod"))       s.mod = juce::jlimit (0, 100, (int) params::number (a, "mod", s.mod));
                 if (params::has (a, "gate"))      s.gate = juce::jlimit (0, 100, (int) params::number (a, "gate", s.gate));

                 return CommandResult::success();
             } });

    r.add ({ "steps.setGrid", "Escrever passos",
             schema ({ { "channel", "string", true, "Id do canal" },
                       { "grid", "string", true, "Um caractere por passo: x = ligado, . = desligado, 2/3/4/6/8 = ligado com roll" },
                       { "velocity", "integer", false, "Velocity dos passos ligados (padrão 100)"_t },
                       { "pattern", "string", false, "Id do padrão; padrão = atual"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 auto* pat = targetPattern (p, a);
                 const auto channel = params::string (a, "channel");
                 const auto grid = params::string (a, "grid").removeCharacters (" |");
                 const int velocity = juce::jlimit (1, 127, (int) params::number (a, "velocity", 100));

                 if (pat == nullptr)
                     return CommandResult::fail ("Padrão não encontrado."_t);

                 if (p.findChannel (channel) == nullptr)
                     return CommandResult::fail ("Canal não encontrado: "_t + channel);

                 auto& steps = pat->steps[channel];
                 const int count = pat->stepCountFor (channel);   // na tercina, 24 ou 12 por compasso (07/12)
                 steps.assign ((size_t) count, Step{});

                 for (int i = 0; i < juce::jmin (grid.length(), count); ++i)
                 {
                     const auto ch = grid[i];
                     auto& s = steps[(size_t) i];

                     if (ch == 'x' || ch == 'X')
                     {
                         s.on = true;
                         s.velocity = ch == 'X' ? 127 : velocity;
                     }
                     else if (juce::CharacterFunctions::isDigit (ch))
                     {
                         s.on = true;
                         s.velocity = velocity;
                         s.roll = clampRoll (ch - '0');
                     }
                 }

                 return CommandResult::success();
             } });

    r.add ({ "steps.clear", "Limpar passos",
             schema ({ { "channel", "string", false, "Id do canal; ausente = todos" }, { "pattern", "string", false, "Id do padrão; padrão = atual"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto* pat = targetPattern (c.model.data(), a);

                 if (pat == nullptr)
                     return CommandResult::fail ("Padrão não encontrado."_t);

                 const auto channel = params::string (a, "channel");

                 for (auto& [id, steps] : pat->steps)
                     if (channel.isEmpty() || id == channel)
                         std::fill (steps.begin(), steps.end(), Step{});

                 return CommandResult::success();
             } });

    // preencher e girar passos (10/12, docs/fl-x-whynot-2026-12.md 2.1): o hat a cada 2, o kick a cada 4, a linha deslocada
    r.add ({ "steps.fill", "Preencher passos"_t,
             schema ({ { "channel", "string", true, "Id do canal" },
                       { "every", "integer", true, "Liga um passo a cada N (1 a 32); os outros desligam"_t },
                       { "offset", "integer", false, "Primeiro passo ligado, a partir de 0 (padrão 0)"_t },
                       { "velocity", "integer", false, "Velocity dos passos ligados (padrão 100)"_t },
                       { "pattern", "string", false, "Id do padrão; padrão = atual"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 auto* pat = targetPattern (p, a);
                 const auto channel = params::string (a, "channel");
                 const int every = (int) params::number (a, "every", 0);
                 const int offset = (int) params::number (a, "offset", 0);

                 if (pat == nullptr)
                     return CommandResult::fail ("Padrão não encontrado."_t);

                 if (p.findChannel (channel) == nullptr)
                     return CommandResult::fail ("Canal não encontrado: "_t + channel);

                 const int count = pat->stepCountFor (channel);

                 if (every < 1 || every > 32)
                     return CommandResult::fail ("Use um passo a cada 1 a 32."_t);

                 if (offset < 0 || offset >= count)
                     return CommandResult::fail ("Começo fora do padrão: "_t + juce::String (offset));

                 auto& steps = pat->steps[channel];
                 steps.resize ((size_t) count);
                 const int on = steptools::fillEvery (steps, every, offset, juce::jlimit (1, 127, (int) params::number (a, "velocity", 100)));
                 return CommandResult::success (object ({ { "on", on }, { "steps", count } }));
             } });

    r.add ({ "steps.shift", "Girar passos"_t,
             schema ({ { "channel", "string", true, "Id do canal" },
                       { "by", "integer", true, "Passos para a direita (negativo = para a esquerda); o que sai de um lado volta do outro"_t },
                       { "pattern", "string", false, "Id do padrão; padrão = atual"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 auto* pat = targetPattern (p, a);
                 const auto channel = params::string (a, "channel");
                 const int by = (int) params::number (a, "by", 0);

                 if (pat == nullptr)
                     return CommandResult::fail ("Padrão não encontrado."_t);

                 if (p.findChannel (channel) == nullptr)
                     return CommandResult::fail ("Canal não encontrado: "_t + channel);

                 if (by == 0)
                     return CommandResult::fail ("Diga quantos passos girar (by diferente de 0)."_t);

                 auto& steps = pat->steps[channel];
                 steps.resize ((size_t) pat->stepCountFor (channel));
                 steptools::rotate (steps, by);
                 return CommandResult::success();
             } });

    // rampa de força (11/12): os passos ligados da força "from" à "to", na ordem da linha
    r.add ({ "steps.ramp", "Rampa de força nos passos"_t,
             schema ({ { "channel", "string", true, "Id do canal" },
                       { "from", "integer", true, "Força do primeiro passo ligado (1 a 127)"_t },
                       { "to", "integer", true, "Força do último passo ligado (1 a 127); os do meio ficam em linha reta"_t },
                       { "pattern", "string", false, "Id do padrão; padrão = atual"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 auto* pat = targetPattern (p, a);
                 const auto channel = params::string (a, "channel");

                 if (pat == nullptr)
                     return CommandResult::fail ("Padrão não encontrado."_t);

                 if (p.findChannel (channel) == nullptr)
                     return CommandResult::fail ("Canal não encontrado: "_t + channel);

                 auto& steps = pat->steps[channel];
                 steps.resize ((size_t) pat->stepCountFor (channel));
                 const int on = steptools::velocityRamp (steps, juce::jlimit (1, 127, (int) params::number (a, "from", 100)),
                                                         juce::jlimit (1, 127, (int) params::number (a, "to", 100)));

                 if (on == 0)
                     return CommandResult::fail ("Nenhum passo ligado neste canal para a rampa."_t);

                 return CommandResult::success (object ({ { "on", on } }));
             } });

    // espelhar e inverter (11/12): a linha de trás para frente, ou os ligados viram desligados
    r.add ({ "steps.transform", "Espelhar ou inverter passos"_t,
             schema ({ { "channel", "string", true, "Id do canal" },
                       { "mode", "string", true, "reverse (de trás para frente), invert (ligados desligam, desligados ligam) ou humanize "
                                                 "(a força de cada passo ligado varia um pouco ao acaso)"_t },
                       { "amount", "integer", false, "Só no humanize: quanto a força pode variar para cima ou para baixo, 1 a 60 (padrão 20)"_t },
                       { "seed", "integer", false, "Só no humanize: semente do acaso; a mesma semente dá o mesmo resultado (padrão: nova a cada vez)"_t },
                       { "pattern", "string", false, "Id do padrão; padrão = atual"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 auto* pat = targetPattern (p, a);
                 const auto channel = params::string (a, "channel");
                 const auto mode = params::string (a, "mode");

                 if (pat == nullptr)
                     return CommandResult::fail ("Padrão não encontrado."_t);

                 if (p.findChannel (channel) == nullptr)
                     return CommandResult::fail ("Canal não encontrado: "_t + channel);

                 if (mode != "reverse" && mode != "invert" && mode != "humanize")
                     return CommandResult::fail ("Use mode reverse, invert ou humanize."_t);

                 const int amount = (int) params::number (a, "amount", 20);

                 if (mode == "humanize" && (amount < 1 || amount > 60))
                     return CommandResult::fail ("amount vai de 1 a 60."_t);

                 auto& steps = pat->steps[channel];
                 steps.resize ((size_t) pat->stepCountFor (channel));

                 if (mode == "humanize")
                 {
                     const auto seed = params::has (a, "seed") ? (juce::int64) params::number (a, "seed", 0)
                                                               : juce::Random::getSystemRandom().nextInt64();

                     if (steptools::humanizeVelocity (steps, amount, seed) == 0)
                         return CommandResult::fail ("Nenhum passo ligado neste canal para humanizar."_t);
                 }
                 else if (mode == "reverse")
                     steptools::reverse (steps);
                 else
                     steptools::invert (steps);

                 return CommandResult::success (object ({ { "on", (int) std::count_if (steps.begin(), steps.end(), [] (const Step& s) { return s.on; }) } }));
             } });

    // passos em tercina (07/12, docs/fl-x-whynot-2026-12.md): a grade dos passos de um canal no padrão
    r.add ({ "steps.setResolution", "Grade dos passos"_t,
             schema ({ { "channel", "string", true, "Id do canal" },
                       { "grid", "string", true, "1/16 (padrão do rack), 1/16t (tercina de 16 avos: 6 por tempo, os hats do drill) ou "
                                                 "1/8t (tercina de colcheia: 3 por tempo)"_t },
                       { "pattern", "string", false, "Id do padrão; padrão = atual"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 auto* pat = targetPattern (p, a);
                 const auto channel = params::string (a, "channel");
                 const auto name = params::string (a, "grid");
                 const std::map<juce::String, int> grids { { "1/16", ticksPerStep }, { "1/16t", 160 }, { "1/8t", 320 } };

                 if (pat == nullptr)
                     return CommandResult::fail ("Padrão não encontrado."_t);

                 if (p.findChannel (channel) == nullptr)
                     return CommandResult::fail ("Canal não encontrado: "_t + channel);

                 if (grids.count (name) == 0)
                     return CommandResult::fail ("Grade desconhecida: "_t + name + ". Use 1/16, 1/16t ou 1/8t."_t);

                 // cada passo ligado vai para o passo da grade nova mais perto do mesmo tempo (dois no mesmo lugar: fica o primeiro)
                 const int oldLen = pat->stepTicksFor (channel), newLen = grids.at (name);
                 const auto old = pat->steps[channel];

                 if (newLen == ticksPerStep) pat->stepGrid.erase (channel);
                 else                        pat->stepGrid[channel] = newLen;

                 std::vector<Step> fresh ((size_t) pat->stepCountFor (channel));
                 int moved = 0, merged = 0;

                 for (size_t i = 0; i < old.size(); ++i)
                 {
                     if (! old[i].on)
                         continue;

                     const auto to = (size_t) juce::jlimit (0, (int) fresh.size() - 1, juce::roundToInt ((double) i * oldLen / newLen));

                     if (fresh[to].on)
                         ++merged;
                     else
                     {
                         fresh[to] = old[i];
                         ++moved;
                     }
                 }

                 pat->steps[channel] = std::move (fresh);
                 auto* o = new juce::DynamicObject();
                 o->setProperty ("grid", name);
                 o->setProperty ("steps", pat->stepCountFor (channel));
                 o->setProperty ("moved", moved);
                 o->setProperty ("merged", merged);
                 return CommandResult::success (juce::var (o));
             } });

    //==========================================================================
    // Mixer
    auto findTrack = [] (Project& p, const juce::var& a) { return p.findMixer (params::string (a, "track")); };

    r.add ({ "mixer.setVolume", "Volume",
             schema ({ { "track", "string", true, "Id da trilha de mixer" }, { "db", "number", true, "Volume em dB (-100 a +6)" } }), true,
             [findTrack] (CommandContext& c, const juce::var& a)
             {
                 auto* m = findTrack (c.model.data(), a);

                 if (m == nullptr)
                     return CommandResult::fail ("Trilha de mixer não encontrada."_t);

                 m->volumeDb = (float) juce::jlimit (-100.0, 6.0, params::number (a, "db", m->volumeDb));
                 return CommandResult::success();
             } });

    r.add ({ "mixer.setPan", "Pan",
             schema ({ { "track", "string", true, "Id da trilha de mixer" }, { "pan", "number", true, "-1 = esquerda, 0 = centro, 1 = direita" } }), true,
             [findTrack] (CommandContext& c, const juce::var& a)
             {
                 auto* m = findTrack (c.model.data(), a);

                 if (m == nullptr)
                     return CommandResult::fail ("Trilha de mixer não encontrada."_t);

                 m->pan = (float) juce::jlimit (-1.0, 1.0, params::number (a, "pan", m->pan));
                 return CommandResult::success();
             } });

    r.add ({ "mixer.setMute", "Mute",
             schema ({ { "track", "string", true, "Id da trilha" }, { "on", "boolean", false, "true = mudo; ausente = alterna" } }), true,
             [findTrack] (CommandContext& c, const juce::var& a)
             {
                 auto* m = findTrack (c.model.data(), a);

                 if (m == nullptr)
                     return CommandResult::fail ("Trilha de mixer não encontrada."_t);

                 m->mute = params::boolean (a, "on", ! m->mute);
                 return CommandResult::success();
             } });

    r.add ({ "mixer.setSolo", "Solo",
             schema ({ { "track", "string", true, "Id da trilha" }, { "on", "boolean", false, "true = solo; ausente = alterna" } }), true,
             [findTrack] (CommandContext& c, const juce::var& a)
             {
                 auto* m = findTrack (c.model.data(), a);

                 if (m == nullptr || m->isMaster())
                     return CommandResult::fail ("Trilha de mixer não encontrada (o master não tem solo)."_t);

                 m->solo = params::boolean (a, "on", ! m->solo);
                 return CommandResult::success();
             } });

    r.add ({ "mixer.setOutput", "Mudar saída da trilha"_t,
             schema ({ { "track", "string", true, "Id da trilha" }, { "output", "string", true, "Id da trilha de destino (mx_master = master)" } }), true,
             [findTrack] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 auto* m = findTrack (p, a);
                 const auto output = params::string (a, "output");

                 if (m == nullptr || m->isMaster())
                     return CommandResult::fail ("Trilha de mixer não encontrada (a saída do master é a placa de som)."_t);

                 if (p.findMixer (output) == nullptr)
                     return CommandResult::fail ("Trilha de destino não encontrada: "_t + output);

                 if (wouldLoop (p, m->id, output))
                     return CommandResult::fail ("Essa saída criaria um laço: o som voltaria para a própria trilha."_t);

                 m->output = output == masterTrackId ? juce::String() : output;
                 return CommandResult::success();
             } });

    r.add ({ "mixer.rename", "Renomear trilha",
             schema ({ { "track", "string", true, "Id da trilha" }, { "name", "string", true, "Nome novo" } }), true,
             [findTrack] (CommandContext& c, const juce::var& a)
             {
                 auto* m = findTrack (c.model.data(), a);
                 const auto name = params::string (a, "name").trim();

                 if (m == nullptr)
                     return CommandResult::fail ("Trilha de mixer não encontrada."_t);

                 if (name.isEmpty())
                     return CommandResult::fail ("O nome não pode ficar vazio."_t);

                 m->name = name;
                 return CommandResult::success();
             } });

    //==========================================================================
    // Edição e telas
    // Desfazer ou refazer que falha: diz o motivo quando o passo existe mas a foto dele não abriu (o registro
    // guarda em lastHistoryError); "Nada para ..." só quando não havia passo mesmo.
    const auto historyFail = [] (const CommandRegistry& reg, const char* nothing)
    {
        const auto why = reg.lastHistoryError();
        return CommandResult::fail (why.isNotEmpty() ? why : juce::String::fromUTF8 (nothing));
    };

    r.add ({ "edit.undo", "Desfazer", schema ({}), false,
             [&r, historyFail] (CommandContext&, const juce::var&)
             {
                 return r.undo() ? CommandResult::success() : historyFail (r, "Nada para desfazer.");
             } });

    r.add ({ "edit.redo", "Refazer", schema ({}), false,
             [&r, historyFail] (CommandContext&, const juce::var&)
             {
                 return r.redo() ? CommandResult::success() : historyFail (r, "Nada para refazer.");
             } });

    // Ctrl+Z do FL: desfaz a última edição; apertado de novo, refaz (alterna entre os dois estados).
    r.add ({ "edit.undoToggle", "Desfazer ou refazer a última edição"_t, schema ({}), false,
             [&r, historyFail, undid = std::make_shared<bool> (false)] (CommandContext&, const juce::var&)
             {
                 if (*undid && r.canRedo())
                 {
                     *undid = false;
                     return r.redo() ? CommandResult::success() : historyFail (r, "Nada para refazer.");
                 }

                 *undid = r.undo();
                 return *undid ? CommandResult::success() : historyFail (r, "Nada para desfazer.");
             } });

    r.add ({ "view.toggle", "Mostrar ou esconder painel",
             schema ({ { "panel", "string", true, "playlist, channelRack, pianoRoll, projects (tela Projetos), mixer, sounds (navegador de sons) ou plugins"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 c.app.togglePanel (params::string (a, "panel"));
                 return CommandResult::success();
             } });
}

} // namespace whynot
