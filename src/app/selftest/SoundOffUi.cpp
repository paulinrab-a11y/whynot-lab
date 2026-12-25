// Fluidez (25/12): soltar um som no channel rack lia e analisava o arquivo na tela (nota e papel): 51 de 52 ms no
// CI, quase tudo na análise. Mede a tela parada do jeito antigo e com background, confere que o canal entra igual,
// num Ctrl+Z só, e que o soltar pelo rack já vai pelo fundo. Meta: 50 ms.

#include "SelfTestKit.h"
#include "../../commands/BackgroundRerun.h"
#include "../../ui/ChannelRack.h"
#include "../../ui/NoteNames.h"
#include "../../ui/Theme.h"

#include <algorithm>
#include <vector>

namespace whynot::selftest
{

namespace
{
    constexpr double screenBudgetMs = 50.0;

    double nowMs()   { return juce::Time::getMillisecondCounterHiRes(); }
    juce::String ms (double v)   { return juce::String (v, 1) + " ms"; }

    /** Um som grave de 4 s, sem nome que diga o papel: passa pela análise da nota e do papel. */
    bool writeSound (const juce::File& file)
    {
        constexpr double rate = 48000.0;
        const int n = (int) (rate * 4.0);
        juce::AudioBuffer<float> b (1, n);

        for (int i = 0; i < n; ++i)
            b.setSample (0, i, (float) (0.7 * std::sin (juce::MathConstants<double>::twoPi * 55.0 * i / rate) * std::exp (-i / rate * 0.8)));

        file.getParentDirectory().createDirectory();
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> out (file.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        return w != nullptr && w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    bool waitFor (const std::function<bool()>& done, int timeoutMs, double& longest)
    {
        const auto until = nowMs() + timeoutMs;
        longest = 0.0;

        while (! done() && nowMs() < until)
        {
            const auto t0 = nowMs();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            longest = juce::jmax (longest, nowMs() - t0 - 10.0);
        }

        return done();
    }

    /** O que a análise decide no canal: nome, nota, papel (mono, one shot, ataque, corte). */
    juce::String lastChannel (const Project& p)
    {
        if (p.channels.empty())
            return {};

        const auto& ch = p.channels.back();
        return ch.name + ":" + juce::String (ch.rootKey) + ":" + juce::String (ch.rootCents, 1) + ":" + juce::String ((int) ch.mono) + ":"
               + juce::String ((int) ch.oneShot) + ":" + juce::String (ch.attackMs, 1) + ":" + juce::String ((int) ch.cutItself);
    }
}

/** (25/12) Onde vai a maior espera de um comando em segundo plano, por etapa, em 5 voltas (mediana e pior): a fila de
    mensagens parada (só a máquina), esperando a leitura, o passo da chegada (o comando de novo com o passo de
    desfazer, o aviso, selecionar), os 300 ms depois e o projetor. `start` faz a volta e devolve quantos canais havia. */
void measureArrivalByStage (SelfTestContext& ctx, const juce::String& what, const std::function<size_t (int round)>& start)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    auto step = [] { const auto s = nowMs(); juce::MessageManager::getInstance()->runDispatchLoopUntil (10); return nowMs() - s - 10.0; };
    auto mid = [] (std::vector<double> v) { std::sort (v.begin(), v.end()); return v.empty() ? 0.0 : v[v.size() / 2]; };
    auto top = [] (const std::vector<double>& v) { return v.empty() ? 0.0 : *std::max_element (v.begin(), v.end()); };

    std::vector<double> idle;
    for (int i = 0; i < 100; ++i)
        idle.push_back (step());

    rep.lines.add ("  "_t + what + " por etapa: fila parada, um passo de 10 ms passa " + ms (mid (idle)) + " (mediana de 100), pior " + ms (top (idle)));
    std::vector<double> waitingAll, atAll, afterAll, runAll, toldAll, doneAll, syncAll;

    for (int round = 0; round < 5; ++round)
    {
        const auto count = start (round);
        double waiting = 0.0, arriving = 0.0, settling = 0.0;
        const auto until = nowMs() + 60000.0;

        while (model.get().channels.size() <= count && nowMs() < until)
        {
            const auto o = step();

            if (model.get().channels.size() > count)
                arriving = o;
            else
                waiting = juce::jmax (waiting, o);
        }

        for (int i = 0; i < 30; ++i)   // 300 ms depois: o projetor e o que mais a chegada pôs na fila
            settling = juce::jmax (settling, step());

        const auto t = lastRerunTiming();
        double syncTotal = 0.0, worstMs = 0.0;
        juce::String worst;

        for (const auto& [name, taken] : app.getProjector().lastSyncTimes)
        {
            syncTotal += taken;

            if (taken > worstMs)
            {
                worstMs = taken;
                worst = name;
            }
        }

        waitingAll.push_back (waiting); atAll.push_back (arriving); afterAll.push_back (settling);
        runAll.push_back (t.stepMs); toldAll.push_back (t.noticeMs); doneAll.push_back (t.doneMs); syncAll.push_back (syncTotal);
        rep.lines.add ("  "_t + what + " por etapa, volta " + juce::String (round + 1) + ": esperando " + ms (waiting) + ", no passo da chegada "
                       + ms (arriving) + " (comando de novo " + ms (t.stepMs) + ", aviso " + ms (t.noticeMs) + ", selecionar "
                       + ms (t.doneMs) + "), depois " + ms (settling) + "; projetor " + ms (syncTotal)
                       + (worst.isNotEmpty() ? " (o maior: " + worst + " " + ms (worstMs) + ")" : juce::String()));
        app.run ("edit.undo");
    }

    rep.lines.add ("  "_t + what + " por etapa, mediana / pior das 5: esperando " + ms (mid (waitingAll)) + " / " + ms (top (waitingAll))
                   + "; no passo da chegada " + ms (mid (atAll)) + " / " + ms (top (atAll)) + "; comando de novo " + ms (mid (runAll)) + " / "
                   + ms (top (runAll)) + "; aviso " + ms (mid (toldAll)) + " / " + ms (top (toldAll)) + "; selecionar " + ms (mid (doneAll))
                   + " / " + ms (top (doneAll)) + "; depois " + ms (mid (afterAll)) + " / " + ms (top (afterAll)) + "; projetor "
                   + ms (mid (syncAll)) + " / " + ms (top (syncAll)));
}

void runSoundOffUiSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    rep.section ("Fluidez: soltar um som no channel rack sem parar a tela (25/12)"_t);

