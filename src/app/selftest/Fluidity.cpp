// Autoteste da fluidez (pedido do usuário de 21/10 à noite: "animações fluidas, sem travamentos" e "fluido
// para quem faz o beat em 1 minuto"). Monta um projeto grande por comandos e mede, sem janela:
// - o paint das quatro telas numa área de 1920x1080 (inteiro e só a coluna da agulha), com createComponentSnapshot;
// - a latência dos comandos comuns (com o desfazer e a remontagem do motor) e se eles refazem o grafo do Tracktion;
// - o toJson, abrir e salvar;
// - o congelar: editar um canal que não sai pela trilha congelada não renderiza ela de novo.
// Os números vão para o relatório e para docs/desempenho-ui.md. Dono: frente Fluidez.

#include "SelfTestKit.h"
#include "TimingKit.h"
#include "CpuClock.h"
#include "../../ui/NoteTuneEditor.h"
#include "../../engine/PreviewPlayer.h"
#include "../../engine/Mp3Encoder.h"
#include "../../model/WnlFormat.h"
#include "../../synth/SynthParams.h"
#include "../../dsp/FxCatalog.h"
#include "../../ui/ChannelRack.h"
#include "../../ui/SampleBrowser.h"
#include "../../engine/SoundInfo.h"
#include "../../library/ProjectsView.h"
#include "../../ui/MixerView.h"
#include "../../ui/AutomationLanes.h"
#include "../../ui/PianoRoll.h"
#include "../../ui/Playlist.h"
#include "../../ui/Fluid.h"
#include "../../ui/Theme.h"
#include "../../ui/MainComponent.h"
#include "../../ui/StatusBar.h"
#include "../../ui/SamplerPanel.h"
#include "../../ui/synth/SynthEditor.h"
#include "../../ui/fx/InsertPanel.h"
#include "../../ui/TimeGrid.h"
#include "../../engine/BeatKey.h"

#include <algorithm>
#include <functional>
#include <typeinfo>
#include <cstring>
#include <atomic>
#include <thread>
#include <vector>


namespace whynot::selftest
{

namespace
{
    double nowMs()   { return juce::Time::getMillisecondCounterHiRes(); }

    /** Mediana de n execuções de f (i = número da execução), em ms: um tranco do sistema não estraga a conta. */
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

    /** Como a de cima, mas só f conta: antes e depois preparam e desfazem cada execução, fora da conta. */
    template <typename B, typename F, typename A>
    double medianMs (int n, B&& before, F&& f, A&& after)
    {
        std::vector<double> times;

        for (int i = 0; i < n; ++i)
        {
            before (i);
            const auto t0 = nowMs();
            f (i);
            times.push_back (nowMs() - t0);
            after (i);
        }

        std::sort (times.begin(), times.end());
        return times[times.size() / 2];
    }

    juce::String ms (double v)   { return juce::String (v, v < 10.0 ? 2 : 1) + " ms"; }

    void pump (int milliseconds)   { juce::MessageManager::getInstance()->runDispatchLoopUntil (milliseconds); }

    /** O Edit do Tracktion marca "refazer o grafo de reprodução" (restartPlayback) ligando o próprio Timer por
        1 ms. Ele herda do juce::Timer em privado; o cast no estilo C chega na base mesmo assim, só para olhar. */
    struct RestartProbe
    {
        explicit RestartProbe (te::Edit& e) : timer ((juce::Timer&) e) {}

        void settle()
        {
            for (int i = 0; i < 20 && timer.isTimerRunning(); ++i)
                pump (5);
        }

        bool pending() const   { return timer.isTimerRunning(); }

        juce::Timer& timer;
    };

    bool writeTone (const juce::File& f, double hz, double seconds, double rate)
    {
        const int n = (int) (seconds * rate), ramp = (int) (0.01 * rate);
        juce::AudioBuffer<float> b (2, n);

        for (int i = 0; i < n; ++i)
        {
            const double env = juce::jmin (1.0, juce::jmin (i, n - 1 - i) / (double) ramp);
            const auto v = (float) (0.3 * env * std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }

        f.getParentDirectory().createDirectory();
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (f.createOutputStream().release());

        if (stream == nullptr)
            return false;

        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (16));
        return w != nullptr && w->writeFromAudioSampleBuffer (b, 0, n);
    }

    bool savePng (juce::Component& c, const juce::File& file)
    {
        const auto image = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
        file.deleteFile();

        if (juce::FileOutputStream out (file); out.openedOk())
        {
            juce::PNGImageFormat png;
            return png.writeImageToStream (image, out) && image.getWidth() > 0;
        }

        return false;
    }

    /** 28 canais, 4 padrões com passos e notas, 150 blocos de padrão e 12 clipes de áudio na playlist,
        6 trilhas com 2 ou 3 efeitos. Tudo num gesto, para montar rápido (um passo de desfazer). */
    bool buildBigProject (SelfTestContext& ctx, const juce::File& toneFile)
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

        CommandRegistry::ScopedGesture gesture (app.getCommands(), "Montar o projeto grande");

        for (int i = (int) model.get().channels.size(); i < 28; ++i)
            app.run ("channel.addSampler", args ({ { "path", kit[i % kit.size()].getFullPathName() }, { "name", "Som " + juce::String (i + 1) },
                                                   { "rootKey", 60 }, { "detectRoot", false } }));

        static const char* const grids[] = { "x...x...x...x...", "....x.......x...", "x.x.x.x.x.x.x.x.", "..x...x...x...x.",
                                             "x..x..x...x..x..", "x.......x.......", ".x.x.x.x.x.x.x.x", "3...x...2...x..." };

        const auto firstPattern = model.get().currentPattern;
        juce::StringArray patterns { firstPattern };

        for (const auto& name : { "Verso"_t, "Refrão"_t, "Ponte"_t })
        {
            const auto added = app.run ("pattern.add", args ({ { "name", name } }));
            patterns.add (added.value["pattern"].toString());
        }

        for (int pi = 0; pi < patterns.size(); ++pi)
        {
            app.run ("pattern.select", args ({ { "pattern", patterns[pi] } }));
            const auto channels = model.get().channels;   // cópia: os comandos mexem no modelo

            for (size_t ci = 0; ci < channels.size(); ++ci)
            {
                if ((ci + (size_t) pi) % 3 == 2)
                    continue;   // nem todo canal toca em todo padrão

                setGrid (app, channels[ci].id, grids[(ci + (size_t) pi) % std::size (grids)], 90 + (int) (ci % 30));
            }

            // notas em 4 canais melódicos (o 808, o Bell e dois "Som")
            for (size_t ci : { (size_t) 4, (size_t) 5, (size_t) 10, (size_t) 17 })
            {
                if (ci >= channels.size())
                    continue;

                juce::Array<juce::var> notes;

                for (int n = 0; n < 24; ++n)
                    notes.add (noteVar (n * 0.5 + 0.25 * (n % 2), 0.5, 36 + (n * 5 + pi * 3 + (int) ci) % 36, n % 7 == 3));

                addNotes (app, channels[ci].id, notes);
            }
        }

        app.run ("pattern.select", args ({ { "pattern", firstPattern } }));

        // 150 blocos de padrão nas raias 1 a 10 (15 compassos cada) e 12 clipes de áudio nas raias 11 e 12
        for (int track = 1; track <= 10; ++track)
            for (int bar = 0; bar < 15; ++bar)
                app.run ("playlist.addItem", args ({ { "kind", "pattern" }, { "ref", patterns[(track + bar) % patterns.size()] },
                                                     { "track", track }, { "start", bar * ticksPerBar4 } }));

        for (int k = 0; k < 12; ++k)
            app.run ("playlist.addItem", args ({ { "kind", "audio" }, { "path", toneFile.getFullPathName() },
                                                 { "track", 11 + k % 2 }, { "start", (k / 2) * 2 * ticksPerBar4 + (k % 2) * ticksPerBar4 } }));

        // 6 trilhas com efeitos
        const char* const chains[][3] = { { "eq", "comp", "sat" }, { "eq", "comp", nullptr }, { "filter", "delay", nullptr },
                                          { "eq", "reverb", nullptr }, { "comp", "sat", "limiter" }, { "eq", "stereo", "reverb" } };
        int fxTrack = 0;

        for (auto& m : model.get().mixer)
        {
            if (m.isMaster() || fxTrack >= 6)
                continue;

            const auto id = m.id;

            for (auto* type : chains[fxTrack])
                if (type != nullptr)
                    app.run ("mixer.addInsert", args ({ { "track", id }, { "type", type } }));

            ++fxTrack;
        }

        return true;
    }
    //==========================================================================
    // toJson igual ao de antes: um projeto com tudo o que o .wnl tem, e os casos chatos do texto

    Project trickyProject()
    {
        Project p;
        p.name = "Beat \"aspas\" \\ barra\nlinha\ttab \x01 ctrl ação ñ 漢字 😀"_t;
        p.bpm = 93.33333333;
        p.timeSigNum = 7;
        p.timeSigDen = 8;
        p.keyRoot = 9;
        p.scale = "dorian";
        p.metronome = true;
        p.loop = false;
        p.songMode = true;
        p.punchOn = true;
        p.punchIn = 960;
        p.punchOut = 123457;

        auto channel = [&] (const char* id, const char* kind)
        {
            Channel c;
            c.id = id;
            c.name = juce::String ("Canal ") + id;
            c.kind = kind;
            p.channels.push_back (c);
            return &p.channels.back();
        };

        auto* a = channel ("ch_a", "sampler");
        a->samplePath = "samples/Kick \"duro\".wav";
        a->originalPath = "C:/Users/Fulano/Música/Kick.wav"_t;
        a->rootKey = 36;
        a->oneShot = false;
        a->cutItself = true;
        a->mono = true;
        a->glideMs = 0.0f;
        a->rootCents = -12.34f;
        a->tune = 0.005f;
        a->attackMs = 1.0e-6f;
        a->decayMs = 1.0e7f;
        a->sustain = 0.33333f;
        a->pitchDrop = -24.0f;
        a->pitchDropMs = 2.5f;
        a->start = 0.12345f;
        a->chokeGroup = 3;
        a->swing = 66.66f;
        a->mute = true;
        a->output = "mx_bus";
        a->armed = true;
        // Fatiar e 808 (integração de teste, 22/10): release, laço e fatias
        a->releaseMs = 123.45f;
        a->loop = true;
        a->loopStart = 0.1234567f;
        a->loopEnd = 0.987654f;
        a->loopXfadeMs = 12.34f;
        a->slices = { 0.0f, 0.25f, 0.5000001f };
        a->sliceKey = 48;
        a->sliceBpm = 92.3456f;

        auto* s = channel ("ch_s", "synth");
        s->synthPreset = "Pad \"frio\"";
        int k = 0;

        for (auto& prm : synth::allParams())
            if (++k % 3 != 0)
                s->synthParams[prm.id] = (float) (k * 0.123456) - 3.0f;

        s->synthParams["param_que_nao_existe"] = 1.5f;   // o toJson só escreve os do synth, na ordem dele

        auto* piano = channel ("ch_p", "sampler");
        piano->instrument = "piano";
        piano->instrumentPreset = "lofi";

        auto* plug = channel ("ch_v", "plugin");
        plug->plugin.name = "Synth \"X\"";
        plug->plugin.manufacturer = "Fabricante/ç"_t;
        plug->plugin.file = "C:\\Program Files\\Common Files\\VST3\\X.vst3";
        plug->plugin.uid = "ABCDEF12";
        plug->plugin.instrument = true;
        plug->plugin.state = "VC2!+/=AAAA";

        auto* audio = channel ("ch_au", "audio");
        audio->samplePath = "C:/voz.wav";

        channel ("", "sampler");   // id vazio: arquivo estranho, mas o texto tem de sair igual

        Pattern pat;
        pat.id = "pt_1";
        pat.name = "Padrão ☆"_t;
        pat.lengthSteps = 32;
        pat.steps["ch_a"] = std::vector<Step> (32);
        pat.steps["ch_a"][0] = { true, 127, 1 };
        pat.steps["ch_a"][5] = { true, 1, 8 };
        pat.steps["ch_a"][31] = { true, 64, 3 };
        pat.steps["ch_s"] = std::vector<Step> (32);   // raia sem passo ligado nem nota: não sai
        pat.notes["ch_s"] = { { 1, 0, 240, 60, 100, false }, { 2, 960, 1, 127, 1, true },
                              { 3, 1920, 480, 64, 90, false, true } };   // nota muda (bloco 1, 22/10)
        pat.notes["ch_p"] = {};
        pat.notes["ch_que_nao_existe"] = { { 1, 0, 240, 60, 100, false } };
        p.patterns.push_back (pat);

        Pattern empty;
        empty.id = "pt_2";
        empty.name = "";
        empty.lengthSteps = 1;
        p.patterns.push_back (empty);   // "lanes": {} vazio
        p.currentPattern = "pt_1";

        p.playlistTracks = { { "pl_1", "Raia \"1\"" }, { "pl_2", "" } };

        PlaylistItem i1;
        i1.id = "it_1"; i1.ref = "pt_1"; i1.track = "pl_1"; i1.start = 0; i1.length = 7680;
        i1.patternOffset = 240; i1.muted = true;
        PlaylistItem i2;
        i2.id = "it_2"; i2.kind = "audio"; i2.ref = "ch_au"; i2.track = "pl_2"; i2.start = 3840; i2.length = 12345;
        i2.offsetSeconds = 1.2345678; i2.stretch = 1.5; i2.tape = true;
        PlaylistItem i3;
        i3.id = "it_3"; i3.kind = "audio"; i3.ref = "ch_au"; i3.track = "pl_2"; i3.start = 0; i3.length = 240;
        i3.offsetSeconds = 1.0e-7; i3.stretch = 0.25;
        // gravar voz (integração de teste, 22/10): takes, ganho e fades do bloco, a raia que grava e a escuta
        i2.takeGroup = "tg_1"; i2.take = 2; i2.gainDb = -3.25f; i2.fadeIn = 0.0123456789; i2.fadeOut = 1.5;
        i3.takeGroup = "tg_1"; i3.take = 1; i3.gainDb = 24.0f; i3.fadeOut = 1.0e-7;
        p.playlistTracks[1].recordTrack = "mx_bus";
        p.playlistItems = { i1, i2, i3 };
        p.markers = { { "mk_a", 0, "Intro \"aspas\"" }, { "mk_b", 7680, "Refrão"_t } };   // marcadores (bloco 1, 22/10)

        AutomationLane lane;
        lane.id = "au_1";
        lane.target = { "insert", "mx_bus", "", "fx_1", "cutoff" };
        lane.points = { { 0, 0.0f }, { 960, 0.33333f }, { 1920, 1.0f } };
        AutomationLane lane2;
        lane2.id = "au_2";
        lane2.target = { "channel", "", "ch_v", "", "3" };
        p.automation = { lane, lane2 };

        MixerTrack bus;
        bus.id = "mx_bus";
        bus.name = "Bus \"vocal\"";
        bus.colour = "#FF00AA";
        bus.volumeDb = -100.0f;
        bus.pan = -0.33333f;
        bus.mute = true;
        bus.solo = true;
        bus.autoFor = "ch_a";
        bus.role = "vocal";
        bus.armed = true;
        bus.frozen = true;
        bus.monitor = "on";

        Insert fx;
        fx.id = "fx_1";
        fx.type = "filter";
        fx.bypass = true;
        fx.preset = "Abafado";
        fx.sidechain = "mx_master";

        if (auto* info = dsp::findEffect ("filter"))
            for (auto& prm : info->params)
                fx.params[prm.id] = prm.def + 0.1f;

        fx.params["zzz_desconhecido"] = 2.0f;
        fx.params["aaa_desconhecido"] = -2.0f;

        Insert vst;
        vst.id = "fx_2";
        vst.kind = "vst3";
        vst.type = "EQ externo";
        vst.plugin.name = "EQ";
        vst.plugin.state = "abc";
        vst.params["0"] = 0.5f;

        Insert unknown;
        unknown.id = "fx_3";
        unknown.type = "tipo_que_nao_existe";
        unknown.params["b"] = 1.0f;
        unknown.params["a"] = 0.0f;

        bus.inserts = { fx, vst, unknown };
        bus.sends = { { "mx_master", -6.02f }, { "mx_x", 0.0f, true } };   // o segundo pré-fader (revisão do mixer, 22/10)
        p.mixer.push_back (bus);

        MixerTrack master;
        master.id = masterTrackId;
        master.name = "Master";
        master.volumeDb = 1.0e-6f;
        p.mixer.push_back (master);

        return p;
    }

    /** Compara o toJson novo com o de antes e diz onde o texto começa a diferir. */
    bool sameJson (const Project& p, juce::String& where)
    {
        const auto fast = wnl::toJson (p);
        const auto reference = wnl::toJsonReference (p);

        if (fast == reference)
            return true;

        // comparação pelos bytes (o operator[] do juce::String anda do começo a cada letra)
        const auto* a = reference.toRawUTF8();
        const auto* b = fast.toRawUTF8();
        const auto la = std::strlen (a), lb = std::strlen (b);
        size_t i = 0;

        while (i < la && i < lb && a[i] == b[i])
            ++i;

        auto around = [i] (const char* text, size_t length)
        {
            const size_t from = i > 30 ? i - 30 : 0;
            return juce::String::fromUTF8 (text + from, (int) (juce::jmin (length, i + 30) - from)).replace ("\n", "\\n");
        };

        where = "no byte " + juce::String ((juce::int64) i) + ": \"" + around (a, la) + "\" virou \"" + around (b, lb) + "\"";
        return false;
    }

    //==========================================================================
    /** Os ids dos clipes que o projetor pôs na trilha de um canal. */
    std::vector<juce::uint64> clipIds (AppController& app, const juce::String& channel)
    {
        std::vector<juce::uint64> ids;

        if (auto* track = app.getProjector().trackFor (channel))
            for (auto* clip : track->getClips())
                ids.push_back (clip->itemID.getRawID());

        std::sort (ids.begin(), ids.end());
        return ids;
    }

    int kept (const std::vector<juce::uint64>& before, const std::vector<juce::uint64>& after)
    {
        int n = 0;

        for (auto id : after)
            n += std::binary_search (before.begin(), before.end(), id) ? 1 : 0;

        return n;
    }

