// Autoteste da fluidez do mixer e das janelas de efeito (23/12, pedido do Paulo: "o bagulho não pode ficar todo travado").
// - O Demo 3.2 tocando com EQ e compressor em todas as trilhas, mais 40 trilhas vazias (muitas faixas), e 8 visuais de
//   efeito abertos ao mesmo tempo (EQ com espectro, compressor, medidor): quanto custa um quadro (mixer + visuais + o que
//   eles pedem para repintar). Meta: 8 ms ou menos (um quadro de 60 Hz tem 16,7 ms; sobra para o resto).
// - Parado (sem áudio novo), nenhum visual pede para redesenhar: CPU parado não gasta com a tela.
// - Os medidores andam no relógio, não no número de quadros: o mesmo segundo a 30 e a 144 Hz dá o mesmo desenho
//   (o visual passou do Timer de 30 Hz para o quadro da tela, que pode ser 60, 120 ou 144 Hz).
// - Abrir e fechar a janela de um efeito, e pintar o mixer inteiro (o que rolar o mixer repinta).
// Os números entram no relatório (antes e depois ficam na PR).

#include "SelfTestKit.h"
#include "../../engine/Projector.h"
#include "../../engine/WhynotFx.h"
#include "../../ui/MixerView.h"
#include "../../ui/Theme.h"
#include "../../ui/fx/FxEditor.h"
#include "../../ui/fx/FxVisuals.h"
#include "../../ui/fx/FxWidgets.h"
#include "../../ui/synth/SynthEditor.h"

#include <algorithm>
#include <vector>

namespace whynot::selftest
{

namespace
{
    double nowMs()   { return juce::Time::getMillisecondCounterHiRes(); }
    juce::String ms (double v)   { return juce::String (v, v < 10.0 ? 2 : 1) + " ms"; }
    void pump (int milliseconds)   { juce::MessageManager::getInstance()->runDispatchLoopUntil (milliseconds); }

    template <typename F>
    double medianMs (int n, F&& f)
    {
        std::vector<double> times;

        for (int i = 0; i < n; ++i)
        {
            const auto t0 = nowMs();
            f (i);
            times.push_back (nowMs() - t0);
        }

        std::sort (times.begin(), times.end());
        return times.empty() ? 0.0 : times[times.size() / 2];
    }

    double percentile (std::vector<double> v, double p)
    {
        if (v.empty())
            return 0.0;

        std::sort (v.begin(), v.end());
        return v[(size_t) juce::jlimit (0, (int) v.size() - 1, (int) std::ceil (p * (double) v.size()) - 1)];
    }

    /** O ReductionMeter depois de 12 dB e `seconds` de silêncio, lido a `hz` quadros por segundo: { mostrado, pico }. */
    std::pair<float, float> reductionAfter (double hz, double seconds)
    {
        ReductionMeter meter;
        meter.setSize (40, 200);
        meter.setReduction (12.0f, 1.0 / hz);

        for (int i = 0; i < (int) std::round (seconds * hz); ++i)
            meter.setReduction (0.0f, 1.0 / hz);

        return { meter.getShown(), meter.getPeakHold() };
    }
}

void runFluidMixerSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Fluidez: mixer e janelas de efeito (23/12)"_t);

    // Os medidores no relógio: 1 s e 2,5 s depois de 12 dB, a 30, 60 e 144 quadros por segundo
    {
        juce::String line;
        bool same = true;

        for (double seconds : { 1.0, 2.5 })
        {
            const auto at30 = reductionAfter (30.0, seconds);

            for (double hz : { 60.0, 144.0 })
            {
                const auto other = reductionAfter (hz, seconds);
                same = same && std::abs (other.second - at30.second) < 0.6f && std::abs (other.first - at30.first) < 0.01f;
                line << juce::String (seconds, 1) << " s a " << juce::String ((int) hz) << " Hz: pico " << juce::String (other.second, 1)
                     << " dB (a 30 Hz, " << juce::String (at30.second, 1) << "); ";
            }
        }

        rep.check (same, "medidor de redução: o mesmo tempo de pico e de queda em qualquer taxa de quadros ("_t + line.trimEnd() + ")");
    }

