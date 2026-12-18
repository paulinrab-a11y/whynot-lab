#include "Rhythm.h"

#include <algorithm>
#include <cmath>

namespace whynot::dsp
{

namespace
{
    const char* const rhythmModes[] = { "Gate rítmico", "Picote", "Freio de fita", "Meia velocidade", "Auto pan", "Tremolo" };
    const char* const rhythmDivisions[] = { "1/16", "1/8", "1/4", "1/2", "1 compasso" };
    const char* const rhythmSlices[] = { "1/64", "1/32", "1/16", "1/8" };
    constexpr double divisionBeats[] = { 0.25, 0.5, 1.0, 2.0, 4.0 };
    constexpr double sliceBeats[] = { 0.0625, 0.125, 0.25, 0.5 };

    const ParamInfo rhythmParams[] = {
        { "mode",     "Modo",     0, 5, 1, "", ParamKind::choice, false, rhythmModes,
          "Gate rítmico corta o volume; Picote repete o começo de cada pedaço; Freio de fita desacelera até parar; "
          "Meia velocidade toca cada pedaço na metade do tempo, uma oitava abaixo; Auto pan leva o som de um lado ao outro "
          "e volta a cada pedaço; Tremolo abaixa e sobe o volume a cada pedaço." },
        { "division", "Grade",    0, 4, 2, "", ParamKind::choice, false, rhythmDivisions,
          "O tamanho de cada pedaço, preso à grade da música. O freio e a meia velocidade soam bem em 1/2 e 1 compasso." },
        { "slice",    "Pedaço",   0, 3, 1, "", ParamKind::choice, false, rhythmSlices,
          "No Picote: o trecho que se repete no começo de cada pedaço. Menor = mais metralhadora." },
        { "amount",   "Quanto",   0, 100, 50, "%", ParamKind::continuous, false, {},
          "No gate: quanto do pedaço fica aberto. No freio: quanto do fim do pedaço freia (100% = o pedaço inteiro). "
          "No auto pan e no tremolo: a profundidade (100% = de um lado ao outro; o volume vai a zero)." },
        { "mix",      "Mistura",  0, 100, 100, "%", ParamKind::continuous, false, {},
          "Quanto do som mexido entra. Automatize para ligar o efeito só no fim da frase." },
        { "bpm",      "Andamento", 20, 999, 120, "BPM", ParamKind::continuous, false, {}, "Vem do projeto.", true },
    };