    // o mesmo som em três pastas: o que uma leitura guardou não vale para as outras (o cache é por caminho)
    const auto folder = ctx.work.getChildFile ("fluidez-som");
    folder.deleteRecursively();
    const auto a = folder.getChildFile ("a").getChildFile ("som grave.wav");
    const auto b = folder.getChildFile ("b").getChildFile ("som grave.wav");
    const auto c = folder.getChildFile ("c").getChildFile ("som grave.wav");
    const bool made = writeSound (a) && b.getParentDirectory().createDirectory() && a.copyFileTo (b)
                      && c.getParentDirectory().createDirectory() && a.copyFileTo (c);
    rep.check (made, "som grave de 4 s sem nome que diga o papel, em três pastas"_t);

    if (! made)
        return;

    app.getProjector().setAsyncSampleLoads (true);   // como no app com janela

    // do jeito antigo: a análise na tela
    app.run ("project.new");
    const auto before = model.get().channels.size();
    auto t0 = nowMs();
    const auto sync = app.run ("channel.addSampler", args ({ { "path", a.getFullPathName() } }));
    const double syncMs = nowMs() - t0;
    const auto expected = lastChannel (model.get());
    rep.check (sync.ok && model.get().channels.size() == before + 1, "do jeito antigo o canal entra: "_t + expected);

