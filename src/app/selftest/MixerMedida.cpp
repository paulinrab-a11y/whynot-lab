// Autoteste de medida (25/12, pedido do núcleo): a fluidez do mixer na janela inteira, com 64 canais com efeitos e
// grupos, tocando. Para cada ação, quanto custa um quadro (o trabalho da ação na thread da tela + pintar o que ela pediu
// para repintar) a 100% e a 150%, e quanto da janela é repintado. Ações: medidores tocando, arrastar um fader, rolar o
// mixer para o lado, abrir e fechar o mixer (F9) e trocar a trilha selecionada. O que já era medido na main (o mixer
// inteiro de 47 e de 128 trilhas, um passo do fader com o EQ aberto, solo em massa) fica no FluidMixer e no Mixer128.
//
// A área repintada vem de um CachedComponentImage espião no MainComponent: todo repaint de um filho sobe até ele
// (Component::internalRepaintUnchecked chama invalidate no cachedImage), sem precisar de janela na área de trabalho.
// Medida, não meta: as linhas dizem se passou de 8 ms por quadro ou de 50 ms por ação, mas não falham o autoteste.

#include "SelfTestKit.h"
#include "CpuClock.h"
#include "../../ui/MainComponent.h"
#include "../../ui/MixerView.h"
#include "../../ui/Theme.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <typeinfo>
#include <memory>
#include <vector>

namespace whynot::selftest
{

namespace
{
    /** Junta as áreas que os filhos pedem para repintar (em coordenadas do dono). */
    struct RepaintSpy : juce::CachedComponentImage
    {
        explicit RepaintSpy (juce::RectangleList<int>& into) : region (into) {}

        void paint (juce::Graphics&) override {}
        bool invalidateAll() override               { region.add (everything); return true; }
        bool invalidate (const juce::Rectangle<int>& r) override   { region.add (r); return true; }
        void releaseResources() override {}

        juce::RectangleList<int>& region;
        juce::Rectangle<int> everything { 0, 0, 1 << 20, 1 << 20 };
    };

    struct Sample
    {
        double workMs = 0, paint100 = 0, paint150 = 0, areaPct = 0;
        double frame100() const   { return workMs + paint100; }
        double frame150() const   { return workMs + paint150; }
    };

    double pick (std::vector<double> v, double q)
    {
        if (v.empty())
            return 0.0;

        std::sort (v.begin(), v.end());
        return v[(size_t) juce::jlimit (0, (int) v.size() - 1, (int) std::lround (q * (double) (v.size() - 1)))];
    }

    template <typename T>
    T* findChild (juce::Component& root, std::function<bool (T&)> ok = {})
    {
        for (auto* c : root.getChildren())
        {
            if (auto* t = dynamic_cast<T*> (c); t != nullptr && (! ok || ok (*t)))
                return t;

            if (auto* deeper = findChild<T> (*c, ok))
                return deeper;
        }

        return nullptr;
    }

    juce::String ms (double v)   { return juce::String (v, v < 10.0 ? 2 : 1); }
}

void runMixerMedidaSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    auto pump = [] (int msToRun) { juce::MessageManager::getInstance()->runDispatchLoopUntil (msToRun); };

    rep.section ("Medida: fluidez do mixer com 64 canais, efeitos e grupos, tocando, a 100% e 150% (25/12)"_t);

    // 64 canais de synth, cada um na sua trilha, com notas; EQ e compressor numa trilha sim e outra não; 8 grupos de 8
    app.run ("project.new");
    juce::StringArray tracks;