    static_assert (std::size (rhythmParams) == RhythmProcessor::count);
}

const FxInfo& RhythmProcessor::staticInfo()
{
    static const FxInfo info { "picote", "Picote", "Picote", "Ritmo",
                               "Volume e tempo presos à grade da música: gate rítmico, picote (a repetição do trap), freio de fita "
                               "(o tape stop do phonk), meia velocidade, auto pan e tremolo. Só mexe com a música tocando.",
                               rhythmParams };
    return info;
}

void RhythmProcessor::prepare (double rate, int)
{
    sampleRate = rate;

    for (int i = 0; i < count; ++i)
        values[(size_t) i] = rhythmParams[i].def;

    ringSize = std::max (1024, (int) std::ceil (memorySeconds * rate));

    for (auto& r : ring)
        r.assign ((size_t) ringSize, 0.0f);

    gateCoeff = onePoleCoeff (1.0f, rate);
    reset();
}

void RhythmProcessor::reset() noexcept
{
    for (auto& r : ring)
        std::fill (r.begin(), r.end(), 0.0f);

    writeIndex = 0;
    recorded = 0;
    window = -1;
    windowValid = false;
    gateGain = 1.0f;
}

void RhythmProcessor::setParam (int index, float value) noexcept
{
    if (index >= 0 && index < count)
        values[(size_t) index] = value;
}

void RhythmProcessor::setTransport (double seconds, bool isPlaying) noexcept
{
    // pulou (Ctrl+clique na régua, laço do padrão) ou acabou de dar play: a memória não vale para o pedaço de agora
    if (! isPlaying || ! playing || std::abs (seconds - position) > 0.002)
    {
        recorded = 0;
        window = -1;
    }

    position = seconds;
    playing = isPlaying;
}

void RhythmProcessor::setTransportBeats (double beats, double bpmNow, bool isPlaying) noexcept
{
    // (28/12) a posição guardada anda em segundos no andamento do bloco anterior: compara em tempos, senão uma rampa
    // de andamento pareceria um pulo a cada bloco e apagaria a memória
    const double before = std::max (20.0, (double) values[bpm]) / 60.0;
    const double now = std::max (20.0, bpmNow) / 60.0;

    if (! isPlaying || ! playing || std::abs (beats - position * before) > 0.002 * before)
    {
        recorded = 0;
        window = -1;
    }

    values[bpm] = (float) bpmNow;
    position = beats / now;
    playing = isPlaying;
}

float RhythmProcessor::read (int ch, double offset) const noexcept
{
    const auto& r = ring[(size_t) ch];
    const double whole = std::floor (offset);
    const double frac = offset - whole;
    const int a = (windowStart + (int) whole) % ringSize;

    if (frac <= 0.0)
        return r[(size_t) a];

    const int b = (a + 1) % ringSize;
    return (float) (r[(size_t) a] + (r[(size_t) b] - r[(size_t) a]) * frac);
}

void RhythmProcessor::process (AudioBlock& block) noexcept
{
    const int n = block.numSamples;

    if (! playing)
        return;   // parado: o som passa como está (a grade é a da música)

    const int m = (int) values[mode];
    const double bps = std::max (20.0, (double) values[bpm]) / 60.0;
    const double divBeats = divisionBeats[std::clamp ((int) values[division], 0, 4)];
    const double windowSamples = divBeats / bps * sampleRate;
    const double sliceSamples = sliceBeats[std::clamp ((int) values[slice], 0, 3)] / bps * sampleRate;
    const double share = std::clamp ((double) values[amount] * 0.01, 0.0, 1.0);
    const float wetMix = std::clamp (values[mix] * 0.01f, 0.0f, 1.0f);
    const double fadeSamples = std::max (1.0, fadeSeconds * sampleRate);
    const bool fits = windowSamples < (double) ringSize - 2.0;
    float* io[2] = { block.left, block.right };

    for (int i = 0; i < n; ++i)
    {
        const double beats = position * bps;
        const auto index = (int64_t) std::floor (beats / divBeats);
        const double t = (beats - (double) index * divBeats) / bps * sampleRate;   // amostras desde o começo do pedaço

        for (int ch = 0; ch < 2; ++ch)
            ring[(size_t) ch][(size_t) writeIndex] = io[ch][i];

        if (index != window)
        {
            window = index;
            const auto back = (int64_t) std::llround (t);
            windowValid = fits && recorded >= back;
            windowStart = (int) (((int64_t) writeIndex - back % ringSize + ringSize) % ringSize);
        }

        ++recorded;

        // auto pan e tremolo: uma onda por pedaço, a fase vem do relógio da música (o mesmo pedaço soa igual em todo play)
        float lfoGain[2] = { 1.0f, 1.0f };

        if (m == autoPan || m == tremolo)
        {
            const double phase = 2.0 * pi * t / windowSamples;

            if (m == autoPan)
            {
                // pan de potência constante: no meio, os dois lados em 1 (o som não muda); no canto, um lado some
                const double x = share * std::sin (phase);
                const double angle = (x + 1.0) * pi * 0.25;
                lfoGain[0] = (float) (std::sqrt (2.0) * std::cos (angle));
                lfoGain[1] = (float) (std::sqrt (2.0) * std::sin (angle));
            }
            else
            {
                lfoGain[0] = lfoGain[1] = (float) (1.0 - share * 0.5 * (1.0 - std::cos (phase)));   // cheio no começo do pedaço
            }
        }

        // o ganho do gate anda uma vez por amostra, igual nos dois lados
        if (m == gate)
        {
            const float target = t < share * windowSamples ? 1.0f : 0.0f;
            gateGain = target + (gateGain - target) * gateCoeff;
        }

        for (int ch = 0; ch < 2; ++ch)
        {
            const float live = io[ch][i];
            float wet = live;

            if (m == gate)
            {
                wet = live * gateGain;
            }
            else if (m == autoPan || m == tremolo)
            {
                wet = live * lfoGain[ch];
            }
            else if (windowValid)
            {
                double offset = t;
                float gain = 1.0f;

                if (m == stutter)
                {
                    offset = std::fmod (t, sliceSamples);
                }
                else if (m == halfSpeed)
                {
                    offset = t * 0.5;
                }
                else if (m == tapeStop)
                {
                    // a velocidade cai em reta de 1 a 0 nos últimos `share` do pedaço: a posição é a integral dela
                    const double brake = windowSamples * (1.0 - share);
                    const double length = std::max (1.0, windowSamples - brake);

                    if (t > brake)
                    {
                        const double tau = t - brake;
                        offset = brake + tau - tau * tau / (2.0 * length);
                        gain = (float) std::max (0.0, 1.0 - tau / length);   // e o volume cai junto, até parar
                    }
                }

                wet = read (ch, std::min (offset, t)) * gain;

                // no fim do pedaço, volta ao vivo em 3 ms (o próximo pedaço começa no som de agora)
                const float f = (float) std::clamp ((windowSamples - t) / fadeSamples, 0.0, 1.0);
                wet = live + (wet - live) * f;
            }

            io[ch][i] = live + (wet - live) * wetMix;
        }

        writeIndex = (writeIndex + 1) % ringSize;
        position += 1.0 / sampleRate;
    }
}

//==============================================================================
// Gate de passos (21/12)

namespace
{
    const char* const gateTriggers[] = { "Tempo (grade)", "Transiente do som", "Transiente do sidechain" };
    const char* const gatePatterns[] = { "Todos", "Um sim, um não", "Galope", "3-3-2", "Contratempo", "Síncope", "Quebrado",
                                         "Rolo no fim" };
    const char* const gatePatternSteps[] = { "xxxxxxxxxxxxxxxx", "x.x.x.x.x.x.x.x.", "x.xxx.xxx.xxx.xx", "x..x..x.x..x..x.",
                                             "..x...x...x...x.", "x..x..x...x.x...", "xx.x.xx.x.xx.x.x", "x...x...x...xxxx" };
    const char* const gateSteps[] = { "1/32", "1/16", "1/8" };
    constexpr double gateStepBeats[] = { 0.125, 0.25, 0.5 };