    /** Piano roll liso (23/12, "o bagulho não pode ficar todo travado"): com 2048 notas na tela, quanto custa um quadro de
        cada gesto. O trabalho do gesto (o evento do mouse e o refresh que o app faz depois) e a pintura do que ele
        marcou para repintar, fora da tela. A meta: 8 ms por quadro, metade de um quadro de 60 Hz. */
    void runPianoRollFrames (SelfTestContext& ctx)
    {
        auto& rep = ctx.rep;
        auto& app = ctx.app;
        auto& model = ctx.model;
        constexpr double budget = 8.0;

        // a pintura de uma área numa imagem de software do tamanho dela: o trabalho de CPU do paint. O
        // createComponentSnapshot no Windows pinta numa imagem da GPU e traz de volta, ~160 ms fixos que escondiam tudo
        // (24/12) numa imagem só, do tamanho do componente, como o buffer da janela: uma imagem nova a cada quadro pagava
        // a primeira escrita em cada página dos 8 MB dentro da pintura (o laço medido contra a mesma imagem: 1,3 vez)
        juce::Image canvas;
        auto paintArea = [&canvas] (juce::Component& c, juce::Rectangle<int> area)
        {
            area = area.getIntersection (c.getLocalBounds());

            if (area.isEmpty())
                return;

            if (canvas.getWidth() != c.getWidth() || canvas.getHeight() != c.getHeight())
                canvas = juce::Image (juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());

            juce::Graphics g (canvas);
            g.reduceClipRegion (area);
            c.paintEntireComponent (g, true);
        };

        rep.section ("Fluidez: piano roll com 2048 notas (rolar, zoom, arrastar, esticar, força, seleção, agulha)"_t);

        app.run ("project.new");
        juce::String ch;

        for (auto& c : model.get().channels)   // o primeiro canal de notas (não o de áudio)
            if (ch.isEmpty() && ! c.isAudio())
                ch = c.id;

        const auto grown = app.run ("pattern.setLength", args ({ { "steps", 256 } }));
        juce::Array<juce::var> many;

        for (int s = 0; s < 256; ++s)
            for (int k = 0; k < 8; ++k)
                many.add (args ({ { "t", s }, { "len", 1 }, { "key", 36 + (s * 7 + k * 5) % 48 }, { "vel", 40 + (s * 3 + k * 11) % 80 } }));

        const auto added = app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "notes", many }, { "unit", "steps" } }));
        // as notas do canal agora (a cópia: o desfazer troca o projeto inteiro)
        auto notesNow = [&]() -> std::vector<Note>
        {
            const auto* pat = model.get().currentPatternPtr();
            const auto* list = pat != nullptr ? pat->notesFor (ch) : nullptr;
            return list != nullptr ? *list : std::vector<Note> {};
        };
        const int count = (int) notesNow().size();
        // desfaz o gesto só se ele mudou alguma nota (senão o desfazer levaria as notas do começo)
        auto sameNotes = [] (const std::vector<Note>& a, const std::vector<Note>& b)
        {
            return a.size() == b.size() && std::equal (a.begin(), a.end(), b.begin(), [] (const Note& x, const Note& y)
                                                       { return x.id == y.id && x.start == y.start && x.length == y.length && x.key == y.key && x.velocity == y.velocity; });
        };
        auto undoIfChanged = [&] (const std::vector<Note>& before)
        {
            const bool changed = ! sameNotes (notesNow(), before);

            if (changed)
                app.run ("edit.undo");

            return changed;
        };

        rep.check (count == 2048, "2048 notas no canal "_t + ch + " (padrão: " + (grown.ok ? "ok" : grown.error) + "; notas: " + (added.ok ? "ok" : added.error) + ")");

        if (count != 2048)
            return;

        theme::LookAndFeel laf;
        juce::Component host;
        host.setLookAndFeel (&laf);
        host.setSize (1920, 1080);
        PianoRoll roll (app);
        host.addAndMakeVisible (roll);
        roll.setBounds (host.getLocalBounds());
        roll.setChannel (ch);
        roll.refresh (model.get());
        auto& grid = roll.getGrid();

        // como no app: o piano roll só relê o projeto quando o modelo avisa que mudou
        struct Follow : ProjectModel::Listener
        {
            PianoRoll& roll; int count = 0;
            explicit Follow (PianoRoll& r) : roll (r) {}
            void projectChanged (const ProjectModel& m) override   { ++count; roll.refresh (m.get()); }
        } follow (roll);
        model.addListener (&follow);
        grid.zoomBy (-9.0f, 200.0f);   // os 16 compassos na tela: as 2048 notas visíveis
        pump (30);

        auto mouseAt = [&grid] (juce::Point<float> p, int mods = 0)
        {
            const auto now = juce::Time::getCurrentTime();
            return juce::MouseEvent { juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | mods),
                                      juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                                      juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
                                      &grid, &grid, now, p, now, 1, false };
        };

        // a pintura de um quadro: o que o gesto marcou como sujo (ou a grade inteira, quando não sabe)
        // (25/12) as partes separadas, como a janela: a alça da régua e a nota arrastada não viram um retângulo da altura da tela
        auto paintDirty = [&grid, &paintArea]
        {
            if (grid.lastDirtyParts().isEmpty())
                paintArea (grid, grid.getLocalBounds());

            for (auto& part : grid.lastDirtyParts())
                paintArea (grid, part);

            grid.clearDirtyArea();
        };

        paintArea (grid, grid.getLocalBounds());   // aquece as fontes
        const double tPaint = medianMs (7, [&] (int) { paintArea (grid, grid.getLocalBounds()); });
        {
            // onde vai o tempo da pintura inteira (no log): as notas, a raia de força, o teclado e a régua
            const int w = grid.getWidth(), h = grid.getHeight(), lane = h - 96 - 12;
            const auto part = [&] (juce::Rectangle<int> r) { return ms (medianMs (5, [&] (int) { paintArea (grid, r); })); };
            juce::Logger::writeToLog ("fluidez piano: pintura por parte: notas " + part ({ 72, 28, w - 72, lane - 28 }) + ", força " + part ({ 72, lane, w - 72, 96 })
                                      + ", teclado " + part ({ 0, 28, 72, lane - 28 }) + ", régua " + part ({ 72, 0, w - 72, 28 }));
        }

        struct Frame
        {
            double work = 0, paint = 0;   // ms de CPU da thread (medianas)
            double wall = 0;              // o quadro no relógio (mediana): conta também a espera, que o usuário sente
            double others = 0;            // a parte da máquina que os outros processos usaram enquanto media
            juce::String earlier;         // passou da meta e foi medido de novo (24/12): as medidas que ficaram de fora
            double total() const { return work + paint; }
        };

        // Cada passo: o gesto (trabalho) e depois a pintura do sujo, a mediana de n quadros, no tempo de CPU da thread e
        // no relógio (24/12). Passou da meta: espera a máquina acalmar e mede de novo, até 3 vezes, e fica a menor (como o
        // melhor de 3 do CpuBudget). Na integração o mesmo código deu 4,7 e 6,6 ms na grade inteira em rodadas seguidas,
        // com a CPU igual ao relógio: a máquina inteira mais lenta (outros processos), não a thread esperando. Um custo de
        // verdade passa da meta nas três; a meta não muda.
        double calmWaitLeft = 60000.0;   // a espera pela máquina, somada na seção inteira

        const auto waitForCalm = [&]
        {
            // meio segundo de cada vez, até os outros processos usarem menos de 25% da máquina
            while (calmWaitLeft > 0.0)
            {
                const auto m0 = machineBusyMs();
                const auto w0 = nowMs();
                pump (500);
                const double span = std::max (nowMs() - w0, 1.0);
                calmWaitLeft -= span;

                if ((machineBusyMs() - m0) / (span * juce::SystemStats::getNumCpus()) < 0.25)
                    return;
            }
        };

        auto frames = [&] (int n, std::function<void (int)> step)
        {
            auto measure = [&]
            {
                std::vector<double> work, paint, wall;
                const auto m0 = machineBusyMs();
                const auto w0 = nowMs();
                double own = 0.0;

                for (int i = 0; i < n; ++i)
                {
                    grid.clearDirtyArea();
                    const auto t0 = nowMs();
                    auto c0 = threadCpuMs();
                    step (i);
                    work.push_back (threadCpuMs() - c0);
                    c0 = threadCpuMs();
                    paintDirty();
                    paint.push_back (threadCpuMs() - c0);
                    wall.push_back (nowMs() - t0);
                    own += work.back() + paint.back();
                }

                const double span = std::max (nowMs() - w0, 1.0);
                std::sort (work.begin(), work.end());
                std::sort (paint.begin(), paint.end());
                std::sort (wall.begin(), wall.end());
                const double others = std::max (0.0, (machineBusyMs() - m0 - own) / (span * juce::SystemStats::getNumCpus()));
                return Frame { work[work.size() / 2], paint[paint.size() / 2], wall[wall.size() / 2], others, {} };
            };

            auto f = measure();
            juce::StringArray left;

            for (int round = 1; round < 3 && f.total() > budget; ++round)
            {
                waitForCalm();
                auto again = measure();
                left.add (ms (std::max (f.total(), again.total())));
                f = again.total() < f.total() ? again : f;
            }

            f.earlier = left.joinIntoString (" e ");
            return f;
        };

        auto wheel = [] (float dy) { juce::MouseWheelDetails w {}; w.deltaY = dy; return w; };
        const juce::Point<float> middle ((float) grid.getWidth() * 0.5f, (float) grid.getHeight() * 0.4f);

        const auto scroll = frames (12, [&] (int i) { grid.mouseWheelMove (mouseAt (middle), wheel (i % 2 == 0 ? -0.14f : 0.14f)); });
        const auto zoom = frames (12, [&] (int i) { grid.mouseWheelMove (mouseAt (middle, juce::ModifierKeys::ctrlModifier), wheel (i % 2 == 0 ? 0.14f : -0.14f)); });

        // seleção grande: o laço por cima de tudo, com a ferramenta Selecionar
        grid.setTool (PianoRollGrid::Tool::select);
        const auto origin = grid.pointAt (0.0, 90) + juce::Point<float> (4.0f, 0.0f);
        grid.mouseDown (mouseAt (origin));
        const auto select = frames (12, [&] (int i) { grid.mouseDrag (mouseAt (origin + juce::Point<float> (60.0f + 120.0f * (float) i, 300.0f))); });
        grid.mouseUp (mouseAt (origin));
        grid.setTool (PianoRollGrid::Tool::draw);

        // arrastar e esticar todas: o app roda o comando a cada passo e atualiza a tela pelo modelo
        grid.runShortcut ("pianoroll.selectAll", juce::KeyPress ('a', juce::ModifierKeys::ctrlModifier, 'a'));
        // pega uma nota do começo que está à vista (não atrás da régua nem da raia de força)
        Note first = notesNow().front();

        for (auto& n : notesNow())
        {
            const float y = grid.pointAt (n.start, n.key).y;

            if (n.start < 4 * ticksPerStep && y > 28.0f + 20.0f && y < (float) grid.getHeight() - 96.0f - 12.0f - 20.0f)
            {
                first = n;
                break;
            }
        }

        const auto grab = grid.pointAt (first.start + first.length * 0.4, first.key);
        const int grabStart = first.start;
        const float stepPx = grid.getPxPerTick() * (float) ticksPerStep;
        const float rowPx = grid.pointAt (0.0, 60).y - grid.pointAt (0.0, 61).y;   // a altura de um semitom

        grid.mouseDown (mouseAt (grab));
        const auto move = frames (12, [&] (int i)
        {
            // com Alt, sem o encaixe: de longe a grade automática encaixa no compasso e o passo pequeno não andaria
            // para cima, de 1 a 4 semitons (para a direita as notas do fim sairiam do padrão e o comando recusa tudo)
            grid.mouseDrag (mouseAt (grab + juce::Point<float> (0.0f, -rowPx * (float) (i % 4 + 1)), juce::ModifierKeys::altModifier));
        });
        grid.mouseUp (mouseAt (grab));
        pump (10);
        const auto afterMove = notesNow();
        const bool moveSaved = afterMove.size() == 2048 && std::any_of (afterMove.begin(), afterMove.end(), [&] (const Note& n) { return n.id == first.id && n.key != first.key; });
        if (moveSaved)
            app.run ("edit.undo");

        const auto afterUndo = notesNow();
        juce::Logger::writeToLog ("fluidez piano: depois do arrasto " + juce::String ((int) afterMove.size()) + " notas, a 1a em "
                                  + juce::String (afterMove.empty() ? -1 : afterMove.front().start) + " (antes " + juce::String (grabStart)
                                  + "); depois do desfazer " + juce::String ((int) afterUndo.size()));

        if (afterUndo.size() != 2048)
        {
            rep.check (false, "o arrasto e o desfazer deixam as 2048 notas (ficaram "_t + juce::String ((int) afterUndo.size()) + ")");
            model.removeListener (&follow);
            host.removeChildComponent (&roll);
            host.setLookAndFeel (nullptr);
            return;
        }

        auto again = first;
        for (auto& n : afterUndo) if (n.id == first.id) again = n;
        const auto edge = grid.pointAt (again.start + again.length - 1, again.key);
        const auto beforeResize = notesNow();
        grid.mouseDown (mouseAt (edge));
        const auto resize = frames (12, [&] (int i)
        {
            grid.mouseDrag (mouseAt (edge + juce::Point<float> (stepPx * 0.5f * (float) (i % 4 + 1), 0.0f), juce::ModifierKeys::altModifier));
        });
        grid.mouseUp (mouseAt (edge));
        pump (10);
        const bool resizeSaved = undoIfChanged (beforeResize);

        // a força: arrastar na raia de baixo passando pelas notas (todas selecionadas)
        const float laneY = (float) grid.getHeight() - 12.0f - 40.0f;
        const auto laneStart = juce::Point<float> (grid.pointAt (0.0, 60).x + 1.0f, laneY);
        const auto beforeVelocity = notesNow();
        grid.mouseDown (mouseAt (laneStart));
        const auto velocity = frames (12, [&] (int i)
        {
            grid.mouseDrag (mouseAt (laneStart + juce::Point<float> (stepPx * (float) (i + 1), (float) (i % 3) * 8.0f)));
        });
        grid.mouseUp (mouseAt (laneStart));
        pump (10);
        const bool velocitySaved = undoIfChanged (beforeVelocity);

        // o arrasto pendente é um passo só de desfazer (24/12): arrastar, soltar e desfazer na hora (antes dos 150 ms);
        // e arrastar, parar (o pendente vai sozinho), arrastar de novo, soltar e desfazer uma vez. Nos dois o projeto volta
        // ao de antes, e o passo de antes no desfazer continua o mesmo (nada sobrou fora do gesto)
        bool oneStep = true;

        for (const int way : { 0, 1 })
        {
            const bool pause = way == 1;
            const auto beforeDrag = notesNow();
            const auto stepBefore = app.getCommands().undoDescription();
            auto grabbed = first;
            for (auto& n : beforeDrag) if (n.id == first.id) grabbed = n;
            const auto at = grid.pointAt (grabbed.start + grabbed.length * 0.4, grabbed.key);

            grid.mouseDown (mouseAt (at));
            grid.mouseDrag (mouseAt (at + juce::Point<float> (0.0f, -rowPx), juce::ModifierKeys::altModifier));

            if (pause)
                pump (400);   // o mouse parou: o pendente vai para o projeto, ainda dentro do gesto

            grid.mouseDrag (mouseAt (at + juce::Point<float> (0.0f, -2.0f * rowPx), juce::ModifierKeys::altModifier));

            grid.mouseUp (mouseAt (at + juce::Point<float> (0.0f, -2.0f * rowPx)));
            const bool moved = ! sameNotes (notesNow(), beforeDrag);
            app.run ("edit.undo");
            pump (400);   // se sobrasse algo pendente, o timer mandaria agora, fora do gesto

            const bool back = sameNotes (notesNow(), beforeDrag) && app.getCommands().undoDescription() == stepBefore;
            oneStep = oneStep && moved && back;
        }

        // fechar o piano roll no meio do arrasto (o destrutor fecha o gesto com endEdit, sem soltar o mouse): o arrasto
        // pendente fica no projeto, dentro do gesto, e um desfazer volta ao de antes
        bool closeKeeps = false;
        {
            const auto beforeDrag = notesNow();
            const auto stepBefore = app.getCommands().undoDescription();
            auto grabbed = first;
            for (auto& n : beforeDrag) if (n.id == first.id) grabbed = n;

            {
                PianoRollGrid other (app);
                other.setBounds (grid.getBounds());
                other.refresh (model.get(), ch);
                other.zoomBy (-9.0f, 200.0f);
                const auto event = [&other] (juce::Point<float> p, int mods)
                {
                    const auto now = juce::Time::getCurrentTime();
                    return juce::MouseEvent { juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | mods),
                                              juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                                              juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
                                              &other, &other, now, p, now, 1, false };
                };
                const auto at = other.pointAt (grabbed.start + grabbed.length * 0.4, grabbed.key);
                const float row = other.pointAt (0, 60).y - other.pointAt (0, 61).y;
                other.mouseDown (event (at, 0));
                other.mouseDrag (event (at + juce::Point<float> (0.0f, -2.0f * row), juce::ModifierKeys::altModifier));
            }   // fechou com o mouse apertado

            bool kept = false;
            for (auto& n : notesNow()) if (n.id == grabbed.id) kept = n.key != grabbed.key;
            app.run ("edit.undo");
            pump (400);
            closeKeeps = kept && sameNotes (notesNow(), beforeDrag) && app.getCommands().undoDescription() == stepBefore;
        }

        // a agulha andando: um quadro de 60 Hz a 140 BPM anda ~37 ticks
        const auto playhead = frames (15, [&] (int i) { grid.setPlayhead (4 * ticksPerBeat + 37.0 * (i + 1)); });
        grid.setPlayhead (-1.0);

        auto line = [] (const char* what, const Frame& f)
        {
            return juce::String::fromUTF8 (what) + " " + ms (f.total()) + " de CPU, " + ms (f.wall) + " no relógio (gesto " + ms (f.work) + ", pintura " + ms (f.paint)
                   + (f.earlier.isNotEmpty() ? "; medido de novo, ficaram de fora " + f.earlier : juce::String())
                   + (f.others >= 0.05 ? "; outros processos com " + juce::String (juce::roundToInt (100.0 * f.others)) + "% da máquina" : juce::String()) + ")";
        };

        rep.check (true, "16 compassos na tela; pintar a grade inteira: "_t + ms (tPaint));
        rep.check (scroll.total() <= budget, line ("rolar:", scroll));
        rep.check (zoom.total() <= budget, line ("zoom:", zoom));
        rep.check (select.total() <= budget, line ("seleção grande (o laço):", select));
        rep.check (move.total() <= budget, line ("arrastar as 2048:", move));
        rep.check (moveSaved && resizeSaved && velocitySaved,
                   "ao soltar, o arrasto, o esticar e a força ficam no projeto (e o desfazer volta): "_t
                       + (moveSaved ? "sim" : "não") + "/" + (resizeSaved ? "sim" : "não") + "/" + (velocitySaved ? "sim" : "não"));
        rep.check (oneStep, "arrastar e desfazer na hora (também com uma parada no meio): o projeto volta ao de antes, num passo só"_t);
        rep.check (closeKeeps, "fechar o piano roll no meio do arrasto: o arrasto fica no projeto, e um desfazer volta ao de antes"_t);
        rep.check (resize.total() <= budget, line ("esticar as 2048:", resize));
        rep.check (velocity.total() <= budget, line ("força na raia:", velocity));
        rep.check (playhead.total() <= budget, line ("agulha andando:", playhead));

        // a 100, 125 e 150% (25/12): a grade pintada na escala (o sujo de cada passo) e o soltar do arrasto (R4, com a
        // pintura que ele pede). Só relatório: o que passar de 8 ms por quadro ou de 50 ms por ação vira conserto
        {
            juce::Image scaled;
            auto paintAt = [&] (float s, juce::Rectangle<int> area)
            {
                area = area.getIntersection (grid.getLocalBounds());
                const int w = juce::roundToInt ((float) grid.getWidth() * s), h = juce::roundToInt ((float) grid.getHeight() * s);

                if (scaled.getWidth() != w || scaled.getHeight() != h)
                    scaled = juce::Image (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());

                // como a janela: o recorte em pixels da tela, arredondado para fora (ComponentPeer), e só depois a escala
                juce::Graphics g (scaled);
                g.reduceClipRegion ((area.toFloat() * s).getSmallestIntegerContainer());
                g.addTransform (juce::AffineTransform::scale (s));
                grid.paintEntireComponent (g, true);
            };
            auto paintDirtyAt = [&] (float s)
            {
                paintAt (s, grid.lastDirtyArea().isEmpty() ? grid.getLocalBounds() : grid.lastDirtyArea());
                grid.clearDirtyArea();
            };
            auto stepAt = [&] (float s, int n, const std::function<void (int)>& step)
            {
                return medianMs (n, [&] (int i) { grid.clearDirtyArea(); step (i); paintDirtyAt (s); });
            };
            auto mark = [] (double v, double goal) { return ms (v) + (v > goal ? " (ACIMA DA META)" : ""); };
            juce::StringArray rows;

            for (const float s : { 1.0f, 1.25f, 1.5f })
            {
                paintAt (s, grid.getLocalBounds());
                const double whole = medianMs (5, [&] (int) { paintAt (s, grid.getLocalBounds()); });
                {
                    // onde vai o tempo nesta escala (as 2048 selecionadas): notas, força, teclado e régua
                    const int w = grid.getWidth(), h = grid.getHeight(), lane = h - 96 - 12;
                    const auto part = [&] (juce::Rectangle<int> r) { return ms (medianMs (5, [&] (int) { paintAt (s, r); })); };
                    rows.add (juce::String (juce::roundToInt (s * 100.0f)) + "% por parte: notas " + part ({ 72, 28, w - 72, lane - 28 }) + ", força "
                              + part ({ 72, lane, w - 72, 96 }) + ", teclado " + part ({ 0, 28, 72, lane - 28 }) + ", régua " + part ({ 72, 0, w - 72, 28 }));
                }
                const double sc = stepAt (s, 10, [&] (int i) { grid.mouseWheelMove (mouseAt (middle), wheel (i % 2 == 0 ? -0.14f : 0.14f)); });
                const double zm = stepAt (s, 10, [&] (int i) { grid.mouseWheelMove (mouseAt (middle, juce::ModifierKeys::ctrlModifier), wheel (i % 2 == 0 ? 0.14f : -0.14f)); });
                const auto grabNow = [&]
                {
                    auto n0 = first;
                    for (auto& n : notesNow()) if (n.id == first.id) n0 = n;
                    return grid.pointAt (n0.start + n0.length * 0.4, n0.key);
                };
                auto at = grabNow();
                auto before = notesNow();
                grid.mouseDown (mouseAt (at));
                const double mv = stepAt (s, 9, [&] (int i) { grid.mouseDrag (mouseAt (at + juce::Point<float> (0.0f, -rowPx * (float) (i % 4 + 1)), juce::ModifierKeys::altModifier)); });
                grid.mouseUp (mouseAt (at));
                pump (10);
                undoIfChanged (before);
                // o soltar: um arrasto curto, e o tempo do mouseUp com a pintura do que ele sujou
                const double up = medianMs (5, [&] (int)
                {
                    at = grabNow();
                    before = notesNow();
                    grid.mouseDown (mouseAt (at));
                    grid.mouseDrag (mouseAt (at + juce::Point<float> (0.0f, -2.0f * rowPx), juce::ModifierKeys::altModifier));
                    grid.clearDirtyArea();
                }, [&] (int)
                {
                    grid.mouseUp (mouseAt (at + juce::Point<float> (0.0f, -2.0f * rowPx)));
                    paintDirtyAt (s);
                }, [&] (int)
                {
                    pump (10);
                    undoIfChanged (before);
                });
                rows.add (juce::String (juce::roundToInt (s * 100.0f)) + "%: grade inteira " + mark (whole, 50.0) + ", rolar " + mark (sc, 8.0) + ", zoom " + mark (zm, 8.0)
                          + ", arrastar as 2048 " + mark (mv, 8.0) + ", soltar o arrasto " + mark (up, 50.0));
            }

            rep.check (true, "piano roll por escala (o que o app pinta; metas 8 ms por quadro e 50 ms ao abrir e ao soltar): "_t + rows.joinIntoString ("; "));

            // (25/12, revisão da #297) só o sujo de cada passo, recortado pela lista de partes como a janela repinta, por cima
            // do quadro de antes, fica igual à grade pintada inteira. Num canal com poucas notas: mono, Dó3 e depois Dó5 com
            // slide (a curva de glide sai da nota anterior), e uma nota solta; arrastando uma nota de cada vez, só na altura
            const auto synth = app.run ("channel.addSynth").value["channel"].toString();
            juce::Array<juce::var> few;
            few.add (args ({ { "t", 0 }, { "len", 4 }, { "key", 48 }, { "vel", 100 } }));
            few.add (args ({ { "t", 4 }, { "len", 4 }, { "key", 72 }, { "vel", 100 } }));
            few.add (args ({ { "t", 12 }, { "len", 2 }, { "key", 60 }, { "vel", 100 } }));
            app.run ("pianoroll.addNotes", args ({ { "channel", synth }, { "notes", few }, { "unit", "steps" } }));
            app.run ("channel.setMono", args ({ { "channel", synth }, { "on", true } }));
            const auto fewNow = [&]
            {
                const auto* pat = model.get().currentPatternPtr();
                const auto* list = pat != nullptr ? pat->notesFor (synth) : nullptr;
                return list != nullptr ? *list : std::vector<Note> {};
            };
            const auto keyNote = [&] (int key) { for (auto& n : fewNow()) if (n.key == key) return n; return Note {}; };
            app.run ("pianoroll.updateNotes", args ({ { "channel", synth }, { "notes", juce::Array<juce::var> { args ({ { "id", keyNote (72).id }, { "slide", true } }) } } }));
            roll.setChannel (synth);
            roll.refresh (model.get());
            pump (10);
            const int w = grid.getWidth(), h = grid.getHeight(), laneTop = h - 96 - 12;
            const juce::Rectangle<int> notesArea (72, 28, w - 72, laneTop - 28);
            // a 2 px da borda: a linha de pixels da emenda é das duas partes (a 125/150%)
            const juce::Rectangle<int> ruler (72, 0, w - 72, 26), lane (72, laneTop + 2, w - 72, 94);
            const auto centreOf = [&] (int key) { const auto n = keyNote (key); return grid.pointAt (n.start + n.length * 0.5, n.key); };
            const bool seen = notesArea.contains (centreOf (48).toInt()) && notesArea.contains (centreOf (72).toInt()) && notesArea.contains (centreOf (60).toInt());
            const auto touches = [&] (juce::Rectangle<int> r) { for (auto& p : grid.lastDirtyParts()) if (p.intersects (r)) return true; return false; };
            juce::StringArray dirtyChecks;
            const auto need = [&] (bool ok, const juce::String& what) { if (! ok) dirtyChecks.add (what); };

            for (const float s : { 1.0f, 1.25f, 1.5f })
            {
                const auto paintParts = [&]
                {
                    juce::RectangleList<int> device;

                    for (auto& p : grid.lastDirtyParts())
                        device.add ((p.toFloat() * s).getSmallestIntegerContainer());

                    // as barras de rolagem (filhas da grade) se repintam sozinhas quando andam, fora do repaintPart
                    for (auto* c : grid.getChildren())
                        if (c->isVisible() && ! device.isEmpty())
                            device.add ((c->getBounds().toFloat() * s).getSmallestIntegerContainer());

                    if (device.isEmpty())
                        return paintAt (s, grid.getLocalBounds());   // repaint() inteiro: a janela pinta tudo

                    juce::Graphics g (scaled);
                    g.reduceClipRegion (device);
                    g.addTransform (juce::AffineTransform::scale (s));
                    grid.paintEntireComponent (g, true);
                };
                // em movimento, o pixel na borda do recorte que corta um retângulo fracionado pode sair 1 nível diferente (o JUCE
                // arredonda a cobertura do pedaço recortado): conta à parte. Rastro velho é mais que 1 nível. Parado, igual.
                // A referência de cada passo é a grade inteira pintada por cima do quadro de antes do passo (o que a main pinta):
                // a 125/150% a emenda das linhas das teclas mistura o que já estava na tela (o fundo não é pintado debaixo delas)
                int off = 0, level = 0, rest = 0;
                juce::String where;
                const auto step = [&] (const std::function<void()>& f, bool moving = true)
                {
                    grid.clearDirtyArea();
                    f();
                    const auto before = scaled.createCopy();
                    paintParts();
                    const auto inc = scaled.createCopy();
                    scaled = before;
                    paintAt (s, grid.getLocalBounds());

                    for (int y = 0; y < inc.getHeight(); ++y)
                        for (int x = 0; x < inc.getWidth(); ++x)
                        {
                            const auto a = inc.getPixelAt (x, y), b = scaled.getPixelAt (x, y);

                            if (a == b)
                                continue;

                            const int d = juce::jmax (std::abs (a.getRed() - b.getRed()), std::abs (a.getGreen() - b.getGreen()),
                                                      std::abs (a.getBlue() - b.getBlue()), std::abs (a.getAlpha() - b.getAlpha()));
                            int& count = ! moving ? rest : d <= 1 ? level : off;

                            if (&count != &level && count < 3)
                                where << " (" << juce::String ((float) x / s, 1) << ", " << juce::String ((float) y / s, 1) << (moving ? "" : " parado") << ")";

                            ++count;
                        }

                    scaled = inc;   // segue pelo quadro que a janela teria: o rastro velho acumula
                };
                const auto dragKey = [&] (int key, std::initializer_list<int> rowsUp, float stepsRight = 0.0f)
                {
                    const auto before = fewNow();
                    const auto at = centreOf (key);
                    juce::Point<float> to = at;
                    step ([&] { grid.mouseDown (mouseAt (at)); });

                    for (int r : rowsUp)
                    {
                        to = at + juce::Point<float> (0.0f, -rowPx * (float) r);
                        step ([&] { grid.mouseDrag (mouseAt (to)); });
                        // vazio pintaria tudo e esconderia um repaint que falta (revisão da #306)
                        need (! grid.lastDirtyParts().isEmpty(), "cada passo do arrasto suja alguma parte");
                        need (! touches (lane), "arrastar só na altura não suja a raia");   // a régua sim: a alça de esticar anda junto
                    }

                    if (stepsRight != 0.0f)   // para o lado (com Alt, sem o encaixe): a raia da força anda junto
                    {
                        to = to + juce::Point<float> (stepPx * stepsRight, 0.0f);
                        step ([&] { grid.mouseDrag (mouseAt (to, juce::ModifierKeys::altModifier)); });
                        need (! grid.lastDirtyParts().isEmpty(), "cada passo do arrasto suja alguma parte");
                    }

                    step ([&] { grid.mouseUp (mouseAt (to)); pump (10); }, false);   // solto: o modelo relê e a grade inteira repinta

                    if (! sameNotes (fewNow(), before))
                        app.run ("edit.undo");

                    paintAt (s, grid.getLocalBounds());
                };

                paintAt (s, grid.getLocalBounds());
                // a altura das linhas (Alt + roda), ida e volta: a grade e o teclado mudam inteiros, a régua e a raia não
                for (const float d : { 0.14f, -0.14f })
                {
                    step ([&] { grid.mouseWheelMove (mouseAt (notesArea.getCentre().toFloat(), juce::ModifierKeys::altModifier), wheel (d)); });
                    need (! grid.lastDirtyParts().isEmpty() && ! touches (lane) && ! touches (ruler), "a altura das linhas não suja a raia nem a régua");
                }

                dragKey (72, { 1, -5, 2 });   // a do slide: a curva muda de fim
                dragKey (48, { 3, -2 });       // a anterior: a curva muda de começo
                dragKey (60, { 1, 4 });        // a solta
                dragKey (72, { 1 }, 1.5f);     // a do slide para a direita: a curva e a raia andam
                dragKey (60, { -1 }, -2.0f);   // a solta para a esquerda
                // a parte suja é a da nota: bem menos que a grade (sem o conserto de 25/12, a grade inteira)
                grid.clearDirtyArea();
                grid.mouseDown (mouseAt (centreOf (60)));
                grid.clearDirtyArea();
                grid.mouseDrag (mouseAt (centreOf (60) + juce::Point<float> (0.0f, -rowPx)));
                int one = 0;
                for (auto& p : grid.lastDirtyParts()) { const auto r = p.getIntersection (notesArea); one += r.getWidth() * r.getHeight(); }
                need (one > 0 && one * 10 < notesArea.getWidth() * notesArea.getHeight(), "uma nota arrastada suja menos de 10% da grade ("
                                                                                          + juce::String (one) + " px²)");
                grid.mouseUp (mouseAt (centreOf (60)));
                pump (10);
                app.run ("edit.undo");
                // rolar na vertical: teclas e grade, sem a régua nem a raia
                step ([&] { grid.mouseWheelMove (mouseAt (notesArea.getCentre().toFloat()), wheel (-0.14f)); });
                need (! grid.lastDirtyParts().isEmpty() && ! touches (lane) && ! touches (ruler), "rolar na vertical não suja a raia nem a régua");
                grid.mouseWheelMove (mouseAt (notesArea.getCentre().toFloat()), wheel (0.14f));
                rep.check (seen && off == 0 && rest == 0, "piano roll a "_t + juce::String (juce::roundToInt (s * 100.0f)) + "%, canal mono com slide: pintando só as partes sujas "
                                             "(altura das linhas, arrastar cada nota na altura e para o lado, rolar) fica igual à grade inteira: " + juce::String (off) + " pixels diferentes em movimento ("
                                             + juce::String (level) + " com 1 nível, na borda do recorte), " + juce::String (rest) + " parado" + where
                                             + (seen ? "" : " (as notas não estão à vista)"));
            }

            dirtyChecks.removeDuplicates (false);
            rep.check (seen && dirtyChecks.isEmpty(), "piano roll: o que fica sujo a cada passo é só o que muda"_t
                                                     + (dirtyChecks.isEmpty() ? juce::String() : ": FALTA " + dirtyChecks.joinIntoString ("; ")));
            roll.setChannel (ch);
            roll.refresh (model.get());
            pump (10);
        }

        // a barra de rolagem na mão, tocando (o mesmo da playlist, 79d8c22): a barra avisa por mensagem, e o quadro que
        // chega antes não pode escrever a posição velha por cima
        {
            juce::ScrollBar* bar = nullptr;

            for (auto* child : grid.getChildren())
                if (auto* b = dynamic_cast<juce::ScrollBar*> (child); b != nullptr && ! b->isVertical())
                    bar = b;

            const bool wasFollowing = grid.isFollowing();
            int zoomed = 0;

            while (bar != nullptr && zoomed < 30 && bar->getCurrentRangeSize() * 4.0 > bar->getMaximumRangeLimit())
            {
                grid.zoomBy (1.0f, 200.0f);
                ++zoomed;
            }

            bool takes = false;
            double pageAt = 0.0, held = 0.0, after = 0.0;

            if (bar != nullptr)
            {
                const double page = bar->getCurrentRangeSize();
                grid.setFollowing (true);
                grid.setPlayhead (1.0);
                grid.setPlayhead (page * 1.5);   // a agulha saiu da vista: a tela pula uma página
                pageAt = bar->getCurrentRangeStart();
                held = bar->getMaximumRangeLimit() - page;
                bar->setCurrentRangeStart (held);   // o que o arrasto da barra faz; o aviso ainda está na fila
                grid.setPlayhead (pageAt + page * 1.2);   // o próximo quadro: sem o conserto, a página pulava por cima
                after = bar->getCurrentRangeStart();
                pump (30);
                grid.setPlayhead (pageAt + page * 1.3);
                takes = pageAt > 0.0 && juce::approximatelyEqual (after, held) && juce::approximatelyEqual (bar->getCurrentRangeStart(), held) && ! grid.isFollowing();
                grid.setPlayhead (-1.0);
                grid.setFollowing (wasFollowing);
            }

            rep.check (takes, "tocando, arrastar a barra de rolagem pega na primeira: da página em "_t + juce::String (juce::roundToInt (pageAt)) + " para "
                                  + juce::String (juce::roundToInt (after)) + " ticks (pedido " + juce::String (juce::roundToInt (held)) + "), e o seguir desliga");
        }

        // R11 (achados de 23/12): canal mono com glide, a agulha andando. Cada quadro copiava e ordenava as 2048 notas
        {
            app.run ("channel.setMono", args ({ { "channel", ch }, { "on", true } }));
            juce::Array<juce::var> slides;

            for (auto& n : notesNow())
                if (n.id % 4 == 0)
                    slides.add (args ({ { "id", n.id }, { "slide", true } }));

            app.run ("pianoroll.updateNotes", args ({ { "channel", ch }, { "notes", slides } }));
            pump (5);
            const auto glide = frames (15, [&] (int i) { grid.setPlayhead (4 * ticksPerBeat + 37.0 * (i + 1)); });
            grid.setPlayhead (-1.0);
            rep.check (glide.total() <= budget, line ("agulha andando, canal mono com glide em 512 notas:", glide));
            // (25/12, revisão da #297) arrastar uma nota na altura: a curva de glide antiga e a nova entram no sujo, e cada
            // passo monta a lista das curvas (copia e ordena as 2048) duas vezes
            {
                grid.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));   // só a nota pega
                // uma nota à vista agora (os testes de antes rolaram a tela), longe da régua, da raia e das bordas
                juce::Point<float> at;
                const juce::Rectangle<float> inside (72.0f + 40.0f, 28.0f + 40.0f, (float) grid.getWidth() - 72.0f - 120.0f, (float) grid.getHeight() - 96.0f - 12.0f - 28.0f - 100.0f);

                for (auto& n : notesNow())
                    if (const auto p = grid.pointAt (n.start + n.length * 0.4, n.key); at.isOrigin() && n.slide && inside.contains (p))
                        at = p;

                const auto before = notesNow();
                grid.mouseDown (mouseAt (at));
                juce::Rectangle<int> lastDirty;
                const auto slideDrag = frames (12, [&] (int i) { grid.mouseDrag (mouseAt (at + juce::Point<float> (0.0f, -rowPx * (float) (i % 3 + 1)))); lastDirty = grid.lastDirtyArea(); });
                grid.mouseUp (mouseAt (at));
                pump (10);
                int picked = 0;   // as notas que andaram
                for (auto& n : notesNow()) for (auto& b : before) if (n.id == b.id && n.key != b.key) ++picked;
                const bool moved = undoIfChanged (before);
                rep.check (moved && picked == 1 && slideDrag.total() <= budget, line ("arrastar uma nota na altura, canal mono com glide em 512 das 2048:", slideDrag)
                                                                    + " (andaram " + juce::String (picked) + ", sujo " + lastDirty.toString() + ")");
            }
            app.run ("edit.undo");
            app.run ("edit.undo");
        }

        // R13: o botão Seguir lê e grava o arquivo de ajustes no clique
        {
            const bool was = timegrid::loadViewFlag ("fluidezMedida", false);
            const double click = medianMs (9, [&] (int i) { timegrid::saveViewFlag ("fluidezMedida", (i % 2 == 0) != was); (void) timegrid::loadViewFlag ("fluidezMedida", false); });
            timegrid::saveViewFlag ("fluidezMedida", was);
            rep.check (click <= 50.0, "clicar em Seguir (ler e gravar o arquivo de ajustes): "_t + ms (click) + " (meta 50 ms)");
        }

        // R8: a primeira vez que o tom do beat olha os samples do projeto abre um leitor por arquivo, na thread da tela
        // (BeatKeyAnalyzer::fileSeconds). 24 samples curtos e um beat de 5 min em MP3 (WAV sem o LAME), analisador novo
        {
            const auto folder = ctx.work.getChildFile ("fluidez-r8");
            folder.createDirectory();
            const double rate = 44100.0;
            auto writeWav = [rate] (const juce::File& f, int samples)
            {
                f.deleteFile();
                std::unique_ptr<juce::OutputStream> stream (f.createOutputStream().release());
                juce::WavAudioFormat wav;
                auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (16));
                juce::AudioBuffer<float> b (2, 4096);

                for (int done = 0; w != nullptr && done < samples; done += b.getNumSamples())
                {
                    for (int k = 0; k < b.getNumSamples(); ++k)
                        b.setSample (0, k, 0.3f * std::sin ((float) (done + k) * 0.05f)), b.setSample (1, k, b.getSample (0, k));

                    w->writeFromAudioSampleBuffer (b, 0, juce::jmin (b.getNumSamples(), samples - done));
                }
            };

            app.run ("project.new");
            const auto beatWav = folder.getChildFile ("beat-5min.wav"), beatMp3 = folder.getChildFile ("beat-5min.mp3");
            writeWav (beatWav, (int) (300.0 * rate));
            const bool mp3 = mp3EncoderAvailable() && encodeMp3 (beatWav, beatMp3, {}).wasOk();
            app.run ("channel.addSampler", args ({ { "path", (mp3 ? beatMp3 : beatWav).getFullPathName() }, { "name", "Beat" } }));

            for (int i = 0; i < 24; ++i)
            {
                const auto one = folder.getChildFile ("som-" + juce::String (i) + ".wav");
                writeWav (one, (int) rate / 2);
                app.run ("channel.addSampler", args ({ { "path", one.getFullPathName() } }));
            }

            BeatKeyAnalyzer fresh;
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            const auto beats = fresh.beatsOf (model);
            const double cold = juce::Time::getMillisecondCounterHiRes() - t0;
            const double warm = medianMs (5, [&] (int) { (void) fresh.beatsOf (model); });
            rep.check (cold <= 50.0 && beats.size() == 1, "o tom do beat olhando 25 samples pela primeira vez: "_t + ms (cold) + " (meta 50 ms; depois "
                                                              + ms (warm) + "; beat em " + (mp3 ? "MP3" : "WAV, sem o LAME") + ", "
                                                              + juce::String ((int) beats.size()) + " beat)");
        }

        model.removeListener (&follow);
        host.removeChildComponent (&roll);

        // a automação tocando (R1 da pesquisa, 23/12): 4 curvas de 512 pontos curvados em 64 compassos; a agulha
        // repinta duas colunas de 5 px e o valor ao lado do nome, e cada quadro só pode pintar isso
        rep.section ("Fluidez: automação com 2048 pontos, a agulha andando"_t);
        app.run ("project.new");
        app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "length", 64 }, { "unit", "bars" } }));
        const auto track = model.get().mixer.empty() ? juce::String() : model.get().mixer.front().id;

        for (auto param : { "volume", "pan" })
            for (int copy = 0; copy < 2; ++copy)
            {
                const auto laneId = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "mixer" }, { "track", copy == 0 || model.get().mixer.size() < 2 ? track : model.get().mixer[1].id }, { "param", param } }) } }))
                                        .value["lane"].toString();
                juce::Array<juce::var> pts;

                for (int i = 0; i < 512; ++i)
                    pts.add (args ({ { "t", i * ticksPerBar4 / 8 }, { "v", 0.5f + 0.4f * std::sin ((float) i * 0.7f) }, { "tension", 0.6f } }));

                app.run ("automation.setPoints", args ({ { "lane", laneId }, { "points", pts } }));
            }

        AutomationLanes lanes (app);
        host.addAndMakeVisible (lanes);
        lanes.refresh (model.get());
        lanes.setBounds (0, 0, 1920, lanes.getIdealHeight());
        lanes.setView (0.0, 1800.0f / (float) (64 * ticksPerBar4));   // os 64 compassos na tela
        paintArea (lanes, lanes.getLocalBounds());

        int laneCount = 0;
        for (auto& l : model.get().automation) laneCount += l.points.size() == 512 ? 1 : 0;

        // o quadro: setPlayhead e a pintura das duas colunas que ele marca (a do valor, estreita, entra junto)
        std::vector<double> laneFrames;

        for (int i = 0; i < 15; ++i)
        {
            const double from = 4 * ticksPerBar4 + 37.0 * i, to = from + 37.0;
            const auto t0 = nowMs();
            lanes.setPlayhead (to);
            const int x0 = AutomationLanes::nameWidth + juce::roundToInt (1800.0 * from / (64.0 * ticksPerBar4));
            const int x1 = AutomationLanes::nameWidth + juce::roundToInt (1800.0 * to / (64.0 * ticksPerBar4));
            paintArea (lanes, { x0 - 2, 0, x1 - x0 + 5, lanes.getHeight() });   // as duas colunas
            paintArea (lanes, { 0, 0, AutomationLanes::nameWidth, lanes.getHeight() });   // o valor
            laneFrames.push_back (nowMs() - t0);
        }

        std::sort (laneFrames.begin(), laneFrames.end());
        lanes.setPlayhead (-1.0);
        rep.check (laneCount == 4 && laneFrames[laneFrames.size() / 2] <= budget * 0.5,
                   "agulha sobre 4 curvas de 512 pontos: "_t + ms (laneFrames[laneFrames.size() / 2]) + " por quadro (meta 4 ms: divide o quadro com o piano roll e a playlist)");

        host.removeChildComponent (&lanes);
        host.setLookAndFeel (nullptr);
    }

}

