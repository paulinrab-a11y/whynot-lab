#include "Vocoder.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace whynot::dsp
{

namespace
{
    const char* const carrierNames[] = { "Nota no tom", "Acorde no tom", "Ruído (sussurro)", "Outra trilha (sidechain)" };
    const char* const keyNames[] = { "Dó", "Dó#", "Ré", "Ré#", "Mi", "Fá", "Fá#", "Sol", "Sol#", "Lá", "Lá#", "Si" };
    // a mesma ordem das escalas do projeto e da afinação
    const char* const scaleNames[] = { "Menor", "Maior", "Menor harmônica", "Frígio", "Dórico", "Pentatônica menor", "Cromática",
                                       "Personalizada" };
    const char* const bandNames[] = { "8", "16", "24" };
    constexpr int bandChoices[] = { 8, 16, 24 };

    const ParamInfo vocoderParams[] = {
        { "carrier", "Portadora", 0, 3, 0, "", ParamKind::choice, false, carrierNames,
          "O som que vai falar: uma nota no tom (o robô do funk), o acorde do tom (coral de robôs), ruído (sussurro) ou "
          "outra trilha ligada no sidechain (o synth tocando os acordes). Sem trilha ligada, vale a nota no tom." },
        { "key",     "Tom",       0, 11, 0, "", ParamKind::choice, false, keyNames,
          "Tônica da portadora. Ao entrar no mixer, o efeito pega o tom do projeto." },
        { "scale",   "Escala",    0, 7, 0, "", ParamKind::choice, false, scaleNames,
          "No acorde: menor (nas escalas menores) ou maior (nas outras)." },
        { "follow",  "Seguir o tom do projeto", 0, 1, 1, "", ParamKind::toggle, false, {},
          "Ligado: quando o tom do projeto muda, a portadora muda junto. Escolher o tom aqui desliga." },
        { "octave",  "Oitava",   -2, 1, 0, "", ParamKind::continuous, false, {},
          "A altura da portadora: 0 é a tônica a partir do Dó 3 (130 Hz); -1 desce para o grave do robô." },
        { "bands",   "Bandas",    0, 2, 1, "", ParamKind::choice, false, bandNames,
          "Quantas faixas de frequência: 8 soa mais robô e menos claro; 24 fala mais claro." },
        { "release", "Soltura",   5, 200, 25, "ms", ParamKind::continuous, true, {},
          "Quanto cada banda demora para cair quando a voz para. Curto = picotado; longo = arrastado." },
        { "clarity", "Clareza",   0, 100, 30, "%", ParamKind::continuous, false, {},
          "Quanto do agudo da voz (acima de 5 kHz) volta por cima: o \"s\" e o \"t\" continuam entendidos." },
        { "mix",     "Mistura",   0, 100, 100, "%", ParamKind::continuous, false, {},
          "Quanto do robô entra; o resto é a voz original." },
        { "autoGain", "Volume automático", 0, 1, 1, "", ParamKind::toggle, false, {},
          "Ligado: o robô sai no mesmo volume da voz que entra (de -12 a +18 dB de correção). Com a voz calada, fica onde estava." },
    };

    static_assert (std::size (vocoderParams) == VocoderProcessor::count);

    bool minorScale (int scaleIndex) noexcept
    {
        return scaleIndex == 0 || scaleIndex == 2 || scaleIndex == 3 || scaleIndex == 5;
    }

    /** Serra com PolyBLEP: arredonda o degrau da virada, que sem isso viraria aliasing. */
    float polyBlepSaw (double phase, double increment) noexcept
    {
        double value = 2.0 * phase - 1.0;

        if (phase < increment)
        {
            const double t = phase / increment;
            value -= t + t - t * t - 1.0;
        }
        else if (phase > 1.0 - increment)
        {
            const double t = (phase - 1.0) / increment;
            value -= t * t + t + t + 1.0;
        }

        return (float) value;
    }
}

const FxInfo& VocoderProcessor::staticInfo()
{
    static const FxInfo info { "vocoder", "Vocoder", "Vocod.", "Voz",
                               "A voz robô do funk e do phonk: a voz dá as palavras e uma nota (ou o acorde) no tom do projeto dá "
                               "a altura. Também faz o sussurro, com ruído no lugar da nota, e fala no som de outra trilha "
                               "ligada no sidechain.",
                               vocoderParams, true };
    return info;
}

int VocoderProcessor::carrierNotes (int carrierMode, int keyRoot, int scaleIndex, int octaveShift, double* hzOut) noexcept
{
    const int root = 48 + std::clamp (keyRoot, 0, 11) + 12 * std::clamp (octaveShift, -2, 1);   // 48 = Dó 3
    const int intervals[3] = { 0, minorScale (scaleIndex) ? 3 : 4, 7 };
    const int n = carrierMode == chord ? 3 : 1;

    for (int i = 0; i < n; ++i)
        hzOut[i] = 440.0 * std::pow (2.0, (root + intervals[i] - 69) / 12.0);

    return n;
}

void VocoderProcessor::prepare (double rate, int)
{
    sampleRate = rate;

    for (int i = 0; i < count; ++i)
        values[(size_t) i] = vocoderParams[i].def;

    voiceBallistics.set (2.0f, values[release], rate);
    carrierBallistics.set (2.0f, 25.0f, rate);
    clarityCoeffs = SvfCoeffs::make (FilterType::highpass, 5000.0, 0.707, 0.0, rate);
    wet.prepare (rate, 20.0f);
    clarityGain.prepare (rate, 20.0f);
    powerCoeff = onePoleCoeff (200.0f, rate);
    gainCoeff = onePoleCoeff (50.0f, rate);
    snapToTargets();
    rebuildBands();
    rebuildCarrier();
    reset();
}

void VocoderProcessor::reset() noexcept
{
    for (auto& b : bandState)
    {
        b.voiceA.reset();
        b.voiceB.reset();
        b.carrierA.reset();
        b.carrierB.reset();
        b.voiceEnv = b.carrierEnv = 0.0f;
    }

    clarityFilter.reset();
    voicePower = robotPower = 0.0f;
    makeup = 1.0f;
    phase = {};
    noiseState = 0x9E3779B9u;
}

void VocoderProcessor::setParam (int index, float value) noexcept
{
    if (index < 0 || index >= count || values[(size_t) index] == value)
        return;

    values[(size_t) index] = value;

    // os coeficientes se refazem no começo do próximo bloco, não aqui (setParam pode chegar várias vezes por bloco)
    if (index == bands)
        bandsDirty = true;
    else if (index == carrier || index == key || index == scale || index == octave)
        carrierDirty = true;
    else if (index == release)
        voiceBallistics.set (2.0f, value, sampleRate);
}

void VocoderProcessor::snapToTargets() noexcept
{
    wet.snap (values[mix] * 0.01f);
    clarityGain.snap (values[clarity] * 0.01f);
}

void VocoderProcessor::rebuildBands() noexcept
{
    bandsDirty = false;
    activeBands = bandChoices[std::clamp ((int) values[bands], 0, 2)];

    const double top = std::min (highestHz, sampleRate * 0.45);
    const double ratio = std::pow (top / lowestHz, 1.0 / (activeBands - 1));
    const double q = std::sqrt (ratio) / (ratio - 1.0);   // a largura de cada banda encosta na da vizinha

    for (int b = 0; b < activeBands; ++b)
    {
        centres[(size_t) b] = lowestHz * std::pow (ratio, b);
        coeffs[(size_t) b] = SvfCoeffs::make (FilterType::bandpass, centres[(size_t) b], q, 0.0, sampleRate);
    }
}

void VocoderProcessor::rebuildCarrier() noexcept
{
    carrierDirty = false;
    double hz[3] {};
    voices = carrierNotes ((int) values[carrier] == chord ? (int) chord : (int) note, (int) values[key], (int) values[scale], (int) std::lround (values[octave]), hz);

    for (int i = 0; i < voices; ++i)
        increment[(size_t) i] = hz[i] / sampleRate;
}

float VocoderProcessor::nextCarrier (int mode) noexcept
{
    if (mode == noise)
    {
        noiseState ^= noiseState << 13;
        noiseState ^= noiseState >> 17;
        noiseState ^= noiseState << 5;
        return (float) ((double) noiseState / 2147483648.0 - 1.0);
    }

    float sum = 0.0f;

    for (int i = 0; i < voices; ++i)
    {
        auto& ph = phase[(size_t) i];
        const auto inc = increment[(size_t) i];
        sum += polyBlepSaw (ph, inc);
        ph += inc;

        if (ph >= 1.0)
            ph -= 1.0;
    }

    return sum / (float) voices;
}

void VocoderProcessor::process (AudioBlock& block) noexcept
{
    if (bandsDirty)
        rebuildBands();

    if (carrierDirty)
        rebuildCarrier();

    wet.setTarget (values[mix] * 0.01f);
    clarityGain.setTarget (values[clarity] * 0.01f);

    constexpr float floor = 1.0e-4f;   // o achatamento da portadora não divide por quase zero
    const int nb = activeBands;
    // outra trilha: só com o sidechain ligado; sem ele, a nota no tom (o efeito nunca fica mudo por falta de ligação)
    const bool external = (int) values[carrier] == sidechain && block.sideLeft != nullptr && block.sideRight != nullptr;
    const int synthMode = (int) values[carrier] == sidechain ? (int) note : (int) values[carrier];

    for (int i = 0; i < block.numSamples; ++i)
    {
        const float dryL = block.left[i], dryR = block.right[i];
        const float voice = 0.5f * (dryL + dryR);
        const float source = external ? 0.5f * (block.sideLeft[i] + block.sideRight[i]) : nextCarrier (synthMode);
        float robot = 0.0f;

        for (int b = 0; b < nb; ++b)
        {
            auto& s = bandState[(size_t) b];
            const auto& c = coeffs[(size_t) b];
            const float v = s.voiceB.process (s.voiceA.process (voice, c), c);
            const float k = s.carrierB.process (s.carrierA.process (source, c), c);

            s.voiceEnv = voiceBallistics.apply (s.voiceEnv, std::abs (v));
            s.carrierEnv = carrierBallistics.apply (s.carrierEnv, std::abs (k));

            // a banda da portadora com volume 1 (achatada), vezes o volume da voz nesta banda
            robot += k / (s.carrierEnv + floor) * s.voiceEnv;
        }

        robot += clarityGain.next() * clarityFilter.process (voice, clarityCoeffs);

        // volume automático: o ganho que iguala o robô à voz, só andando com a voz soando (acima de -60 dB)
        voicePower = voice * voice + (voicePower - voice * voice) * powerCoeff;
        robotPower = robot * robot + (robotPower - robot * robot) * powerCoeff;

        if (values[autoGain] >= 0.5f)
        {
            if (voicePower > 1.0e-6f && robotPower > 1.0e-12f)
            {
                const float target = std::clamp (std::sqrt (voicePower / robotPower), 0.25f, 8.0f);
                makeup = target + (makeup - target) * gainCoeff;
            }
        }
        else
        {
            makeup = 1.0f + (makeup - 1.0f) * gainCoeff;
        }

        robot *= makeup;

        const float w = wet.next();
        block.left[i] = dryL + (robot - dryL) * w;
        block.right[i] = dryR + (robot - dryR) * w;
    }
}

} // namespace whynot::dsp
