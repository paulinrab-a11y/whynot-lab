// Autoteste da prévia de MIDI no navegador (12/12; docs/fl-x-whynot-2026-12.md, seção 3):
// - um .mid de 120 BPM com Lá (440 Hz) no tempo 1 e Lá da oitava de cima (880 Hz) no tempo 3 vira áudio com cada nota
//   no lugar e na altura (contagem de cruzamentos por zero), e silêncio no tempo 2 (só a cauda de 30 ms);
// - o navegador reconhece .mid e .midi; um arquivo que não é MIDI dá prévia vazia.

#include "SelfTestKit.h"
#include "../../engine/MidiPreview.h"

namespace whynot::selftest
{

namespace
{
    double rmsOf (const juce::AudioBuffer<float>& b, double from, double to, double rate)
    {
        const int a = juce::jlimit (0, b.getNumSamples(), (int) (from * rate)), e = juce::jlimit (0, b.getNumSamples(), (int) (to * rate));
        return e > a ? b.getRMSLevel (0, a, e - a) : 0.0;
    }

    double pitchOf (const juce::AudioBuffer<float>& b, double from, double to, double rate)
    {
        const int a = (int) (from * rate), e = juce::jmin (b.getNumSamples(), (int) (to * rate));
        const auto* d = b.getReadPointer (0);
        int ups = 0;

        for (int i = a + 1; i < e; ++i)
            if (d[i - 1] <= 0.0f && d[i] > 0.0f)
                ++ups;

        return e > a ? ups / ((e - a) / rate) : 0.0;
    }
}

void runMidiPreviewSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    rep.section ("Prévia de MIDI no navegador (12/12)"_t);

    // o arquivo: 120 BPM, 960 por tempo; Lá4 no tempo 1 e Lá5 no tempo 3, um tempo cada
    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::tempoMetaEvent (500000), 0.0);
    seq.addEvent (juce::MidiMessage::noteOn (1, 69, (juce::uint8) 100), 0.0);
    seq.addEvent (juce::MidiMessage::noteOff (1, 69), 960.0);
    seq.addEvent (juce::MidiMessage::noteOn (1, 81, (juce::uint8) 100), 1920.0);
    seq.addEvent (juce::MidiMessage::noteOff (1, 81), 2880.0);
    seq.updateMatchedPairs();
    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (960);
    mf.addTrack (seq);
    const auto file = ctx.work.getChildFile ("previa.mid");
    file.deleteFile();
    bool written = false;

    if (juce::FileOutputStream out (file); out.openedOk())
        written = mf.writeTo (out, 1);

    const double rate = 48000.0;
    const auto audio = midipreview::render (file, rate);
    const double len = audio.getNumSamples() / rate;
    const double first = rmsOf (audio, 0.05, 0.45, rate), gap = rmsOf (audio, 0.6, 0.95, rate), second = rmsOf (audio, 1.05, 1.45, rate);
    const double f1 = pitchOf (audio, 0.05, 0.45, rate), f2 = pitchOf (audio, 1.05, 1.45, rate);

    rep.check (written && len > 1.5 && len < 1.7 && first > 0.05 && second > 0.05 && gap < 0.001
                   && std::abs (f1 - 440.0) < 10.0 && std::abs (f2 - 880.0) < 15.0,
               "o .mid vira áudio: Lá em "_t + juce::String (f1, 0) + " Hz e o de cima em " + juce::String (f2, 0)
                   + " Hz, nos tempos 1 e 3; o tempo 2 em silêncio (" + juce::String (juce::Decibels::gainToDecibels (gap, -120.0), 0)
                   + " dB); duração " + juce::String (len, 2) + " s");

    const auto notMidi = ctx.work.getChildFile ("nao-e-midi.mid");
    notMidi.replaceWithText ("isto não é MIDI");
    rep.check (midipreview::isMidiFile (file) && midipreview::isMidiFile (juce::File ("C:/x/a.MIDI"))
                   && ! midipreview::isMidiFile (juce::File ("C:/x/a.wav")) && midipreview::render (notMidi, rate).getNumSamples() == 0,
               "o navegador reconhece .mid e .midi (e não .wav); um arquivo que não é MIDI dá prévia vazia"_t);
}

} // namespace whynot::selftest