    // (25/12) Blocos da placa contra quadros da tela: o espectro não pode cair entre um bloco e outro (tremia), e cai
    // depois de um corte. Blocos de 1024 e 2048 a 48 kHz e de 4096 a 44,1 kHz (93 ms), a 60 e 144 quadros por segundo:
    // 2 s tocando, 1 s de corte, e a volta.
    {
        juce::String line;
        bool ok = true;

        for (auto [block, rate] : { std::pair { 1024, 48000.0 }, std::pair { 2048, 48000.0 }, std::pair { 4096, 44100.0 } })
            for (double hz : { 60.0, 144.0 })
            {
                AudioGap gap;
                const double blockDur = block / rate, frameDur = 1.0 / hz;
                long lastBlock = -1;
                int fallsPlaying = 0, framesToFall = -1, fallsAfterReturn = 0;

                for (int f = 1; f * frameDur < 4.0; ++f)
                {
                    const double t = f * frameDur;
                    const bool playing = t < 2.0 || t >= 3.0;
                    const long blockNow = playing ? (long) std::floor (t / blockDur) : lastBlock;
                    const bool fresh = blockNow != lastBlock;
                    lastBlock = blockNow;
                    const bool falls = gap.idle (fresh, frameDur);

                    if (t >= 0.2 && t < 2.0 && falls)
                        ++fallsPlaying;

                    if (t >= 2.0 && t < 3.0 && falls && framesToFall < 0)
                        framesToFall = juce::roundToInt ((t - 2.0) / frameDur);

                    if (t >= 3.0 + blockDur && falls)
                        ++fallsAfterReturn;
                }

                const double fallAfter = framesToFall * frameDur;
                ok = ok && fallsPlaying == 0 && framesToFall >= 0 && fallAfter <= 0.35 && fallsAfterReturn == 0;
                line << block << "@" << juce::String ((int) rate) << " a " << juce::String ((int) hz) << " Hz: " << fallsPlaying
                     << " quedas tocando, cai " << juce::roundToInt (fallAfter * 1000.0) << " ms depois do corte; ";
            }

        rep.check (ok, "espectro entre blocos da placa: parado só depois do corte, nunca entre um bloco e outro ("_t + line.trimEnd() + ")");
    }

    // (25/12) O histórico do loudness depois de um corte para silêncio digital: o momentâneo prende em -100 em 0,4 s,
    // o curto prazo ainda desce por 3 s. O histórico segue até o curto prazo assentar, para, e volta com o som.
    // O medidor atualiza a cada 100 ms de áudio, entregue em blocos de 4096 a 44,1 kHz (93 ms), a 60 quadros por segundo.
    {
        AudioGap gap { 0.25 };
        float lastMom = -100.0f, lastSt = -100.0f;
        double lastPush = -1.0, firstPushAfterReturn = -1.0;
        int pushesWhileSettled = 0;
        bool reachedSettle = false;   // o curto prazo assenta em 3 + 3 = 6 s (de áudio): o histórico precisa ter andado até lá
        double clock = 0.0;
        const double frameDur = 1.0 / 60.0, blockDur = 4096.0 / 44100.0;

        auto meterAt = [] (double audioTime)   // o que o medidor mostra com áudio processado até audioTime
        {
            const double hop = std::floor (audioTime * 10.0) / 10.0;   // atualiza a cada 100 ms
            const double sinceCut = hop - 3.0;

            if (hop < 3.0 || hop >= 8.0)
                return std::pair { -14.0f + 0.3f * (float) std::sin (hop * 7.0), -14.0f + 0.1f * (float) std::sin (hop * 3.0) };

            const float mom = sinceCut >= 0.4 ? -100.0f : -14.0f - 30.0f * (float) sinceCut;
            const float st = sinceCut >= 3.0 ? -100.0f : -14.0f - 12.0f * (float) sinceCut;
            return std::pair { mom, st };
        };

        for (int f = 1; f * frameDur < 10.0; ++f)
        {
            const double t = f * frameDur;
            const double processed = std::floor (t / blockDur) * blockDur;   // a placa entrega bloco a bloco
            const auto [mom, st] = meterAt (processed);
            const bool measured = mom != lastMom || st != lastSt;
            lastMom = mom;
            lastSt = st;
            const bool live = ! gap.idle (measured, frameDur);
            clock += frameDur;

            if (clock >= 0.1)
            {
                clock = juce::jmin (clock - 0.1, 0.1);

                if (live)
                {
                    lastPush = t;
                    reachedSettle |= t >= 5.9 && t < 6.6;

                    if (t >= 6.6 && t < 8.0)
                        ++pushesWhileSettled;

                    if (t >= 8.0 && firstPushAfterReturn < 0.0)
                        firstPushAfterReturn = t;
                }
            }
        }


        rep.check (reachedSettle && pushesWhileSettled == 0 && firstPushAfterReturn >= 8.0 && firstPushAfterReturn < 8.4,
                   "histórico do loudness depois de um corte: segue enquanto o curto prazo desce (até 6 s: "_t
                       + (reachedSettle ? "sim" : "não") + "), para com tudo assentado (" + juce::String (pushesWhileSettled)
                       + " pontos entre 6,6 e 8 s) e volta com o som (primeiro ponto em " + juce::String (firstPushAfterReturn, 2) + " s)");
        juce::ignoreUnused (lastPush);
    }

