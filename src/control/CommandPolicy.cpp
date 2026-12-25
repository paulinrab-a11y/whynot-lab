#include "CommandPolicy.h"

#include "ControlPolicy.h"

#include <algorithm>
#include <array>

namespace whynot::control
{

namespace
{
    struct Entry
    {
        std::string_view id;
        CommandRule rule;
    };

    // o padrão de CommandRule é confirmar; ok() é o livre
    constexpr CommandRule ok()   { CommandRule r; r.risk = Risk::free; return r; }

    constexpr CommandRule reading (std::string_view param)
    {
        CommandRule r;
        r.risk = Risk::free;
        r.path = { param, Access::read, {} };
        return r;
    }

    constexpr CommandRule writing (std::string_view param, std::string_view extension)
    {
        CommandRule r;
        r.risk = Risk::free;
        r.path = { param, Access::write, extension };
        return r;
    }

    constexpr CommandRule confirm (std::string_view why)
    {
        CommandRule r;
        r.risk = Risk::confirm;
        r.why = why;
        return r;
    }

    constexpr CommandRule blocked (std::string_view why)
    {
        CommandRule r;
        r.risk = Risk::blocked;
        r.why = why;
        return r;
    }

    // Mais um parâmetro de caminho no comando: no `path` se ele está vago (regra que confirma), senão no
    // primeiro `more` vago. Sem vaga, a tabela não compila (o throw não é constante): aumente o maxPathParams.
    constexpr CommandRule also (CommandRule r, PathParam p)
    {
        if (r.path.name.empty())
        {
            r.path = p;
            return r;
        }

        for (auto& slot : r.more)
        {
            if (slot.name.empty())
            {
                slot = p;
                return r;
            }
        }

        throw "parâmetros de caminho demais num comando";
    }

    constexpr PathParam reads (std::string_view param)          { return { param, Access::read, {} }; }
    constexpr PathParam readsList (std::string_view param)      { PathParam p = reads (param); p.list = true; return p; }
    constexpr PathParam readsRelative (std::string_view param)  { PathParam p = reads (param); p.relative = true; return p; }
    constexpr PathParam readsIfPath (std::string_view param)    { PathParam p = reads (param); p.whenPathLike = true; return p; }

    constexpr CommandRule unsaved (CommandRule r)      { r.confirmIfUnsaved = true; return r; }
    constexpr CommandRule overProject (CommandRule r)  { r.savesProject = true; return r; }
    constexpr CommandRule intoFolder (CommandRule r)   { r.writesIntoFolder = true; return r; }

    constexpr std::string_view thirdParty  = "abre um plugin VST3 de terceiros dentro do app; se ele cair, o app cai junto";
    constexpr std::string_view scanAll     = "roda todos os plugins VST3 das pastas, um por um";
    constexpr std::string_view pcSetting   = "muda uma configuração do seu computador, fora do projeto";
    constexpr std::string_view stemsModel  = "baixa da internet o modelo de separação de stems (84 MB, uma vez só)";
    constexpr std::string_view recording   = "a gravação fica com você: ela liga a entrada da placa de som";
    constexpr std::string_view preference  = "grava uma preferência sua (favoritos, a tag do produtor), fora do projeto";
    constexpr std::string_view libraryData = "muda a biblioteca da tela Projetos (pastas, combos, tags), fora do projeto";
    constexpr std::string_view userPresets = "grava ou apaga um preset ou uma cadeia sua no disco, fora do projeto";
    constexpr std::string_view userTemplates = "grava ou apaga um template de projeto seu no disco, fora do projeto";