    const ParamInfo gateParams[] = {
        { "trigger",     "Disparo",        0, 2, 0,      "",   ParamKind::choice,     false, gateTriggers,
          "Tempo: o padrão segue a grade da música. Transiente: cada ataque do som (ou do sidechain) abre o gate." },
        { "pattern",     "Padrão",         0, 7, 1,      "",   ParamKind::choice,     false, gatePatterns,
          "Os 16 passos que abrem, no modo Tempo." },
        { "step",        "Passo",          0, 2, 1,      "",   ParamKind::choice,     false, gateSteps, "O tamanho de cada passo." },
        { "open",        "Aberto",         5, 100, 60,   "%",  ParamKind::continuous, false, {},
          "Quanto de cada passo ligado fica aberto." },
        { "length",      "Duração",        10, 2000, 150, "ms", ParamKind::continuous, true,  {},
          "No modo Transiente: quanto o gate fica aberto depois de cada ataque." },
        { "sensitivity", "Sensibilidade",  0, 100, 50,   "%",  ParamKind::continuous, false, {},
          "No modo Transiente: mais alto pega ataques mais fracos." },
        { "attack",      "Ataque",         0.5f, 50, 2,  "ms", ParamKind::continuous, true,  {}, "Quanto o gate leva para abrir." },
        { "release",     "Soltura",        1, 300, 15,   "ms", ParamKind::continuous, true,  {}, "Quanto o gate leva para fechar." },
        { "depth",       "Profundidade",   0, 100, 100,  "%",  ParamKind::continuous, false, {},
          "100% fecha tudo; menos deixa um fundo do som passar." },
        { "mix",         "Mistura",        0, 100, 100,  "%",  ParamKind::continuous, false, {} },
        { "bpm",         "Andamento",      20, 999, 120, "BPM", ParamKind::continuous, false, {}, "Vem do projeto.", true },
    };
}

const char* PatternGateProcessor::patternSteps (int index) noexcept
{
    return gatePatternSteps[std::clamp (index, 0, patternCount - 1)];
}

const FxInfo& PatternGateProcessor::staticInfo()
{
    static const FxInfo info { "patterngate", "Gate de passos", "Passos", "Ritmo",
                               "Abre e fecha o som num padrão de 16 passos na grade da música, ou a cada ataque (o kick que "
                               "abre o pad). O pad vira ritmo; o 808 longo corta no tempo.",
                               gateParams, true };
    return info;
}

void PatternGateProcessor::prepare (double rate, int)
{
    sampleRate = rate;
    reset();
}

void PatternGateProcessor::reset() noexcept
{
    env = values[trigger] < 0.5f ? 1.0f : 0.0f;
    fast = slow = 0.0f;
    holdLeft = lockout = 0;
}

void PatternGateProcessor::setParam (int index, float value) noexcept
{
    if (index >= 0 && index < count)
        values[(size_t) index] = value;
}

void PatternGateProcessor::snapToTargets() noexcept {}

void PatternGateProcessor::setTransport (double seconds, bool isPlaying) noexcept
{
    position = seconds;
    playing = isPlaying;
}

void PatternGateProcessor::setTransportBeats (double beats, double bpmNow, bool isPlaying) noexcept
{
    values[bpm] = (float) bpmNow;   // (28/12) o passo da grade no andamento de agora
    position = beats * 60.0 / std::max (20.0, bpmNow);
    playing = isPlaying;
}

void PatternGateProcessor::process (AudioBlock& block) noexcept
{
    const DenormalGuard guard;
    const int n = block.numSamples;
    const int trig = std::clamp ((int) values[trigger], 0, 2);
    const bool byTime = trig == time;

    if (byTime && ! playing)
    {
        // parado: o som passa (a grade é a da música); o gate volta aberto para o play começar sem fade
        env = 1.0f;
        setMeter (gain, 1.0f);
        return;
    }

    const float aCoeff = onePoleCoeff (std::max (0.5f, values[attack]), sampleRate);
    const float rCoeff = onePoleCoeff (std::max (1.0f, values[release]), sampleRate);
    const float floorGain = 1.0f - std::clamp (values[depth] * 0.01f, 0.0f, 1.0f);
    const float wetMix = std::clamp (values[mix] * 0.01f, 0.0f, 1.0f);

    // tempo
    const double bps = std::max (20.0, (double) values[bpm]) / 60.0;
    const double stepBeats = gateStepBeats[std::clamp ((int) values[step], 0, 2)];
    const double openShare = std::clamp ((double) values[open] * 0.01, 0.0, 1.0);
    const char* steps = patternSteps ((int) values[pattern]);

    // transiente: o rápido segue o ataque em ~1 ms; o lento, a média de ~40 ms. Dispara quando o rápido passa o lento
    // pela razão (de 4x a 1,25x, conforme a sensibilidade) e está acima de -50 dBFS; depois espera 40 ms.
    const float fastUp = onePoleCoeff (1.0f, sampleRate), fastDown = onePoleCoeff (15.0f, sampleRate);
    const float slowCoeff = onePoleCoeff (40.0f, sampleRate);
    const float ratio = 4.0f - 2.75f * std::clamp (values[sensitivity] * 0.01f, 0.0f, 1.0f);
    const int holdSamples = (int) (std::max (1.0f, values[length]) * 0.001f * (float) sampleRate);
    const int lockSamples = (int) (0.04 * sampleRate);
    const bool useSide = trig == sidechain && block.sideLeft != nullptr;

    for (int i = 0; i < n; ++i)
    {
        bool isOpen;

        if (byTime)
        {
            const double beats = position * bps;
            const auto index = (int64_t) std::floor (beats / stepBeats);
            const double into = beats / stepBeats - (double) index;   // 0 a 1 dentro do passo
            isOpen = steps[(size_t) (index & 15)] == 'x' && into < openShare;
            position += 1.0 / sampleRate;
        }
        else
        {
            const float l = useSide ? block.sideLeft[i] : block.left[i];
            const float r = useSide ? (block.sideRight != nullptr ? block.sideRight[i] : l) : block.right[i];
            const float x = std::max (std::abs (l), std::abs (r));
            fast = x > fast ? x + (fast - x) * fastUp : x + (fast - x) * fastDown;
            slow = x + (slow - x) * slowCoeff;

            if (lockout > 0)
                --lockout;
            else if (fast > 0.00316f && fast > ratio * slow)
            {
                holdLeft = holdSamples;
                lockout = lockSamples;
            }

            isOpen = holdLeft > 0;

            if (holdLeft > 0)
                --holdLeft;
        }

        const float target = isOpen ? 1.0f : 0.0f;
        env = target + (env - target) * (target > env ? aCoeff : rCoeff);
        const float g = floorGain + (1.0f - floorGain) * env;
        const float w = 1.0f + wetMix * (g - 1.0f);
        block.left[i] *= w;
        block.right[i] *= w;
    }

    setMeter (gain, floorGain + (1.0f - floorGain) * env);
}

} // namespace whynot::dsp
