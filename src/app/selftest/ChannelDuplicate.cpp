// Autoteste de duplicar canal (12/12; o hat com os mesmos passos para fazer a variação):
// - channel.duplicate: a cópia fica logo abaixo, com o mesmo som, os passos e as notas em todos os padrões e a grade
//   de tercina; ganha trilha própria com os efeitos (ids novos);
// - mexer na cópia não mexe no original; o som da cópia é o do original (o padrão com os dois soa o dobro);
// - canal que não existe falha; o desfazer tira a cópia e a trilha dela.

#include "SelfTestKit.h"
#include "../../library/ProjectImport.h"
#include "../../model/WnlFormat.h"

namespace whynot::selftest
{

void runChannelDuplicateSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto& work = ctx.work;

    rep.section ("Duplicar canal no channel rack (12/12)"_t);
    app.run ("project.new");
    app.run ("pattern.setLength", args ({ { "steps", 16 } }));
    const auto added = app.run ("channel.addSynth", args ({ { "name", "Hat" } }));
    const auto ch = added.value["channel"].toString();
    rep.check (ch.isNotEmpty(), "canal do WHYNOT Synth"_t);

    if (ch.isEmpty())
        return;

    // um efeito na trilha do hat, passos em tercina no padrão 1 e uma nota no padrão 2
    const auto track = model.get().findChannel (ch)->output;
    app.run ("mixer.addInsert", args ({ { "track", track }, { "type", "eq" } }));
    app.run ("steps.setResolution", args ({ { "channel", ch }, { "grid", "1/16t" } }));
    app.run ("steps.setGrid", args ({ { "channel", ch }, { "grid", "x.x.x.x.x.x.x.x.x.x.x.x." } }));
    const auto firstPattern = model.get().currentPattern;
    app.run ("pattern.add");
    app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "unit", "beats" }, { "notes", juce::Array<juce::var> { noteVar (0, 1, 72, false) } } }));
    app.run ("pattern.select", args ({ { "pattern", firstPattern } }));

    const int channelsBefore = (int) model.get().channels.size();
    const int mixerBefore = (int) model.get().mixer.size();
    const auto res = app.run ("channel.duplicate", args ({ { "channel", ch } }));
    const auto copyId = res.value["channel"].toString();
    const auto& p = model.get();
    const auto* copy = p.findChannel (copyId);

    const auto index = [&] (const juce::String& id)
    {
        for (size_t i = 0; i < p.channels.size(); ++i)
            if (p.channels[i].id == id)
                return (int) i;

        return -1;
    };

    rep.check (res.ok && copy != nullptr && copy->name == "Hat 2" && index (copyId) == index (ch) + 1
                   && (int) p.channels.size() == channelsBefore + 1 && copy->kind == p.findChannel (ch)->kind,
               "a cópia \"Hat 2\" fica logo abaixo do original, com o mesmo tipo de som"_t);

    const auto* copyTrack = copy != nullptr ? p.findMixer (copy->output) : nullptr;
    const auto* originalTrack = p.findMixer (track);
    rep.check (copyTrack != nullptr && copyTrack->id != track && copyTrack->autoFor == copyId && (int) p.mixer.size() == mixerBefore + 1
                   && copyTrack->inserts.size() == 1 && originalTrack != nullptr && originalTrack->inserts.size() == 1
                   && copyTrack->inserts[0].id != originalTrack->inserts[0].id && copyTrack->inserts[0].type == originalTrack->inserts[0].type,
               "trilha própria com o mesmo efeito (id novo)"_t);

    const auto* pat = p.currentPatternPtr();
    const auto* second = p.patterns.size() > 1 ? &p.patterns[1] : nullptr;
    rep.check (pat != nullptr && pat->steps.count (copyId) != 0 && pat->steps.at (copyId).size() == pat->steps.at (ch).size()
                   && pat->stepTicksFor (copyId) == 160 && pat->steps.at (copyId)[2].on && ! pat->steps.at (copyId)[1].on,
               "os passos em tercina vêm junto"_t);
    rep.check (second != nullptr && second->notesFor (copyId) != nullptr && second->notesFor (copyId)->size() == 1
                   && second->notesFor (copyId)->front().key == 72,
               "a nota do outro padrão vem junto"_t);

    // mexer na cópia não mexe no original
    app.run ("steps.set", args ({ { "channel", copyId }, { "index", 1 }, { "on", true } }));
    rep.check (model.get().currentPatternPtr()->steps.at (copyId)[1].on && ! model.get().currentPatternPtr()->steps.at (ch)[1].on,
               "ligar um passo na cópia não liga no original"_t);
    app.run ("edit.undo");

    // o som: o padrão com os dois canais soa como o original dobrado
    int files = 0;
    const auto render = [&]
    {
        const auto f = work.getChildFile ("duplicar_" + juce::String (++files) + ".wav");
        app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
        return readWav (f);
    };
    const auto both = render();
    app.run ("channel.setMute", args ({ { "channel", copyId }, { "on", true } }));
    const auto single = render();
    app.run ("channel.setMute", args ({ { "channel", copyId }, { "on", false } }));
    float worst = 0.0f;

    if (both.valid && single.valid && both.buffer.getNumSamples() == single.buffer.getNumSamples())
        for (int c = 0; c < both.buffer.getNumChannels(); ++c)
            for (int i = 0; i < both.buffer.getNumSamples(); ++i)
                worst = juce::jmax (worst, std::abs (both.buffer.getSample (c, i) - 2.0f * single.buffer.getSample (c, i)));

    rep.check (both.valid && single.valid && single.buffer.getMagnitude (0, single.buffer.getNumSamples()) > 0.01f && worst < 1.0e-3f,
               "a cópia soa igual ao original: os dois juntos = o original dobrado (erro máximo "_t + juce::String (worst, 6) + ")");

    rep.check (! app.run ("channel.duplicate", args ({ { "channel", "ch_nada" } })).ok, "canal que não existe falha"_t);
    for (int i = 0; i < 3; ++i)   // o mudo ligado e desligado no teste do som, depois o duplicar
        app.run ("edit.undo");

    rep.check (model.get().findChannel (copyId) == nullptr && (int) model.get().channels.size() == channelsBefore
                   && (int) model.get().mixer.size() == mixerBefore,
               "desfazer tira a cópia e a trilha dela"_t);

    // (31/12, leva 39) um controlador de pico que abre o filtro da trilha: na cópia e no importar, ele move o filtro da
    // trilha nova. Antes ficava ligado ao id do filtro do original: não movia nada, e o abrir do projeto apagava a ligação.
    {
        const auto peak = app.run ("mixer.addInsert", args ({ { "track", track }, { "type", "peak" } })).value["insert"].toString();
        const auto filter = app.run ("mixer.addInsert", args ({ { "track", track }, { "type", "filter" } })).value["insert"].toString();
        const bool linked = app.run ("mixer.linkController", args ({ { "track", track }, { "controller", peak }, { "insert", filter },
                                                                     { "param", "cutoff" } })).ok;
        auto followsOwnFilter = [] (const Project& p, const juce::String& mixerId)   // o pico e o filtro são os 2 últimos
        {
            const auto* mx = p.findMixer (mixerId);

            if (mx == nullptr || mx->inserts.size() < 2)
                return false;

            const auto& peakInsert = mx->inserts[mx->inserts.size() - 2];
            return peakInsert.targets.size() == 1 && peakInsert.targets[0].insert == mx->inserts.back().id;
        };

        const auto copyTrackId = app.run ("channel.duplicate", args ({ { "channel", ch } })).value["mixerTrack"].toString();
        const bool copyFollows = followsOwnFilter (model.get(), copyTrackId);

        library::ImportSource source;
        source.project = model.get();
        Project dest = model.get();
        library::ImportOptions options;
        options.patterns.add (firstPattern);
        library::ImportReport report;
        const bool imported = library::importInto (dest, source, options, report).wasOk() && ! report.tracks.isEmpty();
        bool importFollows = imported;

        for (auto& t : report.tracks)
            importFollows = importFollows && followsOwnFilter (dest, t);

        // a cadeia salva (Minhas cadeias) e carregada noutra trilha: o mesmo
        const juce::String chainName = "Autoteste pico e filtro"_t;
        const bool saved = app.run ("mixer.saveChain", args ({ { "track", track }, { "name", chainName } })).ok;
        const auto other = model.get().findChannel (app.run ("channel.addSynth").value["channel"].toString());
        const auto otherTrack = other != nullptr ? other->output : juce::String();
        const bool loaded = app.run ("mixer.loadChain", args ({ { "track", otherTrack }, { "name", chainName } })).ok;
        const bool chainFollows = saved && loaded && followsOwnFilter (model.get(), otherTrack);
        app.run ("mixer.deleteChain", args ({ { "name", chainName } }));

        // (31/12, leva 40) um .wnl antigo em que a trilha da cópia repete os ids dos efeitos do original (como saía antes
        // da #195): ao abrir, os efeitos repetidos ganham ids novos, e o controlador, a automação do corte e o MIDI learn
        // da cópia vão junto. Antes ficavam no id do efeito do original, que noutra trilha não acham nada.
        bool fileFollows = false;
        {
            Project old = model.get();
            const auto* orig = old.findMixer (track);
            auto* dup = old.findMixer (copyTrackId);

            if (orig != nullptr && dup != nullptr && dup->inserts.size() == orig->inserts.size() && orig->inserts.size() >= 2)
            {
                const auto origFilter = orig->inserts.back().id;

                for (size_t i = 0; i < dup->inserts.size(); ++i)
                    dup->inserts[i].id = orig->inserts[i].id;

                dup->inserts[dup->inserts.size() - 2].targets[0].insert = origFilter;
                old.automation.push_back ({ "au_autoteste", { "insert", copyTrackId, {}, origFilter, "cutoff" }, { { 0, 0.5f, 0.0f } }, {} });
                old.midiMap.push_back ({ 0, 74, "insert", copyTrackId, origFilter, "cutoff" });

                Project opened;
                const bool ok = wnl::fromJson (wnl::toJson (old), opened).wasOk();
                const auto* openedDup = opened.findMixer (copyTrackId);
                const auto dupFilter = openedDup != nullptr ? openedDup->inserts.back().id : juce::String();
                const auto* lane = opened.findLane ("au_autoteste");
                const bool midi = std::any_of (opened.midiMap.begin(), opened.midiMap.end(), [&] (const MidiLink& l)
                                               { return l.track == copyTrackId && l.insert == dupFilter && l.cc == 74; });

                fileFollows = ok && dupFilter != origFilter && followsOwnFilter (opened, copyTrackId) && followsOwnFilter (opened, track)
                              && lane != nullptr && lane->target.insert == dupFilter && midi;
            }
        }

        auto said = [] (bool ok) { return ok ? juce::String ("ok") : "solto"_t; };
        rep.check (fileFollows, "arquivo com os ids dos efeitos repetidos noutra trilha: ao abrir, o controlador, a automação e o "_t
                                "MIDI learn daquela trilha seguem o id novo ("_t + said (fileFollows) + ")");
        rep.check (linked && followsOwnFilter (model.get(), track) && copyFollows && importFollows && chainFollows,
                   "controlador de pico ligado ao filtro: a cópia do canal, o canal importado e a cadeia carregada movem o filtro da "
                   "trilha deles (cópia "_t + said (copyFollows) + ", importado " + said (importFollows) + ", cadeia " + said (chainFollows)
                       + "; antes ficavam ligados ao filtro do original)");
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
