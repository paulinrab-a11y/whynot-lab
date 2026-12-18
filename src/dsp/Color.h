#pragma once

// Cor: saturador (4x sobreamostrado) e filtro.

#include "DelayLine.h"
#include "Formula.h"
#include "Oversampler.h"
#include "Processor.h"
#include "Svf.h"

#include <array>

namespace whynot::dsp
{

enum class SaturationMode { tape, tube, soft, hard, fuzz };

/** Curva de saturação para uma entrada já amplificada pelo drive (ganho ~1 em sinal baixo). */
float saturate (SaturationMode, float x) noexcept;

class SaturatorProcessor final : public Processor
{
public:
    enum Param { mode, drive, tone, protect, mix, autoGain, output, count };
    enum Meter { compensation };

    static const FxInfo& staticInfo();
    const FxInfo& info() const noexcept override   { return staticInfo(); }

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void setParam (int index, float value) noexcept override;
    void snapToTargets() noexcept override;
    void process (AudioBlock&) noexcept override;
    int latencySamples() const noexcept override   { return latency; }

private:
    static constexpr int subBlock = 32;

    void update() noexcept;
    void updateTilt() noexcept;

    double sampleRate = 48000.0;
    std::array<float, count> values {};
    bool dirty = true;
    int latency = 0;

    std::array<Oversampler4x, 2> oversamplers;
    std::array<DelayLine, 2> cleanDelay;          // para a faixa grave protegida
    std::array<LinkwitzRiley4, 2> cleanSplit, dirtySplit;
    std::array<Svf, 2> lowTilt, highTilt;
    std::array<DcBlocker, 2> dcBlock;
    SvfCoeffs lowTiltCoeffs, highTiltCoeffs;
    bool protectRunning = false, dcActive = false;
    float protectFreq = 0.0f;

    SaturationMode currentMode = SaturationMode::tape, previousMode = SaturationMode::tape;
    Smoothed modeFade, protectMix, toneAmount;
    Smoothed driveGain, wet, outGain, autoCompensation;
    float inMeanSquare = 0.0f, outMeanSquare = 0.0f, rmsCoeff = 0.0f;
};

class FilterProcessor final : public Processor
{
public:
    enum Param { mode, cutoff, resonance, slope, drive, mix, count };

    static const FxInfo& staticInfo();
    const FxInfo& info() const noexcept override   { return staticInfo(); }

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void setParam (int index, float value) noexcept override;
    void snapToTargets() noexcept override;
    void process (AudioBlock&) noexcept override;

private:
    static constexpr int subBlock = 8;

    void updateCoefficients() noexcept;

    double sampleRate = 48000.0;
    std::array<float, count> values {};
    Smoothed logCutoff, q, driveGain, driveAmount, wet, typeFade;
    FilterType currentType = FilterType::lowpass, previousType = FilterType::lowpass;
    SvfCascade filters;
};

/** Filtro que segue (12/12): o nível de um som abre ou fecha um filtro, como o controlador de pico ligado num corte.
    - Fonte: o próprio som (o auto-wah do funk na guitarra e no baixo) ou o sidechain (o kick que fecha o 808).
    - Detector de pico: sobe num polo (o ataque) e desce em dB reto, atravessando os 48 dB no tempo da soltura; o nível de -48 a 0 dBFS (deslocado pela sensibilidade) vira 0 a 1.
    - Corte = base · 2^(profundidade · nível), em oitavas: profundidade positiva abre com o som, negativa fecha.
    - Filtro de estado (12 dB/oit) com os coeficientes refeitos a cada 8 amostras. O medidor 0 é o corte atual em Hz. */
class EnvFilterProcessor final : public Processor
{
public:
    enum Param { source, mode, base, depth, sensitivity, attack, release, resonance, mix, count };

    static const FxInfo& staticInfo();
    const FxInfo& info() const noexcept override   { return staticInfo(); }

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void setParam (int index, float value) noexcept override;
    void snapToTargets() noexcept override;
    void process (AudioBlock&) noexcept override;

private:
    static constexpr int subBlock = 8;

    double sampleRate = 48000.0;
    std::array<float, count> values {};
    float env = 0.0f, attackCoeff = 0.0f, releaseStep = 1.0f;   // a soltura desce em dB reto: a faixa toda (48 dB) no tempo dela
    Smoothed logBase, octaves, q, wet;
    SvfCascade filters;
};

/** Controlador de pico (12/12): não muda o som; mede o nível do próprio som ou do sidechain e publica um envelope de
    0 a 1 no medidor 0, que o motor usa para mover parâmetros de outros efeitos da trilha (Insert::targets).
    - Detector igual ao do filtro que segue: sobe num polo (o ataque) e desce em dB reto, os 48 dB no tempo da soltura.
    - Envelope = nível de -48 a 0 dBFS (deslocado pela sensibilidade) levado a 0..1, com a curva (expoente: 1 = reta).
    - Inverter: o som alto leva o envelope a 0 (o kick que abaixa algo). */
class PeakControllerProcessor final : public Processor
{
public:
    enum Param { source, sensitivity, attack, release, curve, invert, count };

    static const FxInfo& staticInfo();
    const FxInfo& info() const noexcept override   { return staticInfo(); }

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void setParam (int index, float value) noexcept override;
    void process (AudioBlock&) noexcept override;

    /** O envelope (0 a 1) de um nível de pico, com estes valores (para o teste e a interface). */
    static float envelopeFor (float peak, float sensitivityDb, float curve, bool invert) noexcept;

private:
    double sampleRate = 48000.0;
    std::array<float, count> values {};
    float env = 0.0f, attackCoeff = 0.0f, releaseStep = 1.0f;
};

/** Controlador de fórmula (20/12): não muda o som; o valor de uma conta escrita pelo usuário (no tempo da música, no
    nível do som e nos knobs a, b, c) vai para o medidor 0 e move os parâmetros ligados, como o controlador de pico.
    O programa chega pronto da thread de mensagem (setProgram, ponteiro de um RtObjectSlot do plugin); sem ele, vale
    defaultFormula. */
class FormulaControllerProcessor final : public Processor
{
public:
    enum Param { a, b, c, bpm, count };
    static constexpr const char* defaultFormula = "0.5 + 0.5*sin(2*pi*t)";   // uma volta por tempo

    static const FxInfo& staticInfo();
    const FxInfo& info() const noexcept override   { return staticInfo(); }

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void setParam (int index, float value) noexcept override;
    void setTransport (double seconds, bool playing) noexcept override   { position = seconds; }

    // (28/12) a fórmula anda em tempos (t): no andamento de agora, pelo mapa de tempo
    void setTransportBeats (double beats, double bpmNow, bool) noexcept override
    {
        values[bpm] = (float) bpmNow;
        position = beats * 60.0 / std::max (20.0, bpmNow);
    }
    void process (AudioBlock&) noexcept override;

    /** Thread de áudio, antes de process: o programa a usar (nullptr = o padrão). Vale até a próxima chamada. */
    void setProgram (const formula::Program* p) noexcept   { program = p; }

private:
    double sampleRate = 48000.0, position = 0.0;
    std::array<float, count> values {};
    formula::Program fallback;
    const formula::Program* program = nullptr;
    float env = 0.0f, attackCoeff = 0.0f, releaseStep = 1.0f;
};

} // namespace whynot::dsp