    // com background: o comando volta na hora e o canal entra quando a leitura acaba
    // o aviso da barra traz a nota achada, como o soltar na hora dizia
    juce::String notice;
    const auto keepNotice = app.onNotice;
    app.onNotice = [&notice] (const juce::String& text, bool) { notice << text << " | "; };   // todos os avisos do trecho
    const int cents = juce::roundToInt ((double) sync.value["rootCents"]);
    const auto expectedNote = "Nota do sample: "_t + noteNamePt ((int) sync.value["rootKey"])
                              + (cents != 0 ? (cents > 0 ? " +" : " ") + juce::String (cents) + " cents" : juce::String());

    app.run ("project.new");
    t0 = nowMs();
    const auto pending = app.run ("channel.addSampler", args ({ { "path", b.getFullPathName() }, { "background", true } }));
    const double frozen = nowMs() - t0;
    double longest = 0.0;
    const bool arrived = waitFor ([&] { return model.get().channels.size() > before; }, 30000, longest);
    app.onNotice = keepNotice;
    rep.check ((bool) sync.value["rootDetected"] && notice.contains (expectedNote),
               "o aviso do som lido no fundo traz a nota: \""_t + notice + "\"");

    rep.lines.add ("  som avulso: tela parada do jeito antigo "_t + ms (syncMs) + "; em segundo plano " + ms (frozen)
                   + " no comando e " + ms (longest) + " na maior espera");
    rep.check (pending.ok && (bool) pending.value["pending"], "com background o comando volta na hora (pending)"_t);
    rep.check (frozen < screenBudgetMs && longest < screenBudgetMs,
               "em segundo plano a tela para menos de 50 ms ("_t + ms (juce::jmax (frozen, longest)) + "; do jeito antigo " + ms (syncMs) + ")");
    rep.check (arrived && lastChannel (model.get()) == expected, "o canal entra igual ao do jeito antigo ("_t + lastChannel (model.get()) + ")");
    app.run ("edit.undo");
    rep.check (model.get().channels.size() == before, "um Ctrl+Z tira o canal que entrou"_t);

    // (25/12) onde vai a maior espera, por etapa, em 5 voltas: no Mac do CI ela passou de 50 ms (53.8)
    measureArrivalByStage (ctx, "som avulso"_t, [&] (int round)
    {
        const auto v = folder.getChildFile ("v" + juce::String (round)).getChildFile ("som grave.wav");
        v.getParentDirectory().createDirectory();
        a.copyFileTo (v);
        app.run ("project.new");
        const auto count = model.get().channels.size();
        app.run ("channel.addSampler", args ({ { "path", v.getFullPathName() }, { "background", true } }));
        return count;
    });

    // pelo rack: soltar o arquivo na área vazia vai pelo fundo (no código antigo, a análise rodava aqui, na tela)
    {
        theme::LookAndFeel laf;
        juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
        host.setLookAndFeel (&laf);
        host.setSize (1200, 2000);
        ChannelRack rack (app);
        host.addAndMakeVisible (rack);
        rack.setBounds (host.getLocalBounds());

        app.run ("project.new");
        t0 = nowMs();
        rack.filesDropped (juce::StringArray { c.getFullPathName() }, 600, 1990);   // embaixo de todos os canais
        const double dropMs = nowMs() - t0;
        const bool dropped = waitFor ([&] { return model.get().channels.size() > before; }, 30000, longest);

        rep.check (dropped && dropMs < screenBudgetMs && longest < screenBudgetMs && lastChannel (model.get()) == expected,
                   "soltar o arquivo no rack: a tela para "_t + ms (juce::jmax (dropMs, longest)) + " (meta 50 ms) e o canal entra igual");

        host.removeChildComponent (&rack);
        host.setLookAndFeel (nullptr);
    }

