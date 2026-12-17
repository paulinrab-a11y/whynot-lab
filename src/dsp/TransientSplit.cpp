#include "TransientSplit.h"

#include <algorithm>
#include <cmath>

namespace whynot::dsp
{

namespace
{
    const char* const listenModes[] = { "Tudo", "Só o ataque", "Só o corpo" };

    const ParamInfo splitParams[] = {
        { "attack", "Ataque",  -40, 12, 0, "dB", ParamKind::continuous, false, {}, "Volume do começo de cada batida. -40 cala o ataque." },
        { "body",   "Corpo",   -40, 12, 0, "dB", ParamKind::continuous, false, {}, "Volume do resto do som, depois do ataque. -40 cala o corpo." },
        { "length", "Tamanho do ataque", 5, 200, 30, "ms", ParamKind::continuous, true, {}, "Quanto do começo conta como ataque." },
        { "listen", "Ouvir",   0, 2, 0, "", ParamKind::choice, false, listenModes, "Ouça só uma parte para acertar o tamanho do ataque." },
        { "output", "Saída",   -24, 12, 0, "dB" },
    };

    static_assert (std::size (splitParams) == TransientSplitProcessor::count);
}

const FxInfo& TransientSplitProcessor::staticInfo()
{
    static const FxInfo info { "split", "Separador", "Separa", "Dinâmica",
                               "Divide o som em ataque e corpo, com um volume para cada: estalo do kick sem embolar o grave.",
                               splitParams };
    return info;
}

void TransientSplitProcessor::prepare (double rate, int)
{
    sampleRate = rate;

    for (int i = 0; i < count; ++i)
        values[(size_t) i] = splitParams[i].def;

    listenMode = both;
    peakRelease = onePoleCoeff (20.0f, rate);   // segura o pico entre as ondas de um grave de até ~50 Hz
    fast.set (0.1f, 1.0f, rate);
    slow.set (15.0f, 60.0f, rate);
    hold.set (0.2f, splitParams[length].def / 3.0f, rate);

    for (auto* s : { &attackGain, &bodyGain, &outGain })
    {
        s->prepare (rate, 20.0f);
        s->snap (1.0f);
    }

    reset();
}

void TransientSplitProcessor::reset() noexcept
{
    peakHeld = envFast = envSlow = weight = 0.0f;
}

void TransientSplitProcessor::snapToTargets() noexcept
{
    for (auto* s : { &attackGain, &bodyGain, &outGain })
        s->snap (s->getTarget());
}

void TransientSplitProcessor::setParam (int index, float value) noexcept
{
    if (index < 0 || index >= count)
        return;

    values[(size_t) index] = value;
    const auto gainOf = [] (float db) { return db <= -40.0f ? 0.0f : dbToGain (db); };

    switch (index)
    {
        case attack: attackGain.setTarget (gainOf (value)); break;
        case body:   bodyGain.setTarget (gainOf (value)); break;
        case length: hold.set (0.2f, std::clamp (value, 5.0f, 200.0f) / 3.0f, sampleRate); break;   // o peso cai a quase zero no tamanho pedido
        case listen: listenMode = std::clamp ((int) std::lround (value), 0, 2); break;
        case output: outGain.setTarget (dbToGain (value)); break;
        default: break;
    }
}

void TransientSplitProcessor::process (AudioBlock& block) noexcept
{
    const DenormalGuard guard;
    constexpr float floorLevel = 1.0e-5f, toDb = 8.6858896f, fullAt = 6.0f;   // 6 dB acima do lento = ataque inteiro

    for (int i = 0; i < block.numSamples; ++i)
    {
        const float l = block.left[i], r = block.right[i];
        const float level = std::max (std::abs (l), std::abs (r));
        peakHeld = level > peakHeld ? level : peakHeld * peakRelease;
        envFast = fast.apply (envFast, peakHeld);
        envSlow = slow.apply (envSlow, peakHeld);

        // o rápido passa à frente do lento só no começo das batidas (na queda o lento fica acima); o peso cai no tamanho do ataque
        const float onsetDb = toDb * std::log (std::max (envFast, floorLevel) / std::max (envSlow, floorLevel));
        weight = hold.apply (weight, std::clamp (onsetDb / fullAt, 0.0f, 1.0f));

        const float ga = attackGain.next(), gb = bodyGain.next(), go = outGain.next();
        const float wa = listenMode == bodyOnly ? 0.0f : weight * ga;
        const float wb = listenMode == attackOnly ? 0.0f : (1.0f - weight) * gb;
        const float g = (wa + wb) * go;
        block.left[i] = l * g;
        block.right[i] = r * g;
    }
}

} // namespace whynot::dsp
