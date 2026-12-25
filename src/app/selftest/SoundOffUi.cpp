// Fluidez (25/12): soltar um som no channel rack lia e analisava o arquivo na tela (nota e papel): 51 de 52 ms no
// CI, quase tudo na análise. Mede a tela parada do jeito antigo e com background, confere que o canal entra igual,
// num Ctrl+Z só, e que o soltar pelo rack já vai pelo fundo. Meta: 50 ms.

#include "SelfTestKit.h"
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

    // medida, sem meta (25/12): trocar o sample soltando sobre o nome do canal (channel.setSample) acha a nota na tela
    {
        const auto d = folder.getChildFile ("d").getChildFile ("som grave.wav");
        d.getParentDirectory().createDirectory();
        a.copyFileTo (d);
        app.run ("project.new");
        app.run ("channel.addSampler", args ({ { "path", a.getFullPathName() }, { "detectRoot", false }, { "detectRole", false } }));
        const auto id = model.get().channels.back().id;
        std::vector<double> withNote, without;

        for (int i = 0; i < 5; ++i)
        {
            t0 = nowMs();
            app.run ("channel.setSample", args ({ { "channel", id }, { "path", d.getFullPathName() } }));
            withNote.push_back (nowMs() - t0);
            app.run ("edit.undo");
            t0 = nowMs();
            app.run ("channel.setSample", args ({ { "channel", id }, { "path", d.getFullPathName() }, { "detectRoot", false } }));
            without.push_back (nowMs() - t0);
            app.run ("edit.undo");
        }

        std::sort (withNote.begin(), withNote.end());
        std::sort (without.begin(), without.end());
        rep.check (true, "medida: trocar o sample de um canal (som de 4 s) para a tela "_t + ms (withNote[2]) + " achando a nota e "
                             + ms (without[2]) + " sem achar (mediana de 5)");
    }

    app.run ("project.new");
    app.getProjector().setAsyncSampleLoads (false);
    folder.deleteRecursively();
}

} // namespace whynot::selftest
