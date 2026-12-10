// Autoteste do arpejador do piano roll (07/12; docs/pesquisa-comunidade-2026-12.md):
// - pianoroll.transform op=arp: sobe, desce, vai e volta, ao acaso com semente, oitavas, velocidades e gate;
// - só os acordes escolhidos mudam; nota solta e notas mudas ficam; desfazer volta o acorde num passo;
// - parâmetros errados são recusados sem mexer em nada;
// - o menu Editar > Arpejar os acordes e o caminho da tela (runTransform), com uma captura sem janela (arpejo-piano.png).

#include "SelfTestKit.h"
#include "../../model/NoteTools.h"
#include "../../ui/PianoRoll.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    std::vector<Note> notesIn (const Project& p, const juce::String& channel)
    {
        const auto* pat = p.currentPatternPtr();
        const auto* list = pat != nullptr ? pat->notesFor (channel) : nullptr;
        auto notes = list != nullptr ? *list : std::vector<Note>();
        std::stable_sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.start != b.start ? a.start < b.start : a.key < b.key; });
        return notes;
    }

    juce::String keysOf (const std::vector<Note>& notes)
    {
        juce::StringArray s;

        for (auto& n : notes)
            s.add (juce::String (n.key));

        return s.joinIntoString (" ");
    }

    juce::String startsOf (const std::vector<Note>& notes)
    {
        juce::StringArray s;

        for (auto& n : notes)
            s.add (juce::String (n.start));

        return s.joinIntoString (" ");
    }

    CommandResult arp (AppController& app, const juce::String& ch, std::initializer_list<std::pair<const char*, juce::var>> extra)
    {
        auto a = args ({ { "channel", ch }, { "op", "arp" } });

        for (auto& [k, v] : extra)
            a.getDynamicObject()->setProperty (k, v);

        return app.run ("pianoroll.transform", a);
    }

    void chord (AppController& app, const juce::String& ch, double beat, double len, std::initializer_list<int> keys)
    {
        juce::Array<juce::var> list;

        for (int k : keys)
            list.add (noteVar (beat, len, k, false));

        addNotes (app, ch, list);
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

void runArpeggioSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Arpejador do piano roll (pesquisa da comunidade, 07/12)"_t);

    app.run ("project.new");
    juce::String ch;

    for (auto& c : model.get().channels)
        if (! c.isAudio())
            ch = c.id;

    if (ch.isEmpty())
    {
        const auto added = app.run ("channel.addSynth");
        ch = added.ok ? added.value["id"].toString() : juce::String();
    }

    rep.check (ch.isNotEmpty(), "um canal de instrumento para arpejar"_t);

    if (ch.isEmpty())
        return;

    const auto clear = [&] { app.run ("pianoroll.clear", args ({ { "channel", ch } })); };

    // sobe a 1/16: Dó maior de 1 tempo vira 4 notas, 60 64 67 60, a cada 240 ticks, 80% do passo
    clear();
    chord (app, ch, 0.0, 1.0, { 60, 64, 67 });
    auto res = arp (app, ch, {});
    auto notes = notesIn (model.get(), ch);
    rep.check (res.ok && notes.size() == 4 && keysOf (notes) == "60 64 67 60" && startsOf (notes) == "0 240 480 720"
                   && notes[0].length == 192 && notes[0].velocity == 110 && res.value["removed"].size() == 3,
               "sobe a 1/16: "_t + keysOf (notes) + " em " + startsOf (notes) + " (tamanho " + juce::String (notes.empty() ? 0 : notes[0].length) + ")"
                   + (res.ok ? juce::String() : ": " + res.error));

    app.run ("edit.undo");
    notes = notesIn (model.get(), ch);
    rep.check (notes.size() == 3 && keysOf (notes) == "60 64 67" && notes[0].length == 960, "desfazer volta o acorde num passo"_t);

    // desce a 1/8 com 2 oitavas, acorde de 2 tempos: 79 76 72 67
    clear();
    chord (app, ch, 0.0, 2.0, { 60, 64, 67 });
    res = arp (app, ch, { { "mode", "down" }, { "rate", "1/8" }, { "octaves", 2 }, { "gate", 1.0 } });
    notes = notesIn (model.get(), ch);
    rep.check (res.ok && keysOf (notes) == "79 76 72 67" && startsOf (notes) == "0 480 960 1440" && notes[0].length == 480,
               "desce a 1/8, 2 oitavas, gate cheio: "_t + keysOf (notes));

    // sobe e desce sem repetir as pontas: 60 64 67 64 60 64 67 64
    clear();
    chord (app, ch, 0.0, 2.0, { 67, 60, 64 });
    res = arp (app, ch, { { "mode", "upDown" } });
    notes = notesIn (model.get(), ch);
    rep.check (res.ok && keysOf (notes) == "60 64 67 64 60 64 67 64", "sobe e desce: "_t + keysOf (notes));

    // tercina de 1/16 (160 ticks): 1 tempo dá 6 notas
    clear();
    chord (app, ch, 0.0, 1.0, { 60, 63 });
    res = arp (app, ch, { { "rate", "1/16t" } });
    notes = notesIn (model.get(), ch);
    rep.check (res.ok && notes.size() == 6 && startsOf (notes) == "0 160 320 480 640 800", "1/16 tercina: "_t + startsOf (notes));

    // ao acaso: a mesma semente dá o mesmo arpejo, e só sai nota do acorde
    clear();
    chord (app, ch, 0.0, 4.0, { 60, 63, 67, 70 });
    arp (app, ch, { { "mode", "random" }, { "seed", 7 } });
    const auto first = keysOf (notesIn (model.get(), ch));
    app.run ("edit.undo");
    arp (app, ch, { { "mode", "random" }, { "seed", 7 } });
    notes = notesIn (model.get(), ch);
    bool inChord = notes.size() == 16;

    for (auto& n : notes)
        inChord = inChord && (n.key == 60 || n.key == 63 || n.key == 67 || n.key == 70);

    rep.check (inChord && keysOf (notes) == first && first != "60 63 67 70 60 63 67 70 60 63 67 70 60 63 67 70",
               "ao acaso com semente: repete igual e só usa notas do acorde ("_t + first + ")");

    // só a seleção: o segundo acorde, a nota solta e as notas mudas ficam
    clear();
    chord (app, ch, 0.0, 1.0, { 60, 64 });
    chord (app, ch, 4.0, 1.0, { 62, 65 });
    chord (app, ch, 8.0, 1.0, { 55 });
    notes = notesIn (model.get(), ch);
    juce::Array<juce::var> firstChord { notes[0].id, notes[1].id };
    res = app.run ("pianoroll.transform", args ({ { "channel", ch }, { "op", "arp" }, { "ids", firstChord } }));
    notes = notesIn (model.get(), ch);
    int second = 0, lone = 0;

    for (auto& n : notes)
    {
        second += n.start == 3840 && n.length == 960 ? 1 : 0;
        lone += n.start == 7680 && n.key == 55 ? 1 : 0;
    }

    rep.check (res.ok && notes.size() == 4 + 2 + 1 && second == 2 && lone == 1, "só o acorde selecionado vira arpejo; o outro e a nota solta ficam"_t);

    res = arp (app, ch, {});
    notes = notesIn (model.get(), ch);
    lone = 0;

    for (auto& n : notes)
        lone += n.start == 7680 && n.key == 55 && n.length == 960 ? 1 : 0;

    rep.check (res.ok && lone == 1, "sem seleção, a nota solta (sem acorde) não é picotada"_t);

    clear();
    chord (app, ch, 0.0, 1.0, { 60, 64 });
    app.run ("pianoroll.transform", args ({ { "channel", ch }, { "op", "mute" } }));
    res = arp (app, ch, {});
    rep.check (res.ok && (int) res.value["changed"] == 0 && notesIn (model.get(), ch).size() == 2, "notas mudas não são arpejadas"_t);

    // parâmetros errados: recusados, nada muda
    clear();
    chord (app, ch, 0.0, 1.0, { 60, 64 });
    rep.check (! arp (app, ch, { { "rate", "1/5" } }).ok && ! arp (app, ch, { { "mode", "sideways" } }).ok && notesIn (model.get(), ch).size() == 2,
               "velocidade e modo desconhecidos são recusados sem mexer nas notas"_t);

    // a função pura com 4 oitavas não passa da tecla 127
    {
        std::vector<Note> list (2);
        list[0].id = 1; list[0].key = 110; list[0].length = 960;
        list[1].id = 2; list[1].key = 115; list[1].length = 960;
        juce::Random rng (1);
        int added = 0;
        notetools::arpeggiate (list, {}, 120, "up", 4, 0.5, rng, added);
        bool ok = added == 8;

        for (auto& n : list)
            ok = ok && n.key <= 127 && n.length == 60;

        rep.check (ok, "oitavas acima de 127 ficam de fora; gate 0,5 a 1/32 = 60 ticks"_t);
    }

    // a tela: o submenu e o caminho do menu (runTransform com os parâmetros a mais), com captura
    theme::LookAndFeel laf;
    juce::Component host;
    host.setLookAndFeel (&laf);
    host.setSize (1400, 700);
    {
        clear();
        chord (app, ch, 0.0, 2.0, { 60, 63, 67 });
        chord (app, ch, 4.0, 2.0, { 58, 62, 65 });

        PianoRoll roll (app);
        host.addAndMakeVisible (roll);
        roll.setBounds (host.getLocalBounds());
        roll.setChannel (ch);
        roll.refresh (model.get());

        rep.check (roll.makeArpMenu().getNumItems() == 4, "Editar > Arpejar os acordes: 4 modos (sobe, desce, sobe e desce, ao acaso)"_t);

        juce::String status;
        roll.getGrid().onStatus = [&status] (const juce::String& s, bool) { status = s; };
        roll.getGrid().runTransform ("arp", 0.5, args ({ { "mode", "upDown" }, { "rate", "1/16" }, { "octaves", 2 } }));
        roll.refresh (model.get());
        notes = notesIn (model.get(), ch);
        rep.check (notes.size() == 16 && status.contains ("arpejo"), "pela tela: 2 acordes de 2 tempos viram 16 notas de arpejo ("_t + status + ")");
        rep.check (savePng (roll, ctx.work.getChildFile ("arpejo-piano.png")), "captura do piano roll com o arpejo (arpejo-piano.png)"_t);

        app.run ("edit.undo");
        rep.check (notesIn (model.get(), ch).size() == 6, "desfazer o arpejo feito pela tela volta os 2 acordes"_t);
        host.removeChildComponent (&roll);
    }
    host.setLookAndFeel (nullptr);
}

} // namespace whynot::selftest
