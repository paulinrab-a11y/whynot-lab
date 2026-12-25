// Autoteste do caminho de um arrasto (fluidez, item 0, 24/12). Num projeto de 64 canais e 2000 blocos, cada passo de um
// gesto (fader, knob de pan, bloco, nota) é um comando: o app.run copia e compara o projeto, as telas se atualizam e o
// motor se reconcilia. Mede, com a tela principal montada fora da área de trabalho (1920x1080, playlist e mixer à vista):
// - o comando, a atualização das telas e a remontagem do motor de cada passo (o pior quadro: cada passo no seu quadro);
// - e confere que, depois de cada tipo de gesto, um sync completo não muda nada no motor: o som é o do projeto.
// Meta: 8 ms por passo. Dono: frente fluido-arrasto.

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"
#include "../../ui/MainComponent.h"

#include <algorithm>
#include <functional>
#include <optional>
#include <vector>

namespace whynot::selftest
{
namespace
{
    double nowMs()   { return juce::Time::getMillisecondCounterHiRes(); }
    juce::String ms (double v)   { return juce::String (v, v < 10.0 ? 2 : 1) + " ms"; }
    void pump (int milliseconds)   { juce::MessageManager::getInstance()->runDispatchLoopUntil (milliseconds); }

    double median (std::vector<double> v)
    {
        if (v.empty())
            return 0.0;

        std::sort (v.begin(), v.end());
        return v[v.size() / 2];
    }

    /** Compassos por raia: 50 (2000 blocos); WNL_ARRASTO_COMPASSOS muda, para ver se um custo cresce com os blocos. */
    int barsPerLane()   { return juce::jlimit (1, 50, juce::SystemStats::getEnvironmentVariable ("WNL_ARRASTO_COMPASSOS", "50").getIntValue()); }

    /** 64 canais, 4 padrões com passos em todos, notas em 8 canais, 40 raias com 50 blocos cada (2000) e efeitos em 8 trilhas. */
    bool buildDragProject (SelfTestContext& ctx)
    {
        auto& app = ctx.app;
        auto& model = ctx.model;

        if (! app.run ("project.new").ok)
            return false;

        juce::Array<juce::File> kit;

        for (auto& c : model.get().channels)
            kit.add (model.resolveSample (c.samplePath));

        if (kit.isEmpty())
            return false;

        CommandRegistry::ScopedGesture gesture (app.getCommands(), "Montar o projeto do arrasto");

        for (int i = (int) model.get().channels.size(); i < 64; ++i)
            app.run ("channel.addSampler", args ({ { "path", kit[i % kit.size()].getFullPathName() }, { "name", "Som " + juce::String (i + 1) },
                                                   { "rootKey", 60 }, { "detectRoot", false } }));

        static const char* const grids[] = { "x...x...x...x...", "....x.......x...", "x.x.x.x.x.x.x.x.", "..x...x...x...x.",
                                             "x..x..x...x..x..", "x.......x.......", ".x.x.x.x.x.x.x.x" };
        const auto firstPattern = model.get().currentPattern;
        juce::StringArray patterns { firstPattern };

        for (const auto& name : { "Verso"_t, "Refrão"_t, "Ponte"_t })
            patterns.add (app.run ("pattern.add", args ({ { "name", name } })).value["pattern"].toString());

        for (int pi = 0; pi < patterns.size(); ++pi)
        {
            app.run ("pattern.select", args ({ { "pattern", patterns[pi] } }));
            const auto channels = model.get().channels;   // cópia: os comandos mexem no modelo

            for (size_t ci = 0; ci < channels.size(); ++ci)
                setGrid (app, channels[ci].id, grids[(ci + (size_t) pi) % std::size (grids)], 90 + (int) (ci % 30));

            for (size_t ci = 4; ci < channels.size(); ci += 8)
            {
                juce::Array<juce::var> notes;

                for (int n = 0; n < 16; ++n)
                    notes.add (noteVar (n * 0.25, 0.25, 36 + (n * 5 + pi * 3 + (int) ci) % 36, false));

                addNotes (app, channels[ci].id, notes);
            }
        }

        app.run ("pattern.select", args ({ { "pattern", firstPattern } }));

        while (model.get().playlistTracks.size() < 40)
            if (! app.run ("playlist.addTrack").ok)
                return false;

        for (int track = 1; track <= 40; ++track)
            for (int bar = 0; bar < barsPerLane(); ++bar)
                app.run ("playlist.addItem", args ({ { "kind", "pattern" }, { "ref", patterns[(track + bar) % patterns.size()] },
                                                     { "track", track }, { "start", bar * ticksPerBar4 } }));

        int fxTrack = 0;
        juce::StringArray fxTracks;

        for (auto& m : model.get().mixer)
            if (! m.isMaster() && fxTracks.size() < 8)
                fxTracks.add (m.id);

        for (auto& id : fxTracks)
            app.run ("mixer.addInsert", args ({ { "track", id }, { "type", (fxTrack++ % 2) == 0 ? "eq" : "comp" } }));

        return true;
    }

