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
    void setTransportBeats (double beats, double bpm, bool playing) noexcept override;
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

/** Gate de passos (21/12; docs/fl-x-whynot-2026-12.md, Transporter): o volume abre e fecha por um padrão de 16 passos
    preso à grade da música, ou a cada ataque do som (o próprio ou o do sidechain: o kick que abre o pad).
    - Tempo: o passo é 1/32, 1/16 ou 1/8; o passo ligado fica aberto por "Aberto" do seu tamanho. Parado, o som passa.
    - Transiente: um detector rápido contra um lento acha o ataque; o gate abre por "Duração" e fecha. Com o transporte
      parado também funciona (não depende da grade).
    - Ataque e soltura num polo (sem estalo); "Profundidade" diz quanto fecha; o medidor 0 é o ganho atual (0 a 1). */
class PatternGateProcessor final : public Processor
{
public:
    enum Param { trigger, pattern, step, open, length, sensitivity, attack, release, depth, mix, bpm, count };
    enum Trigger { time, transient, sidechain };
    enum Meter { gain };

    static constexpr int patternCount = 8;
    /** Os 16 passos de cada padrão, "x" ligado e "." desligado. */
    static const char* patternSteps (int index) noexcept;

    static const FxInfo& staticInfo();
    const FxInfo& info() const noexcept override   { return staticInfo(); }

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void setParam (int index, float value) noexcept override;
    void setTransport (double seconds, bool playing) noexcept override;
    void setTransportBeats (double beats, double bpm, bool playing) noexcept override;
    void snapToTargets() noexcept override;
    void process (AudioBlock&) noexcept override;

private:
    double sampleRate = 48000.0;
    std::array<float, count> values {};
    double position = 0.0;
    bool playing = false;
    float env = 1.0f;                        // 0 fechado, 1 aberto (antes da profundidade)
    float fast = 0.0f, slow = 0.0f;          // detectores do transiente
    int holdLeft = 0, lockout = 0;           // amostras que o gate ainda fica aberto; trava contra disparo duplo
};

} // namespace whynot::dsp
