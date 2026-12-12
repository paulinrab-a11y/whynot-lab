// Autoteste do pan por nota no piano roll (12/12; docs/fl-x-whynot-2026-12.md, seção 3):
// - no sampler, uma nota com pan -100 sai só na esquerda e outra com +100 só na direita, no WAV exportado;
// - no synth o pan da nota não toca (o CC 10 viraria o pan do instrumento inteiro): notesFor devolve 0;
// - o pan vai no .wnl (opcional; toJson igual ao toJsonReference) e volta igual;
// - pela tela: a aba Pan da raia, e arrastar perto do topo leva a nota para a esquerda; um passo de desfazer.

#include "SelfTestKit.h"
#include "../../engine/Projector.h"
#include "../../model/WnlFormat.h"
#include "../../ui/PianoRoll.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    juce::MouseEvent panMouse (juce::Component& c, juce::Point<float> p)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier),
                 juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                 juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
                 &c, &c, now, p, now, 1, false };
    }

    const Note* noteAt (const Project& p, const juce::String& ch, int start)
    {
        const auto* pat = p.currentPatternPtr();
        const auto* notes = pat != nullptr ? pat->notesFor (ch) : nullptr;

        if (notes != nullptr)
            for (auto& n : *notes)
                if (n.start == start)
                    return &n;

        return nullptr;
    }
}

void runNotePanSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    rep.section ("Pan por nota no piano roll (12/12)"_t);

    // um som mono curto e cheio (ruído de 0,3 s), no sampler
    const auto folder = ctx.work.getChildFile ("pan-nota");
    folder.createDirectory();
    const auto hit = folder.getChildFile ("hat.wav");
    {
        juce::AudioBuffer<float> b (1, 14400);
        juce::Random rng (7);

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, 0.5f * (rng.nextFloat() * 2.0f - 1.0f));

        hit.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (hit.createOutputStream().release());
        juce::WavAudioFormat wav;

        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    const auto ch = app.run ("channel.addSampler", args ({ { "path", hit.getFullPathName() }, { "name", "Hat" } })).value["channel"].toString();
    const auto synth = app.run ("channel.addSynth").value["channel"].toString();
    addNotes (app, ch, { juce::var (args ({ { "t", 0 }, { "len", 1 }, { "key", 60 }, { "pan", -100 } })),
                         juce::var (args ({ { "t", 2 }, { "len", 1 }, { "key", 60 }, { "pan", 100 } })) });
    addNotes (app, synth, { juce::var (args ({ { "t", 0 }, { "len", 1 }, { "key", 60 }, { "pan", -100 } })) });

    // o som: esquerda no tempo 1, direita no tempo 3 (120 BPM: 0 a 0,3 s e 1 a 1,3 s)
    app.run ("channel.setMute", args ({ { "channel", synth }, { "on", true } }));
    const auto wavOut = folder.getChildFile ("pan.wav");
    app.run ("project.exportWav", args ({ { "path", wavOut.getFullPathName() }, { "what", "pattern" } }));
    const auto audio = readWav (wavOut);
    auto level = [&] (int channel, double t0, double t1)
    {
        if (! audio.valid || channel >= audio.buffer.getNumChannels())
            return -200.0f;

        const int a = (int) (t0 * audio.sampleRate), e = juce::jmin (audio.buffer.getNumSamples(), (int) (t1 * audio.sampleRate));
        return e > a ? juce::Decibels::gainToDecibels (audio.buffer.getRMSLevel (channel, a, e - a), -200.0f) : -200.0f;
    };
    const float l1 = level (0, 0.02, 0.25), r1 = level (1, 0.02, 0.25), l3 = level (0, 1.02, 1.25), r3 = level (1, 1.02, 1.25);
    rep.check (l1 > -40.0f && r3 > -40.0f && l1 - r1 > 30.0f && r3 - l3 > 30.0f,
               "no sampler, pan -100 sai na esquerda ("_t + juce::String (l1, 1) + " contra " + juce::String (r1, 1)
                   + " dB) e +100 na direita (" + juce::String (r3, 1) + " contra " + juce::String (l3, 1) + " dB)");

    const auto& p = model.get();
    const auto* pat = p.currentPatternPtr();
    const auto* sc = p.findChannel (synth);
    const auto synthNotes = pat != nullptr && sc != nullptr ? Projector::notesFor (p, *pat, *sc, pat->lengthTicks()) : std::vector<Note>();
    const auto* stored = noteAt (p, synth, 0);
    rep.check (synthNotes.size() == 1 && synthNotes[0].pan == 0 && stored != nullptr && stored->pan == -100,
               "no synth, o pan fica guardado na nota mas não toca (o CC 10 viraria o pan do synth inteiro)"_t);

    const auto json = wnl::toJson (p);
    Project back;
    const bool loaded = wnl::fromJson (json, back).wasOk();
    const auto* left = noteAt (back, ch, 0);
    const auto* right = noteAt (back, ch, 2 * ticksPerBeat);
    rep.check (loaded && json == wnl::toJsonReference (p) && json.contains ("\"pan\": -100") && left != nullptr && left->pan == -100
                   && right != nullptr && right->pan == 100,
               "no .wnl: campo opcional \"pan\" na nota, toJson igual ao toJsonReference, e volta igual"_t);

    // a tela: a aba Pan e um arrasto perto do topo da raia na segunda nota (que estava à direita)
    {
        theme::LookAndFeel laf;
        juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
        host.setLookAndFeel (&laf);
        host.setSize (1400, 700);
        PianoRoll roll (app);
        host.addAndMakeVisible (roll);
        roll.setBounds (host.getLocalBounds());
        roll.setChannel (ch);
        roll.refresh (model.get());
        auto& grid = roll.getGrid();

        const float laneTop = (float) grid.getHeight() - 12.0f - 96.0f;
        const juce::Point<float> tab { 20.0f, laneTop + 4.0f + 3 * 17.0f + 8.0f };
        grid.mouseDown (panMouse (grid, tab));
        grid.mouseUp (panMouse (grid, tab));
        const bool onPan = grid.getLaneMode() == PianoRollGrid::LaneMode::pan;

        const float x = grid.pointAt (2.0 * ticksPerBeat, 60).x;
        const juce::Point<float> top { x, laneTop + 8.0f + 4.0f };   // perto do topo: quase toda a esquerda
        grid.mouseDown (panMouse (grid, top));
        grid.mouseUp (panMouse (grid, top));
        const auto* moved = noteAt (model.get(), ch, 2 * ticksPerBeat);
        const int pan = moved != nullptr ? moved->pan : 999;
        app.run ("edit.undo");
        const auto* undone = noteAt (model.get(), ch, 2 * ticksPerBeat);
        rep.check (onPan && pan <= -80 && undone != nullptr && undone->pan == 100,
                   "pela tela: a aba Pan, e clicar perto do topo leva a nota para a esquerda (pan "_t + juce::String (pan)
                       + "); um Ctrl+Z volta");

        grid.setLaneMode (PianoRollGrid::LaneMode::velocity);
        host.removeChildComponent (&roll);
        host.setLookAndFeel (nullptr);
    }
}

} // namespace whynot::selftest