namespace
{
    /** Fluidez das telas (23/12, Paulo: "o bagulho não pode ficar todo travado"): o channel rack com muitos canais, o
        navegador com uma pasta de milhares de sons, a prévia e a tela Projetos com muitos projetos. Meta: 8 ms de
        trabalho por quadro (60 Hz) e nenhuma ação segurando a tela por mais de 50 ms. Dono: frente fluido-rack. */
    // a afinação nota a nota com uma voz de 20 s (24/12): arrastar todas as notas e rolar, cada quadro pintando o editor
    // inteiro (ele não marca partes), no tempo de CPU da thread e no relógio
    // o que a área ainda não media (25/12): a janela inteira a 150%, trocar de tela e de padrão, redimensionar, arrastar a
    // divisória, páginas do synth, o sampler, o menu de efeitos e o recado da barra. Mede e lista, do pior para o melhor;
    // só falha o que passar da meta (8 ms por quadro, 50 ms por ação)
    void runUnmeasured (SelfTestContext& ctx, juce::Component& host)
    {
        auto& rep = ctx.rep;
        auto& app = ctx.app;
        auto& model = ctx.model;
        rep.section ("Fluidez: o que ainda não era medido (projeto grande, 150%, janela cheia)"_t);

        struct Row { juce::String what; double ms = 0; double goal = 0; };
        std::vector<Row> rows;
        constexpr float scale = 1.5f;
        // pinta numa imagem já feita, do tamanho da tela a 150%: o createComponentSnapshot alocaria e limparia 2880x1620
        // a cada quadro, e o quadro de verdade não faz isso
        juce::Image canvas;
        const auto shot = [&canvas, scale] (juce::Component& c)
        {
            const int w = juce::roundToInt ((float) c.getWidth() * scale), h = juce::roundToInt ((float) c.getHeight() * scale);

            if (canvas.getWidth() < w || canvas.getHeight() < h)
                canvas = juce::Image (juce::Image::ARGB, juce::jmax (w, canvas.getWidth()), juce::jmax (h, canvas.getHeight()), false, juce::SoftwareImageType());

            juce::Graphics g (canvas);
            g.reduceClipRegion (0, 0, w, h);
            g.addTransform (juce::AffineTransform::scale (scale));
            c.paintEntireComponent (g, true);
        };
        const auto add = [&rows] (const juce::String& what, double t, double goal) { rows.push_back ({ what, t, goal }); };

        // a janela inteira
        {
            MainComponent screen (app);
            host.addAndMakeVisible (screen);
            screen.setBounds (host.getLocalBounds());

            // o que o app repinta de verdade: a tela fora da janela não tem peer, então um CachedComponentImage na
            // janela anota as áreas que os repaint() dos filhos sobem até ela; só essas áreas são pintadas
            struct DirtyRecorder : juce::CachedComponentImage
            {
                juce::RectangleList<int> dirty;
                juce::Rectangle<int> whole;
                void paint (juce::Graphics&) override {}
                bool invalidateAll() override { dirty.add (whole); return true; }
                bool invalidate (const juce::Rectangle<int>& r) override { dirty.add (r); return true; }
                void releaseResources() override {}
            };
            auto* recorder = new DirtyRecorder();
            recorder->whole = screen.getLocalBounds();
            screen.setCachedComponentImage (recorder);   // a janela fica dona e apaga

            // pinta a 150% só as áreas que o app sujou desde o último clear(); devolve a fração da janela
            const auto paintDirty = [&]
            {
                auto dirty = recorder->dirty;
                dirty.clipTo (screen.getLocalBounds());
                juce::int64 area = 0;

                for (auto r : dirty)
                    area += (juce::int64) r.getWidth() * r.getHeight();

                const int w = juce::roundToInt ((float) screen.getWidth() * scale), h = juce::roundToInt ((float) screen.getHeight() * scale);

                if (canvas.getWidth() < w || canvas.getHeight() < h)
                    canvas = juce::Image (juce::Image::ARGB, w, h, false, juce::SoftwareImageType());

                if (! dirty.isEmpty())
                {
                    juce::Graphics g (canvas);
                    g.addTransform (juce::AffineTransform::scale (scale));
                    g.reduceClipRegion (dirty);
                    screen.paintEntireComponent (g, true);
                }

                return (double) area / ((double) screen.getWidth() * screen.getHeight());
            };
            const auto pct = [] (double share) { return juce::String (juce::roundToInt (share * 100.0)) + "%"; };
            // o mixer pode já estar aberto (o que ficou salvo): só abre e fecha de volta se estava fechado
            const bool mixerWasOpen = [&]
            {
                for (auto* child : screen.getChildren())
                    if (dynamic_cast<MixerView*> (child) != nullptr && child->isVisible())
                        return true;

                return false;
            }();
            screen.flushPendingRefresh();
            pump (30);
            shot (screen);

            const std::pair<View, const char*> views[] = { { View::playlist, "Playlist" }, { View::channelRack, "Channel rack" },
                                                           { View::pianoRoll, "Piano roll" }, { View::projects, "Projetos" } };

            for (auto& [view, name] : views)
            {
                const double change = medianMs (3, [&] (int)
                {
                    screen.showView (views[0].first == view ? View::channelRack : View::playlist);
                    screen.showView (view);
                    screen.flushPendingRefresh();
                    shot (screen);
                });
                add ("trocar para "_t + name + " e pintar a janela", change, 50.0);
                add ("pintar a janela inteira em "_t + name + " (só ao abrir, trocar ou redimensionar)", medianMs (3, [&] (int) { shot (screen); }), 50.0);
            }

            screen.showView (View::playlist);
            const auto& patterns = model.get().patterns;

            if (patterns.size() >= 2)
            {
                const auto a = patterns[0].id, b = patterns[1].id;
                double dirtyShare = 0;
                add ("trocar de padrão (comando, telas e o que o app repinta)"_t, medianMs (5, [&] (int i)
                {
                    recorder->dirty.clear();
                    app.run ("pattern.select", args ({ { "pattern", i % 2 == 0 ? b : a } }));
                    screen.flushPendingRefresh();
                    dirtyShare = paintDirty();
                }), 50.0);
                rep.check (true, "trocar de padrão: o app repinta "_t + pct (dirtyShare) + " da janela");

                // por etapa: o comando (com o que o projeto avisa na hora), as telas pendentes, a pintura, a fila de
                // mensagens que sobra (o sync adiado do motor) e o sync inteiro do motor à parte
                double tRun = 0, tFlush = 0, tPaint = 0, tQueue = 0;
                std::vector<double> run, flush, paint, queue;

                for (int i = 0; i < 6; ++i)
                {
                    const double t0 = juce::Time::getMillisecondCounterHiRes();
                    app.run ("pattern.select", args ({ { "pattern", i % 2 == 0 ? b : a } }));
                    const double t1 = juce::Time::getMillisecondCounterHiRes();
                    screen.flushPendingRefresh();
                    const double t2 = juce::Time::getMillisecondCounterHiRes();
                    shot (screen);
                    const double t3 = juce::Time::getMillisecondCounterHiRes();
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (1);
                    const double t4 = juce::Time::getMillisecondCounterHiRes();
                    run.push_back (t1 - t0); flush.push_back (t2 - t1); paint.push_back (t3 - t2); queue.push_back (t4 - t3);
                }

                const auto median = [] (std::vector<double> v) { std::sort (v.begin(), v.end()); return v[v.size() / 2]; };
                tRun = median (run); tFlush = median (flush); tPaint = median (paint); tQueue = median (queue);
                const double tSync = medianMs (5, [&] (int) { app.getProjector().sync (model.get(), model.projectFolder()); });
                rep.check (true, "trocar de padrão, por etapa: comando "_t + ms (tRun) + ", telas pendentes " + ms (tFlush) + ", pintar a janela "
                                     + ms (tPaint) + ", fila depois (com 1 ms de espera) " + ms (tQueue) + "; o sync inteiro do motor, à parte, "
                                     + ms (tSync));
            }

            // a janela da playlist por parte: cada filho visível escondido de cada vez, a diferença é o que ele custa
            {
                screen.showView (View::playlist);
                screen.flushPendingRefresh();
                shot (screen);
                const double whole = medianMs (3, [&] (int) { shot (screen); });
                std::vector<std::pair<double, juce::String>> parts;
                std::function<void (juce::Component&, int)> walk = [&] (juce::Component& c, int depth)
                {
                    for (auto* child : c.getChildren())
                    {
                        if (! child->isVisible() || child->getWidth() * child->getHeight() < 20000)
                            continue;

                        child->setVisible (false);
                        const double without = medianMs (3, [&] (int) { shot (screen); });
                        child->setVisible (true);
                        juce::String name = typeid (*child).name();
                        name = name.fromLastOccurrenceOf (":", false, false).fromLastOccurrenceOf (" ", false, false);
                        parts.push_back ({ whole - without, juce::String (depth) + " " + name + " " + juce::String (child->getWidth()) + "x"
                                                                + juce::String (child->getHeight()) });

                        if (depth < 3)
                            walk (*child, depth + 1);
                    }
                };
                walk (screen, 1);
                std::sort (parts.begin(), parts.end(), [] (auto& x, auto& y) { return x.first > y.first; });
                juce::StringArray top;

                for (size_t k = 0; k < parts.size() && k < 10; ++k)
                    top.add (parts[k].second + " " + ms (parts[k].first));

                rep.check (true, "a janela da playlist a 150% por parte ("_t + ms (whole) + " inteira; nível, classe, tamanho, custo): "
                                     + top.joinIntoString ("; "));
            }

            add ("redimensionar a janela (um passo do arrasto, pintado)"_t, medianMs (7, [&] (int i)
            {
                screen.setSize (host.getWidth() - 40 * (i % 2 + 1), host.getHeight() - 30 * (i % 2 + 1));
                shot (screen);
            }), 8.0);
            screen.setBounds (host.getLocalBounds());

            // rolar a playlist na vertical e os medidores tocando: o que o app repinta por quadro, na janela inteira
            {
                screen.showView (View::playlist);
                screen.flushPendingRefresh();
                PlaylistGrid* grid = nullptr;
                std::function<void (juce::Component&)> findGrid = [&] (juce::Component& c)
                {
                    for (auto* child : c.getChildren())
                    {
                        if (auto* g = dynamic_cast<PlaylistGrid*> (child))
                            grid = g;

                        findGrid (*child);
                    }
                };
                findGrid (screen);

                if (grid != nullptr)
                {
                    const juce::Point<float> middle ((float) grid->getWidth() * 0.5f, (float) grid->getHeight() * 0.5f);
                    const auto now = juce::Time::getCurrentTime();
                    const juce::MouseEvent e { juce::Desktop::getInstance().getMainMouseSource(), middle, juce::ModifierKeys(),
                                               juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                                               juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                                               juce::MouseInputSource::defaultTiltY, grid, grid, now, middle, now, 0, false };
                    double share = 0;
                    add ("rolar a playlist na vertical (um passo da rodinha, o que o app repinta)"_t, medianMs (9, [&] (int i)
                    {
                        recorder->dirty.clear();
                        juce::MouseWheelDetails w {};
                        w.deltaY = i % 2 == 0 ? -0.14f : 0.14f;
                        grid->mouseWheelMove (e, w);
                        share = paintDirty();
                    }), 8.0);
                    rep.check (true, "rolar a playlist: o app repinta "_t + pct (share) + " da janela por passo");
                }

                if (app.onTogglePanel && ! mixerWasOpen)
                    app.onTogglePanel ("mixer");

                screen.flushPendingRefresh();
                app.run ("transport.play", args ({}));
                pump (100);
                double share = 0;
                std::vector<double> frameMs;

                for (int i = 0; i < 12; ++i)   // a espera de 16 ms (os timers da agulha e dos medidores) fica fora da conta
                {
                    recorder->dirty.clear();
                    pump (16);
                    const double t0 = juce::Time::getMillisecondCounterHiRes();
                    share = paintDirty();
                    frameMs.push_back (juce::Time::getMillisecondCounterHiRes() - t0);
                }

                rep.check (true, "tocando: o transporte "_t + (app.isPlaying() ? "tocava" : "NÃO tocava (sem placa de som?)") + " durante a medida");
                std::sort (frameMs.begin(), frameMs.end());
                add ("tocando, com o mixer aberto (pintar o que agulha e medidores sujam num quadro)"_t, frameMs[frameMs.size() / 2], 8.0);
                app.run ("transport.stop", args ({}));

                if (app.onTogglePanel && ! mixerWasOpen)
                    app.onTogglePanel ("mixer");

                rep.check (true, "tocando: o app repinta "_t + pct (share) + " da janela por quadro");
            }

            // a divisória só aparece com o mixer aberto embaixo da tela de cima
            if (app.onTogglePanel && ! mixerWasOpen)
                app.onTogglePanel ("mixer");

            screen.flushPendingRefresh();
            juce::StretchableLayoutResizerBar* bar = nullptr;

            std::function<void (juce::Component&)> findBar = [&] (juce::Component& c)   // fica dentro de um painel, não na janela
            {
                for (auto* child : c.getChildren())
                {
                    if (auto* b = dynamic_cast<juce::StretchableLayoutResizerBar*> (child); b != nullptr && b->isVisible())
                        bar = b;

                    findBar (*child);
                }
            };
            findBar (screen);

            if (bar != nullptr && bar->isVisible())
            {
                const juce::Point<float> start (bar->getWidth() * 0.5f, bar->getHeight() * 0.5f);
                auto at = [bar, start] (float dy)
                {
                    const auto now = juce::Time::getCurrentTime();
                    const auto p = start.translated (0.0f, dy);
                    return juce::MouseEvent { juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier),
                                              juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                                              juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
                                              bar, bar, now, start, now, 1, dy != 0.0f };
                };
                bar->mouseDown (at (0.0f));
                add ("arrastar a divisória da janela (um passo, pintado)"_t, medianMs (7, [&] (int i)
                {
                    bar->mouseDrag (at (i % 2 == 0 ? -24.0f : 24.0f));
                    shot (screen);
                }), 8.0);
                bar->mouseDrag (at (0.0f));
                bar->mouseUp (at (0.0f));
            }
            else
            {
                rep.check (false, "divisória da janela: não apareceu nem com o mixer aberto"_t);
            }

            if (app.onTogglePanel && ! mixerWasOpen)
                app.onTogglePanel ("mixer");   // o mixer volta como estava

            screen.setCachedComponentImage (nullptr);
            host.removeChildComponent (&screen);
        }

