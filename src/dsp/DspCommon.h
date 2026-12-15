#pragma once

// Peças básicas do DSP da WHYNOT: sem JUCE, para os testes compilarem em segundos.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

#if defined(_M_X64) || defined(__x86_64__) || defined(_M_IX86) || defined(__i386__)
 #include <xmmintrin.h>
 #define WHYNOT_DSP_X86 1
#endif

namespace whynot::dsp
{

constexpr double pi = 3.14159265358979323846;

inline float dbToGain (float db) noexcept
{
    return db <= -120.0f ? 0.0f : std::exp (db * 0.11512925f);   // 10^(db/20), mais barato que pow
}

inline float gainToDb (float gain, float floorDb = -120.0f) noexcept
{
    return gain <= 0.0f ? floorDb : std::max (floorDb, 20.0f * std::log10 (gain));
}

/** tanh em float sem a biblioteca (21/12): o std::tanh era quase todo o custo do saturador (4 por amostra por canal,
    com a sobreamostragem de 4x). Erro absoluto de no máximo 1e-7 contra a tanh em double, ímpar, monótona e nunca
    passa de 1 (conferido no test_dsp e no ajuste, feito aqui: mínimos quadrados nos nós de Chebyshev).
    - |x| < 0,625: x · (1 + d1·x² + ... + d5·x¹⁰);
    - acima: 1 - 2 / (e^(2|x|) + 1), com e^(2|x|) = 2^v: o expoente inteiro entra direto nos bits do float e a parte
      fracionária vai num polinômio de grau 6. |x| acima de 10 vale 10 (tanh(10) arredonda para 1 em float; tanh(9) não). */
inline float fastTanh (float x) noexcept
{
    const float a = std::abs (x);

    if (a < 0.625f)
    {
        const float u = x * x;
        const float p = -0.33333292603492737f + u * (0.13331760466098785f + u * (-0.05376720800995827f
                        + u * (0.02073114924132824f + u * -0.005810004658997059f)));
        return x + x * u * p;
    }

    const float v = std::min (a, 10.0f) * 2.8853900817779268f;   // 2|x| · log2(e)
    const int n = (int) v;                                      // v >= 1,8: o corte é o piso
    const float f = v - (float) n;
    const float p = 1.0f + f * (0.6931470632553101f + f * (0.24022932350635529f + f * (0.05548521876335144f
                    + f * (0.009675536304712296f + f * (0.00124673405662179f + f * 0.00021613943681586534f)))));
    const float e = p * std::bit_cast<float> ((std::uint32_t) (n + 127) << 23);
    return std::copysign (1.0f - 2.0f / (e + 1.0f), x);
}

/** Coeficiente de um polo: o valor percorre ~63% do caminho até o alvo em `ms`. */
inline float onePoleCoeff (float ms, double sampleRate) noexcept
{
    const double samples = std::max (1.0e-3, (double) ms * 0.001 * sampleRate);
    return (float) std::exp (-1.0 / samples);
}

/** Desliga números desnormais (FTZ/DAZ) enquanto existe. Reverb e delay
    decaem até lá, e a CPU fica dezenas de vezes mais lenta com eles. */
class DenormalGuard
{
public:
#if WHYNOT_DSP_X86
    DenormalGuard() noexcept : previous (_mm_getcsr())   { _mm_setcsr (previous | 0x8040u); }
    ~DenormalGuard() noexcept                            { _mm_setcsr (previous); }
private:
    unsigned int previous;
#elif defined(__aarch64__)
    // Apple Silicon: o bit FZ (24) do FPCR zera os desnormais
    DenormalGuard() noexcept   { asm volatile ("mrs %0, fpcr" : "=r" (previous)); asm volatile ("msr fpcr, %0" : : "r" (previous | (1ull << 24))); }
    ~DenormalGuard() noexcept  { asm volatile ("msr fpcr, %0" : : "r" (previous)); }
private:
    std::uint64_t previous = 0;
#endif
};

/** Valor suavizado por um polo (ganhos, misturas, frequências em escala log). */
class Smoothed
{
public:
    void prepare (double sampleRate, float ms) noexcept   { coeff = onePoleCoeff (ms, sampleRate); }
    void setTarget (float t) noexcept                     { target = t; }
    void snap (float v) noexcept                          { target = current = v; }

    float next() noexcept
    {
        const float previous = current;
        current = target + (current - target) * coeff;
        settle (previous);
        return current;
    }

    /** Avança n amostras de uma vez (para quem atualiza coeficientes por sub-bloco). */
    float skip (int n) noexcept
    {
        const float previous = current;
        current = target + (current - target) * std::pow (coeff, (float) n);
        settle (previous);
        return current;
    }

    bool isSmoothing() const noexcept   { return current != target; }
    float getTarget() const noexcept    { return target; }
    float getCurrent() const noexcept   { return current; }

private:
    // Chega no alvo quando está perto o bastante ou quando o float parou de andar
    // (perto de 1,0 o passo vira menor que a precisão e o valor "empaca" para sempre).
    void settle (float previous) noexcept
    {
        if (current == previous || std::abs (current - target) < 1.0e-5f * (1.0f + std::abs (target)))
            current = target;
    }

    float coeff = 0.0f, target = 0.0f, current = 0.0f;
};

/** Filtro de um polo para envelopes: sobe com `attack`, desce com `release`. */
struct Ballistics
{
    float attack = 0.0f, release = 0.0f;

    void set (float attackMs, float releaseMs, double sampleRate) noexcept
    {
        attack = onePoleCoeff (attackMs, sampleRate);
        release = onePoleCoeff (releaseMs, sampleRate);
    }

    float apply (float state, float input) const noexcept
    {
        const float c = input > state ? attack : release;
        return input + (state - input) * c;
    }
};

/** Bloqueio de DC de primeira ordem (~10 Hz), para depois de distorções assimétricas. */
class DcBlocker
{
public:
    void prepare (double sampleRate) noexcept   { r = (float) std::exp (-2.0 * pi * 10.0 / sampleRate); }
    void reset() noexcept                       { x1 = y1 = 0.0f; }

    float process (float x) noexcept
    {
        const float y = x - x1 + r * y1;
        x1 = x;
        y1 = y;
        return y;
    }

private:
    float r = 0.999f, x1 = 0.0f, y1 = 0.0f;
};

} // namespace whynot::dsp
