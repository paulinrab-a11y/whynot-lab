// Autoteste do picotar e do flam no piano roll (07/12; docs/fl-x-whynot-2026-12.md, item 1):
// - pianoroll.transform op=chop: cada nota vira repetições do rate até onde acabava (a última com o resto), a força
//   cai com amount, só a seleção, rate errado recusado; op=flam: nota mais fraca antes, a do começo anda para frente;
// - desfazer num passo; o caminho do menu Editar (runTransform com o rate) e a captura do piano roll.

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

    juce::String startsOf (const std::vector<Note>& notes)
    {
        juce::StringArray s;

        for (auto& n : notes)
            s.add (juce::String (n.start));

        return s.joinIntoString (" ");
    }

    int countKey (const std::vector<Note>& notes, int key)
    {
        return (int) std::count_if (notes.begin(), notes.end(), [key] (const Note& n) { return n.key == key; });
    }

    CommandResult tool (AppController& app, const juce::String& ch, const char* op, std::initializer_list<std::pair<const char*, juce::var>> extra)
    {
        auto a = args ({ { "channel", ch }, { "op", op } });

        for (auto& [k, v] : extra)
            a.getDynamicObject()->setProperty (k, v);

        return app.run ("pianoroll.transform", a);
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

void runNoteChopSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Picotar e flam no piano roll (pesquisa FL x WHYNOT, 07/12)"_t);

    app.run ("project.new");
    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Hat" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty(), "um canal de instrumento"_t);

    if (ch.isEmpty())
        return;

    const auto clear = [&] { app.run ("pianoroll.clear", args ({ { "channel", ch } })); };
    const auto note = [&] (double beat, double len, int key) { addNotes (app, ch, juce::Array<juce::var> { noteVar (beat, len, key, false) }); };

    // 1 tempo a 1/16: 4 repetições iguais, a cada 240 ticks
    clear();
    note (0.0, 1.0, 42);
    auto res = tool (app, ch, "chop", {});
    auto notes = notesIn (model.get(), ch);
    bool same = notes.size() == 4;

    for (auto& n : notes)
        same = same && n.key == 42 && n.length == 240 && n.velocity == notes[0].velocity;

    rep.check (res.ok && same && startsOf (notes) == "0 240 480 720" && (int) res.value["changed"] == 3,
               "picotar a 1/16: 1 tempo vira 4 repetições em "_t + startsOf (notes) + (res.ok ? juce::String() : ": " + res.error));

    app.run ("edit.undo");
    notes = notesIn (model.get(), ch);
    rep.check (notes.size() == 1 && notes[0].length == 960, "desfazer volta a nota inteira num passo"_t);

    // 1/32 tercina sumindo: 12 repetições de 80 ticks, a força cai até 30 % no fim
    res = tool (app, ch, "chop", { { "rate", "1/32t" }, { "amount", 0.7 } });
    notes = notesIn (model.get(), ch);
    rep.check (res.ok && notes.size() == 12 && notes[1].start == 80 && notes.front().velocity > notes.back().velocity
                   && std::abs (notes.back().velocity - juce::roundToInt (notes.front().velocity * 0.3f)) <= 1,
               "1/32 tercina sumindo: 12 repetições, força "_t + juce::String (notes.empty() ? 0 : notes.front().velocity) + " até "
                   + juce::String (notes.empty() ? 0 : notes.back().velocity));

    // nota que não fecha no rate: a última repetição fica com o resto
    clear();
    note (0.0, 0.625, 50);   // 600 ticks a 1/16: 240 + 240 + 120
    tool (app, ch, "chop", {});
    notes = notesIn (model.get(), ch);
    rep.check (notes.size() == 3 && notes[2].start == 480 && notes[2].length == 120, "600 ticks a 1/16: 240, 240 e o resto de 120"_t);

    // nota longa demais para 64 pedaços: o passo cresce e a nota continua inteira (antes o fim sumia)
    clear();
    note (0.0, 20.0, 50);   // 19200 ticks a 1/16 dariam 80 pedaços
    tool (app, ch, "chop", {});
    notes = notesIn (model.get(), ch);
    rep.check (notes.size() == 64 && ! notes.empty() && notes.back().end() == 19200, "nota longa: 64 pedaços cobrindo até o fim"_t);

    // só a seleção; nota menor que o rate fica
    clear();
    note (0.0, 1.0, 42);
    note (2.0, 1.0, 38);
    note (3.0, 0.125, 46);
    notes = notesIn (model.get(), ch);
    res = tool (app, ch, "chop", { { "ids", juce::Array<juce::var> { notes[0].id } } });
    notes = notesIn (model.get(), ch);
    rep.check (res.ok && notes.size() == 4 + 1 + 1 && countKey (notes, 38) == 1 && countKey (notes, 46) == 1, "só a nota selecionada é picotada"_t);

    res = tool (app, ch, "chop", {});
    notes = notesIn (model.get(), ch);
    rep.check (res.ok && notes.size() == 4 + 4 + 1 && countKey (notes, 46) == 1, "sem seleção: a nota menor que o rate fica como está"_t);

    // rate errado: recusado sem mexer
    const auto before = notes.size();
    rep.check (! tool (app, ch, "chop", { { "rate", "1/5" } }).ok && notesIn (model.get(), ch).size() == before, "rate desconhecido é recusado"_t);

    // flam: nota mais fraca 40 ticks antes; a do começo anda para frente
    clear();
    note (0.0, 0.5, 38);
    note (1.0, 0.5, 38);
    res = tool (app, ch, "flam", {});
    notes = notesIn (model.get(), ch);
    rep.check (res.ok && notes.size() == 4 && startsOf (notes) == "0 40 920 960" && notes[0].velocity < notes[1].velocity
                   && notes[2].length == 40 && notes[0].key == 38,
               "flam médio: "_t + startsOf (notes) + " (a nota do começo andou 40 ticks)");

    // a tela: o caminho do menu (runTransform com o rate), com captura
    theme::LookAndFeel laf;
    juce::Component host;
    host.setLookAndFeel (&laf);
    host.setSize (1400, 700);
    {
        clear();

        for (int beat = 0; beat < 8; ++beat)
            note (beat, 0.5, 42);

        note (2.0, 1.0, 38);
        note (6.0, 1.0, 38);

        PianoRoll roll (app);
        host.addAndMakeVisible (roll);
        roll.setBounds (host.getLocalBounds());
        roll.setChannel (ch);
        roll.refresh (model.get());

        juce::String status;
        roll.getGrid().onStatus = [&status] (const juce::String& s, bool) { status = s; };
        roll.getGrid().runTransform ("chop", 0.7, args ({ { "rate", "1/32" } }));
        roll.refresh (model.get());
        const auto count = notesIn (model.get(), ch).size();
        rep.check (count == 8 * 4 + 2 * 8 && status.contains ("picotar"), "pela tela: picotar a 1/32 sumindo ("_t + status + ")");
        rep.check (savePng (roll, ctx.work.getChildFile ("picotar-piano.png")), "captura do piano roll com o rolo picotado (picotar-piano.png)"_t);
        host.removeChildComponent (&roll);
    }
    host.setLookAndFeel (nullptr);
    app.run ("project.new");
}

} // namespace whynot::selftest
