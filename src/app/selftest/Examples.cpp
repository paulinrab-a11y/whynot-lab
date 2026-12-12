// Autoteste dos projetos de exemplo (12/12, a primeira hora no app):
// - examples::open trap e funk: o template do gênero (BPM do gênero), bateria, 808 e melodia com notas, o nome
//   "Exemplo de ..." e um render que soa (não é silêncio);
// - abrir duas vezes dá o mesmo beat (semente fixa); exemplo desconhecido falha sem trocar o projeto.

#include "SelfTestKit.h"
#include "../../library/Examples.h"

namespace whynot::selftest
{

void runExamplesSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto& work = ctx.work;

    rep.section ("Projetos de exemplo (12/12)"_t);

    const auto noteCount = [&]
    {
        std::map<juce::String, int> count;   // por nome de canal: notas mais passos ligados

        for (auto& ch : model.get().channels)
        {
            const auto* pat = model.get().currentPatternPtr();
            int n = 0;

            if (const auto* notes = pat->notesFor (ch.id))
                n += (int) notes->size();

            if (auto it = pat->steps.find (ch.id); it != pat->steps.end())
                n += (int) std::count_if (it->second.begin(), it->second.end(), [] (const Step& s) { return s.on; });

            count[ch.name] = n;
        }

        return count;
    };

    for (const auto& e : examples::all())
    {
        const auto r = examples::open (app.getCommands(), model, e.id);
        const auto counts = noteCount();
        const auto get = [&] (const char* name) { auto it = counts.find (name); return it == counts.end() ? 0 : it->second; };
        const int drums = get ("Kick") + get ("Clap") + get ("Hat");
        const auto& p = model.get();
        rep.check (r.wasOk() && p.name == "Exemplo de "_t + e.id && drums > 4 && get ("808") > 0 && get ("Bell") > 0,
                   juce::String (e.id) + ": abre com bateria (" + juce::String (drums) + "), 808 (" + juce::String (get ("808"))
                       + ") e melodia (" + juce::String (get ("Bell")) + ") em " + juce::String (p.bpm, 0) + " BPM "
                       + (r.wasOk() ? juce::String() : r.getErrorMessage()));

        const auto f = work.getChildFile (juce::String ("exemplo_") + e.id + ".wav");
        app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
        const auto audio = readWav (f);
        const float peak = audio.valid ? audio.buffer.getMagnitude (0, audio.buffer.getNumSamples()) : 0.0f;
        rep.check (audio.valid && peak > 0.05f, juce::String (e.id) + ": o render soa (pico " + juce::String (peak, 2) + ")");

        // a mesma semente: abrir de novo dá exatamente as mesmas notas
        examples::open (app.getCommands(), model, e.id);
        rep.check (noteCount() == counts, juce::String (e.id) + ": abrir de novo dá o mesmo beat");
    }

    const auto before = model.get().name;
    rep.check (examples::open (app.getCommands(), model, "valsa").failed() && model.get().name == before,
               "exemplo desconhecido falha sem trocar o projeto"_t);
    app.run ("project.new");
}

} // namespace whynot::selftest