    // O projeto: o Demo 3.2 (tem som) com EQ e compressor em cada trilha, e 40 trilhas vazias
    const bool demo = ctx.demoProject.existsAsFile() && app.run ("project.open", args ({ { "path", ctx.demoProject.getFullPathName() } })).ok;

    if (! demo)
        app.run ("project.new");

    juce::StringArray soundTracks;

    for (auto& m : model.get().mixer)
        if (! m.isMaster())
            soundTracks.add (m.id);

    juce::Array<std::pair<juce::String, juce::String>> eqs, comps;

    for (auto& id : soundTracks)
    {
        const auto eq = app.run ("mixer.addInsert", args ({ { "track", id }, { "type", "eq" } }));
        const auto comp = app.run ("mixer.addInsert", args ({ { "track", id }, { "type", "comp" } }));

        if (eq.ok)
            eqs.add ({ id, eq.value["insert"].toString() });

        if (comp.ok)
            comps.add ({ id, comp.value["insert"].toString() });
    }

    for (int i = 0; i < 40; ++i)
        app.run ("mixer.addTrack", args ({ { "name", "Vazia " + juce::String (i + 1) } }));

    const auto masterMeter = app.run ("mixer.addInsert", args ({ { "track", masterTrackId }, { "type", "meter" } }));
    const int tracks = (int) model.get().mixer.size();
    rep.check (tracks >= 41 && ! eqs.isEmpty(), juce::String (tracks) + " trilhas no mixer, " + juce::String (eqs.size()) + " com EQ e compressor"
                                                     + (demo ? " (Demo 3.2 tocando)" : " (sem o Demo 3.2: projeto novo, sem som)"));

    // As telas, fora da área de trabalho (não rouba o foco de ninguém)
    theme::LookAndFeel laf;
    juce::Component host;
    host.setLookAndFeel (&laf);
    host.setSize (1920, 1080);

    MixerView mixerView (app);
    host.addAndMakeVisible (mixerView);
    mixerView.setBounds (0, 0, 1920, 560);
    mixerView.refresh (model.get());

    // 8 visuais de efeito abertos: os EQs das trilhas com som, um compressor e o medidor do master
    juce::OwnedArray<FxVisual> visuals;
    juce::StringArray visualTypes;              // o efeito de cada visual, para dizer qual pinta mais caro
    std::vector<double> worstPaint;
    std::vector<juce::Image> surfaces;          // uma superfície por visual, como a da janela (criada uma vez)

    auto open = [&] (const juce::String& track, const juce::String& insert)
    {
        auto* fx = app.getProjector().fxFor (track, insert);
        const auto* m = model.get().findMixer (track);
        const auto* ins = m != nullptr ? m->findInsert (insert) : nullptr;

        if (fx == nullptr || ins == nullptr || visuals.size() >= 8)
            return;

        if (auto v = FxVisual::create (*fx))
        {
            std::vector<float> values;

            for (auto& prm : fx->getInfo().params)
            {
                const auto it = ins->params.find (juce::String (prm.id));
                values.push_back (it != ins->params.end() ? it->second : prm.def);
            }

            v->setValues (values);
            host.addAndMakeVisible (*v);
            const int i = visuals.size();
            v->setBounds ((i % 4) * 480, 560 + (i / 4) * 260, 480, juce::jlimit (40, 260, FxVisual::heightFor (fx->getFxType())));
            visuals.add (v.release());
            visualTypes.add (fx->getFxType());
            worstPaint.push_back (0.0);
            surfaces.emplace_back (juce::Image::ARGB, visuals.getLast()->getWidth(), visuals.getLast()->getHeight(), true, juce::NativeImageType());
        }
    };

