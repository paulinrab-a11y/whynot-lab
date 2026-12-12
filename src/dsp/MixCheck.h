#pragma once

#include "LoudnessMeter.h"

#include <JuceHeader.h>

namespace whynot::dsp
{

/** Checar a mix (12/12): as medidas de um render inteiro, fora da thread de áudio. */
struct LoudnessReport
{
    float integrated = LoudnessMeter::silence;   // LUFS integrado (a música toda)
    float shortTermMax = LoudnessMeter::silence; // o trecho de 3 s mais alto (o refrão)
    float truePeak = LoudnessMeter::silence;     // dBTP
};

inline LoudnessReport measureLoudness (const juce::AudioBuffer<float>& audio, double sampleRate)
{
    LoudnessMeter meter;
    meter.prepare (sampleRate);
    LoudnessReport r;
    const int hop = juce::jmax (1, (int) (sampleRate / 10.0));   // a cada 100 ms, o curto prazo da hora
    const auto* left = audio.getReadPointer (0);
    const auto* right = audio.getReadPointer (audio.getNumChannels() > 1 ? 1 : 0);

    for (int i = 0; i < audio.getNumSamples(); i += hop)
    {
        const int n = juce::jmin (hop, audio.getNumSamples() - i);
        meter.process (left + i, right + i, n);
        r.shortTermMax = juce::jmax (r.shortTermMax, meter.shortTerm());
    }

    r.integrated = meter.integrated();
    r.truePeak = meter.truePeak();
    return r;
}

} // namespace whynot::dsp
