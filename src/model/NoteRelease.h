#pragma once

// Release por nota (12/12): o tempo que a nota leva para sumir depois de solta, só nela (o 808 que segura a cauda numa
// nota e corta seco na outra). Vai do Projector ao sampler pelo CC 72 (o "release time" do MIDI), numa escala
// logarítmica de 5 ms a 5 s em 127 degraus (cerca de 5,7 % cada); 0 = o release do canal. Sem JUCE.

#include <algorithm>
#include <cmath>

namespace whynot::noterelease
{

constexpr int minMs = 5, maxMs = 5000, controller = 72;

/** ms (0 = o do canal) -> valor do CC 72 (0 = o do canal, 1..127 = 5 ms..5 s). */
inline int toController (int ms) noexcept
{
    if (ms <= 0)
        return 0;

    const double x = std::log ((double) std::clamp (ms, minMs, maxMs) / minMs) / std::log ((double) maxMs / minMs);
    return 1 + (int) std::lround (x * 126.0);
}

/** Valor do CC 72 -> ms; negativo = o do canal. */
inline float fromController (int value) noexcept
{
    if (value <= 0)
        return -1.0f;

    return (float) (minMs * std::pow ((double) maxMs / minMs, (std::min (value, 127) - 1) / 126.0));
}

} // namespace whynot::noterelease