    for (int i = 0; i < eqs.size() && visuals.size() < 6; ++i)
        open (eqs[i].first, eqs[i].second);

    if (! comps.isEmpty())
        open (comps[0].first, comps[0].second);

    if (masterMeter.ok)
        open (masterTrackId, masterMeter.value["insert"].toString());

    // Um quadro: o mixer anda, cada visual lê os medidores, e os que pediram redesenho são pintados (só a área pedida;
    // os filhos que se repintam sozinhos, como o osciloscópio, não entram nesta conta)
    auto frame = [&] (double dt)
    {
        mixerView.tick();
        int painted = 0;

        for (auto* v : visuals)
        {
            const int before = v->getRedraws();
            v->tick (dt);

            if (v->getRedraws() != before)
            {
                const auto p0 = nowMs();
                // (25/12) numa superfície reaproveitada, como a janela: uma imagem nativa (Direct2D) nova a cada pintura
                // custa ~340 ms fixos neste PC (até de 8x8 px) e ~10 ms no CI, e media isso, não o desenho
                {
                    juce::Graphics g (surfaces[(size_t) visuals.indexOf (v)]);   // o fim do Graphics descarrega o desenho: conta
                    g.reduceClipRegion (v->getRedrawArea());
                    v->paintEntireComponent (g, true);
                }

                auto& worst = worstPaint[(size_t) visuals.indexOf (v)];
                worst = juce::jmax (worst, nowMs() - p0);
                ++painted;
            }
        }

        return painted;
    };

    (void) mixerView.createComponentSnapshot (mixerView.getLocalBounds(), true, 1.0f);   // aquece os caches de fonte

    // Tocando: 3 s de quadros de 60 Hz (o tempo do pump não conta, só o trabalho do quadro)
    app.run ("transport.play");
    std::vector<double> playing;
    int paintedPlaying = 0;
    pump (300);

    for (int i = 0; i < 180; ++i)
    {
        pump (16);
        const auto t0 = nowMs();
        paintedPlaying += frame (1.0 / 60.0);
        playing.push_back (nowMs() - t0);
    }

    app.run ("transport.stop");
    const double p95 = percentile (playing, 0.95);
    rep.check (p95 <= 8.0, "tocando, "_t + juce::String (visuals.size()) + " visuais abertos e " + juce::String (tracks) + " trilhas: um quadro custa "
                               + ms (percentile (playing, 0.5)) + " (mediana), " + ms (p95) + " (95%), " + ms (percentile (playing, 1.0))
                               + " (o pior); " + juce::String (paintedPlaying) + " pinturas de visual em 180 quadros. Meta: 8 ms. Pintura mais cara: "
                               + [&] { juce::StringArray s; for (int i = 0; i < visualTypes.size(); ++i) s.add (visualTypes[i] + " " + ms (worstPaint[(size_t) i])); return s.joinIntoString (", "); }());

    // Parado: depois de 3 s para o espectro e os medidores caírem, 2 s de quadros não pedem nenhum redesenho
    pump (100);

    for (int i = 0; i < 180; ++i)
        frame (1.0 / 60.0);

    std::vector<double> idle;
    int redrawsIdle = 0;

    for (int i = 0; i < 120; ++i)
    {
        const auto t0 = nowMs();
        redrawsIdle += frame (1.0 / 60.0);
        idle.push_back (nowMs() - t0);
    }

    rep.check (redrawsIdle == 0, "parado: "_t + juce::String (redrawsIdle) + " redesenhos de visual em 2 s (devia ser 0); um quadro custa "
                                     + ms (percentile (idle, 0.5)));

