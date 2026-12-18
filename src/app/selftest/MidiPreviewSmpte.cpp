// Autoteste (27/12, leva 27): a prévia de um .mid em SMPTE (tempo por segundos, não por tempos). A importação põe as
// notas em ticks pelo BPM do projeto, e a prévia voltava para segundos pelo BPM do arquivo: com o arquivo em 100 e o
// projeto em 140, tudo tocava 1,4 vez mais devagar.

#include "SelfTestKit.h"
#include "../../engine/MidiPreview.h"

namespace whynot::selftest
{

void runMidiPreviewSmpteSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;

    rep.section ("Prévia de MIDI em SMPTE (27/12)"_t);

    // 25 quadros de 40: 1000 ticks por segundo; andamento de 100 BPM; uma nota em 1,2 s
    juce::MidiFile midi;
    midi.setSmpteTimeFormat (25, 40);
    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::tempoMetaEvent (600000), 0.0);
    track.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 1200.0);
    track.addEvent (juce::MidiMessage::noteOff (1, 60), 1700.0);
    track.updateMatchedPairs();
    midi.addTrack (track);

    const auto file = ctx.work.getChildFile ("smpte.mid");
    file.deleteFile();
    bool written = false;

    if (juce::FileOutputStream out (file); out.openedOk())
        written = midi.writeTo (out);

    constexpr double rate = 48000.0;
    const auto audio = midipreview::render (file, rate, 140.0, 10.0);
    int onset = -1;

    for (int i = 0; i < audio.getNumSamples() && onset < 0; ++i)
        if (std::abs (audio.getSample (0, i)) > 1.0e-4f)
            onset = i;

    rep.check (written && std::abs (onset - 1.2 * rate) < 0.01 * rate,
               "a nota em 1,2 s toca na prévia em "_t + juce::String (onset / rate, 3) + " s");
}

} // namespace whynot::selftest
