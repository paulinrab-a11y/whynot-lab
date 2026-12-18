#include "MidiPreview.h"
#include "MidiImport.h"

#include <cmath>

namespace whynot::midipreview
{

bool isMidiFile (const juce::File& f)
{
    return f.hasFileExtension ("mid;midi");
}

juce::AudioBuffer<float> render (const juce::File& file, double sampleRate, double fallbackBpm, double maxSeconds)
{
    MidiImportOptions options;
    options.limitTicks = 64 * ticksPerBar4;   // até 64 compassos: a prévia corta em maxSeconds de qualquer jeito
    options.projectBpm = fallbackBpm;
    MidiImportResult midi;

    if (sampleRate <= 0.0 || ! readMidiNotes (file, options, midi).wasOk() || midi.notes.empty())
        return {};

    // (27/12) um arquivo em SMPTE vira ticks pelo BPM do projeto (MidiImport): volta a segundos pelo mesmo
    const double bpm = midi.info.ticksPerBeat > 0 && midi.info.bpm > 0.0 ? midi.info.bpm : fallbackBpm;
    const double secondsPerTick = 60.0 / (bpm * ticksPerBeat);
    const double release = 0.03;
    int lastEnd = 0;

    for (auto& n : midi.notes)
        lastEnd = juce::jmax (lastEnd, n.end());

    const double total = juce::jmin (maxSeconds, lastEnd * secondsPerTick + release + 0.05);
    juce::AudioBuffer<float> out (1, juce::jmax (1, (int) std::ceil (total * sampleRate)));
    out.clear();
    auto* d = out.getWritePointer (0);
    const int frames = out.getNumSamples();

    for (auto& n : midi.notes)
    {
        const int start = (int) std::round (n.start * secondsPerTick * sampleRate);

        if (start >= frames)
            continue;

        const double held = n.length * secondsPerTick;
        const int end = juce::jmin (frames, start + (int) std::ceil ((held + release) * sampleRate));
        const double freq = 440.0 * std::pow (2.0, (n.key - 69) / 12.0);
        const double w = juce::MathConstants<double>::twoPi * freq / sampleRate;
        const float amp = 0.25f * (float) n.velocity / 127.0f;

        for (int i = start; i < end; ++i)
        {
            const double t = (i - start) / sampleRate;
            const double attack = juce::jmin (1.0, t / 0.002);
            const double decay = std::exp (-t * 1.5);   // queda leve, como um piano elétrico
            const double tail = t <= held ? 1.0 : juce::jmax (0.0, 1.0 - (t - held) / release);
            const double phase = w * (i - start);
            d[i] += amp * (float) (attack * decay * tail * (std::sin (phase) + 0.3 * std::sin (2.0 * phase)));
        }
    }

    if (const float peak = out.getMagnitude (0, frames); peak > 0.0f)
        out.applyGain (0.8f / peak);

    return out;
}

} // namespace whynot::midipreview