    // trocar o sample soltando sobre o nome do canal (channel.setSample): achar a nota do som novo levava ~70 ms na tela
    {
        // cada troca num caminho novo: o que uma leitura guardou não vale para a seguinte
        auto copyOf = [&] (const juce::String& sub)
        {
            const auto f = folder.getChildFile (sub).getChildFile ("som grave.wav");
            f.getParentDirectory().createDirectory();
            a.copyFileTo (f);
            return f;
        };

        app.run ("project.new");
        app.run ("channel.addSampler", args ({ { "path", a.getFullPathName() }, { "detectRoot", false }, { "detectRole", false } }));
        const auto id = model.get().channels.back().id;
        const auto oldPath = model.get().channels.back().samplePath;
        auto channelOf = [&]() -> const Channel* { return model.get().findChannel (id); };

        // do jeito antigo (o comando na hora), mediana de 5
        std::vector<double> syncTimes;
        int syncKey = -1;
        float syncCents = 0.0f;

        for (int i = 0; i < 5; ++i)
        {
            const auto f = copyOf ("troca-" + juce::String (i));
            t0 = nowMs();
            app.run ("channel.setSample", args ({ { "channel", id }, { "path", f.getFullPathName() } }));
            syncTimes.push_back (nowMs() - t0);
            syncKey = channelOf()->rootKey;
            syncCents = channelOf()->rootCents;
            app.run ("edit.undo");
        }

        std::sort (syncTimes.begin(), syncTimes.end());

        // com background: volta na hora, a troca entra com a mesma nota, num Ctrl+Z
        const auto e = copyOf ("troca-fundo");
        juce::String swapNotice;
        const auto keep = app.onNotice;
        app.onNotice = [&swapNotice] (const juce::String& text, bool) { swapNotice << text << " | "; };
        t0 = nowMs();
        const auto swap = app.run ("channel.setSample", args ({ { "channel", id }, { "path", e.getFullPathName() }, { "background", true } }));
        const double swapFrozen = nowMs() - t0;
        const auto ePath = e.getFullPathName().replaceCharacter ('\\', '/');
        const bool swapped = waitFor ([&] { return channelOf() != nullptr && channelOf()->samplePath == ePath; }, 30000, longest);

        rep.lines.add ("  trocar sample: tela parada do jeito antigo "_t + ms (syncTimes[2]) + " (mediana de 5); em segundo plano "
                       + ms (swapFrozen) + " no comando e " + ms (longest) + " na maior espera");
        rep.check (swap.ok && (bool) swap.value["pending"] && swapFrozen < screenBudgetMs && longest < screenBudgetMs,
                   "trocar sample em segundo plano: a tela para menos de 50 ms ("_t + ms (juce::jmax (swapFrozen, longest)) + "; do jeito antigo "
                       + ms (syncTimes[2]) + ")");
        rep.check (swapped && channelOf()->rootKey == syncKey && channelOf()->rootCents == syncCents && swapNotice.contains ("Sample trocado"),
                   "a troca entra com a mesma nota do jeito antigo ("_t + juce::String (syncKey) + ") e o aviso sai na barra: \"" + swapNotice + "\"");
        app.run ("edit.undo");
        rep.check (channelOf() != nullptr && channelOf()->samplePath == oldPath, "um Ctrl+Z volta o sample de antes"_t);

        // o canal apagado durante a leitura: avisa e não faz nada
        const auto g = copyOf ("troca-apagado");
        swapNotice.clear();
        const auto count = model.get().channels.size();
        app.run ("channel.setSample", args ({ { "channel", id }, { "path", g.getFullPathName() }, { "background", true } }));
        app.run ("channel.remove", args ({ { "channel", id } }));
        waitFor ([&] { return swapNotice.contains ("apagado"); }, 30000, longest);
        app.onNotice = keep;
        const auto gPath = g.getFullPathName().replaceCharacter ('\\', '/');
        const bool untouched = model.get().channels.size() == count - 1
                               && std::none_of (model.get().channels.begin(), model.get().channels.end(),
                                                [&] (const Channel& ch) { return ch.samplePath == gPath; });
        rep.check (untouched && swapNotice.contains ("nada mudou"),
                   "o canal apagado durante a leitura: nada muda e a barra avisa (\""_t + swapNotice + "\")");
    }

    app.run ("project.new");
    app.getProjector().setAsyncSampleLoads (false);
    folder.deleteRecursively();
}

} // namespace whynot::selftest
