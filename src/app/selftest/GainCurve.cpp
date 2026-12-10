// Autoteste da curva de ganho no bloco de áudio (10/12; docs/pesquisa-comunidade-2026-12.md, candidato 8):
// audio.setGainCurve põe pontos (ms, dB) no bloco; o export segue a curva (reta em dB entre os pontos); o .wnl leva a
// curva (os dois escritores iguais, o recurso "playlist.gainCurve" em app.features); a playlist desenha a linha, e o
// mouse edita os pontos (curva-mouse.png).
// Captura sem janela (curva-de-ganho.png).

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"
#include "../../ui/Playlist.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

void runGainCurveSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto work = ctx.work.getChildFile ("curva-ganho");
    work.createDirectory();
    constexpr double rate = 48000.0;

    rep.section ("Curva de ganho no bloco (pesquisa da comunidade, 10/12)"_t);

    for (const int channels : { 1, 2 })
    {
        const juce::String label = channels == 1 ? "mono"_t : "estéreo"_t;

        // 2 s de seno a 440 Hz, pico 0,25
        app.run ("project.new");
        app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
        app.run ("transport.setSongMode", args ({ { "on", true } }));
        juce::AudioBuffer<float> sine (channels, (int) (2.0 * rate));

        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < sine.getNumSamples(); ++i)
                sine.setSample (ch, i, (float) (0.25 * std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / rate)));

        const auto wav = work.getChildFile ("seno-" + juce::String (channels) + ".wav");
        wav.deleteFile();

        if (auto stream = std::unique_ptr<juce::OutputStream> (wav.createOutputStream().release()))
        {
            juce::WavAudioFormat format;
            if (auto w = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (channels).withBitsPerSample (24)))
                w->writeFromAudioSampleBuffer (sine, 0, sine.getNumSamples());
        }

        const auto added = app.run ("playlist.addItem", args ({ { "kind", "audio" }, { "path", wav.getFullPathName() }, { "track", 1 }, { "start", 0 } }));
        const auto id = added.value["item"].toString();
        auto render = [&] (const juce::String& name)
        {
            const auto f = work.getChildFile (juce::String (channels) + "-" + name);
            app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "what", "song" } }));
            return readWav (f);
        };

        const auto plain = render ("sem-curva.wav");
        const float early = juce::jmax (1.0e-6f, peakIn (plain, 0.2, 0.8)), mid = juce::jmax (1.0e-6f, peakIn (plain, 0.998, 1.002)),
                    late = juce::jmax (1.0e-6f, peakIn (plain, 1.3, 1.9));

        // 0 dB até 0,9 s, desce reto em dB até -12 dB em 1,1 s e fica
        juce::Array<juce::var> pts;
        for (auto [ms, db] : { std::pair { 0, 0.0 }, std::pair { 900, 0.0 }, std::pair { 1100, -12.0 } })
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("ms", ms);
            o->setProperty ("db", db);
            pts.add (juce::var (o));
        }

        const auto set = app.run ("audio.setGainCurve", args ({ { "item", id }, { "points", pts } }));
        const auto* item = model.get().findItem (id);
        rep.check (added.ok && set.ok && item != nullptr && item->gainCurve.size() == 3 && item->gainCurve[2].v == -12.0f,
                   "audio.setGainCurve guarda os 3 pontos ("_t + label + ")" + (set.ok ? juce::String() : ": " + set.error));

        const auto curved = render ("com-curva.wav");
        const float dbEarly = 20.0f * std::log10 (juce::jmax (1.0e-6f, peakIn (curved, 0.2, 0.8)) / early);
        const float dbMid = 20.0f * std::log10 (juce::jmax (1.0e-6f, peakIn (curved, 0.998, 1.002)) / mid);
        const float dbLate = 20.0f * std::log10 (juce::jmax (1.0e-6f, peakIn (curved, 1.3, 1.9)) / late);
        rep.check (std::abs (dbEarly) < 0.3f && std::abs (dbMid + 6.0f) < 1.5f && std::abs (dbLate + 12.0f) < 0.5f,
                   "no export ("_t + label + "): " + juce::String (dbEarly, 1) + " dB antes, " + juce::String (dbMid, 1) + " dB no meio da descida (espera -6), "
                       + juce::String (dbLate, 1) + " dB depois (espera -12)");

        if (channels == 1)
        {
            // o .wnl
            {
                const auto& p = model.get();
                const auto json = wnl::toJson (p);
                Project back;
                wnl::LoadReport report;
                const bool read = wnl::fromJson (json, back, &report).wasOk();
                const auto* again = back.findItem (id);
                rep.check (json == wnl::toJsonReference (p) && json.contains ("\"gainCurve\"") && json.contains ("playlist.gainCurve") && read
                               && again != nullptr && item != nullptr && again->gainCurve == item->gainCurve && ! report.savedByNewerApp(),
                           "o .wnl leva a curva (os dois escritores iguais, o recurso em app.features) e volta igual"_t);
            }

            // a tela
            {
                theme::LookAndFeel laf;
                juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
                host.setLookAndFeel (&laf);
                host.setSize (900, 260);
                Playlist list (app);
                host.addAndMakeVisible (list);
                list.setBounds (host.getLocalBounds());
                list.refresh (model.get());
                const auto png = ctx.work.getChildFile ("curva-de-ganho.png");
                const auto image = juce::SoftwareImageType().convert (host.createComponentSnapshot (host.getLocalBounds(), true, 1.0f));
                png.deleteFile();
                bool saved = false;

                if (juce::FileOutputStream out (png); out.openedOk())
                    saved = juce::PNGImageFormat().writeImageToStream (image, out);

                rep.check (saved, "captura da playlist com a curva no bloco (curva-de-ganho.png)"_t);
                host.removeChildComponent (&list);
                host.setLookAndFeel (nullptr);
            }

            // limites e desfazer
            juce::Array<juce::var> tooMany;
            for (int i = 0; i < maxGainCurvePoints + 1; ++i)
            {
                auto* o = new juce::DynamicObject();
                o->setProperty ("ms", i * 10);
                o->setProperty ("db", -1.0);
                tooMany.add (juce::var (o));
            }

            rep.check (! app.run ("audio.setGainCurve", args ({ { "item", id }, { "points", tooMany } })).ok
                           && ! app.run ("audio.setGainCurve", args ({ { "item", "nada" } })).ok,
                       "mais de 64 pontos e bloco que não existe são recusados"_t);
            rep.check (app.run ("audio.setGainCurve", args ({ { "item", id } })).ok && model.get().findItem (id)->gainCurve.empty()
                           && app.run ("edit.undo").ok && model.get().findItem (id)->gainCurve.size() == 3,
                       "sem pontos tira a curva; Ctrl+Z volta"_t);

        }
    }   // mono e estéreo

    // Editar com o mouse (10/12): a curva reta do menu do bloco, o clique na linha cria um ponto, arrastar move,
    // duplo clique e botão direito apagam. A grade sem janela; a linha é achada pela dica do mouse.
    rep.section ("Curva de ganho com o mouse (10/12)"_t);
    {
        app.run ("project.new");
        app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
        const auto added = app.run ("playlist.addItem", args ({ { "kind", "audio" }, { "path", work.getChildFile ("seno-1.wav").getFullPathName() },
                                                                { "track", 1 }, { "start", 0 } }));
        const auto id = added.value["item"].toString();
        auto curve = [&model, id] { const auto* it = model.get().findItem (id); return it != nullptr ? it->gainCurve : std::vector<CurvePoint>(); };

        // o que o item "Curva de ganho" do menu do bloco faz: dois pontos em 0 dB nas pontas, e a curva fica
        const auto flat = app.run ("audio.setGainCurve", args ({ { "item", id }, { "points", juce::Array<juce::var> {
                                       args ({ { "ms", 0 }, { "db", 0.0 } }), args ({ { "ms", 2000 }, { "db", 0.0 } }) } } }));
        rep.check (added.ok && flat.ok && curve().size() == 2, "a curva reta em 0 dB fica no bloco (antes sumia por não mudar nada)"_t);

        theme::LookAndFeel laf;
        juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
        host.setLookAndFeel (&laf);
        host.setBounds (0, 0, 1200, 300);
        {
            PlaylistGrid grid (app);
            host.addAndMakeVisible (grid);
            grid.setBounds (host.getLocalBounds());
            grid.refresh (model.get());
            grid.zoomToRange (0, ticksPerBar4);   // o bloco de 2 s (1 compasso a 120) ocupa a grade

            auto mouseAt = [&grid] (juce::Point<float> p, juce::ModifierKeys mods)
            {
                const auto now = juce::Time::getCurrentTime();
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, mods,
                                         juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                                         juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                                         juce::MouseInputSource::defaultTiltY, &grid, &grid, now, p, now, 1, false);
            };
            const juce::ModifierKeys left (juce::ModifierKeys::leftButtonModifier), right (juce::ModifierKeys::rightButtonModifier);

            // a linha: desce na coluna do meio até a dica falar da curva
            const float x = grid.getWidth() * 0.6f;
            float y = -1.0f;

            for (float probe = 0.0f; probe < (float) grid.getHeight() && y < 0.0f; probe += 1.0f)
            {
                grid.mouseMove (mouseAt ({ x, probe }, {}));

                if (grid.getTooltip().startsWith ("Curva de ganho"))
                    y = probe + 2.0f;   // a faixa de 5 px em volta da linha: o meio dela
            }

            rep.check (y >= 0.0f, "a dica do mouse acha a linha laranja"_t);

            grid.mouseDown (mouseAt ({ x, y }, left));
            grid.mouseUp (mouseAt ({ x, y }, left));
            grid.refresh (model.get());   // no app, a janela avisa a grade a cada mudança; aqui, à mão
            auto pts = curve();
            rep.check (pts.size() == 3 && pts[1].v == 0.0f && pts[1].t > 0 && pts[1].t < 2000,
                       "clique na linha cria um ponto nela ("_t + juce::String ((int) pts.size()) + " pontos)");

            // arrasta o ponto 15 px para baixo (o corpo do bloco tem uns 35)
            grid.mouseDown (mouseAt ({ x, y }, left));
            grid.mouseDrag (mouseAt ({ x, y + 8.0f }, left));
            grid.mouseDrag (mouseAt ({ x, y + 15.0f }, left));
            grid.mouseUp (mouseAt ({ x, y + 15.0f }, left));
            grid.refresh (model.get());
            pts = curve();
            const float dragged = pts.size() == 3 ? pts[1].v : 0.0f;
            rep.check (pts.size() == 3 && dragged < -3.0f, "arrastar para baixo abaixa o ponto ("_t + juce::String (dragged, 1) + " dB)");

            const auto png = ctx.work.getChildFile ("curva-mouse.png");
            const auto image = juce::SoftwareImageType().convert (host.createComponentSnapshot (host.getLocalBounds(), true, 1.0f));
            png.deleteFile();
            bool saved = false;

            if (juce::FileOutputStream out (png); out.openedOk())
                saved = juce::PNGImageFormat().writeImageToStream (image, out);

            rep.check (saved, "captura da grade com o ponto arrastado (curva-mouse.png)"_t);

            // o ponto agora está 15 px abaixo: duplo clique apaga, Ctrl+Z volta, botão direito apaga
            grid.refresh (model.get());
            grid.mouseDoubleClick (mouseAt ({ x, y + 15.0f }, left));
            const bool doubleDeleted = curve().size() == 2;
            const bool undone = app.run ("edit.undo").ok && curve().size() == 3;
            grid.refresh (model.get());
            grid.mouseDown (mouseAt ({ x, y + 15.0f }, right));
            grid.mouseUp (mouseAt ({ x, y + 15.0f }, right));
            rep.check (doubleDeleted && undone && curve().size() == 2 && model.get().findItem (id) != nullptr,
                       "duplo clique apaga o ponto, Ctrl+Z volta, botão direito apaga o ponto (e não o bloco)"_t);

            host.removeChildComponent (&grid);
        }
        host.setLookAndFeel (nullptr);
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