        // o recado da barra de baixo
        {
            StatusBar status;
            host.addAndMakeVisible (status);
            status.setBounds (0, 0, host.getWidth(), 28);
            add ("recado na barra de baixo (mostrar e pintar a barra)"_t, medianMs (9, [&] (int i)
            {
                status.showInfo ("Nota em Mi4 " + juce::String (i));
                shot (status);
            }), 8.0);
            host.removeChildComponent (&status);
        }

        // o sampler de um canal do projeto
        {
            juce::String pad;

            for (auto& c : model.get().channels)
                if (pad.isEmpty() && c.kind == "sampler" && c.samplePath.isNotEmpty())
                    pad = c.id;

            if (pad.isNotEmpty())
            {
                add ("abrir o painel do sampler e pintar"_t, medianMs (3, [&] (int)
                {
                    SamplerPanel panel (app, pad);
                    host.addAndMakeVisible (panel);
                    panel.setSize (900, 520);
                    shot (panel);
                    host.removeChildComponent (&panel);
                }), 50.0);

                SamplerPanel panel (app, pad);
                host.addAndMakeVisible (panel);
                panel.setSize (900, 520);
                pump (30);
                add ("pintar o painel do sampler inteiro"_t, medianMs (5, [&] (int) { shot (panel); }), 8.0);
                host.removeChildComponent (&panel);
            }
        }

