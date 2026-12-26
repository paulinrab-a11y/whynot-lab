// Autoteste da playlist lisa (23/12, leva 53; pedido do Paulo: "ficar liso, todas as animações serem bem lisinhas").
// Um projeto com 40 raias e 800 blocos, sem janela, com quadros de 60 Hz chamados à mão (PlaylistGrid::animate):
// - rolar e dar zoom andam em passos pequenos até o alvo, em vez de pular tudo num quadro;
// - arrastar um bloco não roda comando a cada passo do mouse (o motor refazia o grafo no meio do gesto);
// - um quadro inteiro (andar e pintar 1920x1080) custa menos do que só desenhar as notas à vista uma a uma (24/12:
//   47 a 72 % disso; a playlist de antes, 135 % ou mais). A meta é
//   8 ms, só no relatório: com o PC cheio o mesmo código deu de 5,9 a 14,4 ms (24/12), mesmo contando ciclos da thread.

#include "CpuClock.h"
#include "SelfTestKit.h"
#include "TimingKit.h"
#include "../../model/WnlFormat.h"
#include "../../ui/Icons.h"
#include "../../ui/Playlist.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    constexpr double frame60 = 1.0 / 60.0, frameBudgetMs = 8.0;

    juce::String ms (double v)   { return juce::String (v, 2).replaceCharacter ('.', ',') + " ms"; }

    juce::MouseEvent mouseAt (juce::Component& c, juce::Point<float> p, juce::Point<float> down, juce::ModifierKeys mods)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), p, mods,
                 juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                 juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
                 &c, &c, now, down, now, 1, p != down };
    }

    void wheel (PlaylistGrid& c, float notches, juce::ModifierKeys mods)
    {
        juce::MouseWheelDetails w;
        w.deltaX = 0.0f;
        w.deltaY = 0.14f * notches;
        w.isReversed = w.isSmooth = w.isInertial = false;
        const juce::Point<float> p { 900.0f, 500.0f };
        c.mouseWheelMove (mouseAt (c, p, p, mods), w);
    }

    /** Anota se a grade mandou repintar, sem janela. */
    struct RepaintAsked final : juce::CachedComponentImage
    {
        explicit RepaintAsked (bool& a) : asked (a) {}
        void paint (juce::Graphics&) override                    {}
        bool invalidateAll() override                            { return asked = true; }
        bool invalidate (const juce::Rectangle<int>&) override   { return asked = true; }
        void releaseResources() override                         {}
        bool& asked;
    };

    /** O que a grade mandou repintar, para pintar só isso, como a janela faz. */
    struct DirtyRegion final : juce::CachedComponentImage
    {
        DirtyRegion (juce::RectangleList<int>& d, juce::Rectangle<int> a) : dirty (d), area (a) {}
        void paint (juce::Graphics&) override                     {}
        bool invalidateAll() override                             { dirty.add (area); return true; }
        bool invalidate (const juce::Rectangle<int>& r) override  { dirty.add (r.getIntersection (area)); return true; }
        void releaseResources() override                          {}
        juce::RectangleList<int>& dirty;
        juce::Rectangle<int> area;
    };

    /** 40 raias, 800 blocos (760 de padrão, 40 de áudio), 8 padrões com 6 canais tocando. */
    Project manyLanes (const Project& base, const juce::File& tone)
    {
        Project p = base;
        p.patterns.clear();
        p.playlistTracks.clear();
        p.playlistItems.clear();
        std::vector<juce::String> players;

        for (auto& c : p.channels)
            if (! c.isAudio() && players.size() < 6)
                players.push_back (c.id);

        Channel audio;
        audio.id = "ch_liso";
        audio.name = "Voz lisa";
        audio.kind = "audio";
        audio.samplePath = tone.getFullPathName();
        p.channels.push_back (audio);

        for (int k = 0; k < 8; ++k)
        {
            Pattern pat;
            pat.id = "pt_liso" + juce::String (k);
            pat.name = "Padrão longo "_t + juce::String (k + 1);
            pat.lengthSteps = 16;

            for (size_t c = 0; c < players.size(); ++c)
            {
                int id = 1;

                for (int n = 0; n < 16; ++n)
                    pat.notes[players[c]].push_back ({ id++, n * ticksPerStep, ticksPerStep / 2, 40 + (n * 5 + k * 3 + (int) c) % 36, 100, false });
            }

            p.patterns.push_back (pat);
        }

        p.currentPattern = p.patterns.front().id;

        for (int lane = 0; lane < 40; ++lane)
        {
            const auto id = "pl_liso" + juce::String (lane);
            p.playlistTracks.push_back ({ id, "Raia "_t + juce::String (lane + 1) });

            for (int bar = 0; bar < 20; ++bar)
            {
                PlaylistItem i;
                i.id = "it_liso" + juce::String (lane * 100 + bar);
                i.track = id;
                i.start = bar * ticksPerBar4;
                i.length = ticksPerBar4;

                if (bar == 7)
                {
                    i.kind = "audio";
                    i.ref = audio.id;
                }
                else
                {
                    i.ref = p.patterns[(size_t) (lane + bar) % p.patterns.size()].id;
                }

                p.playlistItems.push_back (i);
            }
        }

        return p;
    }

    /** Quadros medidos: o menor e a mediana, em ms de CPU da própria thread. */
    struct FrameCost { double best = 0.0, median = 0.0; };

    template <typename F>
    FrameCost costOf (int frames, double cyclesPerMs, F&& oneFrame)
    {
        std::vector<double> costs;

        for (int i = 0; i < frames; ++i)
        {
            const auto c0 = threadCycles();
            oneFrame (i);
            costs.push_back ((threadCycles() - c0) / cyclesPerMs);
        }

        std::sort (costs.begin(), costs.end());
        return { costs.front(), costs[costs.size() / 2] };
    }

    double measureCyclesPerMs()
    {
        double best = 0.0;

        for (int i = 0; i < 9; ++i)   // o maior: a rodada em que a thread não perdeu a vez
        {
            const auto c0 = threadCycles();
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            while (juce::Time::getMillisecondCounterHiRes() - t0 < 4.0) {}
            best = juce::jmax (best, (threadCycles() - c0) / (juce::Time::getMillisecondCounterHiRes() - t0));
        }

        return best;
    }
}

void runPlaylistGlideSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Playlist lisa: 40 raias e 800 blocos (leva 53)"_t);

    app.run ("project.new");
    const auto folder = ctx.work.getChildFile ("playlist-lisa");
    folder.createDirectory();
    const auto tone = folder.getChildFile ("tom.wav");
    {
        juce::AudioBuffer<float> b (1, 44100);

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, 0.3f * std::sin ((float) i * 0.03f));

        std::unique_ptr<juce::OutputStream> stream (tone.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16));
        rep.check (w != nullptr && w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()), "WAV de 1 s para os blocos de áudio"_t);
    }

    const auto file = folder.getChildFile ("Muitas raias.wnl");
    file.replaceWithText (wnl::toJson (manyLanes (model.get(), tone)));
    const auto opened = app.run ("project.open", args ({ { "path", file.getFullPathName() } }));
    rep.check (opened.ok && model.get().playlistItems.size() == 800 && model.get().playlistTracks.size() >= 40,
               "o projeto abre: "_t + juce::String ((int) model.get().playlistItems.size()) + " blocos em "
                   + juce::String ((int) model.get().playlistTracks.size()) + " raias " + opened.error);

    theme::LookAndFeel laf;
    juce::Component host;
    host.setLookAndFeel (&laf);
    host.setSize (1920, 1080);
    PlaylistGrid grid (app);
    host.addAndMakeVisible (grid);
    grid.setBounds (host.getLocalBounds());
    grid.refresh (model.get());
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);   // as miniaturas de onda

    const juce::Image screen (juce::Image::ARGB, 1920, 1080, true, juce::NativeImageType());
    auto paint = [&] (juce::Rectangle<int> dirty)
    {
        juce::Graphics g (screen);
        g.reduceClipRegion (dirty);
        grid.paintEntireComponent (g, true);
    };

    const auto all = grid.getLocalBounds();
    const juce::ModifierKeys none, ctrl (juce::ModifierKeys::commandModifier);   // Ctrl no Windows, Cmd no Mac
    const double cyclesPerMs = measureCyclesPerMs();

    for (int i = 0; i < 5; ++i)
        paint (all);

    // ---- a imagem dos blocos é nítida: neste zoom cada nota ocupa 3 de cada 6 colunas, sem borrar para os lados
    {
        const juce::Image::BitmapData px (screen, juce::Image::BitmapData::readOnly);
        int empty = 0;

        for (int x = 160; x < 238; ++x)
        {
            bool same = true;

            for (int y = 51; y < 76; ++y)
                same = same && px.getPixelColour (x, y) == px.getPixelColour (x, 50);

            empty += same ? 1 : 0;
        }

        rep.check (empty == 39, "as notas dos blocos saem nítidas: "_t + juce::String (empty) + " de 78 colunas vazias (certo: 39)");
    }

    // e iguais às desenhadas uma a uma, também com a escala do monitor em 125, 150 e 200 % (o miolo da raia 1, compassos 1 a 7),
    // com a grade no canto da janela e deslocada nela (1 x 1,25 cai no meio de um pixel, como no app)
    for (const int offset : { 0, 1 })
    for (const float scale : { 1.0f, 1.25f, 1.5f, 2.0f })
    {
        grid.setTopLeftPosition (offset, offset);
        auto shot = [&] (int widest)
        {
            const juce::Image image (juce::Image::ARGB, 1920, 1080, true, juce::NativeImageType());
            const juce::ScopedValueSetter<int> limit (grid.widestPicture, widest);
            {
                juce::Graphics g (image);
                g.addTransform (juce::AffineTransform::scale (scale));
                host.paintEntireComponent (g, true);
            }
            return image;
        };
        const auto asPicture = shot (grid.widestPicture), oneByOne = shot (0);
        const juce::Image::BitmapData a (asPicture, juce::Image::BitmapData::readOnly), b (oneByOne, juce::Image::BitmapData::readOnly);
        const auto area = ((juce::Rectangle<float> (150.0f, 48.0f, 7.0f * 96.0f, 30.0f) + juce::Point<float> ((float) offset, (float) offset)) * scale).toNearestInt();
        double sum = 0.0;

        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
                sum += std::abs ((int) a.getPixelColour (x, y).getGreen() - (int) b.getPixelColour (x, y).getGreen());

        const double mean = sum / (area.getWidth() * area.getHeight());
        rep.check (mean < 1.0, "monitor a "_t + juce::String (juce::roundToInt (scale * 100.0f)) + " %, grade em "_t + juce::String (offset) + ": a imagem difere das notas uma a uma em "_t
                                   + juce::String (mean, 2) + " de 255, na média"_t);
    }

    grid.setTopLeftPosition (0, 0);

    for (int i = 0; i < 3; ++i)
        paint (all);

    // ---- o custo de um quadro
    const auto busy0 = machineBusyMs(), wall0 = juce::Time::getMillisecondCounterHiRes();
    auto stillCost = [&] { return costOf (30, cyclesPerMs, [&] (int) { paint (all); }); };
    auto scrollCost = [&] { return costOf (60, cyclesPerMs, [&] (int i) { if (i % 6 == 0) wheel (grid, i < 30 ? -1.0f : 1.0f, none); grid.animate (frame60); paint (all); }); };
    const auto still = stillCost(), scroll = scrollCost();
    const auto zoom = costOf (60, cyclesPerMs, [&] (int i) { if (i % 6 == 0) wheel (grid, i < 30 ? 1.0f : -1.0f, ctrl); grid.animate (frame60); paint (all); });
    const auto column = costOf (60, cyclesPerMs, [&] (int i) { paint ({ 600 + 7 * i, 0, 5, all.getHeight() }); });
    rep.check (true, "um quadro (o menor / a mediana, em ms de CPU): parada "_t + ms (still.best) + " / " + ms (still.median) + ", rolando "
                         + ms (scroll.best) + " / " + ms (scroll.median) + ", no zoom " + ms (zoom.best) + " / " + ms (zoom.median)
                         + ", a coluna da agulha " + ms (column.best) + " / " + ms (column.median));

    // a régua: só as notas à vista (340 blocos de 96), uma a uma, na mesma máquina e no mesmo instante
    const auto oneByOne = costOf (15, cyclesPerMs, [&] (int)
    {
        juce::Graphics g (screen);
        g.setColour (theme::colour::textDim);

        for (int i = 0; i < 340 * 96; ++i)
            g.fillRect (150.0f + (float) (i % 290) * 6.0f, 48.0f + (float) (i / 290) * 8.7f, 3.0f, 1.5f);
    });

    // de onde vem o custo, para comparar o Windows com o Mac: as mesmas partes, soltas, com 340 blocos
    {
        const auto byNote = costOf (15, cyclesPerMs, [&] (int) { const juce::ScopedValueSetter<int> limit (grid.widestPicture, 0); paint (all); });
        auto noBlocks = model.get();
        noBlocks.playlistItems.clear();
        grid.refresh (noBlocks);
        const auto background = costOf (15, cyclesPerMs, [&] (int) { paint (all); });
        grid.refresh (model.get());
        const juce::Image notes (juce::Image::ARGB, 90, 28, true, juce::NativeImageType());
        {
            juce::Graphics g (notes);
            g.setColour (theme::colour::textDim);

            for (int i = 0; i < 96; ++i)
                g.fillRect ((float) (i % 16) * 5.6f, (float) (i / 16) * 4.5f, 2.8f, 1.5f);
        }
        juce::GlyphArrangement name;
        name.addLineOfText (theme::font (12.5f, theme::Weight::semibold), "Padrão longo 1"_t, 0.0f, 0.0f);
        auto each = [&] (auto&& draw)
        {
            return costOf (15, cyclesPerMs, [&] (int)
            {
                juce::Graphics g (screen);
                g.setColour (theme::colour::textDim);

                for (int i = 0; i < 340; ++i)
                    draw (g, 150.0f + (float) (i % 18) * 96.0f, 30.0f + (float) (i / 18) * 54.0f);
            }).best;
        };
        const double pictures = each ([&] (juce::Graphics& g, float x, float y) { g.drawImageTransformed (notes, juce::AffineTransform::translation (x, y + 18.0f)); });
        const double names = each ([&] (juce::Graphics& g, float x, float y) { name.draw (g, juce::AffineTransform::translation (x + 6.0f, y + 12.0f)); });
        const double boxes = each ([] (juce::Graphics& g, float x, float y) { g.fillRoundedRectangle (x, y, 95.0f, 50.0f, 3.0f); g.fillRoundedRectangle (x, y, 95.0f, 17.0f, 3.0f); });
        rep.check (true, "de onde vem o custo: o quadro com as notas em imagem "_t + ms (still.best) + ", com as notas uma a uma "_t + ms (byNote.best)
                             + ", sem nenhum bloco "_t + ms (background.best) + "; soltos, 340 imagens "_t + ms (pictures) + ", 340 nomes "_t + ms (names) + ", 340 caixas arredondadas "_t + ms (boxes));
        paint (all);
    }

    const double load = 100.0 * (machineBusyMs() - busy0)
                        / juce::jmax (1.0, (juce::Time::getMillisecondCounterHiRes() - wall0) * juce::SystemStats::getNumCpus());
    const double worst = juce::jmax (still.best, scroll.best, zoom.best);
    const auto report = "rolar, dar zoom e pintar a tela inteira: "_t + ms (worst) + " por quadro (meta "_t + ms (frameBudgetMs)
                            + ", com a máquina a "_t + juce::String (juce::roundToInt (load)) + " %), contra "_t + ms (oneByOne.best) + " só das notas uma a uma"_t;
   #if JUCE_MAC
    constexpr bool onMac = true;
   #else
    constexpr bool onMac = false;
   #endif

    if constexpr (onMac)
    {
        // No Mac, 32 mil retângulos soltos custam 4 ms e a playlist sem nota nenhuma, 10: a régua do Windows não serve. Lá, a
        // mesma playlist com as notas uma a uma, alternando as duas. O zoom é por contagem, mais embaixo: nele as duas são iguais.
        double stillBest = still.best, scrollBest = scroll.best, stillDirect = 1.0e9, scrollDirect = 1.0e9;

        for (int round = 0; round < 3; ++round)
        {
            {
                const juce::ScopedValueSetter<int> noPictures (grid.widestPicture, 0);
                stillDirect = juce::jmin (stillDirect, stillCost().best);
                scrollDirect = juce::jmin (scrollDirect, scrollCost().best);
            }
            stillBest = juce::jmin (stillBest, stillCost().best);
            scrollBest = juce::jmin (scrollBest, scrollCost().best);
        }

        rep.check (stillBest < stillDirect && scrollBest < scrollDirect,
                   report + ". A régua do Mac, com imagem contra nota por nota: parada "_t + ms (stillBest) + " contra "_t + ms (stillDirect)
                       + ", rolando "_t + ms (scrollBest) + " contra "_t + ms (scrollDirect));
    }
    else
    {
        rep.check (worst < oneByOne.best, report);
    }

    // ---- a imagem dos blocos iguais: refaz com o tema e a escala do monitor, e não cresce sem fim
    {
        for (int i = 0; i < 120; ++i)
            grid.animate (frame60);

        paint (all);
        const auto oneScreen = grid.getPictureBytes();
        auto redNotes = [&]   // no miolo do primeiro bloco
        {
            const juce::Image::BitmapData px (screen, juce::Image::BitmapData::readOnly);
            int n = 0;

            for (int y = 50; y < 76; ++y)
                for (int x = 160; x < 240; ++x)
                    if (const auto c = px.getPixelColour (x, y); c.getRed() > c.getBlue() + 60)
                        ++n;

            return n;
        };
        const int before = redNotes();
        {
            const juce::ScopedValueSetter<juce::Colour> otherTheme (theme::colour::textDim, juce::Colours::red);
            paint (all);
        }
        const int after = redNotes();
        rep.check (before == 0 && after > 50, "trocar o tema troca a cor das notas nos blocos ("_t + juce::String (after) + " pixels)");

        paint (all);
        {
            juce::Graphics g (screen);
            g.addTransform (juce::AffineTransform::scale (2.0f));
            grid.paintEntireComponent (g, true);
        }
        const auto doubled = grid.getPictureBytes();
        rep.check (oneScreen > 0 && doubled > oneScreen * 3 && doubled < oneScreen * 5,
                   "num monitor a 200% as imagens são refeitas com o dobro da nitidez ("_t + juce::String ((int) (oneScreen / 1024)) + " KB, "
                       + juce::String ((int) (doubled / 1024)) + " KB)");

        paint (all);
        PlaylistGrid tight (app);
        tight.setLookAndFeel (&laf);
        tight.setBounds (all);
        tight.refresh (model.get());
        const auto limit = tight.pictureLimit;
        tight.pictureLimit = oneScreen / 2;   // nem os blocos à vista cabem: o que couber fica, o resto sai nota por nota
        auto tenFrames = [&]
        {
            for (int i = 0; i < 10; ++i)
            {
                tight.animate (frame60);
                juce::Graphics g (screen);
                tight.paintEntireComponent (g, true);
            }
        };
        tenFrames();
        const auto kept = tight.getPictureBytes();
        const int had = tight.getPicturesMade();
        tenFrames();
        const int again = tight.getPicturesMade() - had;
        tight.setLookAndFeel (nullptr);
        rep.check (kept > 0 && kept <= oneScreen / 2 && tight.getPictureBytes() == kept && again == 0 && oneScreen < limit,
                   "o que está à vista não cabe no teto de memória: "_t + juce::String ((int) (kept / 1024)) + " de "_t + juce::String ((int) (oneScreen / 2048))
                       + " KB, e repintar 10 vezes refaz "_t + juce::String (again) + " imagens (certo: 0)");
        paint (all);
    }

    auto unlike = [] (const juce::Image& one, const juce::Image& other)   // pixels diferentes
    {
        const juce::Image::BitmapData x (one, juce::Image::BitmapData::readOnly), y (other, juce::Image::BitmapData::readOnly);
        int count = 0;

        for (int row = 0; row < x.height; ++row)
            for (int col = 0; col < x.width; ++col)
            {
                const auto u = x.getPixelColour (col, row), v = y.getPixelColour (col, row);
                count += std::abs ((int) u.getRed() - (int) v.getRed()) > 3 || std::abs ((int) u.getGreen() - (int) v.getGreen()) > 3 ? 1 : 0;
            }

        return count;
    };

    // ---- cada bloco cortado de um jeito, nenhum divide a imagem: refazer todas de uma vez travava a tela por 0,3 s ou
    // mais ao parar o zoom e ao trocar o tema (24/12). Poucas por quadro, até ficarem todas nítidas
    {
        auto allDifferent = model.get();
        int nextOffset = 0;

        for (auto& item : allDifferent.playlistItems)
            if (item.kind == "pattern")
                item.patternOffset = ++nextOffset % 380;

        PlaylistGrid cut (app);
        cut.setLookAndFeel (&laf);
        cut.setBounds (all);
        cut.refresh (allDifferent);
        int most = 0;
        auto frames = [&] (int count)   // devolve as imagens refeitas no último quadro
        {
            int made = 0;

            for (int i = 0; i < count; ++i)
            {
                const int had = cut.getPicturesMade();
                cut.animate (frame60);
                juce::Graphics g (screen);
                cut.paintEntireComponent (g, true);
                made = cut.getPicturesMade() - had;
                most = juce::jmax (most, made);
            }

            return made;
        };
        const int openLast = frames (60), built = cut.getPicturesMade();
        wheel (cut, 1.0f, ctrl);
        const int zoomLast = frames (120), zoomed = cut.getPicturesMade() - built;
        int themeLast = 0;
        {
            const juce::ScopedValueSetter<juce::Colour> otherTheme (theme::colour::textDim, juce::Colours::red);
            frames (1);
            const auto firstFrame = screen.createCopy();
            themeLast = frames (60);
            const int blinked = unlike (firstFrame, screen.createCopy());
            rep.check (blinked == 0, "trocar o tema não pisca: o primeiro quadro já é igual ao último ("_t + juce::String (blinked) + " pixels diferentes)");
        }
        const int themed = cut.getPicturesMade() - built - zoomed;
        rep.check (built > 200 && zoomed > 200 && themed > 200 && most <= 8 && openLast == 0 && zoomLast == 0 && themeLast == 0,
                   "cada bloco com a sua imagem: abrir refaz "_t + juce::String (built) + ", um zoom "_t + juce::String (zoomed) + ", o tema "_t
                       + juce::String (themed) + ", no máximo "_t + juce::String (most) + " por quadro (limite 8), e depois nenhuma"_t);

        // mudar o projeto só refaz as imagens do padrão que mudou
        frames (60);
        int had = cut.getPicturesMade();
        allDifferent.playlistItems.front().muted = ! allDifferent.playlistItems.front().muted;
        cut.refresh (allDifferent);
        frames (60);
        const int muted = cut.getPicturesMade() - had;
        had = cut.getPicturesMade();
        auto& edited = allDifferent.patterns.front();
        edited.notes.begin()->second.front().length *= 2;
        cut.refresh (allDifferent);
        frames (60);
        const int noted = cut.getPicturesMade() - had;
        const auto users = std::count_if (allDifferent.playlistItems.begin(), allDifferent.playlistItems.end(), [&] (auto& i) { return i.ref == edited.id; });
        rep.check (muted == 0 && noted > 0 && noted <= users, "mudar o mudo de um bloco refaz "_t + juce::String (muted) + " imagens; mudar uma nota, "_t
                                                                  + juce::String (noted) + " (blocos do padrão: "_t + juce::String ((int) users) + ")");

        // como na janela: só pinta quando a grade pede. No fim, a tela tem de ser a das notas desenhadas uma a uma
        bool asked = false;
        cut.setVisible (true);
        cut.setCachedComponentImage (new RepaintAsked (asked));
        auto live = [&] (int count)
        {
            for (int i = 0; i < count; ++i)
            {
                cut.animate (frame60);

                if (std::exchange (asked, false))
                {
                    juce::Graphics g (screen);
                    cut.paintEntireComponent (g, true);
                }
            }
        };
        auto blurred = [&]   // pixels diferentes entre o que está na tela e as notas uma a uma
        {
            const auto shown = screen.createCopy();
            const juce::ScopedValueSetter<int> noPictures (cut.widestPicture, 0);
            {
                juce::Graphics g (screen);
                cut.paintEntireComponent (g, true);
            }
            return unlike (shown, screen);
        };
        const juce::Point<float> middle { 900.0f, 500.0f };
        cut.setTool (PlaylistGrid::Tool::zoom);   // o clique dela não repinta nada por conta própria

        wheel (cut, -1.0f, ctrl);
        live (4);
        cut.mouseDown (mouseAt (cut, middle, middle, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier)));
        frames (60);
        const int away = blurred();
        frames (60);
        wheel (cut, 1.0f, ctrl);   // aproximar: não entra bloco novo, que pediria outro quadro sozinho
        live (4);
        cut.mouseDown (mouseAt (cut, middle, middle, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier)));
        live (60);
        const auto clicked = screen.createCopy();
        frames (60);
        const int stale = unlike (clicked, screen);
        rep.check (stale == 0, "clicar no meio do zoom não deixa nota esticada na tela ("_t + juce::String (stale) + " pixels diferentes)");
        const int closer = blurred();
        rep.check (away == 0 && closer == 0, "com o zoom parado no meio, as imagens são iguais às notas uma a uma ("_t + juce::String (away) + " pixels diferentes ao afastar, "_t
                                                 + juce::String (closer) + " ao aproximar)"_t);
        juce::StringArray stops;

        for (const float way : { -1.0f, -1.0f, 1.0f, -1.0f, 1.0f, 1.0f, 1.0f, -1.0f })   // em cada parada, outros blocos cortados pela borda da tela
        {
            frames (60);
            wheel (cut, way, ctrl);
            live (4);
            cut.mouseDown (mouseAt (cut, middle, middle, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier)));
            frames (60);
            stops.add (juce::String (blurred()));
        }

        rep.check (stops.joinIntoString ("").containsOnly ("0"), "parando o zoom em oito lugares, as imagens são iguais às notas uma a uma (pixels diferentes: "_t + stops.joinIntoString (", ") + ")");

        frames (60);
        cut.pictureLimit = cut.getPictureBytes() + 1;   // estoura ao refazer as primeiras, maiores
        wheel (cut, 1.0f, ctrl);
        live (120);
        const int overLimit = blurred();
        rep.check (overLimit == 0, "o teto de memória estourando no meio não deixa bloco esticado para trás ("_t + juce::String (overLimit) + " pixels diferentes)");

        // rolar com o teto justo: saem as imagens de fora da vista, e as dos blocos que continuam nela ficam
        cut.pictureLimit = 64 * 1024 * 1024;
        frames (120);
        auto noNotes = allDifferent;

        for (auto& pat : noNotes.patterns)
            pat.notes.clear();

        cut.refresh (noNotes);   // solta todas: sobram só as da vista
        cut.refresh (allDifferent);
        frames (120);
        const auto inView = cut.getPictureBytes();
        cut.pictureLimit = inView + inView / 5;
        const int beforeScroll = cut.getPicturesMade();

        for (int i = 0; i < 4; ++i)   // 160 px de cada vez: três das vinte raias à vista são novas
        {
            wheel (cut, -4.0f, none);
            frames (120);
        }

        const int remade = cut.getPicturesMade() - beforeScroll, wrong = blurred();
        const int perRow = (int) std::ceil (all.getWidth() / ((double) ticksPerBar4 * cut.getPxPerTick())) + 1;
        rep.check (remade > 0 && remade <= perRow * 13 * 2 && cut.getPictureBytes() <= cut.pictureLimit && cut.getPictureBytes() > inView / 2 && wrong == 0,
                   "rolar 12 raias com o teto justo refaz "_t + juce::String (remade) + " imagens (limite "_t + juce::String (perRow * 13 * 2) + ": 13 raias entraram, uma vez no caminho e outra ao parar), e "_t
                       + juce::String (wrong) + " pixels saem diferentes"_t);
        cut.setCachedComponentImage (nullptr);

        // ---- onde esticar a imagem sai caro (o Mac), o zoom desenha as notas direto: nenhuma imagem refeita no gesto, e cada
        // quadro, também depois de parar, igual às notas uma a uma. Esticando (o Windows), as mesmas contas não dão zero
        cut.refresh (allDifferent);
        const bool usual = std::exchange (cut.stretchPictures, true);
        struct Gesture { int made = 0, off = 0, offAfter = 0, back = 0, last = 0; };
        auto zoomGesture = [&]
        {
            Gesture r;

            for (const float way : { 1.0f, -1.0f })
            {
                frames (120);
                const int had = cut.getPicturesMade();

                for (int i = 0; i < 12; ++i)   // a rodinha não para: passa do dobro da largura
                {
                    wheel (cut, way, ctrl);
                    frames (1);
                    r.off += blurred();
                }

                const int stopped = cut.getPicturesMade();
                r.made += stopped - had;

                for (int i = 0; i < 40; ++i)   // desliza até parar, e as imagens voltam aos poucos
                {
                    r.last = frames (3);
                    r.offAfter += blurred();
                }

                r.back += cut.getPicturesMade() - stopped;
            }

            return r;
        };
        const auto stretched = zoomGesture();
        cut.stretchPictures = false;
        const auto plain = zoomGesture();
        cut.stretchPictures = usual;
        rep.check (plain.made == 0 && plain.off == 0 && plain.offAfter == 0 && plain.back > 0 && plain.last == 0 && stretched.off > 0,
                   "zoom sem esticar imagem: "_t + juce::String (plain.made) + " refeitas no gesto e "_t + juce::String (plain.off) + " pixels diferentes das notas uma a uma, "_t
                       + juce::String (plain.offAfter) + " até ficar parado; parado, "_t + juce::String (plain.back) + " imagens voltam (esticando: "_t + juce::String (stretched.made)
                       + " refeitas, "_t + juce::String (stretched.off) + " e "_t + juce::String (stretched.offAfter) + " pixels)");
        cut.setLookAndFeel (nullptr);
        paint (all);
    }

    // ---- blocos iguais dividem a imagem só quando começam na mesma fração de pixel, e parado o cabeçalho é o de sempre
    {
        PlaylistGrid same (app);
        same.setLookAndFeel (&laf);
        same.setBounds (all);
        same.refresh (model.get());
        auto shot = [&] (float scale)
        {
            const juce::Image image (juce::Image::ARGB, all.getWidth(), all.getHeight(), true, juce::NativeImageType());
            juce::Graphics g (image);
            g.addTransform (juce::AffineTransform::scale (scale));
            same.paintEntireComponent (g, true);
            return image;
        };
        juce::StringArray notes, names, arrows;
        int last = 0;

        for (const float scale : { 1.0f, 1.25f, 1.5f })
            for (const float way : { -1.0f, -1.7f, 0.6f, -0.9f })
            {
                wheel (same, way, ctrl);
                wheel (same, -0.37f, juce::ModifierKeys (juce::ModifierKeys::shiftModifier));

                for (int i = 0; i < 120; ++i)
                {
                    same.animate (frame60);
                    const int had = same.getPicturesMade();
                    shot (scale);
                    last = same.getPicturesMade() - had;
                }

                const auto shown = shot (scale);
                {
                    const juce::ScopedValueSetter<int> noPictures (same.widestPicture, 0);
                    notes.add (juce::String (unlike (shown, shot (scale))) + (last == 0 ? "" : " (e não para de refazer)"_t));
                }

                // o cabeçalho de um bloco da primeira raia, refeito aqui: a setinha do Icons e o nome na largura inteira
                const float barPx = (float) ticksPerBar4 * same.getPxPerTick();
                const int bar = (int) (same.getScrollTicks() / ticksPerBar4) + 2;

                if (barPx < 46.0f || bar == 7)
                    continue;

                const float left = 150.0f + (float) ((bar * ticksPerBar4 - same.getScrollTicks()) * same.getPxPerTick());
                const juce::Rectangle<float> arrow (left + 9.0f, 30.0f, 14.0f, 17.0f), name = juce::Rectangle<float>::leftTopRightBottom (left + 25.0f, 30.0f, left + barPx - 6.5f, 47.0f);
                auto differs = [&] (juce::Rectangle<float> part, auto&& draw)
                {
                    const auto expected = shown.createCopy();
                    {
                        juce::Graphics g (expected);
                        g.addTransform (juce::AffineTransform::scale (scale));
                        g.setColour (theme::colour::raisedHigh);
                        g.fillRect (part.reduced (0.0f, 1.0f));
                        draw (g);
                    }
                    return juce::String (unlike (shown, expected));
                };
                arrows.add (differs (arrow, [&] (juce::Graphics& g) { icons::draw (g, Icon::chevronDown, arrow.withSizeKeepingCentre (10.0f, 10.0f), theme::colour::textDim); }));
                names.add (differs (name, [&] (juce::Graphics& g)
                {
                    g.setColour (theme::colour::text);
                    g.setFont (theme::font (12.5f, theme::Weight::semibold));
                    g.drawText ("Padrão longo "_t + juce::String (bar % 8 + 1), name, juce::Justification::centredLeft, true);
                }));
            }

        rep.check (notes.joinIntoString ("").containsOnly ("0"), "blocos iguais em 12 paradas, a 100, 125 e 150 %: a imagem dividida é igual às notas uma a uma (pixels diferentes: "_t + notes.joinIntoString (", ") + ")");
        rep.check (names.size() >= 6 && names.joinIntoString ("").containsOnly ("0"), "parado, o nome usa a largura inteira do bloco (pixels diferentes: "_t + names.joinIntoString (", ") + ")");
        rep.check (arrows.size() >= 6 && arrows.joinIntoString ("").containsOnly ("0"), "a setinha do bloco é a do Icons (pixels diferentes: "_t + arrows.joinIntoString (", ") + ")");
        same.setLookAndFeel (nullptr);
    }

    // ---- numa tela por software as notas saem uma a uma, sem imagem da placa
    {
        PlaylistGrid soft (app);
        soft.setLookAndFeel (&laf);
        soft.setBounds (all);
        soft.refresh (model.get());
        const juce::Image memory (juce::Image::ARGB, all.getWidth(), all.getHeight(), true, juce::SoftwareImageType());
        {
            juce::Graphics g (memory);
            soft.paintEntireComponent (g, true);
        }
        rep.check (soft.getPicturesMade() == 0, "pintando por software, a playlist não faz imagem da placa ("_t + juce::String (soft.getPicturesMade()) + ")");
        soft.setLookAndFeel (nullptr);
    }

    // ---- a rodinha: passos pequenos até o mesmo lugar de quem vai direto
    PlaylistGrid direct (app);   // sem quadros: o caminho de sempre
    direct.setBounds (all);
    direct.refresh (model.get());

    auto settle = [&] { for (int i = 0; i < 120; ++i) grid.animate (frame60); };
    settle();
    grid.zoomToRange (0, 8 * ticksPerBar4);
    direct.zoomToRange (0, 8 * ticksPerBar4);
    settle();

    auto glide = [&] (double dt, auto&& value, double& biggestStep)
    {
        double last = value();
        int frames = 0;
        biggestStep = 0.0;

        for (int i = 1; i <= 400; ++i)
        {
            grid.animate (dt);

            if (const double now = value(); now != last)
            {
                biggestStep = juce::jmax (biggestStep, std::abs (now - last));
                last = now;
                frames = i;
            }
        }

        return frames;
    };

    const juce::ModifierKeys shift (juce::ModifierKeys::shiftModifier);
    auto scrollPx = [&] { return grid.getScrollTicks() * grid.getPxPerTick(); };
    double from = scrollPx(), step60 = 0.0, step144 = 0.0;
    wheel (grid, -3.0f, shift);
    wheel (direct, -3.0f, shift);
    const int frames60 = glide (frame60, scrollPx, step60);
    const double moved = scrollPx() - from;
    rep.check (moved > 200.0 && step60 < moved * 0.45 && frames60 >= 5,
               "rolar "_t + juce::String (moved, 0) + " px: "_t + juce::String (frames60) + " quadros, o maior passo com "_t + juce::String (step60, 0)
                   + " px (antes, tudo num quadro)"_t);
    rep.check (juce::approximatelyEqual (grid.getScrollTicks(), direct.getScrollTicks()), "e para no mesmo lugar de antes"_t);

    wheel (grid, 3.0f, shift);
    const int frames144 = glide (1.0 / 144.0, scrollPx, step144);
    rep.check (step144 < step60 && std::abs (frames144 / 144.0 - frames60 / 60.0) < 0.06,
               "num monitor de 144 Hz leva o mesmo tempo ("_t + juce::String (frames144 / 0.144, 0) + " ms contra " + juce::String (frames60 / 0.06, 0)
                   + " ms), com passos menores (" + juce::String (step144, 0) + " px)");

    // ---- o zoom: o que está debaixo do mouse não sai do lugar
    wheel (direct, 3.0f, shift);
    wheel (grid, -5.0f, shift);
    wheel (direct, -5.0f, shift);
    settle();
    auto tickAtMouse = [&] { return grid.getScrollTicks() + (900.0 - 150.0) / grid.getPxPerTick(); };
    const double anchor = tickAtMouse(), pxBefore = grid.getPxPerTick();
    double drift = 0.0, zoomStep = 0.0;
    wheel (grid, 2.0f, ctrl);
    wheel (grid, 2.0f, ctrl);
    wheel (direct, 2.0f, ctrl);
    wheel (direct, 2.0f, ctrl);
    const int zoomFrames = glide (frame60, [&] { drift = juce::jmax (drift, std::abs (tickAtMouse() - anchor) * grid.getPxPerTick()); return (double) grid.getPxPerTick(); }, zoomStep);
    const double zoomed = grid.getPxPerTick() - pxBefore;
    rep.check (zoomFrames >= 5 && zoomed > 0.0 && zoomStep < zoomed * 0.45 && drift < 1.0,
               "zoom de 4 cliques em "_t + juce::String (zoomFrames) + " quadros; o ponto debaixo do mouse anda no máximo "_t + juce::String (drift, 2) + " px");
    rep.check (std::abs (grid.getPxPerTick() / direct.getPxPerTick() - 1.0f) < 1.0e-4f
                   && std::abs (grid.getScrollTicks() - direct.getScrollTicks()) * grid.getPxPerTick() < 1.0,
               "e chega no mesmo zoom de antes"_t);

    // ---- a barra de rolagem na mão, tocando: a barra avisa por mensagem, e o quadro que chega antes não pode desfazer
    for (auto* view : { &direct, &grid })   // sem quadros (o pulo de página de sempre) e com a página deslizando
    {
        juce::ScrollBar* bar = nullptr;

        for (auto* child : view->getChildren())
            if (auto* s = dynamic_cast<juce::ScrollBar*> (child); s != nullptr && ! s->isVertical())
                bar = s;

        const bool wasFollowing = view->isFollowing();
        view->zoomToRange (0, 4 * ticksPerBar4);
        settle();
        view->setFollowing (true);
        view->setPlayhead (ticksPerBar4);
        const double held = 16.0 * ticksPerBar4;

        if (view == &grid)   // a agulha saiu da vista: a página já está deslizando quando a mão chega
        {
            view->setPlayhead (6 * ticksPerBar4);
            grid.animate (frame60);
        }

        const double pageAt = view->getScrollTicks();

        if (bar != nullptr)
            bar->setCurrentRangeStart (held);   // o que o arrasto da barra faz; o aviso ainda está na fila

        if (view == &grid)
            grid.animate (frame60);

        view->setPlayhead (6 * ticksPerBar4 + ticksPerStep);
        const double after = view->getScrollTicks();
        settle();
        view->setPlayhead (6 * ticksPerBar4 + 2 * ticksPerStep);
        settle();
        rep.check (bar != nullptr && juce::approximatelyEqual (after, held) && juce::approximatelyEqual (view->getScrollTicks(), held) && ! view->isFollowing(),
                   juce::String (view == &grid ? "com a página deslizando"_t : "no pulo de página"_t) + ", arrastar a barra de rolagem tocando pega na primeira: do compasso "_t
                       + juce::String (pageAt / ticksPerBar4 + 1.0, 1) + " para o "_t + juce::String (view->getScrollTicks() / ticksPerBar4 + 1.0, 1)
                       + " (pedido 17,0), e o seguir desliga"_t);
        view->setPlayhead (-1.0);
        view->setFollowing (wasFollowing);
    }

    // ---- cada gesto repinta só o que mudou, e a tela fica igual à pintada inteira
    grid.zoomToRange (0, 16 * ticksPerBar4);
    settle();
    {
        juce::RectangleList<int> dirty;
        grid.setCachedComponentImage (new DirtyRegion (dirty, all));
        const juce::Image full (juce::Image::ARGB, 1920, 1080, true, juce::NativeImageType());
        const juce::ModifierKeys button (juce::ModifierKeys::leftButtonModifier);
        auto xOf = [&] (double tick) { return 150.0f + (float) ((tick - grid.getScrollTicks()) * grid.getPxPerTick()); };

        auto only = [&] (const juce::String& what, double limit, auto&& gesture, bool rowsMove = false)
        {
            for (int i = 0; i < 60; ++i)   // até não faltar imagem das notas: a que falta manda repintar a grade inteira
            {
                grid.animate (frame60);
                paint (all);
            }

            dirty.clear();
            gesture();
            double area = 0.0;
            bool names = false;

            for (auto& r : dirty)
            {
                paint (r);
                area += (double) r.getWidth() * r.getHeight();
                names = names || r.getX() < 140;
            }

            const double part = area / ((double) all.getWidth() * all.getHeight());
            {
                juce::Graphics g (full);
                grid.paintEntireComponent (g, true);
            }
            const int wrong = unlike (screen, full);
            rep.check (part > 0.0 && part < limit && names == rowsMove && wrong == 0,
                       what + " repinta "_t + juce::String (part * 100.0, 1) + " % da tela (limite "_t + juce::String (limit * 100.0, 0)
                           + " %), "_t + (rowsMove ? "com" : "sem") + " os nomes das raias, e nada fica velho: "_t + juce::String (wrong) + " pixels diferentes"_t);
        };

        only ("rolar na horizontal"_t, 0.95, [&] { wheel (grid, -2.0f, shift); grid.animate (frame60); });
        settle();
        only ("rolar na vertical"_t, 1.01, [&] { wheel (grid, -2.0f, none); grid.animate (frame60); }, true);
        settle();
        wheel (grid, 2.0f, none);
        settle();
        only ("o zoom"_t, 0.95, [&] { wheel (grid, 1.0f, ctrl); grid.animate (frame60); });
        settle();
        grid.zoomToRange (0, 16 * ticksPerBar4);
        settle();

        const juce::Point<float> onAudio { xOf (7.5 * ticksPerBar4), 28.0f + 40.0f }, onPattern { xOf (3.5 * ticksPerBar4), 28.0f + 40.0f };
        grid.mouseMove (mouseAt (grid, onPattern, onPattern, none));
        only ("passar o mouse num bloco de áudio"_t, 0.05, [&] { grid.mouseMove (mouseAt (grid, onAudio, onAudio, none)); });
        only ("sair dele"_t, 0.05, [&] { grid.mouseMove (mouseAt (grid, onPattern, onPattern, none)); });

        app.run ("record.setPunch", args ({ { "start", 2 * ticksPerBar4 }, { "end", 6 * ticksPerBar4 }, { "on", true } }));
        grid.refresh (model.get());
        const juce::Point<float> punchEnd { xOf (6 * ticksPerBar4), 10.0f };
        grid.mouseDown (mouseAt (grid, punchEnd, punchEnd, button));
        only ("arrastar a ponta do punch"_t, 0.15, [&] { grid.mouseDrag (mouseAt (grid, { xOf (7 * ticksPerBar4), 10.0f }, punchEnd, button)); });
        grid.mouseUp (mouseAt (grid, { xOf (7 * ticksPerBar4), 10.0f }, punchEnd, button));
        app.run ("record.setPunch", args ({ { "on", false } }));
        grid.refresh (model.get());

        grid.setTimeSelection ({ 2 * ticksPerBar4, 6 * ticksPerBar4 });
        only ("esticar a seleção de tempo"_t, 0.15, [&] { grid.setTimeSelection ({ 2 * ticksPerBar4, 7 * ticksPerBar4 }); });
        only ("limpar a seleção de tempo"_t, 0.45, [&] { grid.setTimeSelection ({}); });

        const auto toolBefore = grid.getTool();
        for (const auto tool : { PlaylistGrid::Tool::zoom, PlaylistGrid::Tool::select })
        {
            const bool selecting = tool == PlaylistGrid::Tool::select;
            grid.setTool (tool);

            if (selecting)   // a caixa só começa no vazio: depois do compasso 20 não há blocos, e ela volta por cima deles
            {
                grid.zoomToRange (8 * ticksPerBar4, 24 * ticksPerBar4);
                settle();
            }

            const juce::Point<float> corner { selecting ? xOf (20.5 * ticksPerBar4) : 300.0f, 100.0f };
            const juce::Point<float> first { selecting ? xOf (18.5 * ticksPerBar4) : 500.0f, 200.0f }, second { selecting ? xOf (19.5 * ticksPerBar4) : 420.0f, 260.0f };
            grid.mouseDown (mouseAt (grid, corner, corner, button));
            grid.mouseDrag (mouseAt (grid, first, corner, button));
            only (selecting ? "a caixa de seleção"_t : "a caixa do zoom"_t, 0.15,
                  [&] { grid.mouseDrag (mouseAt (grid, second, corner, button)); });
            grid.mouseUp (mouseAt (grid, second, corner, button));
            grid.zoomToRange (0, 16 * ticksPerBar4);
            settle();
        }

        grid.setTool (toolBefore);
        grid.fileDragEnter ({ tone.getFullPathName() }, 400, 300);
        only ("arrastar um arquivo por cima"_t, 0.05, [&] { grid.fileDragMove ({ tone.getFullPathName() }, 700, 420); });
        grid.fileDragExit ({ tone.getFullPathName() });

        grid.setCachedComponentImage (nullptr);
    }

    // ---- com a página virando, a rodinha na vertical não desliga o seguir; na horizontal, desliga
    for (const bool sideways : { false, true })
    {
        const bool wasFollowing = grid.isFollowing();
        grid.zoomToRange (0, 8 * ticksPerBar4);
        settle();
        grid.setFollowing (true);
        grid.setPlayhead (4 * ticksPerBar4);
        grid.setPlayhead (10 * ticksPerBar4);   // fora da vista: a página começa a virar
        grid.animate (frame60);
        const double midway = grid.getScrollTicks();
        wheel (grid, sideways ? -1.0f : -3.0f, sideways ? juce::ModifierKeys (juce::ModifierKeys::shiftModifier) : none);

        for (int i = 1; i <= 120; ++i)
        {
            grid.animate (frame60);
            grid.setPlayhead (10 * ticksPerBar4 + i);
        }

        rep.check (midway > 0.0 && midway < 8 * ticksPerBar4 && grid.getScrollTicks() > 8 * ticksPerBar4 && grid.isFollowing() == ! sideways,
                   "rodinha na "_t + (sideways ? "horizontal"_t : "vertical"_t) + " com a página virando: o seguir "_t
                       + (grid.isFollowing() ? "continua"_t : "desliga"_t) + (sideways ? " (certo: desliga)"_t : " (certo: continua)"_t));
        grid.setPlayhead (-1.0);
        grid.setFollowing (wasFollowing);
        wheel (grid, 100.0f, none);   // de volta à primeira raia
        settle();
    }

    // ---- arrastar um bloco: a tela segue o mouse, o motor só é refeito no fim
    grid.zoomToRange (0, 8 * ticksPerBar4);
    settle();

    struct Changes final : ProjectModel::Listener
    {
        explicit Changes (PlaylistGrid& g) : grid (g) {}
        void projectChanged (const ProjectModel& m) override   { ++count; grid.refresh (m.get()); }   // como a janela faz
        PlaylistGrid& grid;
        int count = 0;
    } changes (grid);

    model.addListener (&changes);
    const juce::ModifierKeys left (juce::ModifierKeys::leftButtonModifier);
    const auto id = model.get().playlistItems.front().id;
    const int length = model.get().playlistItems.front().length;
    const float barPx = (float) ticksPerBar4 * grid.getPxPerTick();
    const juce::Point<float> down { 150.0f + barPx * 0.5f, 28.0f + 40.0f };
    grid.mouseDown (mouseAt (grid, down, down, left));
    const int before = changes.count;
    const juce::Point<float> to = down.translated (barPx * 2.0f, 54.0f);
    double dragCost = 0.0;
    std::vector<double> dragCosts;

    for (int i = 1; i <= 32; ++i)
    {
        const auto at = down + (to - down) * ((float) i / 32.0f);

        for (int k = 0; k < 4; ++k)   // o mouse manda vários eventos por quadro
            grid.mouseDrag (mouseAt (grid, at.translated ((float) k * 0.1f, 0.0f), down, left));

        const auto c0 = threadCycles();
        grid.animate (frame60);
        dragCosts.push_back ((threadCycles() - c0) / cyclesPerMs);
    }

    std::sort (dragCosts.begin(), dragCosts.end());
    dragCost = dragCosts.back();
    const int during = changes.count - before;
    rep.check (during == 0, "arrastar um bloco por 32 quadros e 128 eventos do mouse: "_t + juce::String (during)
                                + " comandos no meio do gesto (cada um refaz o grafo do motor); o quadro mais caro, sem pintar, "_t + ms (dragCost));

    for (int i = 0; i < 12; ++i)
        grid.animate (frame60);

    const auto* resting = model.get().findItem (id);
    rep.check (changes.count - before == 1 && resting != nullptr && resting->start == 2 * ticksPerBar4,
               "parou o mouse sem soltar: em 0,2 s o som acompanha, com um comando só"_t);
    grid.mouseDrag (mouseAt (grid, to.translated (barPx, 0.0f), down, left));   // solta antes do quadro seguinte
    grid.mouseUp (mouseAt (grid, to.translated (barPx, 0.0f), down, left));
    const auto* dropped = model.get().findItem (id);
    rep.check (dropped != nullptr && dropped->start == 3 * ticksPerBar4 && dropped->length == length && dropped->track == model.get().playlistTracks[1].id,
               "soltar deixa o bloco onde o mouse soltou (compasso 4, raia 2)"_t);
    app.run ("edit.undo");
    const auto* undone = model.get().findItem (id);
    rep.check (undone != nullptr && undone->start == 0 && undone->track == model.get().playlistTracks[0].id, "e um Ctrl+Z desfaz o gesto inteiro"_t);

    // ---- mudar a vista com o bloco na mão: ele fica onde estava na tela em que o mouse o deixou
    {
        const juce::ModifierKeys leftCtrl (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier),
                                 leftAlt (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);
        juce::StringArray wrong;

        for (const bool waiting : { true, false })   // o último movimento ainda esperando o quadro, ou já na tela
            for (const int change : { 0, 1, 2, 3 })
            {
                grid.zoomToRange (0, 8 * ticksPerBar4);
                settle();
                const float px = (float) ticksPerBar4 * grid.getPxPerTick();
                const juce::Point<float> grabAt { 150.0f + px * 0.5f, 68.0f }, dropAt = grabAt.translated (px * 2.0f, 54.0f);
                grid.mouseDown (mouseAt (grid, grabAt, grabAt, left));
                grid.mouseDrag (mouseAt (grid, dropAt, grabAt, left));

                if (! waiting)
                    grid.animate (frame60);

                if (change == 0)        wheel (grid, 4.0f, leftCtrl);    // zoom
                else if (change == 1)   wheel (grid, -4.0f, left);       // rolar as raias
                else if (change == 2)   wheel (grid, 4.0f, leftAlt);     // altura da raia
                else                    grid.zoomToRange (4 * ticksPerBar4, 6 * ticksPerBar4);

                for (int i = 0; i < 40; ++i)
                    grid.animate (frame60);

                grid.mouseUp (mouseAt (grid, dropAt, grabAt, left));
                const auto* landed = model.get().findItem (id);

                if (landed == nullptr || landed->start != 2 * ticksPerBar4 || landed->track != model.get().playlistTracks[1].id)
                    wrong.add (juce::String (change) + (waiting ? " esperando"_t : " na tela"_t) + ": tick "_t + juce::String (landed != nullptr ? landed->start : -1));

                app.run ("edit.undo");

                if (change == 1)   wheel (grid, 4.0f, none);
                if (change == 2)   wheel (grid, -4.0f, juce::ModifierKeys (juce::ModifierKeys::altModifier));
                settle();
            }

        rep.check (wrong.isEmpty(), "zoom, rolagem e altura da raia no meio de um arrasto não mudam onde o bloco cai (8 casos; errados: "_t
                                        + (wrong.isEmpty() ? "nenhum"_t : wrong.joinIntoString (", ")) + ")");
        grid.zoomToRange (0, 8 * ticksPerBar4);
        settle();
    }

    // ---- a barra de rolagem com o bloco na mão: o último movimento do mouse vale na vista em que ele foi feito
    {
        juce::ScrollBar *across = nullptr, *upDown = nullptr;

        for (auto* child : grid.getChildren())
            if (auto* s = dynamic_cast<juce::ScrollBar*> (child))
                (s->isVertical() ? upDown : across) = s;

        auto roll = [] (juce::ScrollBar& bar, double to) { bar.setCurrentRangeStart (to); bar.handleUpdateNowIfNeeded(); };
        const float px = (float) ticksPerBar4 * grid.getPxPerTick();
        juce::StringArray lanes, fades;

        for (const bool waiting : { true, false })
        {
            // 20 px abaixo já é a raia 2; com a tela 20 px rolada, o mesmo mouse dava raia nenhuma de diferença
            const juce::Point<float> grabAt { 150.0f + px * 0.5f, 68.0f }, dropAt = grabAt.translated (px * 2.0f, 20.0f);
            grid.mouseDown (mouseAt (grid, grabAt, grabAt, left));
            grid.mouseDrag (mouseAt (grid, dropAt, grabAt, left));

            if (! waiting)
                grid.animate (frame60);

            roll (*upDown, 20.0);

            for (int i = 0; i < 40; ++i)
                grid.animate (frame60);

            grid.mouseUp (mouseAt (grid, dropAt, grabAt, left));
            const auto* landed = model.get().findItem (id);
            const bool right = landed != nullptr && landed->start == 2 * ticksPerBar4 && landed->track == model.get().playlistTracks[1].id;
            lanes.add (right ? "certo" : "errado");
            app.run ("edit.undo");
            roll (*upDown, 0.0);
            settle();
        }

        for (const bool rolled : { false, true })   // o fade do bloco de áudio do compasso 8, sem e com a barra no meio
        {
            const juce::Point<float> grabAt { 150.0f + px * 7.0f + 4.0f, 35.0f }, dropAt = grabAt.translated (px * 0.25f, 0.0f);
            grid.mouseDown (mouseAt (grid, grabAt, grabAt, left));
            grid.mouseDrag (mouseAt (grid, dropAt, grabAt, left));

            if (rolled)
                roll (*across, ticksPerBar4 * 0.125);

            grid.animate (frame60);
            grid.mouseUp (mouseAt (grid, dropAt, grabAt, left));
            const auto* faded = model.get().findItem ("it_liso7");
            fades.add (juce::String (faded != nullptr ? faded->fadeIn : -1.0, 4));
            app.run ("edit.undo");
            roll (*across, 0.0);
            settle();
        }

        rep.check (lanes.joinIntoString (" ") == "certo certo" && fades[0].getDoubleValue() > 0.0 && fades[0] == fades[1],
                   "a barra de rolagem no meio de um arrasto não muda onde o bloco cai (esperando o quadro e na tela: "_t + lanes.joinIntoString (", ")
                       + ") nem o tamanho do fade ("_t + fades.joinIntoString (" s sem a barra, "_t) + " s com ela)"_t);
    }

    // ---- como na janela, só pinta o que a grade pede: no fim, a tela tem de ser igual à pintada inteira
    {
        juce::RectangleList<int> dirty;
        grid.setCachedComponentImage (new DirtyRegion (dirty, all));
        auto live = [&] (int count)
        {
            for (int i = 0; i < count; ++i)
            {
                grid.animate (frame60);
                const auto asked = std::exchange (dirty, {});

                for (auto& r : asked)
                    paint (r);
            }
        };
        auto paintWhole = [&]   // até não faltar imagem: a que falta manda repintar a grade inteira e esconderia o defeito
        {
            for (int i = 0; i < 60; ++i)
            {
                grid.animate (frame60);
                paint (all);
            }

            dirty.clear();
        };
        auto stale = [&]
        {
            const auto shown = screen.createCopy();
            paintWhole();
            return unlike (shown, screen);
        };

        // apertar a barra de rolagem com a página virando, sem mover
        const bool wasFollowing = grid.isFollowing();
        paintWhole();
        grid.setFollowing (true);
        grid.setPlayhead (4 * ticksPerBar4);
        grid.setPlayhead (10 * ticksPerBar4);
        live (5);
        const double midPage = grid.getScrollTicks();
        grid.pressedForTest = true;
        grid.setPlayhead (10 * ticksPerBar4 + 1);
        live (60);
        const bool stopped = midPage > 0.0 && midPage < 8 * ticksPerBar4 && juce::approximatelyEqual (grid.getScrollTicks(), midPage);
        const int stretched = stale();
        grid.pressedForTest = false;
        grid.setPlayhead (-1.0);
        grid.setFollowing (wasFollowing);
        rep.check (stopped && stretched == 0, "apertar a barra de rolagem com a página virando para a tela, e nada fica esticado ("_t + juce::String (stretched) + " pixels diferentes)");

        // o projeto chega igual com o bloco ainda deslizando para o lugar
        grid.zoomToRange (0, 8 * ticksPerBar4);
        settle();
        paintWhole();
        const float px = (float) ticksPerBar4 * grid.getPxPerTick();
        const juce::Point<float> grabAt { 150.0f + px * 0.5f, 68.0f }, dropAt = grabAt.translated (px * 2.0f, 54.0f);
        grid.mouseDown (mouseAt (grid, grabAt, grabAt, left));
        grid.mouseDrag (mouseAt (grid, dropAt, grabAt, left));
        live (2);
        grid.mouseUp (mouseAt (grid, dropAt, grabAt, left));
        grid.refresh (model.get());
        live (1);
        dirty.clear();
        grid.refresh (model.get());   // nada mudou, e o bloco ainda está no caminho
        live (60);
        const int ghost = stale();
        rep.check (ghost == 0, "o projeto que chega igual no meio do deslize não deixa rastro do bloco ("_t + juce::String (ghost) + " pixels diferentes)");
        app.run ("edit.undo");
        grid.setCachedComponentImage (nullptr);
        settle();
    }

    // ---- encurtar um bloco: a imagem estica no caminho, em vez de uma nova por quadro
    {
        const float barNow = (float) ticksPerBar4 * grid.getPxPerTick();
        const juce::Point<float> edge { 150.0f + (float) length * grid.getPxPerTick() - 2.0f, 68.0f }, shorter = edge.translated (barNow * -0.25f, 0.0f);

        for (int i = 0; i < 40; ++i)
        {
            grid.animate (frame60);
            paint (all);
        }

        const int had = grid.getPicturesMade();
        grid.mouseDown (mouseAt (grid, edge, edge, left));
        grid.mouseDrag (mouseAt (grid, shorter, edge, left));

        for (int i = 0; i < 60; ++i)
        {
            grid.animate (frame60);
            paint (all);
        }

        const int made = grid.getPicturesMade() - had;
        grid.mouseUp (mouseAt (grid, shorter, edge, left));
        const auto* cutShort = model.get().findItem (id);
        rep.check (cutShort != nullptr && cutShort->length < length && made > 0 && made <= 3,
                   "encurtar um bloco refaz "_t + juce::String (made) + " imagens em 60 quadros (limite 3)"_t);
        app.run ("edit.undo");
    }

    // ---- os outros gestos de um bloco e o marcador: nenhum comando no meio, um ao parar, e o resultado de sempre
    {
        Changes directChanges (direct);
        model.addListener (&directChanges);
        const juce::String voice ("it_liso107"), notes ("it_liso103");   // raia 2: o áudio do compasso 8 e um padrão
        app.run ("audio.setGainCurve", args ({ { "item", voice }, { "points", juce::Array<juce::var> {
            args ({ { "ms", 500 }, { "db", -20.0 } }), args ({ { "ms", 1000 }, { "db", -10.0 } }) } } }));
        app.run ("playlist.addMarker", args ({ { "at", 2 * ticksPerBar4 }, { "name", "Refrão"_t } }));
        direct.refresh (model.get());

        for (auto* view : { &direct, &grid })
            view->zoomToRange (0, 8 * ticksPerBar4);

        settle();
        const float px = grid.getPxPerTick(), bar = (float) ticksPerBar4 * px;
        auto x = [&] (double tick) { return 150.0f + (float) (tick - grid.getScrollTicks()) * px; };
        const float start = x (7 * ticksPerBar4), end = start + bar;
        const float pointX = start + (float) secondsToTicks (0.5, model.get().bpm) * px;
        const float pointY = 134.0f - (-20.0f - minGainCurveDb) / (maxGainCurveDb - minGainCurveDb) * 33.0f;   // o corpo do bloco: 101 a 134

        struct Gesture { juce::String name, item; juce::Point<float> from, by; PlaylistGrid::Tool tool = PlaylistGrid::Tool::draw; bool stretch = false; };
        const Gesture gestures[] {
            { "aparar pela esquerda"_t, voice, { start + 3.0f, 128.0f }, { bar * 0.5f, 0.0f } },
            { "encurtar pelo fim"_t, voice, { end - 3.0f, 128.0f }, { bar * -0.5f, 0.0f } },
            { "deslizar o áudio"_t, voice, { start + bar * 0.5f, 110.0f }, { bar * -0.5f, 0.0f }, PlaylistGrid::Tool::slip },
            { "deslizar o padrão"_t, notes, { x (3.5 * ticksPerBar4), 110.0f }, { bar * -0.5f, 0.0f }, PlaylistGrid::Tool::slip },
            { "esticar pelo fim"_t, voice, { end - 3.0f, 128.0f }, { bar * -0.5f, 0.0f }, PlaylistGrid::Tool::draw, true },
            { "esticar pelo começo"_t, voice, { start + 3.0f, 128.0f }, { bar * 0.5f, 0.0f }, PlaylistGrid::Tool::draw, true },
            { "fade de entrada"_t, voice, { start + 4.0f, 90.0f }, { bar * 0.3f, 0.0f } },
            { "fade de saída, com a curva"_t, voice, { end - 4.0f, 90.0f }, { bar * -0.3f, 24.0f } },
            { "ganho"_t, voice, { start + bar * 0.5f, 130.0f }, { 0.0f, -20.0f } },
            { "ponto da curva de ganho"_t, voice, { pointX, pointY }, { 20.0f, -8.0f } },
            { "marcador"_t, {}, { x (2 * ticksPerBar4) + 6.0f, 8.0f }, { bar, 0.0f } },
        };

        for (auto& gesture : gestures)
        {
            using State = std::pair<PlaylistItem, std::vector<Marker>>;
            auto state = [&]
            {
                const auto* item = model.get().findItem (gesture.item);
                return State { item != nullptr ? *item : PlaylistItem(), model.get().markers };
            };
            const auto original = state();
            const auto target = gesture.from + gesture.by;
            auto begin = [&] (PlaylistGrid& g)
            {
                g.setTool (gesture.tool);

                if (gesture.stretch)
                    g.keyPressed (juce::KeyPress ('a'));

                g.mouseDown (mouseAt (g, gesture.from, gesture.from, left));
            };
            auto finish = [&] (PlaylistGrid& g)
            {
                g.mouseUp (mouseAt (g, target, gesture.from, left));
                g.keyStateChanged (false);
                g.setTool (PlaylistGrid::Tool::draw);
            };

            // o caminho sem quadros: um comando por passo
            begin (direct);
            int count = changes.count;

            for (int i = 1; i <= 16; ++i)
                direct.mouseDrag (mouseAt (direct, gesture.from + gesture.by * ((float) i / 16.0f), gesture.from, left));

            const int perStep = changes.count - count;
            finish (direct);
            const auto expected = state();
            app.run ("edit.undo");
            const bool restored = state() == original;

            // com quadros
            grid.animate (frame60);
            begin (grid);
            count = changes.count;

            juce::RectangleList<int> areas;

            for (int i = 1; i <= 16; ++i)
            {
                if (i == 16)   // o último passo: pintar só o que ele mandou repintar tem de dar a tela inteira certa
                {
                    grid.setCachedComponentImage (new DirtyRegion (areas, all));

                    for (int k = 0; k < 60; ++k)   // até não faltar imagem das notas: a que falta manda repintar a grade inteira
                        paint (all);

                    grid.animate (1.0e-4);
                    paint (all);
                    areas.clear();
                }

                grid.mouseDrag (mouseAt (grid, gesture.from + gesture.by * ((float) i / 16.0f), gesture.from, left));
                grid.animate (frame60);
            }

            grid.animate (0.11);   // a borda termina de deslizar, sem dar o tempo de rodar o comando
            const int moving = changes.count - count;
            grid.setCachedComponentImage (nullptr);

            for (const auto& area : areas)
                paint (area);

            const auto patched = screen.createCopy();
            paint (all);
            const auto held = screen.createCopy();
            const int stale = unlike (patched, held);

            for (int i = 0; i < 12; ++i)
                grid.animate (frame60);

            const int atRest = changes.count - count;
            const bool heard = state() == expected;
            paint (all);
            const int settled = unlike (held, screen);   // o comando arredonda ao microssegundo: um pixel ou outro pode mudar
            finish (grid);
            const bool same = state() == expected;
            app.run ("edit.undo");
            rep.check (restored && ! (expected == original) && perStep > 1 && moving == 0 && atRest == 1 && heard && same && stale == 0 && settled < 30 && state() == original,
                       gesture.name + ": "_t + juce::String (moving) + " comandos no gesto (eram "_t + juce::String (perStep) + "), "_t + juce::String (atRest)
                           + " ao parar, "_t + juce::String (stale) + " pixels velhos, a tela já mostrava o resultado ("_t + juce::String (settled) + " pixels mudam ao parar), "_t
                           + (heard && same ? "igual ao de sempre"_t : "DIFERENTE do de sempre"_t) + ", e um Ctrl+Z desfaz"_t
                           + (restored && state() == original ? juce::String() : " (NÃO desfez)"_t));
        }

        // ---- outra coisa acontece com o bloco na mão: o projeto já tem o que está na tela, e o que mudou por fora fica
        {
            using Items = std::vector<PlaylistItem>;
            auto items = [&] { return model.get().playlistItems; };
            const Items untouched = items();
            const juce::Point<float> trimAt { start + 3.0f, 128.0f }, endAt { end - 3.0f, 128.0f };
            auto dragTo = [&] (juce::Point<float> at, float bars) { grid.mouseDrag (mouseAt (grid, at.translated (bar * bars, 0.0f), at, left)); };
            auto frames = [&] (int count) { for (int i = 0; i < count; ++i) grid.animate (frame60); };
            auto undoneAll = [&] { app.run ("edit.undo"); const bool same = items() == untouched; model.data().playlistItems = untouched; model.changed (change::all); return same; };
            auto spans = [&]   // o áudio da raia 2: começo e fim de cada pedaço, em quartos de compasso
            {
                juce::StringArray out;

                for (auto& i : items())
                    if (i.kind == "audio" && i.track == "pl_liso1")
                        out.add (juce::String (i.start * 4.0 / ticksPerBar4, 2) + "-" + juce::String (i.end() * 4.0 / ticksPerBar4, 2));

                out.sort (false);
                return out.joinIntoString (" ");
            };

            const int needle = 7 * ticksPerBar4 + ticksPerBar4 * 3 / 4;
            app.run ("transport.setPosition", args ({ { "at", needle } }));
            juce::StringArray cuts;
            bool cutUndone = true;

            for (const bool byKey : { true, false })
                for (const bool shown : { false, true })   // o último movimento ainda esperando o quadro, ou já na tela
                {
                    frames (1);
                    grid.mouseDown (mouseAt (grid, trimAt, trimAt, left));
                    dragTo (trimAt, 0.5f);

                    if (shown)
                        frames (1);

                    if (byKey)
                        grid.keyPressed (juce::KeyPress ('e', ctrl, 0));
                    else
                        app.run ("playlist.cutAt", args ({ { "at", needle }, { "items", juce::Array<juce::var> { voice } } }));   // como a IA

                    cuts.add (spans());
                    dragTo (trimAt, 0.2f);   // a mão ainda não soltou
                    frames (12);
                    grid.mouseUp (mouseAt (grid, trimAt, trimAt, left));
                    cuts.add (spans());
                    cutUndone = undoneAll() && cutUndone;
                }

            bool cutRight = app.playStart() == needle;

            for (auto& c : cuts)
                cutRight = cutRight && c == "30.00-31.00 31.00-32.00";

            rep.check (cutRight && cutUndone, "aparar e, sem soltar, cortar na agulha (pela tecla e por comando de fora): corta o bloco já aparado, e o resto do arrasto não junta os pedaços ("_t
                                                  + cuts.joinIntoString (" | ") + ")" + (cutUndone ? juce::String() : " (NÃO desfez)"_t));

            // o mesmo corte com o botão apertado e o mouse ainda parado: o bloco que o gesto pegou já não existe assim
            juce::StringArray early;

            for (const bool stretching : { false, true })
                for (const auto& at : { trimAt, endAt })
                {
                    frames (1);

                    if (stretching)
                        grid.keyPressed (juce::KeyPress ('a'));

                    grid.mouseDown (mouseAt (grid, at, at, left));
                    app.run ("playlist.cutAt", args ({ { "at", needle }, { "items", juce::Array<juce::var> { voice } } }));
                    dragTo (at, at == trimAt ? 0.25f : -0.5f);
                    frames (12);
                    grid.mouseUp (mouseAt (grid, at, at, left));
                    grid.keyStateChanged (false);
                    early.add (spans());

                    if (! undoneAll())
                        early.add ("NÃO desfez"_t);
                }

            rep.check (early.joinIntoString ("|") == "28.00-31.00 31.00-32.00|28.00-31.00 31.00-32.00|28.00-31.00 31.00-32.00|28.00-31.00 31.00-32.00",
                       "apertar a borda, cortar na agulha e só então arrastar (aparar e esticar, pelas duas pontas): os pedaços ficam como o corte deixou ("_t
                           + early.joinIntoString (" | ") + ")");

            juce::StringArray seen;

            for (const bool byKey : { true, false })
            {
                frames (1);
                grid.mouseDown (mouseAt (grid, trimAt, trimAt, left));
                dragTo (trimAt, 0.5f);
                frames (1);

                if (byKey)
                    grid.keyPressed (juce::KeyPress ('s', ctrl, 0));   // a janela salva direto, sem comando
                else
                    app.run ("transport.setPosition", args ({ { "at", 0 } }));   // o tocar e os outros que não mudam o projeto

                seen.add (spans());
                dragTo (trimAt, 0.25f);   // e o gesto continua
                grid.mouseUp (mouseAt (grid, trimAt, trimAt, left));
                seen.add (spans());
                undoneAll();
            }

            rep.check (seen.joinIntoString ("|") == "30.00-32.00|29.00-32.00|30.00-32.00|29.00-32.00",
                       "salvar ou tocar no meio do gesto pega o bloco como está na tela, e o gesto segue ("_t + seen.joinIntoString (" | ") + ")");

            // o bloco na mão muda ou some por fora
            juce::StringArray wrong;

            for (const bool removed : { true, false })
                for (const bool byEnd : { true, false })
                {
                    const auto at = byEnd ? endAt : trimAt;
                    const float way = byEnd ? -1.0f : 1.0f;
                    frames (1);
                    grid.mouseDown (mouseAt (grid, at, at, left));
                    dragTo (at, 0.25f * way);
                    frames (1);
                    app.run (removed ? "playlist.removeItem" : "playlist.updateItem",
                             removed ? args ({ { "item", voice } }) : args ({ { "item", voice }, { "start", 7 * ticksPerBar4 }, { "length", ticksPerBar4 / 8 } }));
                    const auto outside = items();
                    dragTo (at, 0.5f * way);
                    frames (12);
                    grid.mouseUp (mouseAt (grid, at, at, left));
                    const auto* left7 = model.get().findItem (voice);

                    if (items() != outside || (removed ? left7 != nullptr : left7 == nullptr || left7->length != ticksPerBar4 / 8))
                        wrong.add ((removed ? "apagado"_t : "mudado"_t) + (byEnd ? " pelo fim"_t : " pelo começo"_t));

                    if (! undoneAll())
                        wrong.add ("desfazer"_t);
                }

            // dois blocos na mão, e um some
            {
                const juce::Point<float> one { x (3.5 * ticksPerBar4), 110.0f }, two { x (4.5 * ticksPerBar4), 110.0f };
                const juce::ModifierKeys leftCtrl (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier);
                frames (1);
                grid.mouseDown (mouseAt (grid, one, one, left));
                grid.mouseUp (mouseAt (grid, one, one, left));
                grid.mouseDown (mouseAt (grid, two, two, leftCtrl));
                grid.mouseUp (mouseAt (grid, two, two, leftCtrl));
                grid.mouseDown (mouseAt (grid, one, one, left));
                dragTo (one, 1.0f);
                frames (1);
                app.run ("playlist.removeItem", args ({ { "item", "it_liso104" } }));
                dragTo (one, 2.0f);
                frames (12);
                grid.mouseUp (mouseAt (grid, one, one, left));
                const auto* stays = model.get().findItem (notes);

                if (stays == nullptr || stays->start != 4 * ticksPerBar4 || model.get().findItem ("it_liso104") != nullptr)
                    wrong.add ("dois blocos: tick "_t + juce::String (stays != nullptr ? stays->start : -1));

                if (! undoneAll())
                    wrong.add ("desfazer dois"_t);
            }

            rep.check (wrong.isEmpty(), "bloco apagado ou mudado por fora no meio do gesto fica como o outro comando deixou (5 casos; errados: "_t
                                            + (wrong.isEmpty() ? "nenhum"_t : wrong.joinIntoString (", ")) + ")");

            // travado e takes: quem sabe a regra é o comando
            {
                const juce::Point<float> body { start + bar * 0.5f, 120.0f };
                app.run ("audio.setProperties", args ({ { "item", voice }, { "locked", true } }));
                const auto locked = items();
                frames (1);
                grid.mouseDown (mouseAt (grid, trimAt, trimAt, left));
                dragTo (trimAt, 0.5f);
                frames (12);
                grid.mouseUp (mouseAt (grid, trimAt, trimAt, left));
                const bool unmoved = locked != untouched && items() == locked;
                undoneAll();

                auto& data = model.data().playlistItems;
                auto second = *model.get().findItem (voice);
                second.id = "it_lisotake";
                second.takeGroup = "tg_liso";
                second.take = 2;
                second.muted = true;
                std::find_if (data.begin(), data.end(), [&] (auto& i) { return i.id == voice; })->takeGroup = "tg_liso";
                std::find_if (data.begin(), data.end(), [&] (auto& i) { return i.id == voice; })->take = 1;
                data.push_back (second);
                model.changed (change::all);
                const auto withTakes = items();
                frames (1);
                grid.mouseDown (mouseAt (grid, body, body, left));
                dragTo (body, -0.5f);
                frames (1);
                dragTo (body, -1.0f);
                frames (1);
                grid.mouseUp (mouseAt (grid, body, body, left));
                const auto *first = model.get().findItem (voice), *other = model.get().findItem ("it_lisotake");
                const bool together = first != nullptr && other != nullptr && first->start == 6 * ticksPerBar4 && other->start == first->start;
                const int landedBar = first != nullptr ? first->start / ticksPerBar4 + 1 : 0;
                app.run ("edit.undo");
                rep.check (unmoved && together && items() == withTakes, "o bloco travado não sai do lugar, e os takes andam juntos (compasso "_t
                                                                          + juce::String (landedBar) + ")");

                // o mouse por cima dos takes abertos: repintar só o que a grade pediu dá a tela inteira certa
                grid.setGroupOpen ("tg_liso", true);
                juce::RectangleList<int> asked;
                auto hover = [&] (float y) { const juce::Point<float> p { start + bar * 0.5f, y }; grid.mouseMove (mouseAt (grid, p, p, none)); };
                hover (5.0f);

                for (int i = 0; i < 60; ++i)
                {
                    grid.animate (frame60);
                    paint (all);
                }

                const auto dark = screen.createCopy();
                int lit = 0, stale = 0;
                grid.setCachedComponentImage (new DirtyRegion (asked, all));

                for (float y = 84.0f; y < 300.0f; y += 8.0f)
                {
                    asked.clear();
                    hover (y);

                    for (const auto& area : asked)
                        paint (area);

                    const auto patched = screen.createCopy();
                    paint (all);
                    stale += unlike (patched, screen);
                    lit += unlike (dark, screen) > 0 ? 1 : 0;
                }

                grid.setCachedComponentImage (nullptr);
                rep.check (lit > 0 && stale == 0, "o mouse por cima dos takes acende o pedaço ("_t + juce::String (lit) + " alturas de 27) e não deixa rastro ("_t
                                                      + juce::String (stale) + " pixels velhos)");
                grid.setGroupOpen ("tg_liso", false);
                model.data().playlistItems = untouched;
                model.changed (change::all);
            }

            // o fade com o andamento automatizado: o teto é o do comando, pelo tempo que o bloco toca
            {
                const double seconds = ticksToSeconds (ticksPerBar4, model.get().bpm);   // pela metade do andamento, toca o dobro
                const auto lane = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "tempo" }, { "param", "bpm" } }) } })).value["lane"].toString();
                app.run ("automation.setPoints", args ({ { "lane", lane }, { "points", juce::Array<juce::var> { args ({ { "t", 0 }, { "value", model.get().bpm * 0.5 } }) } } }));
                app.run ("audio.setFades", args ({ { "item", voice }, { "in", seconds * 0.75 } }));
                const auto preFade = items();
                const juce::Point<float> corner { end - 4.0f, 90.0f };
                frames (1);
                grid.mouseDown (mouseAt (grid, corner, corner, left));
                dragTo (corner, -0.6f);
                frames (12);
                grid.mouseUp (mouseAt (grid, corner, corner, left));
                const auto* faded = model.get().findItem (voice);
                const double out = faded != nullptr ? faded->fadeOut : 0.0;
                rep.check (faded != nullptr && std::abs (out / seconds - 0.6) < 0.1 && std::abs (faded->fadeIn / seconds - 0.75) < 0.01,
                           "com o andamento pela metade, o fade de saída segue o mouse: "_t + juce::String (out, 2) + " s (certo: perto de "_t + juce::String (seconds * 0.6, 2) + ")");
                app.run ("edit.undo");
                const bool fadeUndone = items() == preFade;

                for (int i = 0; i < 3; ++i)
                    app.run ("edit.undo");

                rep.check (fadeUndone && items() == untouched && model.get().automation.empty(), "e o Ctrl+Z desfaz o fade e o andamento"_t);
            }

            // a grade fecha com o bloco na mão
            {
                {
                    PlaylistGrid closing (app);
                    closing.setBounds (all);
                    closing.refresh (model.get());
                    closing.zoomToRange (0, 8 * ticksPerBar4);
                    closing.animate (frame60);
                    closing.mouseDown (mouseAt (closing, trimAt, trimAt, left));
                    closing.mouseDrag (mouseAt (closing, trimAt.translated (bar * 0.5f, 0.0f), trimAt, left));
                }
                const auto kept = spans();
                rep.check (kept == "30.00-32.00" && undoneAll(), "fechar a playlist no meio do gesto guarda o último ajuste ("_t + kept + "), e o Ctrl+Z desfaz"_t);
            }

            // o projeto troca com um bloco ou o marcador na mão (reabrir o mesmo arquivo: os ids são os mesmos)
            {
                const auto saved = folder.getChildFile ("Troca.wnl");
                app.run ("project.save", args ({ { "path", saved.getFullPathName() } }));
                bool ready = app.openProject (saved).wasOk();
                const auto clean = model.get();
                const juce::Point<float> flag { x (2 * ticksPerBar4) + 6.0f, 8.0f };
                enum class Swap { open, recover, background };
                juce::StringArray leaked;

                for (const auto swap : { Swap::open, Swap::recover, Swap::background })
                    for (const auto& at : { trimAt, flag })
                        for (const int steps : { 0, 1, 2 })   // só apertado, esperando o quadro, já na tela
                        {
                            const auto name = juce::String (swap == Swap::open ? "abrir" : swap == Swap::recover ? "recuperar" : "abrir de fundo")
                                            + (at == flag ? ", marcador " : ", bloco ") + juce::String (steps);
                            frames (1);
                            grid.mouseDown (mouseAt (grid, at, at, left));

                            if (steps > 0)
                                dragTo (at, 0.5f);

                            if (steps > 1)
                                frames (1);

                            auto result = juce::Result::fail ("nada");

                            if (swap == Swap::open)
                                result = app.openProject (saved);
                            else if (swap == Swap::recover)
                            {
                                Session::Recovery recovery;
                                recovery.autosave = recovery.original = saved;
                                result = app.recoverProject (recovery);
                            }
                            else
                            {
                                app.openProjectInBackground (saved, [&] (const juce::Result& r) { result = r; });
                                app.waitForSaves();
                            }

                            const bool swapped = result.wasOk();
                            const auto after = model.get();
                            dragTo (at, 0.25f);   // a mão ainda não soltou
                            frames (12);
                            grid.mouseUp (mouseAt (grid, at, at, left));

                            if (! swapped)
                                leaked.add (name + ": "_t + result.getErrorMessage());
                            else if (after != clean || model.get() != clean || app.getCommands().canUndo() || app.getCommands().isInGesture())
                                leaked.add (name);

                            ready = app.openProject (saved).wasOk() && model.get() == clean && ready;
                        }

                rep.check (ready && leaked.isEmpty(), "trocar o projeto com um bloco ou o marcador na mão: o que abriu fica intacto, sem passo de desfazer (18 casos; errados: "_t
                                                          + (leaked.isEmpty() ? "nenhum"_t : leaked.joinIntoString (", ")) + ")");

                // a leitura já corria, e o arraste começou depois: é edição, como mexer num passo durante o abrir
                juce::StringArray lost;

                for (const auto& at : { trimAt, flag })
                {
                    auto result = juce::Result::ok();
                    frames (1);
                    app.openProjectInBackground (saved, [&] (const juce::Result& r) { result = r; });
                    grid.mouseDown (mouseAt (grid, at, at, left));
                    dragTo (at, 0.5f);
                    app.waitForSaves();
                    const auto kept = model.get();
                    grid.mouseUp (mouseAt (grid, at, at, left));

                    if (result.wasOk() || ! result.getErrorMessage().contains ("mexeu"_t) || kept == clean || ! model.dirty)
                        lost.add (at == flag ? "marcador" : "bloco");

                    ready = app.openProject (saved).wasOk() && ready;
                }

                rep.check (ready && lost.isEmpty(), "arrastar enquanto outro projeto abre conta como edição: não troca, e o ajuste fica (perdidos: "_t
                                                        + (lost.isEmpty() ? "nenhum"_t : lost.joinIntoString (", ")) + ")");

                // Alt+F4 com o botão apertado: a janela pergunta por aqui se há o que salvar
                const bool askedBefore = app.hasUnsavedWork();
                frames (1);
                grid.mouseDown (mouseAt (grid, trimAt, trimAt, left));
                dragTo (trimAt, 0.5f);
                const bool asks = app.hasUnsavedWork();
                const auto shown = spans();
                grid.mouseUp (mouseAt (grid, trimAt.translated (bar * 0.5f, 0.0f), trimAt, left));
                rep.check (! askedBefore && asks && shown == "30.00-32.00", "fechar a janela com o ajuste ainda na mão: conta como alteração não salva ("_t + shown + ")");
            }
        }

        model.removeListener (&directChanges);
    }

    model.removeListener (&changes);

    host.setLookAndFeel (nullptr);
    app.run ("project.new");
}

} // namespace whynot::selftest
