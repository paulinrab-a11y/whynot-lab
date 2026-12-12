#pragma once

// Picote (08/12, docs/fl-x-whynot-2026-12.md item 5): volume e tempo presos à grade da música.
// Gate rítmico, picote (repete o começo de cada pedaço: o stutter), freio de fita (o tape stop do phonk) e meia velocidade.
// Auto pan e tremolo (12/12): uma onda por pedaço da grade, presa ao relógio da música (o hat que passeia no estéreo).

#include "Processor.h"

#include <array>
#include <vector>

namespace whynot::dsp
{

class RhythmProcessor final : public Processor
{
public:
    enum Param { mode, division, slice, amount, mix, bpm, count };
    enum Mode { gate, stutter, tapeStop, halfSpeed, autoPan, tremolo };   // auto pan e tremolo: 12/12

    static const FxInfo& staticInfo();
    const FxInfo& info() const noexcept override   { return staticInfo(); }

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void setParam (int index, float value) noexcept override;
    void setTransport (double seconds, bool playing) noexcept override;
    void process (AudioBlock&) noexcept override;

    /** A memória: a grade mais longa que o efeito segura (1 compasso a 40 BPM cabe). */
    static constexpr double memorySeconds = 8.0;
    /** A troca entre o som mexido e o ao vivo, no fim de cada pedaço da grade (sem estalo). */
    static constexpr double fadeSeconds = 0.003;

private:
    double sampleRate = 48000.0;
    std::array<float, count> values {};

    std::array<std::vector<float>, 2> ring;
    int ringSize = 1, writeIndex = 0;

    // o relógio da música: onde o bloco começa (setTransport) e quantas amostras seguidas já entraram na memória
    double position = 0.0;            // segundos de música da próxima amostra
    bool playing = false;
    int64_t recorded = 0;             // amostras seguidas desde que o relógio andou certo
    int64_t window = -1;              // o pedaço da grade em que estamos
    int windowStart = 0;              // onde ele começa na memória
    bool windowValid = false;         // entramos no começo dele (senão, ao vivo até o próximo)
    float gateGain = 1.0f, gateCoeff = 0.0f;

    float read (int ch, double offset) const noexcept;
};

} // namespace whynot::dsp
