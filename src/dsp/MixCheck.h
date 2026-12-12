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

/** Checar o mono (12/12): o que acontece com a mix num celular ou numa caixa de som mono. */
struct MonoReport
{
    float correlation = 1.0f;      // -1 (fase invertida) a 1 (mono); 0 = os lados não têm nada a ver
    float lowCorrelation = 1.0f;   // a mesma conta só no grave (abaixo de 150 Hz): o 808 e o kick
    float monoLossDb = 0.0f;       // quanto o LUFS cai somando os lados ((E + D) / 2 nos dois)
};

inline float correlationOf (const float* l, const float* r, int n)
{
    double lr = 0.0, ll = 0.0, rr = 0.0;

    for (int i = 0; i < n; ++i)
    {
        lr += (double) l[i] * r[i];
        ll += (double) l[i] * l[i];
        rr += (double) r[i] * r[i];
    }

    return ll > 1.0e-12 && rr > 1.0e-12 ? (float) (lr / std::sqrt (ll * rr)) : (ll + rr > 1.0e-12 ? 0.0f : 1.0f);   // um lado mudo = 0
}

inline MonoReport measureMono (const juce::AudioBuffer<float>& audio, double sampleRate)
{
    MonoReport r;
    const int n = audio.getNumSamples();

    if (audio.getNumChannels() < 2 || n == 0)
        return r;

    const auto* l = audio.getReadPointer (0);
    const auto* rt = audio.getReadPointer (1);
    r.correlation = correlationOf (l, rt, n);

    // o grave: 2 passadas de passa-baixa de 2 polos em 150 Hz (24 dB/oitava) em cada lado
    juce::AudioBuffer<float> low (audio);

    for (int c = 0; c < 2; ++c)
        for (int pass = 0; pass < 2; ++pass)
        {
            juce::IIRFilter f;
            f.setCoefficients (juce::IIRCoefficients::makeLowPass (sampleRate, 150.0));
            f.processSamples (low.getWritePointer (c), n);
        }

    r.lowCorrelation = correlationOf (low.getReadPointer (0), low.getReadPointer (1), n);

    juce::AudioBuffer<float> mono (2, n);

    for (int i = 0; i < n; ++i)
        mono.setSample (0, i, 0.5f * (l[i] + rt[i]));

    mono.copyFrom (1, 0, mono, 0, 0, n);
    const float stereoLufs = measureLoudness (audio, sampleRate).integrated;
    const float monoLufs = measureLoudness (mono, sampleRate).integrated;
    r.monoLossDb = stereoLufs <= -70.0f ? 0.0f : juce::jmax (0.0f, stereoLufs - juce::jmax (monoLufs, -100.0f));
    return r;
}

} // namespace whynot::dsp