    // Pintar o mixer inteiro (o que rolar repinta) e uma faixa só
    const double tFull = medianMs (5, [&] (int) { (void) mixerView.createComponentSnapshot (mixerView.getLocalBounds(), true, 1.0f); });
    const double tStrip = medianMs (9, [&] (int) { (void) mixerView.createComponentSnapshot ({ 0, 0, 96, mixerView.getHeight() }, true, 1.0f); });
    rep.check (true, "mixer 1920x560 com "_t + juce::String (tracks) + " trilhas: pintar inteiro " + ms (tFull) + ", uma faixa " + ms (tStrip));

    // Abrir, pintar e fechar a janela de um efeito (EQ e medidor)
    auto openClose = [&] (const juce::String& track, const juce::String& insert)
    {
        auto* fx = app.getProjector().fxFor (track, insert);

        if (fx == nullptr)
            return -1.0;

        return medianMs (7, [&] (int)
        {
            FxEditor editor (app, *fx);
            (void) editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
        });
    };

    const double tEq = eqs.isEmpty() ? -1.0 : openClose (eqs[0].first, eqs[0].second);
    const double tMeter = masterMeter.ok ? openClose (masterTrackId, masterMeter.value["insert"].toString()) : -1.0;
    rep.check (tEq >= 0.0, "abrir, pintar e fechar a janela de um efeito: EQ "_t + ms (tEq) + ", medidor " + ms (tMeter));

    // (25/12) De onde vem o custo de uma captura: o desenho, ou a imagem nativa (Direct2D no Windows) criada a cada vez?
    // Uma captura de 8x8 mostra o custo fixo; a imagem reaproveitada mostra só o desenho.
    if (auto* v = visuals.isEmpty() ? nullptr : visuals.getLast())
    {
        const auto area = v->getLocalBounds();
        const double tNative = medianMs (9, [&] (int) { (void) v->createComponentSnapshot (area, true, 1.0f); });
        const double tSoft = medianMs (9, [&] (int) { (void) v->createComponentSnapshot (area, true, 1.0f, juce::SoftwareImageType()); });
        const double tTiny = medianMs (9, [&] (int) { (void) v->createComponentSnapshot ({ 0, 0, 8, 8 }, true, 1.0f); });
        juce::Image nativeImage (juce::Image::ARGB, area.getWidth(), area.getHeight(), true, juce::NativeImageType());
        juce::Image softImage (juce::Image::ARGB, area.getWidth(), area.getHeight(), true, juce::SoftwareImageType());
        const double tNativeReused = medianMs (9, [&] (int) { juce::Graphics g (nativeImage); v->paintEntireComponent (g, true); });
        const double tSoftReused = medianMs (9, [&] (int) { juce::Graphics g (softImage); v->paintEntireComponent (g, true); });
        rep.check (true, "uma captura do visual "_t + visualTypes[visuals.size() - 1] + " (" + juce::String (area.getWidth()) + "x"
                             + juce::String (area.getHeight()) + "): nativa " + ms (tNative) + ", software " + ms (tSoft) + ", nativa 8x8 "
                             + ms (tTiny) + "; desenho numa imagem reaproveitada: nativa " + ms (tNativeReused) + ", software " + ms (tSoftReused)
                             + "; escala do monitor " + juce::String (juce::Desktop::getInstance().getGlobalScaleFactor(), 2));
    }

    // Um passo do fader com a janela do EQ aberta (o comando, a janela que escuta o projeto e o mixer atualizado), e um
    // passo no rack (não é do mixer: a janela não tem nada a refazer)
    if (auto* fx = eqs.isEmpty() ? nullptr : app.getProjector().fxFor (eqs[0].first, eqs[0].second))
    {
        FxEditor editor (app, *fx);
        host.addAndMakeVisible (editor);
        const auto track = eqs[0].first;
        const double tFader = medianMs (15, [&] (int i)
        {
            app.run ("mixer.setVolume", args ({ { "track", track }, { "db", -6.0 - 0.1 * i } }));
            mixerView.refresh (model.get());
        });

        const auto* ch = model.get().channels.empty() ? nullptr : &model.get().channels.front();
        const juce::String channel = ch != nullptr ? ch->id : juce::String();
        const double tStep = channel.isEmpty() ? -1.0 : medianMs (15, [&] (int i)
        {
            app.run ("steps.set", args ({ { "channel", channel }, { "index", i % 16 }, { "on", i % 2 == 0 } }));
        });

        rep.check (true, "com a janela do EQ aberta: um passo do fader (comando + mixer) "_t + ms (tFader) + ", um passo no rack " + ms (tStep));
        host.removeChildComponent (&editor);
    }