    // Em ordem alfabética (o static_assert abaixo confere). Os motivos vão para a IA e para a tela.
    constexpr std::array table {
        Entry { "arrangement.add",            ok() },   // arranjos alternativos (08/12): desfazem num passo
        Entry { "arrangement.delete",         ok() },
        Entry { "arrangement.list",           ok() },
        Entry { "arrangement.rename",         ok() },
        Entry { "arrangement.select",         ok() },
        Entry { "audio.analyzeNotes",         ok() },   // afinação nota a nota (27/10)
        Entry { "audio.cancelBackground",     ok() },   // fluidez (23/12): cancela a análise ou o render de fundo
        Entry { "audio.cancelStems",          ok() },   // separação de stems (06/12)
        Entry { "audio.clearNoteTune",        ok() },   // afinação nota a nota (27/10)
        Entry { "audio.consolidate",          ok() },
        Entry { "audio.declip",               ok() },   // 12/12: escreve um WAV ao lado, o original fica
        Entry { "audio.detectBpm",            ok() },
        Entry { "audio.detectKey",            reading ("path") },   // um WAV ou MP3 no lugar do canal
        Entry { "audio.deverb",               ok() },   // 12/12: escreve um WAV ao lado, o original fica
        Entry { "audio.devices",              ok() },
        Entry { "audio.downloadStemsModel",   confirm (stemsModel) },   // separação de stems (06/12)
        Entry { "audio.editNotes",            ok() },   // afinação nota a nota (27/10)
        Entry { "audio.extractGroove",        ok() },
        Entry { "audio.findSilence",          ok() },
        Entry { "audio.matchBpm",             ok() },
        Entry { "audio.mergeNotes",           ok() },   // afinação nota a nota (27/10)
        Entry { "audio.normalize",            ok() },
        Entry { "audio.performance",          ok() },
        Entry { "audio.quantize",             ok() },   // quantizar áudio (10/12)
        Entry { "audio.removeSilence",        ok() },
        Entry { "audio.resetXruns",           ok() },
        Entry { "audio.reverse",              ok() },
        Entry { "audio.separateStems",        reading ("path") },   // separação de stems (06/12): os WAVs ao lado
        Entry { "audio.setDevice",            blocked (pcSetting) },
        Entry { "audio.setFades",             ok() },
        Entry { "audio.setGain",              ok() },
        Entry { "audio.setGainCurve",         ok() },   // curva de ganho no bloco (10/12)
        Entry { "audio.setNoteTune",          ok() },   // afinação nota a nota (27/10)
        Entry { "audio.setPitch",             ok() },
        Entry { "audio.setProperties",        ok() },   // playlist fatia 6 (27/10, noite): o painel do bloco
        Entry { "audio.splitNote",            ok() },   // afinação nota a nota (27/10)
        Entry { "audio.stemsStatus",          ok() },   // separação de stems (06/12)
        Entry { "audio.toMidi",               reading ("path") },
        Entry { "audio.tuneToScale",          ok() },   // afinação nota a nota (27/10)
        Entry { "audio.warpToProject",        ok() },
        Entry { "automation.addLane",         ok() },
        Entry { "automation.capture",         ok() },   // (22/12) o que a pessoa mexeu tocando vira curva, com desfazer
        Entry { "automation.list",            ok() },
        Entry { "automation.recordPass",      ok() },   // (26/10) uma passada gravada, com desfazer
        Entry { "automation.removeLane",      ok() },
        Entry { "automation.repeat",          ok() },   // (22/12) clip: o trecho repete ligado, com desfazer
        Entry { "automation.setPoints",       ok() },
        Entry { "automation.setRecording",    ok() },   // (26/10) só o modo; quem mexe nos controles é a pessoa
        Entry { "automation.setTension",      ok() },   // (26/10)
        Entry { "automation.shape",           ok() },   // (07/12) forma pronta num trecho, com desfazer
        Entry { "automation.targets",         ok() },
        Entry { "automation.unlinkClips",     ok() },   // (22/12) solta os clips; os pontos ficam
        Entry { "browser.find",               also (reading ("folder"), reads ("similarTo")) },   // similarTo: o som de referência (08/12)
        Entry { "browser.info",               reading ("path") },
        Entry { "browser.preview",            reading ("path") },
        Entry { "browser.setTags",            also (confirm (preference), readsList ("paths")) },   // grava tags-sons.json
        Entry { "browser.stopPreview",        ok() },
        Entry { "browser.tags",               reading ("path") },
        Entry { "channel.addAudio",           reading ("path") },
        Entry { "channel.addKit",             reading ("folder") },
        Entry { "channel.addLayer",           reading ("path") },
        Entry { "channel.addPiano",           ok() },
        Entry { "channel.addPlugin",          confirm (thirdParty) },
        Entry { "channel.addSampler",         reading ("path") },
        Entry { "channel.addSlicer",          reading ("path") },
        Entry { "channel.addSynth",           ok() },
        Entry { "channel.detectRoot",         ok() },
        Entry { "channel.duplicate",          ok() },   // duplicar canal (12/12)
        Entry { "channel.layers",             ok() },
        Entry { "channel.remove",             ok() },
        Entry { "channel.removeLayer",        ok() },
        Entry { "channel.rename",             ok() },
        Entry { "channel.renderInPlace",      ok() },
        Entry { "channel.setBendRange",       ok() },
        Entry { "channel.setChoke",           ok() },
        Entry { "channel.setColour",          ok() },   // a cor do canal (07/12)
        Entry { "channel.setCutItself",       ok() },
        Entry { "channel.setFrozen",          ok() },
        Entry { "channel.setGlide",           ok() },
        Entry { "channel.setGroove",          ok() },   // swing e humanizar das notas (29/10): só o projeto
        Entry { "channel.setLayer",           reading ("path") },
        Entry { "channel.setMono",            ok() },
        Entry { "channel.setMute",            ok() },
        Entry { "channel.setNoteName",        ok() },   // nomes de nota (12/12): só o projeto
        Entry { "channel.setOneShot",         ok() },
        Entry { "channel.setOutput",          ok() },
        Entry { "channel.setSample",          reading ("path") },
        Entry { "channel.setSampler",         ok() },
        Entry { "channel.setSwing",           ok() },
        Entry { "channel.slice",              ok() },
        Entry { "channel.slicesToPianoRoll",  ok() },
        Entry { "edit.redo",                  ok() },   // a ponte só deixa refazer passo da IA
        Entry { "edit.undo",                  ok() },   // e só desfazer passo da IA
        Entry { "edit.undoToggle",            blocked ("é o Ctrl+Z da tela, que alterna sozinho; a IA usa edit.undo e edit.redo") },
        Entry { "export.cancel",              ok() },   // exportação em segundo plano (extra-onda1): só para
        Entry { "export.producerTag",         ok() },
        Entry { "export.setProducerTag",      also (confirm (preference), reads ("path")) },
        Entry { "export.status",              ok() },   // e só lê
        Entry { "favorites.list",             ok() },
        Entry { "favorites.set",              also (confirm (preference), readsIfPath ("id")) },   // sample e folder: o id é o caminho
        Entry { "favorites.toggle",           also (confirm (preference), readsIfPath ("id")) },
        Entry { "fx.list",                    ok() },
        Entry { "ideas.detectChords",         ok() },
        Entry { "ideas.generate",             ok() },
        Entry { "ideas.options",              ok() },
        Entry { "ideas.parse",                ok() },
        Entry { "ideas.progressions",         ok() },
        Entry { "library.addFolder",          also (confirm (libraryData), reads ("path")) },
        Entry { "library.comboAdd",           also (confirm (libraryData), reads ("path")) },
        Entry { "library.comboCreate",        confirm (libraryData) },
        Entry { "library.comboDelete",        confirm (libraryData) },
        Entry { "library.comboLatest",        ok() },
        Entry { "library.comboMove",          confirm (libraryData) },
        Entry { "library.comboNote",          confirm (libraryData) },
        Entry { "library.comboPlay",          ok() },
        Entry { "library.comboRemove",        confirm (libraryData) },
        Entry { "library.comboRename",        confirm (libraryData) },
        Entry { "library.combos",             ok() },
        Entry { "library.deck",               ok() },
        Entry { "library.list",               ok() },
        Entry { "library.loadDeck",           reading ("path") },
        Entry { "library.loop",               ok() },
        Entry { "library.matchLoudness",      ok() },
        Entry { "library.pause",              ok() },
        Entry { "library.play",               reading ("path") },
        Entry { "library.refresh",            also (ok(), readsList ("folders")) },   // varre cada pasta da lista
        Entry { "library.removeFolder",       also (confirm (libraryData), reads ("path")) },
        Entry { "library.renderPending",      ok() },
        Entry { "library.renderPreview",      reading ("path") },
        Entry { "library.search",             ok() },
        Entry { "library.seek",               ok() },
        Entry { "library.setActive",          ok() },
        Entry { "library.setMeta",            also (confirm (libraryData), reads ("path")) },
        Entry { "library.setSync",            ok() },
        Entry { "library.stop",               ok() },
        Entry { "library.switchDeck",         ok() },
        Entry { "library.toggleVersions",     reading ("path") },
        Entry { "live.note",                  blocked ("nota ao vivo fica pendurada se o \"solta\" não chegar; para ouvir, use o render_preview") },
        Entry { "live.setScaleSnap",          ok() },   // encaixar na escala ao tocar (08/12)
        Entry { "midi.cancelLearn",           ok() },
        Entry { "midi.inputs",                ok() },
        Entry { "midi.learn",                 ok() },
        Entry { "midi.map",                   ok() },
        Entry { "midi.mappings",              ok() },
        Entry { "midi.setInputEnabled",       blocked (pcSetting) },
        Entry { "midi.setLiveChannel",        ok() },
        Entry { "midi.unmap",                 ok() },
        Entry { "mixer.addInsert",            ok() },
        Entry { "mixer.addPluginInsert",      confirm (thirdParty) },
        Entry { "mixer.addTrack",             ok() },
        Entry { "mixer.applyStyle",           ok() },
        Entry { "mixer.compare",              ok() },
        Entry { "mixer.deleteChain",          confirm (userPresets) },
        Entry { "mixer.deleteInsertPreset",   confirm (userPresets) },
        Entry { "mixer.duck",                 ok() },   // sidechain em um clique (12/12)
        Entry { "mixer.group",                ok() },   // grupos (04/12)
        Entry { "mixer.insertAB",             ok() },   // A/B do efeito (leva 51): só o projeto
        Entry { "mixer.linkController",       ok() },   // controlador de pico (12/12): só o projeto
        Entry { "mixer.listChains",           ok() },
        Entry { "mixer.loadChain",            ok() },
        Entry { "mixer.loadInsertPreset",     ok() },
        Entry { "mixer.macros",               ok() },
        Entry { "mixer.mapMacro",             ok() },
        Entry { "mixer.moveInsert",           ok() },
        Entry { "mixer.removeInsert",         ok() },
        Entry { "mixer.removeSend",           ok() },
        Entry { "mixer.removeTrack",          ok() },
        Entry { "mixer.rename",               ok() },
        Entry { "mixer.saveChain",            confirm (userPresets) },
        Entry { "mixer.saveInsertPreset",     confirm (userPresets) },
        Entry { "mixer.setCollapsed",         ok() },
        Entry { "mixer.setFormula",           ok() },   // controlador de fórmula (20/12): só o projeto
        Entry { "mixer.setFrozen",            ok() },
        Entry { "mixer.setInsertBypass",      ok() },
        Entry { "mixer.setInsertParam",       ok() },
        Entry { "mixer.setInsertSidechain",   ok() },
        Entry { "mixer.setMacro",             ok() },
        Entry { "mixer.setMute",              ok() },
        Entry { "mixer.setOutput",            ok() },
        Entry { "mixer.setPan",               ok() },
        Entry { "mixer.setRole",              ok() },
        Entry { "mixer.setSend",              ok() },
        Entry { "mixer.setSolo",              ok() },
        Entry { "mixer.setVolume",            ok() },
        Entry { "mixer.showInsert",           ok() },
        Entry { "mixer.soloInsert",           ok() },   // solo de um insert (10/12): só no motor
        Entry { "mixer.ungroup",              ok() },
        Entry { "mixer.unmapMacro",           ok() },
        Entry { "pattern.add",                ok() },
        Entry { "pattern.clone",              ok() },
        Entry { "pattern.rename",             ok() },
        Entry { "pattern.select",             ok() },
        Entry { "pattern.setLength",          ok() },
        Entry { "piano.listPresets",          ok() },
        Entry { "piano.setPreset",            ok() },
        Entry { "piano.status",               ok() },
        Entry { "pianoroll.addNotes",         ok() },
        Entry { "pianoroll.clear",            ok() },
        Entry { "pianoroll.compTake",         ok() },   // comping de MIDI (10/12)
        Entry { "pianoroll.followRhythm",     ok() },   // o 808 no ritmo do kick (12/12)
        Entry { "pianoroll.importMidi",       reading ("path") },
        Entry { "pianoroll.inspectMidi",      reading ("path") },
        Entry { "pianoroll.loopTakes",        ok() },   // comping de MIDI (10/12)
        Entry { "pianoroll.removeNotes",      ok() },
        Entry { "pianoroll.setNoteCurve",     ok() },
        Entry { "pianoroll.stepRecord",       ok() },   // gravação passo a passo (07/12): só o estado, as notas vão pelo addNotes
        Entry { "pianoroll.stepsToNotes",     ok() },
        Entry { "pianoroll.transform",        ok() },
        Entry { "pianoroll.updateNotes",      ok() },
        Entry { "playlist.addItem",           also (reading ("path"), readsRelative ("file")) },   // file: o consolidado do bloco
        Entry { "playlist.addMarker",         ok() },
        Entry { "playlist.addTrack",          ok() },
        Entry { "playlist.chopItem",          ok() },
        Entry { "playlist.clear",             ok() },
        Entry { "playlist.cutAt",             ok() },
        Entry { "playlist.gotoMarker",        ok() },   // playlist fatia 6: só a agulha
        Entry { "playlist.groupLanes",        ok() },   // pastas (04/12)
        Entry { "playlist.insertSpace",       ok() },
        Entry { "playlist.moveTrack",         ok() },
        Entry { "playlist.removeItem",        ok() },
        Entry { "playlist.removeMarker",      ok() },
        Entry { "playlist.removeSpace",       ok() },
        Entry { "playlist.removeTrack",       ok() },
        Entry { "playlist.renameTrack",       ok() },
        Entry { "playlist.selectMarkers",     ok() },   // playlist fatia 6: o trecho e o laço
        Entry { "playlist.setLaneCollapsed",  ok() },
        Entry { "playlist.setLaneFolder",     ok() },
        Entry { "playlist.setLaneInput",      blocked (recording) },
        Entry { "playlist.setTrack",          ok() },
        Entry { "playlist.splitByChannel",    ok() },   // bloco por canal (16/11): só o modelo
        Entry { "playlist.splitItem",         ok() },
        Entry { "playlist.stretchItem",       ok() },
        Entry { "playlist.ungroupLanes",      ok() },
        Entry { "playlist.updateItem",        ok() },
        Entry { "playlist.updateMarker",      ok() },
        Entry { "plugin.openEditor",          ok() },
        Entry { "plugin.parameters",          ok() },
        Entry { "plugin.setOnTop",            ok() },   // janela do plugin na frente (09/12)
        Entry { "plugin.setParameter",        ok() },
        Entry { "plugins.blocked",            ok() },
        Entry { "plugins.list",               ok() },
        Entry { "plugins.scan",               confirm (scanAll) },
        Entry { "plugins.setFolders",         blocked (pcSetting) },
        Entry { "plugins.setIsolated",        blocked (pcSetting) },   // plugin isolado (item 11): fica no plugins.xml
        Entry { "plugins.unblock",            blocked ("libera um plugin que já travou ou derrubou o app") },
        Entry { "project.autosave",           ok() },
        Entry { "project.checkLoudness",      ok() },   // checar o volume (12/12): só renderiza num arquivo temporário e mede
        Entry { "project.checkMix",           ok() },   // checar a mix (12/12): o volume e o mono num render só
        Entry { "project.checkMono",          ok() },   // checar o mono (12/12): idem
        Entry { "project.cleanup",            ok() },   // limpar o projeto (07/12): um passo de desfazer
        Entry { "project.exportFlac",         writing ("path", ".flac") },   // FLAC (10/12)
        Entry { "project.exportMidi",         writing ("path", ".mid") },
        Entry { "project.exportMp3",          writing ("path", ".mp3") },
        Entry { "project.exportOgg",          writing ("path", ".ogg") },    // OGG Vorbis (10/12)
        Entry { "project.exportPack",         also (intoFolder (writing ("folder", {})), reads ("tag")) },   // tag: o áudio que o MP3 leva
        Entry { "project.exportStems",        intoFolder (writing ("folder", {})) },
        Entry { "project.exportWav",          writing ("path", ".wav") },
        Entry { "project.importFrom",         reading ("path") },
        Entry { "project.new",                unsaved (ok()) },
        Entry { "project.open",               unsaved (reading ("path")) },
        Entry { "project.producerTag",        ok() },   // tag de produtor do projeto (item 31, 07/12)
        Entry { "project.rename",             ok() },
        Entry { "project.resample",           ok() },
        Entry { "project.save",               overProject (writing ("path", ".wnl")) },
        Entry { "project.saveNewVersion",     ok() },   // nunca grava por cima: pula os nomes que existem
        Entry { "project.setKey",             ok() },
        Entry { "project.setProducerTag",     reading ("path") },   // tag de produtor do projeto (item 31, 07/12): o projeto, com desfazer
        Entry { "project.setSwing",           ok() },   // o swing global do rack (29/10)
        Entry { "record.arm",                 blocked (recording) },
        Entry { "record.cancel",              blocked (recording) },
        Entry { "record.captureAudio",        ok() },   // gravador sempre ligado (07/12)
        Entry { "record.captureMidi",         ok() },
        Entry { "record.commitTake",          blocked (recording) },
        Entry { "record.guide",               ok() },
        Entry { "record.inputDevices",        ok() },
        Entry { "record.note",                blocked (recording) },
        Entry { "record.saveMaster",          ok() },   // (23/12) WAV dos últimos 60 s do master, na pasta das gravações
        Entry { "record.setCountIn",          blocked (pcSetting) },
        Entry { "record.setHeadphones",       blocked (pcSetting) },
        Entry { "record.setInput",            blocked (pcSetting) },
        Entry { "record.setInputDevice",      blocked (pcSetting) },
        Entry { "record.setLatency",          blocked (pcSetting) },
        Entry { "record.setLogger",           ok() },   // gravador sempre ligado (07/12)
        Entry { "record.setLowLatency",       blocked (pcSetting) },
        Entry { "record.setMic",              blocked (pcSetting) },
        Entry { "record.setMonitor",          blocked (recording) },
        Entry { "record.setPunch",            ok() },
        Entry { "record.state",               ok() },
        Entry { "record.voice",               blocked (recording) },
        Entry { "shortcuts.list",             ok() },
        Entry { "shortcuts.set",              blocked (pcSetting) },
        Entry { "shortcuts.setPreset",        blocked (pcSetting) },
        Entry { "steps.clear",                ok() },
        Entry { "steps.fill",                 ok() },   // preencher a cada N passos (10/12)
        Entry { "steps.ramp",                 ok() },   // rampa de força nos passos (11/12)
        Entry { "steps.set",                  ok() },
        Entry { "steps.setGrid",              ok() },
        Entry { "steps.setResolution",        ok() },   // passos em tercina (07/12)
        Entry { "steps.shift",                ok() },   // girar os passos (10/12)
        Entry { "steps.transform",            ok() },   // espelhar e inverter os passos (11/12)
        Entry { "synth.listPresets",          ok() },
        Entry { "synth.loadPreset",           ok() },
        Entry { "synth.params",               ok() },
        Entry { "synth.randomize",            ok() },
        Entry { "synth.setFavorite",          confirm ("grava nos favoritos do synth, fora do projeto") },
        Entry { "synth.setParam",             ok() },
        Entry { "takes.choose",               ok() },
        Entry { "takes.cut",                  ok() },
        Entry { "takes.list",                 ok() },
        Entry { "template.choose",            ok() },                       // só abre a escolha na tela
        Entry { "template.delete",            confirm (userTemplates) },    // vai para Templates/apagados
        Entry { "template.list",              ok() },
        Entry { "template.new",               unsaved (ok()) },             // larga o projeto aberto, como o project.new
        Entry { "template.save",              confirm (userTemplates) },    // grava em <dados>/Templates
        Entry { "template.saveDialog",        ok() },                       // só abre o pedido do nome na tela
        Entry { "template.setDefault",        confirm (preference) },       // muda o "novo projeto" do app
        Entry { "transport.play",             ok() },
        Entry { "transport.playFrom",         ok() },
        Entry { "transport.record",           blocked (recording) },
        Entry { "transport.setBpm",           ok() },
        Entry { "transport.setLoop",          ok() },
        Entry { "transport.setMetronome",     ok() },
        Entry { "transport.setPatternStart",  ok() },   // o começo do play no PAT (29/10), como a agulha
        Entry { "transport.setPosition",      ok() },
        Entry { "transport.setSongMode",      ok() },
        Entry { "transport.setTimeSignature", ok() },
        Entry { "transport.stop",             ok() },
        Entry { "transport.togglePause",      ok() },
        Entry { "transport.togglePlay",       ok() },
        Entry { "view.toggle",                ok() },
    };