        // as páginas do synth
        {
            const auto added = app.run ("channel.addSynth");
            const auto synthCh = added.value["channel"].toString();

            if (auto* plugin = app.getProjector().synthFor (synthCh))
            {
                SynthEditor editor (app, *plugin);
                editor.setSize (SynthEditor::editorWidth, SynthEditor::editorHeight);
                host.addAndMakeVisible (editor);
                pump (30);
                double worst = 0.0;

                for (int page = 0; page < 4; ++page)
                    worst = juce::jmax (worst, medianMs (3, [&] (int) { editor.showPage (page + 1 == 4 ? 0 : page + 1); editor.showPage (page); shot (editor); }));

                add ("trocar de página no synth e pintar (a pior das páginas)"_t, worst, 50.0);
                add ("pintar o editor do synth inteiro (só ao abrir e trocar de página)"_t, medianMs (5, [&] (int) { shot (editor); }), 50.0);
                host.removeChildComponent (&editor);
            }

            if (added.ok)
                app.run ("edit.undo");
        }

        // o menu de efeitos
        {
            InsertPanel panel (app);
            host.addAndMakeVisible (panel);
            panel.setSize (360, 600);

            if (! model.get().mixer.empty())
                panel.setTrack (model.get().mixer[juce::jmin ((size_t) 1, model.get().mixer.size() - 1)].id);

            panel.refresh (model.get());
            add ("abrir o menu de efeitos (montar e mostrar)"_t, medianMs (5, [&] (int)
            {
                std::vector<std::function<void()>> actions;
                auto menu = panel.createAddMenu (0, actions);
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ 200, 200, 1, 1 }));
                juce::PopupMenu::dismissAllActiveMenus();
            }), 50.0);

            // o menu fecha pela fila de mensagens: sem isto ele fica aberto (modal) e recusa o que vier depois
            pump (100);
            juce::ModalComponentManager::getInstance()->cancelAllModalComponents();
            pump (50);
            host.removeChildComponent (&panel);
        }

        rep.check (juce::ModalComponentManager::getInstance()->getNumModalComponents() == 0, "nada modal ficou aberto depois das medidas"_t);
        std::sort (rows.begin(), rows.end(), [] (const Row& a, const Row& b) { return a.ms / a.goal > b.ms / b.goal; });

        // só medida (a #271): o que passa da meta vira uma PR própria, com o conserto e esta linha virando prova
        for (auto& r : rows)
            rep.check (true, r.what + ": " + ms (r.ms) + " (meta " + juce::String (juce::roundToInt (r.goal)) + " ms"
                                 + (r.ms > r.goal ? ", ACIMA DA META)" : ")"));
    }

    void runNoteTuneFrames (SelfTestContext& ctx)
    {
        auto& rep = ctx.rep;
        auto& app = ctx.app;
        constexpr double budget = 8.0, rate = 48000.0, seconds = 20.0;
        rep.section ("Fluidez: afinação nota a nota com uma voz de 20 s (arrastar todas, rolar)"_t);

        // a voz: uma nota a cada 0,3 s (0,25 s cantada), subindo e descendo uma escala; 8 harmônicos
        juce::AudioBuffer<float> voice (1, (int) (seconds * rate));
        voice.clear();
        const int scale[] = { 57, 59, 60, 62, 64, 65, 67, 69, 67, 65, 64, 62, 60, 59 };
        double phase = 0.0;

        for (int i = 0; i < voice.getNumSamples(); ++i)
        {
            const double t = i / rate, at = std::fmod (t, 0.3);
            const int note = (int) (t / 0.3);

            if (at > 0.25)
                continue;

            const double f0 = 440.0 * std::pow (2.0, (scale[note % 14] - 69) / 12.0);
            const double amp = juce::jmin (1.0, at / 0.02, (0.25 - at) / 0.02);
            phase = std::fmod (phase + juce::MathConstants<double>::twoPi * f0 / rate, juce::MathConstants<double>::twoPi * 1000.0);
            double x = 0.0;

            for (int h = 1; h <= 8; ++h)
                x += std::sin (phase * h) / h;

            voice.setSample (0, i, (float) (0.2 * amp * x));
        }

        const auto file = ctx.work.getChildFile ("fluidez-voz-20s.wav");
        bool written = false;
        {
            file.deleteFile();
            std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
            juce::WavAudioFormat wav;

            if (stream != nullptr)
                if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24)))
                    written = w->writeFromAudioSampleBuffer (voice, 0, voice.getNumSamples());
        }

        app.run ("project.new");
        const auto clip = app.run ("playlist.addItem", args ({ { "kind", "audio" }, { "path", file.getFullPathName() }, { "track", 1 }, { "start", 0 } }))
                              .value["item"].toString();

        theme::LookAndFeel laf;
        NoteTuneEditor editor (app, clip);   // fora da tela, como no autoteste da afinação
        editor.setLookAndFeel (&laf);
        editor.setSize (1600, 900);
        const bool ready = editor.waitForAnalysis (60000);
        const int count = (int) editor.shownNotes().size();
        rep.check (written && ready && count >= 30, "a voz analisada no editor: "_t + juce::String (count) + " notas");

        if (! ready || count < 30)
        {
            editor.setLookAndFeel (nullptr);
            return;
        }

        juce::Image canvas (juce::Image::ARGB, editor.getWidth(), editor.getHeight(), true, juce::SoftwareImageType());
        auto paint = [&] { juce::Graphics g (canvas); editor.paintEntireComponent (g, true); };

        // o canto redondo de antes nas notas grandes (25/12): o pixel junto ao canto fica com a cor do fundo da linha,
        // não com a da nota (o corte de 1 px pintava ali)
        {
            paint();
            const auto b = editor.noteBounds (count / 2);
            const int x = juce::roundToInt (b.getX()), y = juce::roundToInt (b.getY());
            const auto near = [] (juce::Colour p, juce::Colour q)
            {
                return std::abs (p.getRed() - q.getRed()) + std::abs (p.getGreen() - q.getGreen()) + std::abs (p.getBlue() - q.getBlue()) < 24;
            };
            const auto bg = canvas.getPixelAt (x - 3, y + 1), at = canvas.getPixelAt (x, y + 1), edge = canvas.getPixelAt (x + 8, y);
            rep.check (b.getHeight() > 12.0f && near (at, bg) && ! near (edge, bg),
                       "as notas grandes com o canto redondo: altura "_t + juce::String (b.getHeight(), 1) + " px, junto ao canto "
                           + at.toDisplayString (false) + " (fundo " + bg.toDisplayString (false) + ", borda " + edge.toDisplayString (false) + ")");

            // a 125% não pode haver emenda dentro da nota: a linha de cima, do canto direito até o meio, é toda da mesma cor
            {
                const auto shot = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.25f);
                auto wide = b;   // a mais larga à vista: a do meio pode ser curta

                for (int i = 0; i < count; ++i)
                    if (const auto c = editor.noteBounds (i); c.getWidth() > wide.getWidth() && editor.getLocalBounds().toFloat().contains (c))
                        wide = c;

                // a linha de cima por dentro, de um canto ao outro: as emendas ficam a 5 px de cada ponta
                const int left = juce::roundToInt (wide.getX()), right = juce::roundToInt (wide.getRight());
                const int row = juce::roundToInt ((wide.getY() + 3.0f) * 1.25f);
                const auto ref = shot.getPixelAt (juce::roundToInt (wide.getCentreX() * 1.25f), row);
                int odd = 0;

                for (int px = juce::roundToInt ((float) (left + 2) * 1.25f); px <= juce::roundToInt ((float) (right - 3) * 1.25f); ++px)
                    odd += near (shot.getPixelAt (px, row), ref) ? 0 : 1;

                rep.check (wide.getWidth() > 16.0f && wide.getHeight() > 12.0f && odd == 0, "as notas grandes a 125% sem emenda no canto: "_t + juce::String (odd)
                                                                                    + " pixels fora da cor da nota (nota de " + juce::String (wide.getWidth(), 0) + " px)");
            }

            // o contorno fantasma (a nota movida, alfa 0,6): o canto com a mesma força das linhas retas. O drawImageAt
            // multiplica pela opacidade da cor atual, e o canto já vem com o alfa dele: saía a 0,36
            {
                int pick = -1;

                for (int i = 0; i < count; ++i)
                    if (const auto c = editor.noteBounds (i); c.getWidth() > 16.0f && c.getHeight() > 12.0f && editor.getLocalBounds().toFloat().contains (c)
                                                              && (pick < 0 || c.getWidth() > editor.noteBounds (pick).getWidth()))
                        pick = i;

                if (pick >= 0)
                {
                    const auto was = editor.noteBounds (pick);
                    editor.selectNotes ({ pick });
                    const bool moved = editor.moveSelected (4.0f, false);
                    paint();
                    const int gx = juce::roundToInt (was.getX()), gy = juce::roundToInt (was.getY());
                    const int gw = juce::roundToInt (was.getRight()) - gx, gh = juce::roundToInt (was.getBottom()) - gy;
                    const auto line = canvas.getPixelAt (gx + 8, gy), corner = canvas.getPixelAt (gx + 4, gy), back = canvas.getPixelAt (gx - 3, gy + 1);

                    // a régua: o mesmo contorno desenhado direto (drawRoundedRectangle), na mesma cor, sobre o fundo de
                    // baixo do canto (o pixel da ponta, de fora do arco)
                    juce::Image ruler (juce::Image::ARGB, gw, gh, false, juce::SoftwareImageType());
                    {
                        juce::Graphics r (ruler);
                        r.fillAll (canvas.getPixelAt (gx, gy));
                        r.setColour (theme::colour::textFaint.withAlpha (0.6f));
                        r.drawRoundedRectangle (juce::Rectangle<float> (0.0f, 0.0f, (float) gw, (float) gh).reduced (0.5f), theme::metric::radiusSmall, 1.0f);
                    }
                    const auto want = ruler.getPixelAt (4, 0);
                    const auto close = [] (juce::Colour p, juce::Colour q)
                    {
                        return std::abs (p.getRed() - q.getRed()) <= 2 && std::abs (p.getGreen() - q.getGreen()) <= 2 && std::abs (p.getBlue() - q.getBlue()) <= 2;
                    };

                    if (moved)
                        app.run ("edit.undo");

                    editor.selectNotes ({});
                    paint();
                    rep.check (moved && ! near (line, back) && close (corner, want),
                               "o contorno da nota movida tem o canto igual ao drawRoundedRectangle (2 níveis por canal): canto "_t
                                   + corner.toDisplayString (false) + ", régua " + want.toDisplayString (false) + ", linha " + line.toDisplayString (false)
                                   + ", fundo " + back.toDisplayString (false));
                }
                else
                {
                    rep.check (false, "o contorno da nota movida: nenhuma nota grande à vista"_t);
                }
            }
        }
        auto mouseAt = [&editor] (juce::Point<float> p, int mods = 0)
        {
            const auto now = juce::Time::getCurrentTime();
            return juce::MouseEvent { juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | mods),
                                      juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                                      juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
                                      &editor, &editor, now, p, now, 1, false };
        };

        struct Frame { double cpu = 1.0e9, wall = 1.0e9; };
        // a mediana de n quadros (gesto e pintura); a melhor de 3 rodadas, como o CpuBudget
        auto frames = [&] (int n, std::function<void (int)> step)
        {
            Frame best;

            for (int round = 0; round < 3; ++round)
            {
                std::vector<double> cpu, wall;

                for (int i = 0; i < n; ++i)
                {
                    const auto w0 = nowMs();
                    const auto c0 = threadCpuMs();
                    step (i);
                    paint();
                    cpu.push_back (threadCpuMs() - c0);
                    wall.push_back (nowMs() - w0);
                }

                std::sort (cpu.begin(), cpu.end());
                std::sort (wall.begin(), wall.end());

                if (cpu[cpu.size() / 2] < best.cpu)
                    best = { cpu[cpu.size() / 2], wall[wall.size() / 2] };

                if (best.cpu <= budget)
                    break;
            }

            return best;
        };

        paint();   // aquece as fontes
        const auto full = frames (9, [] (int) {});
        // onde vai o tempo (24/12): a pintura por faixa de 100 px de altura, com os controles por cima
        auto bands = [&]
        {
            juce::StringArray parts;

            for (int y = 0; y < editor.getHeight(); y += 100)
            {
                const juce::Rectangle<int> band (0, y, editor.getWidth(), 100);
                parts.add (juce::String (y) + " " + ms (medianMs (5, [&] (int) { juce::Graphics g (canvas); g.reduceClipRegion (band); editor.paintEntireComponent (g, true); })));
            }

            return parts.joinIntoString (", ");
        };
        const auto bandsIdle = bands();

        std::set<int> all;
        for (int i = 0; i < count; ++i) all.insert (i);
        editor.selectNotes (all);
        const auto grab = editor.noteBounds (count / 2).getCentre();
        const float row = editor.noteBounds (count / 2).getHeight() / 0.78f;
        editor.mouseDown (mouseAt (grab));
        const auto drag = frames (12, [&] (int i) { editor.mouseDrag (mouseAt (grab + juce::Point<float> (0.0f, -row * (float) (i % 3 + 1)))); });
        const auto bandsDrag = bands();
        const double dragWork = medianMs (9, [&] (int i) { editor.mouseDrag (mouseAt (grab + juce::Point<float> (0.0f, -row * (float) (i % 3 + 1)))); });
        editor.mouseUp (mouseAt (grab));
        app.run ("edit.undo");

        juce::MouseWheelDetails w {};
        const auto scroll = frames (12, [&] (int i) { w.deltaY = i % 2 == 0 ? 0.14f : -0.14f; editor.mouseWheelMove (mouseAt (grab, 0), w); });

        auto line = [] (const char* what, const Frame& f)
        {
            return juce::String::fromUTF8 (what) + " " + ms (f.cpu) + " de CPU, " + ms (f.wall) + " no relógio";
        };

        // a 100, 125 e 150% (25/12): o editor pintado na escala a cada passo e o soltar do arrasto (com a pintura).
        // Só relatório: o que passar de 8 ms por quadro ou de 50 ms por ação vira conserto
        juce::StringArray scaleRows;
        {
            juce::Image scaled;
            auto paintAt = [&] (float s)
            {
                const int w = juce::roundToInt ((float) editor.getWidth() * s), h = juce::roundToInt ((float) editor.getHeight() * s);

                if (scaled.getWidth() != w || scaled.getHeight() != h)
                    scaled = juce::Image (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());

                juce::Graphics g (scaled);
                g.addTransform (juce::AffineTransform::scale (s));
                editor.paintEntireComponent (g, true);
            };
            // o que a janela pinta: só o sujo desde o último quadro (vazio = tudo), recortado em pixels da tela arredondados
            // para fora (ComponentPeer) e só depois na escala, por cima do quadro de antes
            auto paintDirtyAt = [&] (float s)
            {
                juce::RectangleList<int> device;

                for (auto& p : editor.lastDirtyParts())
                    device.add ((p.toFloat() * s).getSmallestIntegerContainer());

                editor.clearDirtyArea();

                if (device.isEmpty() || scaled.isNull())
                    return paintAt (s);

                juce::Graphics g (scaled);
                g.reduceClipRegion (device);
                g.addTransform (juce::AffineTransform::scale (s));
                editor.paintEntireComponent (g, true);
            };
            auto mark = [] (double v, double goal) { return ms (v) + (v > goal ? " (ACIMA DA META)" : ""); };

            for (const float s : { 1.0f, 1.25f, 1.5f })
            {
                paintAt (s);
                const double whole = medianMs (5, [&] (int) { paintAt (s); });
                editor.selectNotes (all);
                editor.mouseDown (mouseAt (grab));
                paintAt (s);
                editor.clearDirtyArea();
                const double dr = medianMs (9, [&] (int i) { editor.mouseDrag (mouseAt (grab + juce::Point<float> (0.0f, -row * (float) (i % 3 + 1)))); paintDirtyAt (s); });
                editor.mouseUp (mouseAt (grab));
                app.run ("edit.undo");
                // só o sujo de cada passo do arrasto, por cima do quadro de antes, fica igual ao editor pintado inteiro (25/12)
                {
                    int empty = 0;   // passo do arrasto sem nada sujo: o teste pintaria tudo e esconderia o repaint que falta
                    const auto stepDirty = [&] (const std::function<void()>& f, bool mustDirty = true)
                    {
                        f();
                        if (mustDirty && editor.lastDirtyParts().isEmpty()) ++empty;
                        paintDirtyAt (s);
                    };
                    int off = 0, part = 0;
                    juce::String where;
                    // três vizinhas e três distantes (o começo, o meio e o fim da voz), com um salto de uma oitava na altura
                    const std::vector<int> near { 2, 3, 4 }, far { 1, count / 2, count - 2 };   // o do meio é o que se pega

                    for (const auto* pick : { &near, &far })
                    {
                        editor.selectNotes (std::set<int> (pick->begin(), pick->end()));
                        paintAt (s);
                        editor.clearDirtyArea();
                        const auto at = editor.noteBounds ((*pick)[1]).getCentre();
                        stepDirty ([&] { editor.mouseDown (mouseAt (at)); }, false);
                        stepDirty ([&] { editor.mouseDrag (mouseAt (at + juce::Point<float> (0.0f, -row)));
                                         if (pick == &near) for (auto& p : editor.lastDirtyParts()) part += p.getWidth() * p.getHeight(); });
                        stepDirty ([&] { editor.mouseDrag (mouseAt (at + juce::Point<float> (0.0f, -3.0f * row))); });
                        stepDirty ([&] { editor.mouseDrag (mouseAt (at + juce::Point<float> (0.0f, -1.3f * row), juce::ModifierKeys::altModifier)); });
                        stepDirty ([&] { editor.mouseDrag (mouseAt (at + juce::Point<float> (0.0f, 12.0f * row))); });   // o salto
                        stepDirty ([&] { editor.mouseDrag (mouseAt (at + juce::Point<float> (0.0f, 2.0f * row))); });
                        const auto inc = scaled.createCopy();
                        paintAt (s);

                        for (int y = 0; y < inc.getHeight(); ++y)
                            for (int x = 0; x < inc.getWidth(); ++x)
                                if (inc.getPixelAt (x, y) != scaled.getPixelAt (x, y) && off++ < 3)
                                    where << " (" << juce::String ((float) x / s, 1) << ", " << juce::String ((float) y / s, 1) << (pick == &far ? " distantes" : "") << ")";

                        editor.mouseUp (mouseAt (at + juce::Point<float> (0.0f, 2.0f * row)));
                        app.run ("edit.undo");
                    }

                    const int editorPx = editor.getWidth() * editor.getHeight();
                    rep.check (part > 0 && part * 3 < editorPx, "afinação a "_t + juce::String (juce::roundToInt (s * 100.0f)) + "%: arrastar três notas suja "
                                                             + juce::String (juce::roundToInt (100.0 * part / editorPx)) + "% do editor (meta: menos de um terço)");
                    rep.check (off == 0 && empty == 0, "afinação a "_t + juce::String (juce::roundToInt (s * 100.0f)) + "%: pintando só o sujo do arrasto (vizinhas e distantes; "
                                         "na altura, fino com Alt, um salto de oitava e de volta) fica igual ao editor inteiro: " + juce::String (off) + " pixels diferentes"
                                         + where + (empty > 0 ? ", " + juce::String (empty) + " passos sem nada sujo" : juce::String()));
                }
                const double sc = medianMs (10, [&] (int i) { w.deltaY = i % 2 == 0 ? 0.14f : -0.14f; editor.mouseWheelMove (mouseAt (grab, 0), w); paintAt (s); });
                const double up = medianMs (5, [&] (int)
                {
                    editor.selectNotes (all);
                    editor.mouseDown (mouseAt (grab));
                    editor.mouseDrag (mouseAt (grab + juce::Point<float> (0.0f, -2.0f * row)));
                }, [&] (int)
                {
                    editor.mouseUp (mouseAt (grab + juce::Point<float> (0.0f, -2.0f * row)));
                    paintAt (s);
                }, [&] (int) { app.run ("edit.undo"); });
                scaleRows.add (juce::String (juce::roundToInt (s * 100.0f)) + "%: inteiro " + mark (whole, 50.0) + ", arrastar as " + juce::String (count) + " " + mark (dr, 8.0)
                               + ", rolar " + mark (sc, 8.0) + ", soltar o arrasto " + mark (up, 50.0));
            }
        }

        rep.check (true, line ("pintar o editor inteiro:", full));
        rep.check (true, "pintura por faixa de 100 px: parado "_t + bandsIdle + "; arrastando " + bandsDrag + "; o gesto sem pintar " + ms (dragWork));
        rep.check (drag.cpu <= budget, line ("arrastar as notas todas:", drag));
        rep.check (scroll.cpu <= budget, line ("rolar:", scroll));
        rep.check (true, "afinação nota a nota por escala (metas 8 ms por quadro e 50 ms ao abrir e ao soltar): "_t + scaleRows.joinIntoString ("; "));
        editor.setLookAndFeel (nullptr);
    }

    void runScreensFluidity (SelfTestContext& ctx)
    {
        auto& rep = ctx.rep;
        auto& app = ctx.app;
        auto& model = ctx.model;
        rep.section ("Fluidez das telas: rack, navegador de sons e Projetos (meta: 8 ms por quadro, nada acima de 50 ms)"_t);

        auto pumpUntil = [] (const std::function<bool()>& done, int timeoutMs)
        {
            const auto end = nowMs() + timeoutMs;

            while (! done())
            {
                if (nowMs() > end)
                    return false;

                pump (10);
            }

            return true;
        };

        theme::LookAndFeel laf;
        juce::Component host;
        host.setLookAndFeel (&laf);
        host.setSize (1920, 1080);
        const auto folder = ctx.work.getChildFile ("fluidez-telas");
        folder.deleteRecursively();
        folder.createDirectory();
        const auto one = folder.getChildFile ("um.wav");
        writeTone (one, 110.0, 0.05, 44100.0);

        // --- channel rack com 64 canais: um quadro do play é andar a agulha um passo e pintar as duas colunas
        {
            app.run ("project.new");

            {
                CommandRegistry::ScopedGesture gesture (app.getCommands(), "64 canais");

                while (model.get().channels.size() < 64)
                    if (! app.run ("channel.addSampler", args ({ { "path", one.getFullPathName() } })).ok)
                        break;
            }

            for (size_t i = 0; i < model.get().channels.size(); ++i)
                setGrid (app, model.get().channels[i].id, i % 2 == 0 ? "x...x...x...x..." : "..x...x.x...x.x.");

            pump (120);

            ChannelRack rack (app);
            host.addAndMakeVisible (rack);
            rack.refresh (model.get());
            rack.setBounds (0, 0, 1920, juce::jmax (1080, rack.getIdealHeight()));
            (void) rack.createComponentSnapshot (rack.getLocalBounds(), true, 1.0f);   // aquece as fontes

            int step = 0;
            const double frame = medianMs (48, [&] (int)
            {
                const auto before = rack.playheadColumn (step);
                step = (step + 1) % 16;
                rack.setPlayheadStep (step);
                (void) rack.createComponentSnapshot (before, true, 1.0f);
                (void) rack.createComponentSnapshot (rack.playheadColumn (step), true, 1.0f);
            });

            const double full = medianMs (5, [&] (int) { (void) rack.createComponentSnapshot (rack.getLocalBounds(), true, 1.0f); });
            rep.check (frame <= 8.0, "channel rack com "_t + juce::String ((int) model.get().channels.size()) + " canais: um quadro da agulha (andar um passo e "
                                         "pintar as duas colunas) " + ms (frame) + " (meta 8 ms); o rack inteiro " + ms (full));
            // o mouse cruzando os passos (achado N13 da pesquisa, 23/12): cada passo cruzado repinta o hover de antes e o
            // de agora. Antes, o rack inteiro (a medida de cima) a cada passo.
            auto moveTo = [&] (juce::Point<int> pos)
            {
                const auto now = juce::Time::getCurrentTime();
                const auto pf = pos.toFloat();
                rack.mouseMove (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pf, {},
                                                  juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                                                  juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                                                  juce::MouseInputSource::defaultTiltY, &rack, &rack, now, pf, now, 0, false));
            };

            int cell = 0;
            juce::Point<int> where (rack.playheadColumn (0).getX() + 19, theme::metric::toolbar + 20);
            moveTo (where);
            const double hover = medianMs (48, [&] (int)
            {
                const auto before = rack.hoverRepaintArea (where);
                cell = (cell + 1) % 64;
                where = { rack.playheadColumn (cell % 16).getX() + 19, theme::metric::toolbar + 20 + 40 * (cell / 4) };
                moveTo (where);
                (void) rack.createComponentSnapshot (before, true, 1.0f);
                (void) rack.createComponentSnapshot (rack.hoverRepaintArea (where), true, 1.0f);
            });
            rep.check (hover <= 8.0 && rack.hoverRepaintArea (where).getHeight() < rack.getHeight() / 4,
                       "o mouse cruzando um passo do rack repinta "_t + ms (hover) + " (meta 8 ms; antes, o rack inteiro)");

            savePng (rack, folder.getChildFile ("rack-64-canais.png"));
            host.removeChildComponent (&rack);
            app.run ("project.new");
        }

        // --- navegador de sons: abrir e rolar uma pasta com 3000 sons
        {
            const int n = 3000;
            const auto big = folder.getChildFile ("3000 sons");
            big.createDirectory();
            auto nameOf = [] (int i) { return "som " + juce::String (i).paddedLeft ('0', 4) + ".wav"; };

            for (int i = 0; i < n; ++i)
                one.copyFileTo (big.getChildFile (nameOf (i)));

            const auto last = big.getChildFile (nameOf (n - 1));

            SampleBrowser browser (app);
            host.addAndMakeVisible (browser);
            browser.setBounds (0, 0, 320, 900);
            pump (30);

            const auto t0 = nowMs();
            browser.showOnlyFolderForTest (big);
            const double open = nowMs() - t0;
            const bool listed = pumpUntil ([&] { return browser.rowOf (last) >= 0; }, 10000);
            const double shown = nowMs() - t0;

            // cada letra da busca, cada estrela e cada leitura de BPM refazem a lista
            const double rebuild = medianMs (7, [&] (int) { browser.setSearchForTest ({}); });

            auto& list = browser.getList();
            (void) list.createComponentSnapshot (list.getLocalBounds(), true, 1.0f);
            int row = 0;
            const double scroll = medianMs (21, [&] (int)
            {
                row = (row + 29) % n;
                list.scrollToEnsureRowIsOnscreen (row);
                (void) list.createComponentSnapshot (list.getLocalBounds(), true, 1.0f);
            });

            rep.check (listed && open <= 50.0, "abrir uma pasta com "_t + juce::String (n) + " sons segura a tela " + ms (open)
                                                   + " (meta 50 ms); a lista inteira aparece em " + ms (shown));
            rep.check (rebuild <= 8.0, "refazer a lista com a pasta aberta (cada letra da busca, cada estrela) "_t + ms (rebuild) + " (meta 8 ms)");
            rep.check (scroll <= 8.0, "rolar a lista e pintar a página "_t + ms (scroll) + " (meta 8 ms)");

            // abrir e fechar pastas não grava os ajustes no clique (24/12, achado N2): com a pasta de dados no OneDrive,
            // um tranco por clique. Uma gravação só, depois que os cliques param.
            {
                const int before = browser.settingsWritesForTest();

                for (int i = 0; i < 20; ++i)
                    browser.toggleFolderForTest (big);

                const int inClicks = browser.settingsWritesForTest() - before;
                pumpUntil ([&] { return browser.settingsWritesForTest() > before; }, 3000);
                pump (300);
                const int after = browser.settingsWritesForTest() - before;
                rep.check (inClicks == 0 && after == 1, "abrir e fechar a pasta 20 vezes grava os ajustes "_t + juce::String (inClicks)
                                                           + " vezes no clique e " + juce::String (after) + " depois (meta 0 e 1)");
                pumpUntil ([&] { return browser.rowOf (last) >= 0; }, 10000);
            }

            // a busca numa biblioteca de 50 mil sons (achado N7): o resultado de uma busca, depois que a digitação para
            {
                juce::Array<juce::File> many;
                many.ensureStorageAllocated (50000);

                for (int i = 0; i < 50000; ++i)
                    many.add (big.getChildFile ((i % 7 == 0 ? "kick " : "som ") + juce::String (i) + ".wav"));

                browser.setIndexForTest (std::move (many));
                const double search = medianMs (5, [&] (int i) { browser.setSearchForTest (i % 2 == 0 ? "kick 7" : "som 12"); });
                rep.check (search <= 50.0, "buscar em 50 mil sons "_t + ms (search) + " (meta 50 ms; digitando, a lista espera 150 ms sem tecla)");
                browser.setSearchForTest ({});
            }

            // o filtro de tom e BPM numa biblioteca de 50 mil sons já lidos (24/12, achados N7 e N8): cada aviso da leitura
            // refazia a lista copiando as 50 mil leituras e pondo os 50 mil caminhos em minúsculas
            if (auto* cache = app.soundInfo())
            {
                const auto ghosts = folder.getChildFile ("fantasmas");   // não existem: a leitura de cada um é instantânea
                juce::Array<juce::File> many;
                many.ensureStorageAllocated (50000);

                for (int i = 0; i < 50000; ++i)
                    many.add (ghosts.getChildFile ("loop " + juce::String (i) + ".wav"));

                const auto probe = many;
                browser.setIndexForTest (std::move (many));
                browser.setFilters (soundinfo::KeyFilter::any, soundinfo::BpmFilter::any, soundinfo::KindFilter::loops);
                const bool allRead = pumpUntil ([&]
                {
                    for (int i = 0; i < probe.size(); i += 997)
                        if (! cache->isSettled (probe.getReference (i)))
                            return false;

                    return cache->isSettled (probe.getLast()) && cache->pending() == 0;
                }, 180000);
                pump (1500);   // o último aviso da leitura refaz a lista
                const double filtered = medianMs (7, [&] (int) { browser.setSearchForTest ({}); });
                rep.check (allRead && filtered <= 8.0, "refazer a lista com o filtro ligado e 50 mil sons já lidos "_t + ms (filtered)
                                                           + " (meta 8 ms; a leitura avisa a cada 1 s" + (allRead ? juce::String (")") : juce::String ("; a leitura não terminou)")));
                browser.setFilters (soundinfo::KeyFilter::any, soundinfo::BpmFilter::any, soundinfo::KindFilter::any);
            }

            // o filtro guarda as leituras (N8): um loop exportado de novo como one-shot, relido pelo browser.info, sai do
            // "Só loops" (revisão de 24/12; antes, o filtro seguia com o BPM do loop velho)
            if (auto* cache = app.soundInfo())
            {
                const auto dir = folder.getChildFile ("troca");
                dir.createDirectory();
                const auto file = dir.getChildFile ("troca.wav");
                constexpr double rate = 44100.0;
                const double twoPi = juce::MathConstants<double>::twoPi;
                juce::Random noise (7);

                auto write = [&] (double seconds, const std::function<float (double)>& sample)
                {
                    juce::AudioBuffer<float> b (1, (int) (seconds * rate));

                    for (int i = 0; i < b.getNumSamples(); ++i)
                        b.setSample (0, i, sample (i / rate));

                    file.deleteFile();
                    std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (file);

                    if (auto w = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24)))
                        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                };

                // o loop de 120 BPM do autoteste da comunidade (uma batida a cada 0,5 s sobre um acorde)
                auto chord = [twoPi] (double t) { return 0.2 * std::sin (twoPi * 110.0 * t) + 0.1 * (std::sin (twoPi * 220.0 * t) + std::sin (twoPi * 261.63 * t) + std::sin (twoPi * 329.63 * t)); };
                write (4.0, [&] (double t)
                {
                    const double sinceBeat = std::fmod (t, 0.5);
                    const double hit = sinceBeat < 0.012 ? 0.8 * (noise.nextFloat() * 2.0 - 1.0) * (1.0 - sinceBeat / 0.012) : 0.0;
                    return (float) (chord (t) + hit);
                });

                browser.setIndexForTest ({ file });
                browser.setFilters (soundinfo::KeyFilter::any, soundinfo::BpmFilter::any, soundinfo::KindFilter::loops);
                const bool loopRead = cache->waitFor (file, 30000).isLoop();
                pump (600);
                browser.setSearchForTest ({});
                const bool shownAsLoop = browser.rowOf (file) >= 0;

                // o mesmo nome, agora um kick (one-shot)
                write (0.35, [&] (double t) { return (float) (0.9 * std::sin (twoPi * (55.0 + 120.0 * std::exp (-t * 40.0)) * t) * std::exp (-t * 12.0)); });
                const auto info = app.run ("browser.info", args ({ { "path", file.getFullPathName() }, { "wait", true } }));
                pump (600);
                browser.setSearchForTest ({});
                const bool gone = browser.rowOf (file) < 0;
                rep.check (loopRead && shownAsLoop && info.ok && ! (bool) info.value["loop"] && gone,
                           "o loop exportado de novo como one-shot sai do filtro \"Só loops\" depois de relido ("_t
                               + (loopRead && shownAsLoop ? "antes aparecia" : "o loop não apareceu antes") + "; depois "
                               + (gone ? "saiu" : "ficou com a leitura velha") + ")");
                browser.setFilters (soundinfo::KeyFilter::any, soundinfo::BpmFilter::any, soundinfo::KindFilter::any);
            }

            // trocar o índice no meio da leitura não espera o velho (24/12, achado N10): abrir e fechar o painel Sons
            // durante a leitura esperava o índice velho terminar as tags dos 50 mil sons
            // A melhor de 5 trocas (revisão de 24/12): uma preempção da máquina ou a criação da thread não reprovam
            // sozinhas; a espera pelo índice velho aparecia nas 5.
            {
                juce::Array<juce::File> first;

                for (int i = 0; i < 50000; ++i)
                    first.add (big.getChildFile ("Drums/Kits/Trap/kick snare hat 808 " + juce::String (i) + ".wav"));

                double restart = 1.0e9;
                bool done = true;

                for (int round = 0; round < 5; ++round)
                {
                    auto second = first;
                    second.removeLast();
                    browser.startIndexingForTest (first);
                    juce::Thread::sleep (5);   // o índice velho já está nas tags
                    const auto tSwap = nowMs();
                    browser.startIndexingForTest (std::move (second));
                    restart = std::min (restart, nowMs() - tSwap);
                    done = pumpUntil ([&] { return ! browser.isIndexingForTest(); }, 30000) && done;
                }

                pump (200);   // se um velho ainda entregasse, chegaria aqui
                rep.check (restart <= 8.0 && done && browser.indexSizeForTest() == 49999,
                           "trocar o índice de 50 mil sons no meio da leitura segura a tela "_t + ms (restart)
                               + " (a melhor de 5; meta 8 ms); fica o índice novo: " + juce::String (browser.indexSizeForTest()) + " sons (meta 49999)");
            }

            browser.showOnlyFolderForTest ({});
            host.removeChildComponent (&browser);
        }

        // --- o cache de BPM e tom gravando 100 mil sons não segura a lista (24/12, achado N9): a gravação copiava tudo
        // segurando a trava que a lista pega a cada linha pintada
        {
            const auto dir = folder.getChildFile ("cache-100mil");
            dir.createDirectory();
            const auto cacheFile = dir.getChildFile ("sons.json");
            const auto base = dir.getFullPathName().replace ("\\", "\\\\");
            const char* sep = juce::File::getSeparatorChar() == '\\' ? "\\\\" : "/";   // a barra do Windows, escapada no JSON
            juce::MemoryOutputStream json;
            json << "{\"format\":\"whynot-sons\",\"version\":1,\"sounds\":[";

            for (int i = 0; i < 100000; ++i)
                json << (i > 0 ? "," : "") << "{\"path\":\"" << base << sep << "som " << i << ".wav\",\"stamp\":\"1 2\",\"readable\":true,"
                     << "\"seconds\":2.0,\"bpm\":120,\"bpmSource\":\"nome\",\"root\":9,\"major\":false,\"note\":false,"
                     << "\"keySource\":\"nome\",\"role\":\"loop\",\"print\":[0.1,0.2,0.3,0.4,0.5,0.6,0.7,0.8,0.9,0.1,0.2,0.3,0.4,0.5,0.6,0.7]}";

            json << "]}";
            const bool written = cacheFile.replaceWithText (json.toString());
            SoundInfoCache cache (cacheFile);
            const auto probe = dir.getChildFile ("som 777.wav");
            const bool loaded = cache.find (probe).has_value();

            // o pior caso de cada gravação; vale a melhor de 3 (revisão de 24/12): uma preempção da máquina no meio de
            // ~400 mil consultas não reprova sozinha, e a cópia segurando a trava aparecia nas 3
            double worst = 1.0e9;
            int probes = 0;
            bool savedAll = true;

            for (int round = 0; round < 3; ++round)
            {
                cacheFile.deleteFile();   // sem o arquivo, o save() grava tudo de novo
                std::atomic<bool> saved { false };
                std::thread saver ([&] { cache.save(); saved = true; });
                double roundWorst = 0.0;

                while (! saved)
                {
                    const auto t0 = nowMs();
                    (void) cache.find (probe);
                    roundWorst = std::max (roundWorst, nowMs() - t0);
                    ++probes;
                }

                saver.join();
                worst = std::min (worst, roundWorst);
                savedAll = savedAll && cacheFile.existsAsFile();
            }

            rep.check (written && loaded && savedAll && probes > 3 && worst <= 8.0,
                       "o cache gravando 100 mil sons: a consulta de uma linha da lista espera no pior caso "_t + ms (worst)
                           + " (a melhor de 3 gravações; meta 8 ms; " + juce::String (probes) + " consultas nas 3)");
        }

        // --- a prévia do navegador decodifica o som (até 30 s) antes de tocar
        {
            const auto longFile = folder.getChildFile ("30s.wav");
            writeTone (longFile, 220.0, 30.0, 44100.0);
            PreviewPlayer player;
            auto& formats = app.getEngine().getAudioFileFormatManager().readFormatManager;
            const double t = medianMs (3, [&] (int) { player.play (longFile, formats); player.stop(); });

            // achado N1 (23/12): um MP3 e um FLAC de 5 min, como os que vêm da internet (a prévia lê os 30 s do começo)
            const auto fiveMin = folder.getChildFile ("5min.wav"), mp3 = folder.getChildFile ("5min.mp3"), flac = folder.getChildFile ("5min.flac");
            writeTone (fiveMin, 330.0, 300.0, 44100.0);
            const bool mp3Ok = mp3EncoderAvailable() && encodeMp3 (fiveMin, mp3, {}).wasOk();
            bool flacOk = false;

            if (juce::AudioFormatReader* r = formats.createReaderFor (fiveMin))
            {
                std::unique_ptr<juce::AudioFormatReader> reader (r);
                flac.deleteFile();
                std::unique_ptr<juce::OutputStream> stream (flac.createOutputStream().release());
                juce::FlacAudioFormat flacFormat;
                auto w = flacFormat.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (44100.0).withNumChannels (2).withBitsPerSample (16));
                flacOk = w != nullptr && w->writeFromAudioReader (*reader, 0, -1);
            }

            const double tMp3 = mp3Ok ? medianMs (3, [&] (int) { player.play (mp3, formats); player.stop(); }) : -1.0;
            const double tFlac = flacOk ? medianMs (3, [&] (int) { player.play (flac, formats); player.stop(); }) : -1.0;
            rep.check (true, "prévia (decodificar os 30 s do começo, o que o previewFile faz na thread da tela): WAV de 30 s "_t + ms (t)
                                 + ", MP3 de 5 min " + (mp3Ok ? ms (tMp3) : juce::String ("sem LAME"))
                                 + ", FLAC de 5 min " + (flacOk ? ms (tFlac) : juce::String ("não gravou")));

            // agora a tela só pede: o clique volta logo, a leitura chega depois, e o clique de antes é cancelado
            if (mp3Ok && flacOk)
            {
                SampleBrowser browser (app);
                host.addAndMakeVisible (browser);
                std::vector<std::pair<juce::File, int>> got;
                browser.onPreviewDecodedForTest = [&] (const juce::File& f, int samples, double) { got.push_back ({ f, samples }); };

                const auto t0 = nowMs();
                browser.previewFileForTest (flac);   // a seta passou pelo FLAC e parou no MP3
                browser.previewFileForTest (mp3);
                const double click = nowMs() - t0;
                const bool arrived = pumpUntil ([&] { return ! got.empty(); }, 10000);
                const double ready = nowMs() - t0;
                pump (300);   // o FLAC, se não fosse cancelado, chegaria aqui

                rep.check (click <= 50.0 && arrived && got.size() == 1 && got[0].first == mp3 && got[0].second >= (int) (29.0 * 44100.0),
                           "clicar num MP3 de 5 min segura a tela "_t + ms (click) + " (meta 50 ms; antes " + ms (tMp3)
                               + "); os 30 s chegam, lidos fora da tela, em " + ms (ready) + ", e o FLAC clicado antes foi cancelado");
                host.removeChildComponent (&browser);
            }
        }

        // --- Projetos com 200 projetos
        if (auto* lib = app.library())
        {
            const int n = 200;
            const auto projects = folder.getChildFile ("projetos");
            projects.createDirectory();
            auto nameOf = [] (int i) { return "projeto " + juce::String (i).paddedLeft ('0', 3) + ".wnl"; };
            app.run ("project.new");
            const bool saved = app.saveProject (projects.getChildFile (nameOf (0))).wasOk();

            for (int i = 1; i < n; ++i)
                projects.getChildFile (nameOf (0)).copyFileTo (projects.getChildFile (nameOf (i)));

            app.run ("project.new");
            const auto oldRoots = lib->getRoots();
            lib->setRoots ({ projects });
            const auto t0 = nowMs();
            lib->refresh();
            const bool scanned = pumpUntil ([lib] { return ! lib->isScanning(); }, 15000);
            const double scan = nowMs() - t0;

            {
                const auto t1 = nowMs();
                ProjectsView view (lib);
                host.addAndMakeVisible (view);
                view.setBounds (0, 0, 1280, 700);
                (void) view.createComponentSnapshot (view.getLocalBounds(), true, 1.0f);
                const double openView = nowMs() - t1;
                pumpUntil ([lib] { return ! lib->isScanning(); }, 15000);

                const double page = medianMs (9, [&] (int i)
                {
                    view.selectProject (projects.getChildFile (nameOf ((i * 23) % n)));
                    (void) view.createComponentSnapshot (view.getLocalBounds(), true, 1.0f);
                });

                rep.check (saved && scanned && openView <= 50.0, "Projetos com "_t + juce::String (n) + " projetos: a leitura das pastas (fora da tela) "
                                                                     + ms (scan) + "; abrir a tela e pintar " + ms (openView) + " (meta 50 ms); "
                                                                     "descer na lista e pintar a tela " + ms (page));
                host.removeChildComponent (&view);
            }

            lib->setRoots (oldRoots);
            lib->refresh();
            pumpUntil ([lib] { return ! lib->isScanning(); }, 15000);
        }

        host.setLookAndFeel (nullptr);
    }
} // namespace

void runFluiditySelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Fluidez: projeto grande (28 canais, 162 blocos, 6 trilhas com efeitos)"_t);

    const auto folder = ctx.work.getChildFile ("fluidez");
    folder.createDirectory();
    const auto toneFile = folder.getChildFile ("tom-4s.wav");
    rep.check (writeTone (toneFile, 220.0, 4.0, 44100.0), "WAV de 4 s para os clipes de áudio"_t);

    const auto t0 = nowMs();
    const bool built = buildBigProject (ctx, toneFile);
    pump (120);   // a remontagem do motor que o gesto deixou para depois
    const double buildMs = nowMs() - t0;

    const auto& p = model.get();
    int notes = 0, steps = 0;

    for (auto& pat : p.patterns)
    {
        for (auto& [id, list] : pat.notes)   notes += (int) list.size();
        for (auto& [id, list] : pat.steps)   for (auto& s : list) steps += s.on ? 1 : 0;
    }

    int inserts = 0;

    for (auto& m : p.mixer)
        inserts += (int) m.inserts.size();

    rep.check (built && p.channels.size() >= 29 && p.playlistItems.size() == 162 && inserts >= 14,
               juce::String ((int) p.channels.size()) + " canais (com o de áudio), "_t + juce::String ((int) p.patterns.size()) + " padrões, "_t
                   + juce::String (steps) + " passos ligados, " + juce::String (notes) + " notas, " + juce::String ((int) p.playlistItems.size())
                   + " blocos, " + juce::String ((int) p.mixer.size()) + " trilhas de mixer, " + juce::String (inserts) + " efeitos; montado em "
                   + ms (buildMs));

    //--------------------------------------------------------------------------
    // toJson, ler, abrir e salvar
    const auto json = wnl::toJson (p);
    const double tJson = medianMs (9, [&] (int) { (void) wnl::toJson (model.get()); });
    const double tRead = medianMs (9, [&] (int) { Project q; (void) wnl::fromJson (json, q); });
    const double tNormalise = medianMs (9, [&] (int) { Project q = model.get(); wnl::normalise (q); });

    rep.check (json.length() > 50000, "toJson "_t + ms (tJson) + " para " + juce::String (json.getNumBytesAsUTF8() / 1024) + " KB (2 por comando), ler "
                                      + ms (tRead) + ", normalise com cópia "_t + ms (tNormalise));

    const auto projectFile = folder.getChildFile ("Grande.wnl");
    projectFile.deleteFile();
    const double tSaveFirst = medianMs (1, [&] (int) { app.run ("project.save", args ({ { "path", projectFile.getFullPathName() } })); });
    const double tSave = medianMs (5, [&] (int) { app.run ("project.save", args ({ { "path", projectFile.getFullPathName() } })); });
    const double tOpen = medianMs (3, [&] (int) { app.run ("project.open", args ({ { "path", projectFile.getFullPathName() } })); });
    pump (50);

    rep.check (projectFile.existsAsFile() && model.get().playlistItems.size() == 162,
               "salvar "_t + ms (tSave) + " (o primeiro, que copia os samples para a pasta: " + ms (tSaveFirst) + "), abrir de novo o mesmo "
                   + ms (tOpen) + " (o motor já está montado)");

    // do zero: o motor monta as 60 trilhas, os plugins e os clipes de novo
    std::vector<double> cold;

    for (int i = 0; i < 2; ++i)
    {
        app.run ("project.new");
        pump (20);
        const auto start = nowMs();
        app.run ("project.open", args ({ { "path", projectFile.getFullPathName() } }));
        cold.push_back (nowMs() - start);
    }

    pump (50);
    rep.check (model.get().playlistItems.size() == 162, "abrir o projeto grande com outro aberto antes: "_t + ms (cold[0]) + " e " + ms (cold[1]));

    //--------------------------------------------------------------------------
    // Comandos comuns, cada um um passo de desfazer, com a remontagem do motor
    RestartProbe probe (app.getEdit());
    const auto& q = model.get();
    const auto kick = q.channels.front().id;
    const auto bassId = q.channels.size() > 4 ? q.channels[4].id : kick;
    const auto itemId = q.playlistItems.front().id;
    const int itemStart = q.playlistItems.front().start;
    juce::String volumeTrack;

    for (auto& m : q.mixer)
        if (! m.isMaster() && volumeTrack.isEmpty())
            volumeTrack = m.id;

    struct Timed { double ms = 0.0; bool rebuilds = false; };

    auto timeCommand = [&] (int n, std::function<void (int)> runOne)
    {
        Timed t;
        std::vector<double> times;

        for (int i = 0; i < n; ++i)
        {
            probe.settle();
            const auto start = nowMs();
            runOne (i);
            times.push_back (nowMs() - start);
            t.rebuilds = t.rebuilds || probe.pending();
        }

        std::sort (times.begin(), times.end());
        t.ms = times[times.size() / 2];
        probe.settle();
        return t;
    };

    auto stepToggle = [&] (int i) { app.run ("steps.set", args ({ { "channel", kick }, { "index", 1 + 2 * (i % 7) }, { "on", i % 2 == 0 } })); };
    auto addNote = [&] (int i) { addNotes (app, bassId, { noteVar (8.0 + i * 0.25, 0.25, 48 + i % 12, false) }); };
    auto moveBlock = [&] (int i) { app.run ("playlist.updateItem", args ({ { "item", itemId }, { "start", itemStart + ((i % 2) + 1) * ticksPerStep } })); };
    auto setVolume = [&] (int i) { app.run ("mixer.setVolume", args ({ { "track", volumeTrack }, { "db", -3.0 - 0.5 * (i % 5) } })); };

    app.run ("transport.setSongMode", args ({ { "on", false } }));
    const auto patStep = timeCommand (11, stepToggle);
    const auto patNote = timeCommand (11, addNote);
    const auto patVolume = timeCommand (11, setVolume);

    app.run ("transport.setSongMode", args ({ { "on", true } }));
    const auto songStep = timeCommand (11, stepToggle);
    const auto songMove = timeCommand (11, moveBlock);
    const auto songVolume = timeCommand (11, setVolume);

    auto yesNo = [] (bool b) { return b ? juce::String ("refaz o grafo") : juce::String ("não refaz o grafo"_t); };

    rep.check (true, "PAT: steps.set "_t + ms (patStep.ms) + " (" + yesNo (patStep.rebuilds) + "), pianoroll.addNotes " + ms (patNote.ms) + " ("
                         + yesNo (patNote.rebuilds) + "), mixer.setVolume " + ms (patVolume.ms) + " (" + yesNo (patVolume.rebuilds) + ")");
    rep.check (true, "SONG: steps.set "_t + ms (songStep.ms) + " (" + yesNo (songStep.rebuilds) + "), mover bloco " + ms (songMove.ms) + " ("
                         + yesNo (songMove.rebuilds) + "), mixer.setVolume " + ms (songVolume.ms) + " (" + yesNo (songVolume.rebuilds) + ")");
    rep.check (! patVolume.rebuilds && ! songVolume.rebuilds, "mexer no volume durante a música não refaz o grafo do Tracktion"_t);

    // a remontagem do motor sozinha, sem nada mudado (a conta de reconciliar o projeto inteiro)
    const double tSyncIdle = medianMs (9, [&] (int) { app.getProjector().sync (model.get(), model.projectFolder()); });

    rep.check (true, "motor: reconciliar o projeto inteiro sem mudança "_t + ms (tSyncIdle));

    //--------------------------------------------------------------------------
    // Paint das telas, numa área de 1920x1080, fora da tela
    theme::LookAndFeel laf;
    juce::Component host;
    host.setLookAndFeel (&laf);
    host.setSize (1920, 1080);

    juce::Component blank;
    blank.setSize (1920, 1080);
    const double tBlank = medianMs (5, [&] (int) { (void) blank.createComponentSnapshot (blank.getLocalBounds(), true, 1.0f); });

    struct ViewTimes { double refresh = 0, full = 0, column = 0, row = 0, full2x = 0, column2x = 0; };

    auto timeView = [&] (juce::Component& view, std::function<void()> refresh, const char* png)
    {
        ViewTimes t;
        host.addAndMakeVisible (view);
        view.setBounds (host.getLocalBounds());
        refresh();
        pump (30);
        (void) view.createComponentSnapshot (view.getLocalBounds(), true, 1.0f);   // aquece os caches de fonte

        t.refresh = medianMs (7, [&] (int) { refresh(); });
        t.full = medianMs (5, [&] (int) { (void) view.createComponentSnapshot (view.getLocalBounds(), true, 1.0f); });
        t.column = medianMs (15, [&] (int i) { (void) view.createComponentSnapshot ({ 700 + 9 * i, 0, 5, view.getHeight() }, true, 1.0f); });

        // Retina (2x): no Mac, com o CoreGraphics padrão, a agulha, o transporte e os medidores sujos no mesmo quadro
        // viram um retângulo só, e a tela pinta inteira a cada VBlank. Inteira = o quadro de antes; coluna = o de agora.
        t.full2x = medianMs (3, [&] (int) { (void) view.createComponentSnapshot (view.getLocalBounds(), true, 2.0f); });
        t.column2x = medianMs (9, [&] (int i) { (void) view.createComponentSnapshot ({ 700 + 9 * i, 0, 5, view.getHeight() }, true, 2.0f); });

        // uma linha de 40 px na largura toda: o que um clique num passo repinta no rack (antes, o rack inteiro)
        t.row = medianMs (9, [&] (int) { (void) view.createComponentSnapshot ({ 0, theme::metric::toolbar, view.getWidth(), 40 }, true, 1.0f); });

        if (png != nullptr)
            savePng (view, folder.getChildFile (png));

        host.removeChildComponent (&view);
        return t;
    };

    const auto& big = model.get();
    Playlist list (app);
    PianoRoll roll (app);
    ChannelRack rack (app);
    MixerView mixerView (app);
    roll.setChannel (bassId);

    const auto tList = timeView (list, [&] { list.refresh (big); }, "fluidez-playlist.png");

    // trocar de padrão (25/12): a grade não repinta quando só o padrão atual muda (55 ms a 150% na janela cheia), e
    // repinta quando muda qualquer coisa que ela desenha. Um CachedComponentImage na grade anota os repaint()
    {
        PlaylistGrid* grid = nullptr;

        for (auto* c : list.getChildren())
            if (auto* g = dynamic_cast<PlaylistGrid*> (c))
                grid = g;

        struct Flag : juce::CachedComponentImage
        {
            bool hit = false;
            void paint (juce::Graphics&) override {}
            bool invalidateAll() override { hit = true; return true; }
            bool invalidate (const juce::Rectangle<int>&) override { hit = true; return true; }
            void releaseResources() override {}
        };

        if (grid != nullptr && big.patterns.size() >= 2 && ! big.channels.empty() && ! big.playlistItems.empty() && ! big.playlistTracks.empty())
        {
            auto* flag = new Flag();
            grid->setCachedComponentImage (flag);   // a grade fica dona; sai antes de pintar de novo
            list.refresh (big);
            const auto repaints = [&] (const Project& q) { flag->hit = false; list.refresh (q); return flag->hit; };

            auto other = big;
            other.currentPattern = big.patterns[big.currentPattern == big.patterns[0].id ? 1 : 0].id;
            const bool quiet = ! repaints (other);
            list.refresh (big);

            juce::StringArray missed;
            const auto expect = [&] (const char* what, std::function<void (Project&)> change)
            {
                auto q = big;
                change (q);

                if (! repaints (q))
                    missed.add (juce::String::fromUTF8 (what));

                list.refresh (big);
            };
            expect ("bloco movido", [] (Project& q) { q.playlistItems[0].start += 96; });
            expect ("bloco mudo", [] (Project& q) { q.playlistItems[0].muted = ! q.playlistItems[0].muted; });
            expect ("nome do padrão", [] (Project& q) { q.patterns[0].name += "x"; });
            expect ("cor do canal", [] (Project& q) { q.channels[0].colour = q.channels[0].colour == "#123456" ? "#654321" : "#123456"; });
            expect ("nome do canal", [] (Project& q) { q.channels[0].name += "x"; });
            expect ("notas do padrão (a miniatura)", [] (Project& q)
            {
                auto& notes = q.patterns[0].notes[q.channels[0].id];
                notes.push_back (notes.empty() ? Note {} : notes.back());
                notes.back().start += 24;
            });
            expect ("raia muda", [] (Project& q) { q.playlistTracks[0].muted = ! q.playlistTracks[0].muted; });
            expect ("raia em solo", [] (Project& q) { q.playlistTracks[0].solo = ! q.playlistTracks[0].solo; });
            expect ("cor da raia", [] (Project& q) { q.playlistTracks[0].colour = "#abcdef"; });
            expect ("automação", [] (Project& q)
            {
                if (q.automation.empty())
                    q.automation.push_back ({});

                q.automation[0].points.push_back ({ 96, 0.5f, 0.0f });
            });
            expect ("marcador", [] (Project& q) { q.markers.push_back ({}); });
            expect ("andamento", [] (Project& q) { q.bpm += 1.0; });
            expect ("punch", [] (Project& q) { q.punchOn = ! q.punchOn; });

            // com a playlist vazia o nome do pincel aparece na grade ("Clique na grade para colocar ..."): aí repinta
            {
                auto emptyA = big, emptyB = other;
                emptyA.playlistItems.clear();
                emptyB.playlistItems.clear();
                list.refresh (emptyA);

                if (! repaints (emptyB))
                    missed.add ("o pincel na grade vazia"_t);

                list.refresh (big);
            }

            // a entrada de gravação (no cabeçalho da raia armada) não está no projeto: pelos dois caminhos
            if (auto* rec = app.recorder())
            {
                const auto was = rec->settings();
                rec->setInput (was.firstInput == 1 ? 2 : 1, was.stereo);

                if (! repaints (big))
                    missed.add ("entrada de gravação (pelo refresh, como no playlist.setLaneInput)"_t);

                rec->setInput (was.firstInput, ! was.stereo);
                flag->hit = false;
                list.checkRecordInput();

                if (! flag->hit)
                    missed.add ("entrada de gravação (pelo timer da janela, como no record.setInput)"_t);

                rec->setInput (was.firstInput, was.stereo);
                list.checkRecordInput();
            }
            else
            {
                missed.add ("entrada de gravação: sem gravador neste teste"_t);
            }

            // o grupo de takes aberto por código (setGroupOpen): o refresh compararia com os grupos já trocados
            {
                auto takes = big;
                takes.playlistItems[0].takeGroup = "tg_fluidez";
                takes.playlistItems[0].take = 1;
                list.refresh (takes);
                flag->hit = false;
                grid->setGroupOpen ("tg_fluidez", true);

                if (! flag->hit)
                    missed.add ("grupo de takes aberto por código"_t);

                grid->setGroupOpen ("tg_fluidez", false);
                list.refresh (big);
            }

            const double same = medianMs (9, [&] (int i) { list.refresh (i % 2 == 0 ? other : big); });
            grid->setCachedComponentImage (nullptr);
            list.refresh (big);

            rep.check (quiet, "trocar só o padrão atual não repinta a grade da playlist (a barra com o pincel repinta à parte)"_t);
            rep.check (missed.isEmpty(), "a grade repinta quando muda o que ela desenha (17 casos)"_t
                                             + (missed.isEmpty() ? juce::String() : ": faltou " + missed.joinIntoString (", ")));
            rep.check (true, "atualizar a playlist do projeto grande trocando o padrão (com a comparação do projeto): "_t + ms (same));
        }
        else
        {
            rep.check (false, "trocar de padrão sem repintar a grade: o projeto grande não tem o que o teste precisa"_t);
        }
    }
    const auto tRoll = timeView (roll, [&] { roll.refresh (big); }, "fluidez-pianoroll.png");
    const auto tRack = timeView (rack, [&] { rack.refresh (big); }, "fluidez-rack.png");
    const auto tMixer = timeView (mixerView, [&] { mixerView.refresh (big); }, "fluidez-mixer.png");

    auto line = [&] (const char* name, const ViewTimes& t)
    {
        return juce::String::fromUTF8 (name) + ": atualizar " + ms (t.refresh) + ", pintar inteira " + ms (t.full) + ", coluna da agulha " + ms (t.column);
    };

    rep.check (true, "1920x1080 (o snapshot vazio custa "_t + ms (tBlank) + "). " + line ("playlist", tList));
    rep.check (true, line ("piano roll", tRoll));
    rep.check (true, line ("channel rack", tRack) + "; uma linha (o clique num passo) " + ms (tRack.row));
    rep.check (true, line ("mixer", tMixer));
    rep.check (true, "Retina (2x), por quadro da agulha: playlist inteira "_t + ms (tList.full2x) + ", só a coluna " + ms (tList.column2x)
                       + "; mixer inteiro " + ms (tMixer.full2x) + " (o quadro tem 16,7 ms a 60 Hz e 8,3 ms a 120 Hz)");

    runUnmeasured (ctx, host);   // fluido-piano-roll, 25/12
    host.setLookAndFeel (nullptr);

    //--------------------------------------------------------------------------
    // O toJson novo escreve o texto direto; tem de sair igual ao de antes, byte a byte
    rep.section ("Fluidez: toJson igual ao de antes, byte a byte"_t);
    {
        juce::String where;
        const auto tricky = trickyProject();
        rep.check (sameJson (tricky, where), "projeto com tudo do .wnl (synth, piano, VST3, automação, punch, aspas, barras, controles, "
                                             "acentos, emoji, id vazio, padrão vazio, parâmetros desconhecidos) "_t + where);

        Project reread;
        rep.check (wnl::fromJson (wnl::toJson (tricky), reread).wasOk() && wnl::toJson (reread) == wnl::toJsonReference (reread),
                   "o mesmo projeto lido de volta e escrito de novo"_t);

        Project nothing;
        rep.check (sameJson (nothing, where) && sameJson (big, where), "projeto vazio e o projeto grande "_t + where);

        // todos os .wnl que as outras áreas do autoteste gravaram (esticar, gravação, synth, piano...)
        int files = 0, equal = 0;
        juce::StringArray different;

        for (const auto& entry : juce::RangedDirectoryIterator (ctx.work, true, "*.wnl"))
        {
            Project loaded;

            if (wnl::load (entry.getFile(), loaded).failed())
                continue;

            ++files;

            if (sameJson (loaded, where))
                ++equal;
            else
                different.add (entry.getFile().getFileName() + " " + where);
        }

        rep.check (files >= 1 && equal == files, juce::String (equal) + " de " + juce::String (files) + " projetos do autoteste iguais "
                                                     + different.joinIntoString ("; "));

        // os dois escritores intercalados na mesma rodada (TimingKit.h)
        const auto fastVsReference = medianRatio (3, [&] (int) { (void) wnl::toJson (big); }, [&] (int) { (void) wnl::toJsonReference (big); });
        rep.check (fastVsReference.ratio < 1.0, "toJson do projeto grande: antes "_t + ms (fastVsReference.b) + ", agora " + ms (fastVsReference.a)
                                                    + " (" + juce::String (fastVsReference.b / juce::jmax (0.001, fastVsReference.a), 1) + " vezes mais rápido, na mesma rodada)");
    }

    //--------------------------------------------------------------------------
    // O som não pode falhar enquanto se edita: o Tracktion reconhece o clipe pelo id ao refazer o grafo
    rep.section ("Fluidez: editar durante a música mantém os clipes (o som segue)"_t);
    {
        app.run ("transport.setSongMode", args ({ { "on", true } }));
        pump (20);
        const auto bass = model.get().channels.size() > 4 ? model.get().channels[4].id : juce::String();
        const auto before = clipIds (app, bass);

        app.run ("steps.set", args ({ { "channel", bass }, { "index", 3 }, { "on", true } }));
        const auto afterStep = clipIds (app, bass);
        rep.check (! before.empty() && afterStep == before,
                   "um passo novo no 808: os "_t + juce::String ((int) before.size()) + " clipes dele são os mesmos (mesmo id), reescritos no lugar");

        addNotes (app, bass, { noteVar (2.0, 0.5, 41, false) });
        rep.check (clipIds (app, bass) == before, "uma nota nova no piano roll: os mesmos clipes"_t);

        const auto& items = model.get().playlistItems;
        const auto moved = items[5].id;
        const int movedStart = items[5].start;
        app.run ("playlist.updateItem", args ({ { "item", moved }, { "start", movedStart + ticksPerBar4 * 20 } }));
        const auto afterMove = clipIds (app, bass);
        rep.check (kept (before, afterMove) + 1 >= (int) afterMove.size(),
                   "mover um bloco: "_t + juce::String (kept (before, afterMove)) + " de " + juce::String ((int) afterMove.size())
                       + " clipes do 808 ficam com o mesmo id (antes, todos eram refeitos)");

        app.run ("edit.undo");
        app.run ("edit.undo");
        app.run ("edit.undo");
        pump (20);
        rep.check (model.get().findItem (moved) != nullptr && model.get().findItem (moved)->start == movedStart,
                   "três Ctrl+Z voltam o bloco, a nota e o passo"_t);

        // o que o projetor pôs no Tracktion confere com as notas do modelo (passos + piano roll, bloco a bloco)
        int expected = 0, projected = 0;

        for (auto& spec : model.get().playlistItems)
            if (spec.kind == "pattern" && ! spec.muted)
                if (auto* pat = model.get().findPattern (spec.ref))
                    if (auto* ch = model.get().findChannel (bass))
                        expected += (int) Projector::notesFor (model.get(), *pat, *ch, spec.length, spec.patternOffset).size();

        if (auto* track = app.getProjector().trackFor (bass))
            for (auto* clip : track->getClips())
                if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
                    projected += midi->getSequence().getNumNotes();

        rep.check (expected > 0 && projected == expected, "as notas nos clipes do 808 ("_t + juce::String (projected) + ") batem com o modelo ("
                                                              + juce::String (expected) + ")");
        app.run ("transport.setSongMode", args ({ { "on", false } }));
    }

    //--------------------------------------------------------------------------
    // A agulha: o transporte anda em blocos de áudio; a tela, a cada quadro
    rep.section ("Fluidez: agulha lisa (VBlank e posição suavizada)"_t);
    {
        // 140 BPM, blocos de 512 amostras a 44,1 kHz (11,6 ms), quadros de 60 Hz com até 2 ms de atraso
        const double tps = 140.0 / 60.0 * ticksPerBeat, block = 512.0 / 44100.0;
        auto measuredAt = [&] (double t) { return std::floor (t / block) * block * tps; };   // a posição só anda a cada bloco

        auto worstJitter = [&] (double frameRate, bool smooth)
        {
            fluid::PlayheadSmoother smoother;
            juce::Random rng (7);
            double t = 0.0, previous = -1.0, previousT = 0.0, worst = 0.0;

            for (int frame = 0; frame < 600; ++frame)
            {
                // o Timer de 30 Hz do Windows chega em 31 ou 47 ms; o VBlank chega a cada 16,7 ms, com pouca folga
                const double dt = smooth ? 1.0 / frameRate + rng.nextDouble() * 0.002 : (rng.nextBool() ? 0.0313 : 0.0469);
                t += dt;
                const double shown = smooth ? smoother.update (measuredAt (t), dt, tps) : measuredAt (t);

                if (previous >= 0.0 && frame > 30)
                {
                    // quanto a agulha andou neste quadro contra o que devia ter andado no tempo do quadro
                    const double ideal = (t - previousT) * tps;
                    worst = juce::jmax (worst, std::abs ((shown - previous) - ideal));
                }

                previous = shown;
                previousT = t;
            }

            return worst;
        };

        const double before = worstJitter (30.0, false);
        const double after = worstJitter (60.0, true);
        rep.check (after < before * 0.5, "tranco da agulha (a maior diferença entre o que andou num quadro e o que devia): antes "_t
                                             + juce::String (before, 1) + " ticks a 30 Hz, agora " + juce::String (after, 1) + " ticks a 60 Hz");

        fluid::PlayheadSmoother smoother;
        smoother.update (5000.0, 1.0 / 60.0, tps);
        rep.check (juce::approximatelyEqual (smoother.update (100.0, 1.0 / 60.0, tps), 100.0) && smoother.update (-1.0, 1.0 / 60.0, tps) < 0.0,
                   "o laço que volta ao começo pula direto, e parado some"_t);

        // a rampa das transições (para o Design: a logo ao abrir, os temas): ~95 % no tempo dado, sem passar do alvo
        fluid::Ramp ramp (0.12);
        ramp.jumpTo (0.0);
        ramp.setTarget (1.0);
        double rampValue = 0.0, rampMax = 0.0;

        for (int frame = 0; frame < 7; ++frame)   // 7 quadros de 60 Hz = 0,117 s
        {
            rampValue = ramp.advance (1.0 / 60.0);
            rampMax = juce::jmax (rampMax, rampValue);
        }

        rep.check (rampValue > 0.93 && rampValue < 0.97 && rampMax <= 1.0, "rampa com easing: "_t + juce::String (rampValue * 100.0, 1)
                                                                              + " % do caminho em 7 quadros de 60 Hz");
    }

    //--------------------------------------------------------------------------
    rep.section ("Fluidez: atalhos e cliques do beat de 1 minuto"_t);
    {
        app.run ("project.new");
        const auto first = model.get().currentPattern;
        setGrid (app, model.get().channels.front().id, "x...x...x...x...");
        const auto cloned = app.run ("pattern.clone");
        const auto* copy = model.get().findPattern (cloned.value["pattern"].toString());
        rep.check (cloned.ok && copy != nullptr && model.get().currentPattern == copy->id && copy->id != first
                       && copy->steps == model.get().findPattern (first)->steps && model.get().patterns[1].id == copy->id,
                   "pattern.clone copia os passos e as notas, entra logo depois do original e fica escolhido ("_t + (copy != nullptr ? copy->name : juce::String()) + ")");
        app.run ("edit.undo");
        rep.check (model.get().patterns.size() == 1 && model.get().currentPattern == first, "um Ctrl+Z desfaz o clone"_t);

        auto fl = KeyMap::preset ("fl");
        auto has = [&] (const char* id, const juce::KeyPress& k)
        {
            auto it = fl.find (id);
            return it != fl.end() && std::find (it->second.begin(), it->second.end(), k) != it->second.end();
        };

        using KP = juce::KeyPress;
        rep.check (has ("pattern.new", KP (KP::F4Key)) && has ("pattern.clone", KP ('C', juce::ModifierKeys (juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier), 0))
                       && has ("pattern.next", KP (KP::numberPadAdd)) && has ("pattern.previous", KP (KP::numberPadSubtract))
                       && KeyMap::findAction ("pattern.clone") != nullptr,
                   "preset FL: F4 (próximo padrão vazio), Ctrl+Shift+C (clonar), + e - do teclado numérico (trocar de padrão)"_t);

        // arrastar um som para o rack: o canal nasce com a nota achada no arquivo
        const auto kit = model.resolveSample (model.get().channels[4].samplePath);   // o 808 do kit
        const double tAdd = medianMs (5, [&] (int) { app.run ("channel.addSampler", args ({ { "path", kit.getFullPathName() } })); app.run ("edit.undo"); });
        const auto longFile = ctx.work.getChildFile ("fluidez").getChildFile ("tom-4s.wav");
        const double tAddAudio = medianMs (5, [&] (int i)
        {
            app.run ("playlist.addItem", args ({ { "path", longFile.getFullPathName() }, { "track", 2 }, { "start", i * ticksPerBar4 } }));
        });

        // a prévia do navegador decodifica o arquivo antes de tocar
        PreviewPlayer player;
        auto& formats = app.getEngine().getAudioFileFormatManager().readFormatManager;
        const double tPreviewShort = medianMs (5, [&] (int) { player.play (kit, formats); });
        const auto thirty = ctx.work.getChildFile ("fluidez").getChildFile ("tom-40s.wav");
        writeTone (thirty, 110.0, 40.0, 44100.0);
        const double tPreviewLong = medianMs (3, [&] (int) { player.play (thirty, formats); });

        rep.check (true, "soltar um som no rack (com a nota achada no arquivo e um Ctrl+Z) "_t + ms (tAdd) + "; soltar um áudio na playlist "
                             + ms (tAddAudio) + "; prévia de um som do kit " + ms (tPreviewShort) + ", de um áudio de 40 s " + ms (tPreviewLong));
    }

    //--------------------------------------------------------------------------
    // Achado da revisão de 22/10: com uma trilha congelada, cada clique em qualquer canal renderizava de novo
    // o congelado, na thread da tela (a assinatura levava todos os padrões e a playlist)
    rep.section ("Fluidez: congelar não renderiza de novo a cada clique"_t);
    {
        app.run ("project.new");
        app.run ("transport.setSongMode", args ({ { "on", false } }));
        const auto frozenKick = channelId (model.get(), "Kick");
        const auto otherHat = channelId (model.get(), "Hat");
        setGrid (app, frozenKick, "x...x...x...x...");
        setGrid (app, otherHat, "x.x.x.x.x.x.x.x.", 90);
        const auto* frozenKickChannel = model.get().findChannel (frozenKick);
        const auto mxKick = frozenKickChannel != nullptr ? model.get().resolveOutput (frozenKickChannel->output) : juce::String();
        auto& projector = app.getProjector();

        auto twentyHatSteps = [&]
        {
            const auto start = nowMs();

            for (int i = 0; i < 20; ++i)
                app.run ("steps.set", args ({ { "channel", otherHat }, { "index", 1 + 2 * (i % 8) }, { "on", i % 2 == 0 } }));

            return nowMs() - start;
        };

        const double live = twentyHatSteps();

        const double tFreeze = medianMs (1, [&] (int) { app.run ("channel.setFrozen", args ({ { "channel", frozenKick }, { "on", true } })); });
        const auto freezeFile = projector.freezeFileFor (mxKick);
        const auto renderedAt = freezeFile.getLastModificationTime();
        const auto firstCopy = ctx.work.getChildFile ("fluidez").getChildFile ("congelado-kick.freeze");
        freezeFile.copyFileTo (firstCopy);

        const double frozenHat = twentyHatSteps();
        rep.check (projector.isFrozen (mxKick) && freezeFile.getLastModificationTime() == renderedAt && freezeFile.hasIdenticalContentTo (firstCopy),
                   "20 passos no Hat (que não sai pelo Kick) não renderizam o Kick congelado de novo"_t);
        rep.check (frozenHat < live * 1.5 + 20.0,
                   "20 steps.set no Hat: "_t + ms (frozenHat) + " com o Kick congelado, " + ms (live) + " sem congelar (antes, cada um custava um render do Kick: "
                       + ms (tFreeze) + ")");

        // o conteúdo do Kick muda: sem janela (espera 0) congela de novo na hora, com o som novo
        setGrid (app, frozenKick, "x.......x.......");
        rep.check (projector.isFrozen (mxKick) && ! projector.freezeFileFor (mxKick).hasIdenticalContentTo (firstCopy),
                   "um passo no Kick congela de novo, com o som novo (sem janela, na hora)"_t);

        // com janela: a trilha toca ao vivo na hora e o render sai 1 s depois da última mudança
        projector.setRefreezeDelay (0.4);
        const double tEdit = medianMs (1, [&] (int) { setGrid (app, frozenKick, "x...x...x...x..."); });
        const bool liveNow = ! projector.isFrozen (mxKick) && projector.pendingRefreezes() == 1 && ! projector.isRefreezeDue();
        setGrid (app, frozenKick, "x...x...x...x.x.");   // mexeu de novo: o tempo recomeça
        pump (450);
        const bool due = projector.isRefreezeDue();
        app.getProjector().sync (model.get(), model.projectFolder());   // o que o Housekeeping do app faz quando vence
        rep.check (liveNow && due && projector.isFrozen (mxKick) && projector.pendingRefreezes() == 0,
                   "com espera: mexer no Kick congelado leva "_t + ms (tEdit) + " (ao vivo na hora, sem render), e o render sai depois que para de mexer");

        projector.setRefreezeDelay (0.0);
        app.run ("channel.setFrozen", args ({ { "channel", frozenKick }, { "on", false } }));
    }

    runScreensFluidity (ctx);
    runPianoRollFrames (ctx);
    runNoteTuneFrames (ctx);
}

} // namespace whynot::selftest
