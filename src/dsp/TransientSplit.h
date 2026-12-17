#pragma once

// Separador de ataque e corpo (23/12, leva 23): o som vira duas partes, o ataque (o começo de cada batida) e o
// corpo (o resto), cada uma com o seu volume, e dá para ouvir só uma delas. Com as duas em 0 dB, sai igual ao que
// entrou, amostra por amostra: a divisão é um peso w entre 0 e 1 (ataque = w·x, corpo = (1-w)·x).

#include "Processor.h"

#include <array>

namespace whynot::dsp
{

class TransientSplitProcessor final : public Processor
{
public:
    enum Param { attack, body, length, listen, output, count };
    enum Listen { both, attackOnly, bodyOnly };

    static const FxInfo& staticInfo();
    const FxInfo& info() const noexcept override   { return staticInfo(); }

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void setParam (int index, float value) noexcept override;
    void snapToTargets() noexcept override;
    void process (AudioBlock&) noexcept override;

private:
    double sampleRate = 48000.0;
    std::array<float, count> values {};
    int listenMode = both;

    Ballistics fast, slow, hold;
    float peakHeld = 0.0f, peakRelease = 0.0f, envFast = 0.0f, envSlow = 0.0f, weight = 0.0f;
    Smoothed attackGain, bodyGain, outGain;
};

} // namespace whynot::dsp