    constexpr bool sortedAndUnique()
    {
        for (std::size_t i = 1; i < table.size(); ++i)
            if (! (table[i - 1].id < table[i].id))
                return false;

        return true;
    }

    static_assert (sortedAndUnique(), "a tabela de CommandPolicy.cpp precisa ficar em ordem alfabética, sem repetir id");

    constexpr CommandRule unclassified = confirm ("comando novo, ainda sem classe de risco para a IA");
}

const CommandRule* findRule (std::string_view id) noexcept
{
    const auto it = std::lower_bound (table.begin(), table.end(), id, [] (const Entry& e, std::string_view v) { return e.id < v; });
    return (it != table.end() && it->id == id) ? &it->rule : nullptr;
}

const CommandRule& ruleFor (std::string_view id) noexcept
{
    const auto* rule = findRule (id);
    return rule != nullptr ? *rule : unclassified;
}

std::string_view riskName (Risk r) noexcept
{
    switch (r)
    {
        case Risk::free:     return "free";
        case Risk::blocked:  return "blocked";
        default:             return "confirm";
    }
}

//==============================================================================
namespace
{
    bool isSlash (char c) noexcept   { return c == '\\' || c == '/'; }

    /** Como o juce::File::isAbsolutePath no Windows: começa com barra, ou o segundo caractere é ':'. */
    bool looksAbsolute (std::string_view s) noexcept
    {
        return ! s.empty() && (isSlash (s[0]) || (s.size() >= 2 && s[1] == ':'));
    }