    for (int i = 0; i < 64; ++i)
    {
        const auto ch = app.run ("channel.addSynth", args ({ { "name", "S" + juce::String (i + 1) } })).value["channel"].toString();
        app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "notes", juce::Array<juce::var> {
            args ({ { "t", (i % 16) * 240 }, { "len", 480 }, { "key", 48 + i % 24 } }) } } }));

        if (const auto* c = model.get().findChannel (ch))
        {
            tracks.add (c->output);

            if (i % 2 == 0)
            {
                app.run ("mixer.addInsert", args ({ { "track", c->output }, { "type", "eq" } }));
                app.run ("mixer.addInsert", args ({ { "track", c->output }, { "type", "comp" } }));
            }
        }
    }

    int groups = 0;

    for (int g = 0; g < 8; ++g)
    {
        juce::Array<juce::var> members;

        for (int k = 0; k < 8; ++k)
            members.add (tracks[g * 8 + k]);

        groups += app.run ("mixer.group", args ({ { "tracks", members }, { "name", "Grupo " + juce::String (g + 1) } })).ok ? 1 : 0;
    }

    rep.check (tracks.size() == 64 && groups == 8, juce::String (tracks.size()) + " trilhas de canal, 32 com EQ e compressor, "
                                                       + juce::String (groups) + " grupos de 8");

    // a janela principal fora da área de trabalho, 1920x1080, com o mixer aberto embaixo da playlist
    MainComponent screen (app);
    screen.setSize (1920, 1080);
    screen.setVisible (true);   // sem isso o repaint dos filhos não sobe (visibleFlag), e sem peer nada vai para a tela
    screen.showView (View::playlist);
    pump (100);

    auto* mixer = findChild<MixerView> (screen);

    if (mixer == nullptr || ! mixer->isVisible())
    {
        app.run ("view.toggle", args ({ { "panel", "mixer" } }));
        pump (50);
        mixer = findChild<MixerView> (screen);
    }

    rep.check (mixer != nullptr && mixer->isVisible() && mixer->getHeight() > 200,
               "o mixer aberto na janela: "_t + (mixer != nullptr ? mixer->getBounds().toString() : juce::String ("nenhum")));

    if (mixer == nullptr)
        return;

    const double windowArea = (double) screen.getWidth() * screen.getHeight();
    juce::RectangleList<int> dirty;
    juce::Image canvas100 (juce::Image::ARGB, 1920, 1080, true, juce::SoftwareImageType());
    juce::Image canvas150 (juce::Image::ARGB, 2880, 1620, true, juce::SoftwareImageType());

    // A área suja em pixels físicos, como a janela recebe do sistema: o recorte entra antes da escala. Recortar depois
    // da escala (fracionária) faz o JUCE trocar a lista de retângulos por um caminho suavizado, bem mais caro, e isso
    // inflava a medida a 150% (bancada de 25/12)
    auto physical = [] (const juce::RectangleList<int>& logical, float scale)
    {
        juce::RectangleList<int> out;
        for (auto r : logical) out.add ((r.toFloat() * scale).getSmallestIntegerContainer());
        return out;
    };

    auto paintRegion = [&] (juce::Image& canvas, float scale)
    {
        if (dirty.isEmpty())
            return 0.0;

        const auto a = threadCpuMs();
        juce::Graphics g (canvas);
        g.reduceClipRegion (physical (dirty, scale));
        g.addTransform (juce::AffineTransform::scale (scale));
        screen.paintEntireComponent (g, true);
        return threadCpuMs() - a;
    };

    // Fora da tela (sem peer) o JUCE não repinta o pai de quem se move ou muda de tamanho (setBounds só chama
    // repaintParent com isShowing): rolar e abrir o mixer pareciam repintar quase nada. Então cada componente visível
    // tem a posição anotada antes da ação; quem mudou soma a posição velha e a nova, recortadas pelo pai, à área suja.
    std::map<juce::Component*, juce::Rectangle<int>> before;
    std::function<void (juce::Component&)> snapshot = [&] (juce::Component& c)
    {
        for (auto* k : c.getChildren())
            if (k->isVisible())
            {
                before[k] = k->getBounds();
                snapshot (*k);
            }
    };

    auto addMoved = [&]
    {
        for (auto& [c, old] : before)
            if (auto* parent = c->getParentComponent(); parent != nullptr && c->isVisible() && c->getBounds() != old)
                for (auto r : { old, c->getBounds() })
                    dirty.add (screen.getLocalArea (parent, r.getIntersection (parent->getLocalBounds())));
    };

    // uma medida: anota as posições, a ação roda (com a fila de mensagens que ela gerar) e pinta-se o que ela sujou
    auto measure = [&] (std::function<void()> action, int settleMs)
    {
        before.clear();
        snapshot (screen);
        dirty.clear();
        const auto a = threadCpuMs();
        action();

        if (settleMs > 0)
            pump (settleMs);

        Sample s;
        s.workMs = threadCpuMs() - a;
        addMoved();
        dirty.clipTo (screen.getLocalBounds());
        double area = 0;

        for (auto& r : dirty)
            area += (double) r.getWidth() * r.getHeight();

        s.areaPct = 100.0 * juce::jmin (1.0, area / windowArea);
        s.paint100 = paintRegion (canvas100, 1.0f);
        s.paint150 = paintRegion (canvas150, 1.5f);
        return s;
    };

    // o espião fica posto do começo ao fim: pôr ou tirar um CachedComponentImage chama repaint() da janela inteira, e
    // trocar a cada medida anotava 100% em toda ação (primeira rodada do CI)
    screen.setCachedComponentImage (new RepaintSpy (dirty));

    // Quanto cada classe gasta na própria pintura (paint e paintOverChildren, sem os filhos) para a área suja de agora,
    // somado em `into`: diz quem paga quando a escala muda
    std::map<juce::String, double> perClass;
    std::function<void (juce::Component&, juce::Rectangle<int>, float)> paintEach = [&] (juce::Component& c, juce::Rectangle<int> visible, float scale)
    {
        if (! c.isVisible())
            return;

        visible = visible.getIntersection (screen.getLocalArea (&c, c.getLocalBounds()));
        juce::RectangleList<int> clip (dirty);
        clip.clipTo (visible);

        if (clip.isEmpty())
            return;

        auto& canvas = scale > 1.0f ? canvas150 : canvas100;
        const auto origin = screen.getLocalPoint (&c, juce::Point<int>());
        double t = 0;

        for (int pass = 0; pass < 2; ++pass)
        {
            juce::Graphics g (canvas);
            g.reduceClipRegion (physical (clip, scale));
            g.addTransform (juce::AffineTransform::scale (scale));
            g.setOrigin (origin);
            const auto a = threadCpuMs();
            pass == 0 ? c.paint (g) : c.paintOverChildren (g);
            t += threadCpuMs() - a;

            if (pass == 0)
                for (auto* k : c.getChildren())
                    paintEach (*k, visible, scale);
        }

        perClass[juce::String (typeid (c).name()).fromLastOccurrenceOf (":", false, false).fromLastOccurrenceOf (" ", false, false)] += t;
    };

    auto topClasses = [&] (int n)
    {
        std::vector<std::pair<double, juce::String>> v;
        for (auto& [k, t] : perClass) v.push_back ({ t, k });
        std::sort (v.rbegin(), v.rend());
        juce::StringArray out;
        for (int i = 0; i < juce::jmin (n, (int) v.size()); ++i) out.add (v[(size_t) i].second + " " + ms (v[(size_t) i].first));
        return out.joinIntoString (", ");
    };

    // aquece as fontes e as imagens das duas escalas
    dirty = juce::RectangleList<int> (screen.getLocalBounds());
    paintRegion (canvas100, 1.0f);
    paintRegion (canvas150, 1.5f);

    juce::StringArray over;

    auto report = [&] (const juce::String& name, const std::vector<Sample>& samples, double meta)
    {
        std::vector<double> f100, f150, work, area;

        for (auto& s : samples)
        {
            f100.push_back (s.frame100());
            f150.push_back (s.frame150());
            work.push_back (s.workMs);
            area.push_back (s.areaPct);
        }

        rep.lines.add ("  medida: " + name + ": " + juce::String ((int) samples.size()) + " vezes; 100%: mediana " + ms (pick (f100, 0.5))
                       + " ms, pior " + ms (pick (f100, 1.0)) + " ms; 150%: mediana " + ms (pick (f150, 0.5)) + " ms, pior "
                       + ms (pick (f150, 1.0)) + " ms; a ação sozinha "_t + ms (pick (work, 0.5)) + " ms; repinta "
                       + juce::String (pick (area, 0.5), 1) + "% da janela (pior " + juce::String (pick (area, 1.0), 1) + "%); meta "
                       + juce::String ((int) meta) + " ms");
        rep.flush();

        if (pick (f150, 0.5) > meta || pick (f100, 1.0) > meta)
            over.add (name);
    };

    app.run ("transport.play");
    pump (300);

    // 1. medidores tocando: um quadro do relógio da tela (o MainComponent::animateFrame chama mixer.tick). O CI não tem
    // placa de som (o transporte não toca), então um seno vai direto aos medidores do Tracktion de cada trilha, com o
    // volume mudando a cada quadro e de trilha para trilha, como música tocando; isso fica fora da medida (é o áudio)
    {
        std::vector<Sample> samples;
        juce::AudioBuffer<float> block (2, 800);   // um quadro de 60 Hz a 48 kHz
        int fed = 0;

        auto feed = [&] (int frame)
        {
            fed = 0;

            for (auto* t : te::getAudioTracks (app.getEdit()))
                if (auto* m = t->getLevelMeterPlugin())
                {
                    const float gain = 0.05f + 0.9f * (float) std::abs (std::sin (frame * 0.37 + fed * 0.9));

                    for (int c = 0; c < 2; ++c)
                        for (int k = 0; k < block.getNumSamples(); ++k)
                            block.setSample (c, k, gain * (float) std::sin (k * 0.0575));

                    m->measurer.processBuffer (block, 0, block.getNumSamples());
                    ++fed;
                }
        };

        for (int i = 0; i < 120; ++i)
        {
            pump (16);
            feed (i);
            samples.push_back (measure ([&] { mixer->tick(); }, 0));
        }

        // só a 150%, sem pintar a 100% no meio: separa o custo da escala do custo de alternar as duas escalas
        std::vector<double> only150;

        for (int i = 0; i < 60; ++i)
        {
            pump (16);
            feed (i);
            dirty.clear();
            mixer->tick();
            only150.push_back (paintRegion (canvas150, 1.5f));
        }

        // por classe: 20 quadros a cada escala
        for (float scale : { 1.0f, 1.5f })
        {
            perClass.clear();

            for (int i = 0; i < 20; ++i)
            {
                pump (16);
                feed (i);
                dirty.clear();
                mixer->tick();
                paintEach (screen, screen.getLocalBounds(), scale);
            }

            rep.lines.add ("  medida: medidores, 20 quadros a " + juce::String (juce::roundToInt (scale * 100)) + "%, quem pinta: " + topClasses (6));
        }

        // bancada: cada primitiva da pintura de uma faixa, recortada pelo medidor, em 100, 125 e 150% (200 vezes)
        if (auto* meterComp = findChild<juce::Component> (*mixer, [] (juce::Component& c) { return juce::String (typeid (c).name()).endsWith ("LevelMeter"); }))
        {
            auto* strip = meterComp->getParentComponent();
            const auto stripArea = strip->getLocalBounds().toFloat();
            const auto meterArea = meterComp->getBounds();
            const auto origin = screen.getLocalPoint (strip, juce::Point<int>());
            juce::StringArray rows;

            auto time = [&] (float scale, juce::Rectangle<int> clip, std::function<void (juce::Graphics&)> draw)
            {
                juce::Graphics g (scale > 1.0f ? canvas150 : canvas100);
                g.reduceClipRegion (physical (juce::RectangleList<int> (clip + origin), scale));
                g.addTransform (juce::AffineTransform::scale (scale));
                g.setOrigin (origin);
                const auto a = threadCpuMs();
                for (int i = 0; i < 200; ++i) draw (g);
                return (threadCpuMs() - a) * 1000.0 / 200.0;   // µs
            };

            const std::pair<const char*, std::function<void (juce::Graphics&)>> ops[] = {
                { "fundo arredondado da faixa", [&] (juce::Graphics& g) { g.setColour (juce::Colours::grey.withAlpha (0.45f)); g.fillRoundedRectangle (stripArea.reduced (2.0f), 6.0f); } },
                { "retangulo da faixa", [&] (juce::Graphics& g) { g.setColour (juce::Colours::grey.withAlpha (0.45f)); g.fillRect (stripArea.reduced (2.0f)); } },
                { "retangulo opaco", [&] (juce::Graphics& g) { g.setColour (juce::Colours::grey); g.fillRect (stripArea.reduced (2.0f)); } },
                { "medidor inteiro (paint)", [&] (juce::Graphics& g) { juce::Graphics::ScopedSaveState st (g); g.setOrigin (meterArea.getPosition()); meterComp->paint (g); } },
                { "faixa inteira (paint)", [&] (juce::Graphics& g) { strip->paint (g); } },
            };

            for (auto& [name, op] : ops)
            {
                juce::String row = juce::String (name) + ":";
                for (float scale : { 1.0f, 1.25f, 1.5f })
                    row << " " << juce::roundToInt (scale * 100) << "% " << juce::String (time (scale, meterArea, op), 1) << " us";
                rows.add (row);
            }

            rep.lines.add ("  medida: bancada recortada pelo medidor (" + meterArea.toString() + " na faixa " + strip->getBounds().toString() + "): "
                           + rows.joinIntoString ("; "));
        }

        rep.lines.add ("  medida: medidores, pintar só a 150% (sem alternar com 100%): mediana "_t + ms (pick (only150, 0.5)) + " ms, pior "
                       + ms (pick (only150, 1.0)) + " ms");
        rep.lines.add ("  medida: o transporte "_t + (app.isPlaying() ? juce::String ("tocava") : "NÃO tocava (sem placa de som)"_t)
                       + "; medidores alimentados à mão em "_t + juce::String (fed) + " trilhas");
        report ("medidores tocando"_t, samples, 8.0);
    }

    // 2. arrastar um fader: cada passo do slider, com o caminho de comando que o arrasto faz
    {
        auto* fader = findChild<juce::Slider> (*mixer, [] (juce::Slider& s) { return s.getSliderStyle() == juce::Slider::LinearVertical && s.isVisible() && s.getHeight() > 40; });
        std::vector<Sample> samples;

        if (fader != nullptr)
        {
            if (fader->onDragStart) fader->onDragStart();
            const double lo = fader->getMinimum(), hi = fader->getMaximum();

            for (int i = 0; i < 60; ++i)
            {
                const double v = lo + (hi - lo) * (0.4 + 0.3 * std::sin (i * 0.2));
                samples.push_back (measure ([&] { fader->setValue (v, juce::sendNotificationSync); }, 2));
            }

            if (fader->onDragEnd) fader->onDragEnd();
        }

        rep.check (fader != nullptr, "achei um fader na tela"_t);
        report ("arrastar um fader (um passo)"_t, samples, 8.0);
    }

    // 3. rolar o mixer para o lado: o viewport das faixas, 40 px por passo, ida e volta
    {
        auto* strips = findChild<juce::Viewport> (*mixer, [] (juce::Viewport& v)
                                                  { return v.getViewedComponent() != nullptr && v.getViewedComponent()->getWidth() > v.getWidth(); });
        std::vector<Sample> samples;

        if (strips != nullptr)
        {
            const int maxX = strips->getViewedComponent()->getWidth() - strips->getViewWidth();

            for (int i = 0; i < 60; ++i)
            {
                const int x = juce::jlimit (0, maxX, (i < 30 ? i : 60 - i) * 40);
                samples.push_back (measure ([&] { strips->setViewPosition (x, 0); }, 2));
            }

            for (float scale : { 1.0f, 1.5f })
            {
                perClass.clear();

                for (int i = 0; i < 10; ++i)
                {
                    before.clear();
                    snapshot (screen);
                    dirty.clear();
                    strips->setViewPosition ((i + 1) * 40, 0);
                    addMoved();
                    paintEach (screen, screen.getLocalBounds(), scale);
                }

                rep.lines.add ("  medida: rolar, 10 passos a " + juce::String (juce::roundToInt (scale * 100)) + "%, quem pinta: " + topClasses (6));
            }

            strips->setViewPosition (0, 0);
        }

        rep.check (strips != nullptr, "achei a rolagem das faixas (64 não cabem em 1920 px)"_t);
        report ("rolar o mixer para o lado (40 px)"_t, samples, 8.0);
    }

    // 4. trocar a trilha selecionada (o painel de efeitos da direita troca junto)
    {
        std::vector<Sample> samples;

        for (int i = 0; i < 30; ++i)
            samples.push_back (measure ([&] { screen.selectMixerTrack (tracks[(i * 7) % tracks.size()]); }, 5));

        report ("trocar a trilha selecionada"_t, samples, 50.0);
    }

    // 5. abrir e fechar o mixer (F9)
    {
        std::vector<Sample> closeS, openS;

        for (int i = 0; i < 10; ++i)
        {
            closeS.push_back (measure ([&] { app.run ("view.toggle", args ({ { "panel", "mixer" } })); }, 5));
            openS.push_back (measure ([&] { app.run ("view.toggle", args ({ { "panel", "mixer" } })); }, 5));
        }

        report ("fechar o mixer (F9)"_t, closeS, 50.0);
        report ("abrir o mixer (F9)"_t, openS, 50.0);
    }

    app.run ("transport.stop");
    pump (50);

    rep.lines.add ("  medida: acima da meta (8 ms por quadro, 50 ms por ação, a mediana a 150% ou o pior a 100%): "_t
                   + (over.isEmpty() ? juce::String ("nenhuma") : over.joinIntoString (", ")));
    rep.flush();
    app.run ("project.new");
}

} // namespace whynot::selftest