    // (25/12, M8) o osciloscópio e o vetorscópio do Medidor: parada, a placa escreve zeros sem parar; silêncio depois
    // de silêncio, ou o mesmo sinal, não repinta. Os 2048 pontos ficam numa imagem: repintar sem sinal novo é barato
    {
        ScopeView scope;
        scope.setSize (380, 160);
        std::vector<float> zero ((size_t) ScopeView::length, 0.0f), sine ((size_t) ScopeView::length), other ((size_t) ScopeView::length);

        for (int i = 0; i < ScopeView::length; ++i)
        {
            sine[(size_t) i] = 0.5f * std::sin (0.05f * (float) i);
            other[(size_t) i] = 0.4f * std::sin (0.07f * (float) i);
        }

        const bool firstSilence = scope.setSignal (zero.data(), zero.data());
        const bool firstSine = scope.setSignal (sine.data(), sine.data());
        const bool sameSine = scope.setSignal (sine.data(), sine.data());
        const bool newSine = scope.setSignal (other.data(), sine.data());
        const bool toSilence = scope.setSignal (zero.data(), zero.data());
        const bool silenceAgain = scope.setSignal (zero.data(), zero.data());
        rep.check (! firstSilence && firstSine && ! sameSine && newSine && toSilence && ! silenceAgain,
                   "o scope repinta só com sinal novo: silêncio no começo "_t + (firstSilence ? "repinta" : "não") + ", seno "
                       + (firstSine ? "sim" : "não") + ", o mesmo seno " + (sameSine ? "repinta" : "não") + ", outro sinal "
                       + (newSine ? "sim" : "não") + ", volta ao silêncio " + (toSilence ? "sim" : "não") + ", silêncio de novo "
                       + (silenceAgain ? "repinta" : "não"));

        scope.setSignal (sine.data(), other.data());
        const double tFresh = medianMs (1, [&] (int) { (void) scope.createComponentSnapshot (scope.getLocalBounds(), true, 1.0f, juce::SoftwareImageType()); });
        const double tCached = medianMs (9, [&] (int) { (void) scope.createComponentSnapshot (scope.getLocalBounds(), true, 1.0f, juce::SoftwareImageType()); });
        rep.check (true, "pintar o scope (software): com sinal novo "_t + ms (tFresh) + ", sem sinal novo " + ms (tCached));

        // (25/12, revisão da #258) nítido em 150%: a imagem dos pontos fica na escala física da tela, não na lógica
        const auto box = scope.dotsSize();
        (void) scope.createComponentSnapshot (scope.getLocalBounds(), true, 1.5f, juce::SoftwareImageType());
        const auto box150 = scope.dotsSize();
        rep.check (box150.x >= juce::roundToInt (box.x * 1.5f) - 1 && box150.x <= juce::roundToInt (box.x * 1.5f) + 1,
                   "vetorscópio a 150%: a imagem dos pontos tem "_t + juce::String (box150.x) + "x" + juce::String (box150.y)
                       + " pixels (a 100%, " + juce::String (box.x) + "x" + juce::String (box.y) + "): nítida, sem esticar");

        // trocar o tema sem sinal novo (efeito em bypass) refaz os pontos na cor nova
        const auto oldSignal = theme::colour::signal;
        theme::colour::signal = juce::Colour (0xff00ff00);
        const auto themed = scope.createComponentSnapshot (scope.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
        theme::colour::signal = oldSignal;
        (void) scope.createComponentSnapshot (scope.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
        int green = 0;

        for (int y = 0; y < themed.getHeight(); ++y)
            for (int x = themed.getWidth() - themed.getHeight(); x < themed.getWidth(); ++x)
                if (const auto p = themed.getPixelAt (x, y); (int) p.getGreen() > (int) p.getRed() + 60)
                    ++green;

        rep.check (green > 40, "vetorscópio: trocar a cor do tema sem sinal novo refaz os pontos na cor nova ("_t + juce::String (green)
                                   + " pixels na cor nova)");
    }

    // (25/12, revisão da #258) o afinador do Medidor depois do stop: o YIN lê as últimas 8192 amostras e o scope só as
    // últimas 2048. Tom e depois zeros (corte), a 44,1 e a 96 kHz: a nota precisa sumir. E um sinal que se repete
    // exatamente a cada bloco (o scope não vê nada novo) continua mostrando a nota certa.
    {
        auto run = [] (double sr, double freq, double toneEnd, double total)
        {
            TunerView tuner;
            ScopeView scope;
            TunerGate gate;
            constexpr int block = 2048;
            const int window = dsp::SpectrumTap::size;
            auto sample = [&] (long i) { return i >= 0 && i < (long) (toneEnd * sr) ? 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * freq * (double) i / sr) : 0.0f; };
            std::vector<float> last ((size_t) ScopeView::length), win ((size_t) window);

            for (long pos = block; pos < (long) (total * sr); pos += block)   // a cada bloco entregue pela placa
            {
                gate.clock += block / sr;

                for (int i = 0; i < ScopeView::length; ++i)
                    last[(size_t) i] = sample (pos - ScopeView::length + i);

                if (gate.due (scope.setSignal (last.data(), last.data())))
                {
                    for (int i = 0; i < window; ++i)
                        win[(size_t) i] = sample (pos - window + i);

                    tuner.setSignal (win.data(), window, sr);
                }
            }

            return std::pair { tuner.hasNote(), tuner.noteKey() };
        };

        const auto cut44 = run (44100.0, 220.0, 2.0, 4.0), cut96 = run (96000.0, 220.0, 2.0, 4.0);
        const auto periodic = run (48000.0, 48000.0 * 19.0 / 2048.0, 10.0, 2.0);   // 19 ciclos em cada bloco de 2048: blocos iguais
        rep.check (! cut44.first && ! cut96.first && periodic.first && periodic.second == 69,
                   "afinador depois do stop: a nota some a 44,1 kHz ("_t + (cut44.first ? "não" : "sim") + ") e a 96 kHz ("
                       + (cut96.first ? "não" : "sim") + "); um sinal igual a cada bloco mostra a nota "
                       + (periodic.first ? juce::String (periodic.second) : juce::String ("nenhuma")) + " (devia ser 69, lá 4)");
    }

    // (24/12, M6) girar um knob do synth: cada passo é um comando que muda o projeto. A página do editor não pode ser
    // montada de novo a cada passo (só quando os controles mudam), e o passo cabe num quadro
    {
        const auto added = app.run ("channel.addSynth");
        const auto synthCh = added.value["channel"].toString();

        if (auto* plugin = app.getProjector().synthFor (synthCh))
        {
            SynthEditor editor (app, *plugin);
            editor.setSize (SynthEditor::editorWidth, SynthEditor::editorHeight);
            host.addAndMakeVisible (editor);
            editor.showPage (1);   // filtro e envelopes: o gráfico do filtro acompanha o corte
            const int layoutsBefore = editor.getLayouts();

            const double tKnob = medianMs (30, [&] (int i)
            {
                app.run ("synth.setParam", args ({ { "channel", synthCh }, { "param", "flt.cutoff" }, { "value", 300.0 + 40.0 * i } }));
            });

            const int extra = editor.getLayouts() - layoutsBefore;
            rep.check (extra == 0, "girar o corte do synth (30 passos) não remonta a página do editor: "_t + juce::String (extra)
                                       + " montagens a mais (meta 0); um passo " + ms (tKnob));
            rep.check (tKnob <= 8.0, "um passo do knob do synth com o editor aberto cabe num quadro: "_t + ms (tKnob) + " (meta 8 ms)");
            host.removeChildComponent (&editor);
        }
        else
        {
            rep.check (false, "o synth do canal novo não abriu"_t);
        }
    }

    visuals.clear();
    host.removeChildComponent (&mixerView);
    host.setLookAndFeel (nullptr);
    app.run ("project.new");
}

} // namespace whynot::selftest