    PathsCheck refusePaths (std::string_view param, std::string_view reason)
    {
        PathsCheck c;
        c.ok = false;
        c.reason = "Caminho recusado (" + std::string (param) + "): " + std::string (reason);
        return c;
    }
}

PathsCheck checkPathArguments (const CommandRule& rule, const std::vector<PathArgument>& arguments,
                               const std::vector<std::string>& readRoots, const std::vector<std::string>& writeRoots,
                               std::string_view projectFolder)
{
    PathsCheck out;
    std::array<std::size_t, maxPathParams> perParam {};

    for (auto& arg : arguments)
    {
        const auto* param = rule.findPathParam (arg.param);

        if (param == nullptr)
            continue;

        if (arg.index >= 0 && ! param->list)
            return refusePaths (param->name, "o parâmetro é um caminho só, e veio uma lista.");

        if (arg.value.empty())
            continue;

        // o id de um favorito só é caminho em sample e folder: o que tem cara de caminho passa pelas regras
        if (param->whenPathLike && ! looksAbsolute (arg.value))
            continue;

        for (std::size_t i = 0; i < maxPathParams; ++i)
            if (rule.pathParam (i) == param && ++perParam[i] > maxPathsPerList)
                return refusePaths (param->name, "mais de 64 caminhos numa lista.");

        auto value = arg.value;

        if (param->relative && ! looksAbsolute (value))
        {
            if (projectFolder.empty())
                return refusePaths (param->name, "caminho relativo num projeto que ainda não foi salvo.");

            value = std::string (projectFolder) + "\\" + value;
        }

        const bool writes = param->access == Access::write;
        const auto checked = checkPath (value, writes ? writeRoots : readRoots);

        if (checked.verdict == PathVerdict::invalid)
            return refusePaths (param->name, checked.reason);

        out.paths.push_back ({ param->name, arg.index, param->access, checked.path, checked.verdict == PathVerdict::outside });
    }

    return out;
}

std::size_t ruleCount() noexcept                       { return table.size(); }
std::string_view ruleIdAt (std::size_t index) noexcept { return index < table.size() ? table[index].id : std::string_view(); }

} // namespace whynot::control
