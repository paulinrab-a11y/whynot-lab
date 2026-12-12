#pragma once

// Deverb por bloco (12/12): tira o eco do quarto de uma voz gravada em casa, fora do tempo real (o audio.deverb grava um
// WAV ao lado). Escrito do zero, pela ideia clássica da subtração espectral da reverberação tardia:
// - STFT com janela de Hann de 2048 pontos e salto de 512 (75 % de sobreposição, soma constante na reconstrução);
// - a cauda que chega no quadro t é estimada pela potência de quadros atrás, a partir de 50 ms (o som direto e as
//   primeiras reflexões ficam), decaída pelo tempo de reverberação: P_cauda(t) = e^(-2·δ·Td) · P(t - Nd), com
//   δ = 3·ln(10) / T60;
// - P é a potência de cada faixa alisada no tempo (sem isso a razão oscila e o ganho fica em 1 em boa parte das faixas);
// - o ganho de cada faixa é 1 - força · P_cauda / P, alisado entre as faixas vizinhas (9 faixas, uns 200 Hz), com piso
//   de -14 dB, e alisado no tempo para não tremer de quadro em quadro.
// O "som de água" (ruído musical: faixas isoladas que piscam nos vãos) vem do ganho que muda de uma faixa para a outra e
// do piso fundo. Medido pelo LKR (log da razão da curtose do espectro nos vãos, depois/antes; 0 = nada novo): com piso
// de -20 dB e sem alisar entre faixas dava 0,8 na força 80; com o alisamento e o piso de -14 dB, uns 0,2 em qualquer
// força (o autoteste mede, leva 18).
// O que já é som direto (P bem acima da cauda) passa quase igual; nos vãos entre as frases a cauda cai.

#include <JuceHeader.h>

#include <cmath>
#include <vector>

namespace whynot::dsp::deverb
{

/** Os dois freios do "som de água". O padrão é o seguro; o autoteste usa o antigo (-20 dB, 1 faixa) para comparar. */
struct Shape
{
    double floorDb = -14.0;
    int smoothBins = 9;   // ímpar: o ganho de cada faixa é a média dele com as vizinhas
};

struct Stats
{
    float reductionDb = 0.0f;   // quanto a energia do arquivo caiu
};

/** Tira a cauda de `x` (n amostras) no lugar. `t60` em segundos (0,2 a 2), `strength` de 0 a 1. */
inline Stats process (float* x, int n, double sampleRate, double t60 = 0.6, double strength = 0.7, Shape shape = {})
{
    constexpr int order = 11, size = 1 << order, hop = size / 4;
    Stats st;

    if (n < size || sampleRate <= 0.0)
        return st;

    t60 = juce::jlimit (0.2, 2.0, t60);
    strength = juce::jlimit (0.0, 1.0, strength);
    const int delayFrames = juce::jmax (1, (int) std::lround (0.05 * sampleRate / hop));
    const double delta = 3.0 * std::log (10.0) / t60;
    const double decay = std::exp (-2.0 * delta * delayFrames * hop / sampleRate);
    const double floorGain = std::pow (10.0, juce::jlimit (-40.0, 0.0, shape.floorDb) / 20.0), smooth = 0.5;
    const int half = juce::jlimit (0, 32, shape.smoothBins / 2);

    juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) size);

    for (int i = 0; i < size; ++i)
        window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / size));   // Hann periódica

    const int frames = (n + size) / hop + 1;
    const int bins = size / 2 + 1;
    // só os últimos delayFrames + 1 quadros de potência (um anel): o arquivo inteiro não cabe na memória
    const int ring = delayFrames + 1;
    std::vector<float> power ((size_t) (ring * bins), 0.0f);
    std::vector<float> buffer ((size_t) size * 2), gains ((size_t) bins, 1.0f), out ((size_t) n, 0.0f), smoothed ((size_t) bins, 0.0f);
    std::vector<double> targets ((size_t) bins, 1.0), sums ((size_t) bins + 1, 0.0);
    double before = 0.0, after = 0.0;

    for (int i = 0; i < n; ++i)
        before += (double) x[i] * x[i];

    for (int f = 0; f < frames; ++f)
    {
        const int start = f * hop - size;   // o primeiro quadro começa antes do arquivo (zeros), para a borda reconstruir inteira

        std::fill (buffer.begin(), buffer.end(), 0.0f);

        for (int i = 0; i < size; ++i)
            if (const int at = start + i; at >= 0 && at < n)
                buffer[(size_t) i] = x[at] * window[(size_t) i];

        fft.performRealOnlyForwardTransform (buffer.data());

        for (int k = 0; k < bins; ++k)
        {
            const float re = buffer[(size_t) (2 * k)], im = buffer[(size_t) (2 * k + 1)];
            // a potência alisada no tempo (a de uma faixa num quadro só oscila demais para a razão valer)
            const float p = smoothed[(size_t) k] = 0.6f * smoothed[(size_t) k] + 0.4f * (re * re + im * im);
            const double tail = f >= delayFrames ? decay * power[(size_t) (((f - delayFrames) % ring) * bins + k)] : 0.0;
            power[(size_t) ((f % ring) * bins + k)] = p;
            targets[(size_t) k] = p > 1.0e-20f ? juce::jlimit (floorGain, 1.0, 1.0 - strength * tail / p) : floorGain;
        }

        // a média do ganho com as vizinhas (soma acumulada; na borda, a janela encolhe)
        for (int k = 0; k < bins; ++k)
            sums[(size_t) k + 1] = sums[(size_t) k] + targets[(size_t) k];

        for (int k = 0; k < bins; ++k)
        {
            const int lo = juce::jmax (0, k - half), hi = juce::jmin (bins - 1, k + half);
            const double target = (sums[(size_t) hi + 1] - sums[(size_t) lo]) / (hi - lo + 1);
            gains[(size_t) k] = (float) (smooth * gains[(size_t) k] + (1.0 - smooth) * target);
            buffer[(size_t) (2 * k)] *= gains[(size_t) k];
            buffer[(size_t) (2 * k + 1)] *= gains[(size_t) k];
        }

        fft.performRealOnlyInverseTransform (buffer.data());

        for (int i = 0; i < size; ++i)
            if (const int at = start + i; at >= 0 && at < n)
                out[(size_t) at] += buffer[(size_t) i] * window[(size_t) i];
    }

    // Hann ao quadrado com 75 % de sobreposição soma 1,5 em todo lugar (os quadros começam antes do arquivo e
    // terminam depois, então as bordas também)
    for (int i = 0; i < n; ++i)
    {
        x[i] = out[(size_t) i] / 1.5f;
        after += (double) x[i] * x[i];
    }

    st.reductionDb = before > 0.0 ? (float) (10.0 * std::log10 ((after + 1.0e-20) / before)) : 0.0f;
    return st;
}

} // namespace whynot::dsp::deverb