    /** O estado do Edit do Tracktion em texto: o que o motor toca. */
    juce::String engineState (AppController& app)
    {
        return app.getEdit().state.toXmlString();
    }
}

void runDragPathSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Fluidez: um passo de arrasto num projeto de 64 canais e 2000 blocos (meta: 8 ms por passo)"_t);

    const auto t0 = nowMs();
    const bool built = buildDragProject (ctx);
    app.flushDeferredSyncForTest();
    pump (50);
    const auto& p = model.get();

    rep.check (built && p.channels.size() >= 64 && (int) p.playlistItems.size() >= 40 * barsPerLane(),
               juce::String ((int) p.channels.size()) + " canais, "_t + juce::String ((int) p.playlistItems.size()) + " blocos, "
                   + juce::String ((int) p.mixer.size()) + " trilhas de mixer; montado em " + ms (nowMs() - t0));

    if (! built)
        return;

    // marcos com o tempo da seção: no CI, se a seção estourar, o relatório diz em que parte ela estava
    auto mark = [&] (const juce::String& what) { rep.check (true, "(" + ms (nowMs() - t0) + ") " + what); };

    // SONG (os 2000 blocos tocam) e a tela principal fora da área de trabalho, com a playlist e o mixer à vista (o caso mais caro)
    const auto songStart = nowMs();
    app.run ("transport.setSongMode", args ({ { "on", true } }));
    app.flushDeferredSyncForTest();
    MainComponent screen (app);
    screen.setSize (1920, 1080);
    screen.showView (View::playlist);
    mark ("modo SONG ligado e tela montada"_t);
    screen.flushRefreshForTest();
    pump (50);
    // o Tracktion reordenava a trilha um clipe de cada vez, e cada vez a lista inteira: 800 blocos levavam 89 s aqui (24/12)
    rep.check (nowMs() - songStart < 10000.0, "ligar o SONG e a primeira tela com "_t + juce::String ((int) p.playlistItems.size())
                                                  + " blocos: " + ms (nowMs() - songStart) + " (no máximo 10 s)"_t);

    juce::String faderTrack, panTrack;

    for (auto& m : p.mixer)
    {
        if (m.isMaster())
            continue;

        if (faderTrack.isEmpty())        faderTrack = m.id;
        else if (panTrack.isEmpty())     panTrack = m.id;
    }

    const auto& middle = p.playlistItems[p.playlistItems.size() / 2];
    const auto itemId = middle.id;
    const int itemStart = middle.start;
    juce::String noteChannel;
    int noteId = -1;

    if (const auto* pat = p.currentPatternPtr())
        for (auto& [channel, list] : pat->notes)
            if (! list.empty() && noteId < 0)
            {
                noteChannel = channel;
                noteId = list.front().id;
            }

    struct Gesture { const char* name; std::function<void (int)> step; };

    const Gesture gestures[] = {
        { "fader", [&] (int i) { app.run ("mixer.setVolume", args ({ { "track", faderTrack }, { "db", -6.0 + 0.1 * (i % 40) } })); } },
        { "knob de pan", [&] (int i) { app.run ("mixer.setPan", args ({ { "track", panTrack }, { "pan", -0.5 + 0.025 * (i % 40) } })); } },
        { "bloco", [&] (int i) { app.run ("playlist.updateItem", args ({ { "item", itemId }, { "start", itemStart + (i % 8) * ticksPerStep } })); } },
        { "nota", [&] (int i)
          {
              auto update = new juce::DynamicObject();
              update->setProperty ("id", noteId);
              update->setProperty ("key", 48 + i % 12);
              app.run ("pianoroll.updateNotes", args ({ { "channel", noteChannel }, { "notes", juce::Array<juce::var> { juce::var (update) } } }));
          } },
    };

    // conferência da conferência: o motor sem nada mudado fica igual depois de um sync completo
    {
        const auto before = engineState (app);
        app.getProjector().sync (model.get(), model.projectFolder(), change::all);
        rep.check (engineState (app) == before, "sem mudança, um sync completo não mexe no motor (a comparação abaixo vale)"_t);
    }

    mark ("conferência do motor parado feita"_t);

