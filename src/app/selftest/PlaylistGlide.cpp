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

    /** Anota o que a grade mandou repintar, sem janela. */
    struct DirtyAreas final : juce::CachedComponentImage
    {
        DirtyAreas (juce::Component& c, juce::RectangleList<int>& l) : owner (c), list (l) {}
        void paint (juce::Graphics& g) override                       { owner.paintEntireComponent (g, true); }
        bool invalidateAll() override                                 { list.add (owner.getLocalBounds()); return true; }
        bool invalidate (const juce::Rectangle<int>& area) override   { list.add (area); return true; }
        void releaseResources() override {}

        juce::Component& owner;
        juce::RectangleList<int>& list;
    };

    /** Pixels diferentes entre duas telas do mesmo tamanho. */
    int differentPixels (const juce::Image& x, const juce::Image& y)
    {
        const juce::Image::BitmapData a (x, juce::Image::BitmapData::readOnly), b (y, juce::Image::BitmapData::readOnly);
        int n = 0;

        for (int row = 0; row < a.height; ++row)
            if (std::memcmp (a.getLinePointer (row), b.getLinePointer (row), (size_t) (a.width * a.pixelStride)) != 0)
                for (int col = 0; col < a.width; ++col)
                    n += a.getPixelColour (col, row) != b.getPixelColour (col, row) ? 1 : 0;

        return n;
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
    const auto still = costOf (30, cyclesPerMs, [&] (int) { paint (all); });
    const auto scroll = costOf (60, cyclesPerMs, [&] (int i) { if (i % 6 == 0) wheel (grid, i < 30 ? -1.0f : 1.0f, none); grid.animate (frame60); paint (all); });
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
    rep.check (worst < oneByOne.best, "rolar, dar zoom e pintar a tela inteira: "_t + ms (worst) + " por quadro (meta "_t + ms (frameBudgetMs)
                                                + ", com a máquina a "_t + juce::String (juce::roundToInt (load)) + " %), contra "_t + ms (oneByOne.best) + " só das notas uma a uma"_t);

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
        const auto limit = grid.pictureLimit;
        grid.pictureLimit = 1;
        paint (all);
        paint (all);
        rep.check (grid.getPictureBytes() == oneScreen && oneScreen < limit, "passou do teto de memória: solta tudo e guarda só o que está à vista"_t);
        grid.pictureLimit = limit;
    }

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
            const auto lastFrame = screen.createCopy();
            const juce::Image::BitmapData x (firstFrame, juce::Image::BitmapData::readOnly), y (lastFrame, juce::Image::BitmapData::readOnly);
            int blinked = 0;

            for (int row = 0; row < x.height; ++row)
                for (int col = 0; col < x.width; ++col)
                {
                    const auto u = x.getPixelColour (col, row), v = y.getPixelColour (col, row);
                    blinked += std::abs ((int) u.getRed() - (int) v.getRed()) > 3 || std::abs ((int) u.getGreen() - (int) v.getGreen()) > 3 ? 1 : 0;
                }

            rep.check (blinked == 0, "trocar o tema não pisca: o primeiro quadro já é igual ao último ("_t + juce::String (blinked) + " pixels diferentes)");
        }
        const int themed = cut.getPicturesMade() - built - zoomed;
        rep.check (built > 200 && zoomed > 200 && themed > 200 && most <= 8 && openLast == 0 && zoomLast == 0 && themeLast == 0,
                   "cada bloco com a sua imagem: abrir refaz "_t + juce::String (built) + ", um zoom "_t + juce::String (zoomed) + ", o tema "_t
                       + juce::String (themed) + ", no máximo "_t + juce::String (most) + " por quadro (limite 8), e depois nenhuma"_t);
        cut.setLookAndFeel (nullptr);
        paint (all);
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
        grid.setCachedComponentImage (new DirtyAreas (grid, dirty));
        const juce::Image full (juce::Image::ARGB, 1920, 1080, true, juce::NativeImageType());
        const juce::ModifierKeys button (juce::ModifierKeys::leftButtonModifier);
        auto xOf = [&] (double tick) { return 150.0f + (float) ((tick - grid.getScrollTicks()) * grid.getPxPerTick()); };

        auto only = [&] (const juce::String& what, double limit, auto&& gesture)
        {
            for (int i = 0; i < 6; ++i)   // os nomes viram imagem aos poucos: parte da tela já pronta
                paint (all);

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
            const int wrong = differentPixels (screen, full);
            rep.check (part > 0.0 && part < limit && ! names && wrong == 0,
                       what + " repinta "_t + juce::String (part * 100.0, 1) + " % da tela (limite "_t + juce::String (limit * 100.0, 0)
                           + " %), sem os nomes das raias, e nada fica velho: "_t + juce::String (wrong) + " pixels diferentes"_t);
        };

        only ("rolar na horizontal"_t, 0.95, [&] { wheel (grid, -2.0f, shift); grid.animate (frame60); });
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

        // o nome do bloco é escrito uma vez e reusado: são uns 340 blocos à vista, com 9 nomes
        const int written = grid.getNamesWritten();
        paint (all);
        const int again = grid.getNamesWritten() - written;
        {
            juce::Graphics g (full);
            g.addTransform (juce::AffineTransform::scale (1.25f));
            grid.paintEntireComponent (g, true);
        }
        const int rescaled = grid.getNamesWritten() - written - again;
        rep.check (written > 0 && again == 0 && rescaled > 0 && rescaled <= 4,
                   "os nomes dos blocos: nenhum escrito de novo num quadro parado ("_t + juce::String (again) + "), "_t + juce::String (rescaled)
                       + " no primeiro quadro ao trocar a escala do monitor (limite 4)"_t);
        grid.setCachedComponentImage (nullptr);

        // o nome é nítido também com a grade no meio de um pixel da janela: a 125 %, deslocada 1 (1,25 pixel) ele sai igual,
        // pixel por pixel, ao de deslocada 4 (5 pixels); só pode mudar o lugar
        {
            auto shot = [&] (int offset)
            {
                const juce::Image image (juce::Image::ARGB, 1920, 1080, true, juce::NativeImageType());
                grid.setTopLeftPosition (offset, offset);
                juce::Graphics g (image);
                g.addTransform (juce::AffineTransform::scale (1.25f));

                for (int i = 0; i < 6; ++i)   // os nomes viram imagem aos poucos: vale o último
                    host.paintEntireComponent (g, true);

                return image;
            };
            const auto a = shot (1), b = shot (4);
            grid.setTopLeftPosition (0, 0);
            const juce::Image::BitmapData pa (a, juce::Image::BitmapData::readOnly), pb (b, juce::Image::BitmapData::readOnly);
            const auto area = (juce::Rectangle<float> (xOf (2 * ticksPerBar4) + 30.0f, 35.0f, 50.0f, 10.0f) * 1.25f).toNearestInt();   // só texto sobre o cabeçalho
            int best = area.getWidth() * area.getHeight(), text = 0;

            for (int dy = 0; dy <= 6; ++dy)
                for (int dx = 0; dx <= 6; ++dx)
                {
                    int wrong = 0;

                    for (int y = area.getY(); y < area.getBottom(); ++y)
                        for (int x = area.getX(); x < area.getRight(); ++x)
                            wrong += std::abs ((int) pa.getPixelColour (x, y).getGreen() - (int) pb.getPixelColour (x + dx, y + dy).getGreen()) > 3 ? 1 : 0;

                    best = juce::jmin (best, wrong);
                    text = juce::jmax (text, wrong);
                }

            rep.check (best == 0 && text > 50, "o nome do bloco é nítido a 125 % com a grade fora do pixel inteiro: "_t + juce::String (best)
                                                   + " pixels diferentes (fora do lugar, "_t + juce::String (text) + ")");
        }

        // takes: o mesmo nome no bloco e na sub-raia, mais baixa, não pode ser escrito de novo a cada quadro
        {
            const auto original = model.get();
            auto& project = model.data();   // sem avisar ninguém: só a grade vê, e volta logo abaixo
            int take = 0;

            for (auto& i : project.playlistItems)
                if (i.id == "it_liso7" || i.id == "it_liso107")
                {
                    i.track = project.playlistTracks.front().id;
                    i.takeGroup = "tg_liso";
                    i.take = ++take;
                    i.muted = take == 2;
                }

            grid.setGroupOpen ("tg_liso", true);
            grid.zoomToRange (6 * ticksPerBar4, 10 * ticksPerBar4);   // de perto, o nome cabe inteiro nos dois lugares
            settle();
            paint (all);

            for (int i = 0; i < 5; ++i)
                paint (all);

            const int first = grid.getNamesWritten();
            paint (all);
            rep.check (take == 2 && grid.isGroupOpen ("tg_liso") && grid.getNamesWritten() == first,
                       "com os takes abertos, nenhum nome escrito de novo num quadro parado ("_t + juce::String (grid.getNamesWritten() - first) + ")");
            project = original;
            grid.setGroupOpen ("tg_liso", false);
        }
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
                    grid.setCachedComponentImage (new DirtyAreas (grid, areas));

                    for (int k = 0; k < 6; ++k)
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
            const int stale = differentPixels (patched, held);

            for (int i = 0; i < 12; ++i)
                grid.animate (frame60);

            const int atRest = changes.count - count;
            const bool heard = state() == expected;
            paint (all);
            const int settled = differentPixels (held, screen);   // o comando arredonda ao microssegundo: um pixel ou outro pode mudar
            finish (grid);
            const bool same = state() == expected;
            app.run ("edit.undo");
            rep.check (restored && ! (expected == original) && perStep > 1 && moving == 0 && atRest == 1 && heard && same && stale == 0 && settled < 30 && state() == original,
                       gesture.name + ": "_t + juce::String (moving) + " comandos no gesto (eram "_t + juce::String (perStep) + "), "_t + juce::String (atRest)
                           + " ao parar, "_t + juce::String (stale) + " pixels velhos, a tela já mostrava o resultado ("_t + juce::String (settled) + " pixels mudam ao parar), "_t
                           + (heard && same ? "igual ao de sempre"_t : "DIFERENTE do de sempre"_t) + ", e um Ctrl+Z desfaz"_t
                           + (restored && state() == original ? juce::String() : " (NÃO desfez)"_t));
        }

        model.removeListener (&directChanges);
    }

    model.removeListener (&changes);

    host.setLookAndFeel (nullptr);
    app.run ("project.new");
}

} // namespace whynot::selftest
