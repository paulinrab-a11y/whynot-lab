// Autoteste do comping de MIDI (10/12; docs/pesquisa-comunidade-2026-12.md item 2): gravado em loop, cada volta vira
// um take do canal no padrão (que continua somando todas), e pianoroll.compTake troca o padrão ou um compasso pela volta escolhida.
// Captura do piano roll sem janela (comping-midi.png).

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"
#include "../../ui/PianoRoll.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

void runMidiCompingSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Comping de MIDI (pesquisa da comunidade, 10/12)"_t);

    app.run ("project.new");
    const auto added = app.run ("channel.addSynth");
    const auto ch = added.ok ? added.value["channel"].toString() : juce::String();
    app.run ("pattern.setLength", args ({ { "steps", 32 } }));   // 2 compassos

    // o que o gravador manda (RecordEngine::finish): 3 voltas de 2 compassos, cada uma com uma nota por compasso;
    // a volta k toca a tecla 60 + k no compasso 1 e 70 + k no 2
    juce::Array<juce::var> notes;

    for (int pass = 0; pass < 3; ++pass)
        for (int bar = 0; bar < 2; ++bar)
        {
            auto n = new juce::DynamicObject();
            n->setProperty ("t", bar * ticksPerBar4);
            n->setProperty ("len", ticksPerBeat);
            n->setProperty ("key", (bar == 0 ? 60 : 70) + pass);
            n->setProperty ("vel", 100);

            if (pass > 0)
                n->setProperty ("pass", pass);

            notes.add (juce::var (n));
        }

    auto take = new juce::DynamicObject();
    take->setProperty ("channel", ch);
    take->setProperty ("pattern", model.get().currentPatternPtr() != nullptr ? model.get().currentPatternPtr()->id : juce::String());
    take->setProperty ("notes", notes);
    auto commit = new juce::DynamicObject();
    commit->setProperty ("midi", juce::Array<juce::var> { juce::var (take) });
    const auto committed = app.run ("record.commitTake", juce::var (commit));

    auto keys = [&model, ch]
    {
        std::vector<int> found;

        if (const auto* pat = model.get().currentPatternPtr())
            if (const auto* list = pat->notesFor (ch))
                for (auto& n : *list)
                    found.push_back (n.key);

        std::sort (found.begin(), found.end());
        juce::StringArray out;

        for (int k : found)
            out.add (juce::String (k));

        return out.joinIntoString (" ");
    };

    const auto listed = app.run ("pianoroll.loopTakes", args ({ { "channel", ch } }));
    rep.check (committed.ok && listed.value["takes"].size() == 3 && keys() == "60 61 62 70 71 72",
               "3 voltas viram 3 takes, e o padrão soma as 3 como antes (teclas: "_t + keys() + ")"
                   + (committed.ok ? juce::String() : ": " + committed.error));

    // a volta 1 inteira, depois o compasso 2 da volta 2
    const auto whole = app.run ("pianoroll.compTake", args ({ { "channel", ch }, { "take", 1 } }));
    rep.check (whole.ok && keys() == "60 70", "volta 1 inteira: "_t + keys() + " (espera 60 70)");

    const auto bar2 = app.run ("pianoroll.compTake", args ({ { "channel", ch }, { "take", 2 }, { "fromBar", 2 }, { "toBar", 2 } }));
    rep.check (bar2.ok && keys() == "60 71", "compasso 2 da volta 2: "_t + keys() + " (espera 60 71)");

    rep.check (app.run ("edit.undo").ok && keys() == "60 70", "Ctrl+Z volta o compasso anterior"_t);
    app.run ("edit.redo");

    // o .wnl leva as voltas
    {
        const auto& p = model.get();
        const auto json = wnl::toJson (p);
        Project back;
        wnl::LoadReport report;
        const bool read = wnl::fromJson (json, back, &report).wasOk();
        const auto* pat = p.currentPatternPtr();
        const auto* again = read && pat != nullptr ? back.findPattern (pat->id) : nullptr;
        bool same = again != nullptr && again->midiTakes.count (ch) == 1 && pat->midiTakes.count (ch) == 1
                    && again->midiTakes.at (ch).size() == pat->midiTakes.at (ch).size();

        for (size_t i = 0; same && i < pat->midiTakes.at (ch).size(); ++i)
        {
            const auto& x = pat->midiTakes.at (ch)[i];
            const auto& y = again->midiTakes.at (ch)[i];
            same = x.size() == y.size();

            for (size_t k = 0; same && k < x.size(); ++k)
                same = x[k].start == y[k].start && x[k].length == y[k].length && x[k].key == y[k].key && x[k].velocity == y[k].velocity;
        }

        rep.check (json == wnl::toJsonReference (p) && json.contains ("pattern.midiTakes") && same && ! report.savedByNewerApp(),
                   "o .wnl leva as voltas (os dois escritores iguais, o recurso em app.features) e volta igual"_t);
    }

    rep.check (! app.run ("pianoroll.compTake", args ({ { "channel", ch }, { "take", 4 } })).ok
                   && ! app.run ("pianoroll.compTake", args ({ { "channel", ch }, { "take", 0 } })).ok,
               "volta que não existe é recusada"_t);

    // a tela: o submenu do Editar lista as 3 voltas, e a captura mostra o padrão montado
    {
        theme::LookAndFeel laf;
        juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
        host.setLookAndFeel (&laf);
        host.setSize (1200, 600);
        {
            PianoRoll roll (app);
            host.addAndMakeVisible (roll);
            roll.setBounds (host.getLocalBounds());
            roll.setChannel (ch);
            roll.refresh (model.get());

            int takeItems = 0;

            const auto menu = roll.makeEditMenu();   // o iterador guarda uma referência: o menu precisa ficar vivo

            for (juce::PopupMenu::MenuItemIterator it (menu, true); it.next();)
                if (it.getItem().itemID >= 900 && it.getItem().itemID < 900 + Pattern::maxMidiTakes)
                    ++takeItems;

            rep.check (takeItems == 3, "Editar > Voltas gravadas em loop: "_t + juce::String (takeItems) + " voltas (espera 3)");

            const auto png = ctx.work.getChildFile ("comping-midi.png");
            const auto image = juce::SoftwareImageType().convert (host.createComponentSnapshot (host.getLocalBounds(), true, 1.0f));
            png.deleteFile();
            bool saved = false;

            if (juce::FileOutputStream out (png); out.openedOk())
                saved = juce::PNGImageFormat().writeImageToStream (image, out);

            rep.check (saved, "captura do piano roll com o padrão montado das voltas (comping-midi.png)"_t);
            host.removeChildComponent (&roll);
        }
        host.setLookAndFeel (nullptr);
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