    for (auto& g : gestures)
    {
        // a seção não pode levar o autoteste inteiro junto (o CI para tudo em 20 min): passou de 4 min, as que faltam falham
        if (nowMs() - t0 > 240000.0)
        {
            rep.check (false, juce::String ("arrastar ") + g.name + ": não medido, a seção passou de 4 min"_t);
            continue;
        }

        std::vector<double> runs, screens, syncs, totals;
        juce::String parts;   // onde o motor gastou, no último passo

        const auto jsonBefore = wnl::toJson (model.get());
        std::optional<CommandRegistry::ScopedGesture> gesture;
        gesture.emplace (app.getCommands(), juce::String ("Arrastar ") + g.name);
        const auto start = nowMs();

        // 40 passos, ou o que couber em 20 s (no mínimo 5): um passo lento não segura a seção por 10 minutos
        for (int i = 0; i < 40 && (i < 5 || nowMs() - start < 20000.0); ++i)
        {
            const auto a = nowMs();
            g.step (i);
            const auto b = nowMs();
            screen.flushRefreshForTest();   // a tela de cada passo, como se cada passo caísse no seu quadro
            const auto c = nowMs();
            app.flushDeferredSyncForTest();   // e a remontagem do motor no mesmo quadro
            const auto d = nowMs();
            runs.push_back (b - a);
            screens.push_back (c - b);
            syncs.push_back (d - c);
            totals.push_back (d - a);
        }

        for (auto& [name, t] : app.getProjector().lastSyncTimes)
            if (t >= 0.05)
                parts << (parts.isEmpty() ? "" : ", ") << juce::String::fromUTF8 (name) << " " << ms (t);

        // os passos saem no relatório antes de soltar: se o soltar travar, o tempo dos passos já está lá
        const double total = median (totals);
        rep.check (total <= 8.0, juce::String ("arrastar ") + g.name + ": " + ms (total) + " por passo em " + juce::String ((int) totals.size())
                                     + " passos (comando "_t + ms (median (runs)) + ", telas " + ms (median (screens)) + ", motor "
                                     + ms (median (syncs)) + "; pior passo "_t + ms (*std::max_element (totals.begin(), totals.end()))
                                     + "; motor: " + parts + "; canais só com o clipe do bloco: "
                                     + juce::String (app.getProjector().lastPatchedChannels) + ")");

        // no meio do gesto, depois da remontagem do passo: um sync completo não pode mudar o motor
        const auto during = engineState (app);
        app.getProjector().sync (model.get(), model.projectFolder(), change::all);
        rep.check (engineState (app) == during, juce::String ("depois de arrastar ") + g.name
                                                    + ", o motor fica igual ao de um sync completo (o som é o do projeto)"_t);

        // o soltar, medido à parte: fim do gesto (foto do desfazer), telas e o sync completo do fim
        mark (juce::String ("passos e conferência de ") + g.name + " feitos");
        const auto r0 = nowMs();
        gesture.reset();
        const auto r1 = nowMs();
        screen.flushRefreshForTest();
        app.flushDeferredSyncForTest();
        const auto r2 = nowMs();
        pump (40);
        const auto r3 = nowMs();
        rep.check (true, juce::String ("soltar ") + g.name + ": " + ms (r2 - r0) + " (fim do gesto "_t + ms (r1 - r0)
                             + ", telas e motor " + ms (r2 - r1) + "; fila de mensagens depois " + ms (r3 - r2) + ")");

        // soltou: o motor é o do projeto, e o gesto inteiro sai e volta com um Ctrl+Z e um Ctrl+Y
        const auto jsonAfter = wnl::toJson (model.get());
        const auto released = engineState (app);
        app.getProjector().sync (model.get(), model.projectFolder(), change::all);
        rep.check (engineState (app) == released, juce::String ("depois de soltar ") + g.name + ", o motor fica igual ao de um sync completo"_t);

        auto settle = [&] { screen.flushRefreshForTest(); app.flushDeferredSyncForTest(); pump (40); };
        app.run ("edit.undo");
        settle();
        const auto undone = engineState (app);
        app.getProjector().sync (model.get(), model.projectFolder(), change::all);
        rep.check (jsonAfter != jsonBefore && wnl::toJson (model.get()) == jsonBefore && engineState (app) == undone,
                   juce::String ("arrastar ") + g.name + ": um Ctrl+Z desfaz o gesto inteiro, e o motor acompanha"_t);
        app.run ("edit.redo");
        settle();
        rep.check (wnl::toJson (model.get()) == jsonAfter, juce::String ("arrastar ") + g.name + ": um Ctrl+Y refaz o gesto inteiro"_t);
    }

    // a comparação enxerga um motor velho: um volume mudado no modelo sem avisar ninguém tem de aparecer
    {
        const auto before = engineState (app);
        auto* m = model.data().findMixer (faderTrack);

        if (m != nullptr)
            m->volumeDb -= 7.0f;

        app.getProjector().sync (model.get(), model.projectFolder(), change::all);
        rep.check (m != nullptr && engineState (app) != before, "conferência: um volume que o motor não recebeu aparece na comparação"_t);

        if (m != nullptr)
            m->volumeDb += 7.0f;

        app.getProjector().sync (model.get(), model.projectFolder(), change::all);
    }
}

} // namespace whynot::selftest
