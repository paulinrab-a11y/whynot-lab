#pragma once

// Osciloscópio e vetorscópio do Medidor (22/12, item da pesquisa: ver fase e mono do grave antes de exportar).
// Contas puras, sem JUCE: a tela chama com as últimas amostras das derivações (SpectrumTap) do medidor.

#include <cmath>

namespace whynot::dsp::scope
{

/** Onde começa a janela do osciloscópio: a última subida por zero (de <= 0 para > 0) que ainda deixa `window`
    amostras depois dela, para a onda parar parada na tela. Sem subida (silêncio, DC): n - window. */
inline int trigger (const float* x, int n, int window) noexcept
{
    if (n <= window || window <= 0)
        return 0;

    for (int i = n - window; i > 0; --i)
        if (x[i - 1] <= 0.0f && x[i] > 0.0f)
            return i;

    return n - window;
}

struct Dot { float x, y; };

/** Um ponto do vetorscópio (Lissajous girado 45°): mono fica na vertical, fase invertida na horizontal, o estéreo
    aberto espalha. Escala 1 = amostra cheia (0 dBFS) na borda. */
inline Dot vector (float left, float right) noexcept
{
    constexpr float k = 0.70710678f;
    return { (right - left) * k, (left + right) * k };
}

} // namespace whynot::dsp::scope
