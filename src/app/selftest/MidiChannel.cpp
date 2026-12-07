// Autoteste do MIDI de um canal só (07/12; docs/pesquisa-comunidade-2026-12.md, "exportar MIDI de um clipe só"):
// - project.exportMidi com "channels": só as faixas pedidas, por id ou por nome, no padrão e na música inteira;
// - canal que não existe, lista vazia e canal sem notas: recusados com explicação; sem "channels", todos como antes;
// - o caminho da tela (ChannelRack::exportChannelMidi, o item "Exportar o MIDI só deste canal") e uma captura do
//   piano roll com o MIDI exportado importado de volta num canal novo (midi-canal-importado.png).

#include "SelfTestKit.h"
#include "../../ui/ChannelRack.h"
#include "../../ui/PianoRoll.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    struct MidiRead
    {
        bool ok = false;
        juce::StringArray names;   // o nome de cada faixa com notas
        int notes = 0;
    };

    MidiRead readMidi (const juce::File& file)
    {
        MidiRead r;
        juce::MidiFile midi;
        juce::FileInputStream in (file);

        if (! in.openedOk() || ! midi.readFrom (in))
            return r;

        r.ok = true;

        for (int t = 1; t < midi.getNumTracks(); ++t)   // a 0 é a do andamento
        {
            juce::String name;

            for (auto* e : *midi.getTrack (t))
            {
                if (e->message.isTrackNameEvent())
                    name = e->message.getTextFromTextMetaEvent();

                r.notes += e->message.isNoteOn() ? 1 : 0;
            }

            r.names.add (name);
        }

        return r;
    }

    bool savePng (juce::Component& c, const juce::File& file)
    {
        juce::Image image (juce::Image::ARGB, juce::jmax (1, c.getWidth()), juce::jmax (1, c.getHeight()), true);
        {
            juce::Graphics g (image);
            g.fillAll (theme::colour::panel);
            g.drawImageAt (c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f), 0, 0);
        }
        file.deleteFile();

        if (juce::FileOutputStream out (file); out.openedOk())
        {
            juce::PNGImageFormat png;
            return png.writeImageToStream (image, out) && image.getWidth() > 0;
        }

        return false;
    }
}

void runMidiChannelSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto folder = ctx.work.getChildFile ("MidiCanal");
    folder.deleteRecursively();
    folder.createDirectory();

    rep.section ("MIDI de um canal só (pesquisa da comunidade, 07/12)"_t);

    app.run ("project.new");
    const auto kick = channelId (model.get(), "Kick");
    const auto hat = channelId (model.get(), "Hat");
    const auto bass = channelId (model.get(), "808");
    setGrid (app, kick, "x---x---x---x---");
    setGrid (app, hat, "x-x-x-x-x-x-x-x-");
    addNotes (app, bass, { noteVar (0.0, 1.0, 36, false), noteVar (2.0, 1.0, 39, false) });
    rep.check (kick.isNotEmpty() && hat.isNotEmpty() && bass.isNotEmpty(), "kit com kick (4), hat (8) e 808 (2 notas)"_t);

    // sem "channels": todas as faixas, como antes
    const auto all = folder.getChildFile ("tudo.mid");
    auto res = app.run ("project.exportMidi", args ({ { "path", all.getFullPathName() }, { "what", "pattern" } }));
    auto m = readMidi (all);
    rep.check (res.ok && m.ok && m.names.size() == 3 && m.notes == 14, "sem canais escolhidos: as 3 faixas com notas ("_t + m.names.joinIntoString (", ") + ")");

    // só o 808, pelo id
    const auto only808 = folder.getChildFile ("so-808.mid");
    res = app.run ("project.exportMidi", args ({ { "path", only808.getFullPathName() }, { "what", "pattern" }, { "channels", juce::Array<juce::var> { bass } } }));
    m = readMidi (only808);
    rep.check (res.ok && m.ok && m.names == juce::StringArray { "808" } && m.notes == 2,
               "só o 808: 1 faixa, 2 notas ("_t + m.names.joinIntoString (", ") + ", " + juce::String (m.notes) + " notas)"
                   + (res.ok ? juce::String() : ": " + res.error));

    // dois canais pelo nome, repetido não duplica
    const auto drums = folder.getChildFile ("bateria.mid");
    res = app.run ("project.exportMidi", args ({ { "path", drums.getFullPathName() }, { "what", "pattern" },
                                                 { "channels", juce::Array<juce::var> { "Kick", "Hat", kick } } }));
    m = readMidi (drums);
    rep.check (res.ok && m.ok && m.names.size() == 2 && m.names.contains ("Kick") && m.names.contains ("Hat") && m.notes == 12,
               "Kick e Hat pelo nome (e o kick de novo pelo id): 2 faixas, 12 notas"_t);

    // na música inteira: o 808 num bloco de 2 compassos com o padrão de 1 compasso = as notas duas vezes
    app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "length", 2 }, { "unit", "bars" } }));
    const auto song = folder.getChildFile ("808-musica.mid");
    res = app.run ("project.exportMidi", args ({ { "path", song.getFullPathName() }, { "what", "song" }, { "channels", juce::Array<juce::var> { "808" } } }));
    m = readMidi (song);
    rep.check (res.ok && m.ok && m.names == juce::StringArray { "808" } && m.notes == 4, "só o 808 na música inteira: "_t + juce::String (m.notes) + " notas");

    // pedidos errados: nada é gravado
    const auto bad = folder.getChildFile ("nao.mid");
    const auto clap = channelId (model.get(), "Clap");
    const bool refused = ! app.run ("project.exportMidi", args ({ { "path", bad.getFullPathName() }, { "channels", juce::Array<juce::var> { "ch_nao_existe" } } })).ok
                      && ! app.run ("project.exportMidi", args ({ { "path", bad.getFullPathName() }, { "channels", juce::Array<juce::var>() } })).ok
                      && (clap.isEmpty() || ! app.run ("project.exportMidi", args ({ { "path", bad.getFullPathName() }, { "what", "pattern" },
                                                                                       { "channels", juce::Array<juce::var> { clap } } })).ok);
    rep.check (refused && ! bad.exists(), "canal que não existe, lista vazia e canal sem notas: recusados, sem arquivo"_t);

    // a tela: o item do menu do canal (depois de escolher o arquivo) e a volta do MIDI num canal novo, com captura
    theme::LookAndFeel laf;
    juce::Component host;
    host.setLookAndFeel (&laf);
    host.setSize (1400, 700);
    {
        app.run ("transport.setSongMode", args ({ { "on", false } }));
        ChannelRack rack (app);
        host.addAndMakeVisible (rack);
        rack.setBounds (0, 0, 1400, 400);
        rack.refresh (model.get());

        juce::String status;
        rack.onStatus = [&status] (const juce::String& s, bool) { status = s; };
        const auto fromRack = folder.getChildFile ("pelo-rack");   // sem extensão: o .mid entra sozinho
        const bool ok = rack.exportChannelMidi (bass, fromRack);
        m = readMidi (fromRack.withFileExtension ("mid"));
        rep.check (ok && m.names == juce::StringArray { "808" } && m.notes == 2 && status.contains ("pelo-rack.mid"),
                   "pelo menu do canal: só o 808 em pelo-rack.mid ("_t + status + ")");
        host.removeChildComponent (&rack);

        // o MIDI volta num canal novo do WHYNOT Synth e aparece no piano roll
        const auto synth = app.run ("channel.addSynth");
        const auto target = synth.ok ? synth.value["channel"].toString() : juce::String();
        const auto imported = target.isNotEmpty() ? app.run ("pianoroll.importMidi", args ({ { "channel", target }, { "path", fromRack.withFileExtension ("mid").getFullPathName() } }))
                                                  : CommandResult::fail ("sem canal novo");
        PianoRoll roll (app);
        host.addAndMakeVisible (roll);
        roll.setBounds (host.getLocalBounds());
        roll.setChannel (target);
        roll.refresh (model.get());
        rep.check (imported.ok, "o MIDI do 808 volta num canal novo pelo Importar MIDI"_t + (imported.ok ? juce::String() : ": " + imported.error));
        rep.check (savePng (roll, ctx.work.getChildFile ("midi-canal-importado.png")), "captura do piano roll com o MIDI do canal (midi-canal-importado.png)"_t);
        host.removeChildComponent (&roll);
    }
    host.setLookAndFeel (nullptr);
}

} // namespace whynot::selftest
