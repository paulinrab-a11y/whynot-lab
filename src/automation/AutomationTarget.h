#pragma once

#include "AutomationMath.h"
#include "../dsp/FxCatalog.h"
#include "../model/Project.h"

#include <limits>
#include <optional>

namespace whynot::automation
{

/** A faixa de um parâmetro de efeito nativo. */
inline Range rangeOf (const dsp::ParamInfo& p)
{
    Range r;
    r.min = p.min;
    r.max = p.max;
    r.scale = p.logScale && p.min > 0.0f ? Range::Scale::log : Range::Scale::linear;
    r.stepped = p.kind != dsp::ParamKind::continuous;
    return r;
}

/** Os parâmetros VST3 andam de 0 a 1 (o valor que o plugin chama de normalizado). */
inline Range pluginRange()   { return {}; }

/** O andamento (08/12, docs/fl-x-whynot-2026-12.md item 7): kind "tempo", param "bpm", sem trilha. */
inline Range tempoRange()   { return Range { 40.0f, 240.0f }; }

inline AutomationTarget tempoTarget()
{
    AutomationTarget t;
    t.kind = "tempo";
    t.param = "bpm";
    return t;
}

/** O índice de um parâmetro VST3 ("0", "1"...). */
inline bool isIndex (const juce::String& s)   { return s.isNotEmpty() && s.containsOnly ("0123456789") && s.length() < 7; }

/** A faixa do alvo, pelo que existe no projeto; nullopt se ele não existe (trilha, efeito ou
    parâmetro que saiu, parâmetro escondido, canal que não é VST3). O índice de um VST3 não dá para
    conferir sem o plugin aberto: vale qualquer número. */
inline std::optional<Range> rangeFor (const Project& p, const AutomationTarget& t)
{
    if (t.kind == "mixer")
    {
        if (p.findMixer (t.track) != nullptr)
        {
            if (t.param == "volume")   return Range { -100.0f, 6.0f, Range::Scale::fader };
            if (t.param == "pan")      return Range { -1.0f, 1.0f };
        }
    }
    else if (t.kind == "insert")
    {
        if (auto* m = p.findMixer (t.track))
        {
            if (auto* ins = m->findInsert (t.insert))
            {
                if (ins->kind == "vst3")
                    return isIndex (t.param) ? std::optional<Range> (pluginRange()) : std::nullopt;

                if (auto* info = dsp::findEffect (ins->type.toStdString()))
                {
                    const int index = info->indexOf (t.param.toRawUTF8());

                    if (index >= 0 && ! info->params[(size_t) index].hidden)
                        return rangeOf (info->params[(size_t) index]);
                }
            }
        }
    }
    else if (t.kind == "tempo")
    {
        if (t.param == "bpm")
            return tempoRange();
    }
    else if (t.kind == "channel")
    {
        if (auto* c = p.findChannel (t.channel); c != nullptr && c->isPlugin() && isIndex (t.param))
            return pluginRange();
    }

    return std::nullopt;
}

/** Os pontos de uma curva do modelo, com a tensão, para as contas. */
inline std::vector<Point> pointsOf (const AutomationLane& lane)
{
    std::vector<Point> out;
    out.reserve (lane.points.size());

    for (auto& pt : lane.points)
        out.push_back ({ pt.t, pt.v, pt.tension });

    return out;
}

/** O alvo só com os campos do tipo dele (o resto vazio): dois alvos iguais têm a mesma chave. */
inline AutomationTarget tidy (AutomationTarget t)
{
    if (t.kind == "mixer")        { t.channel = {}; t.insert = {}; }
    else if (t.kind == "insert")  { t.channel = {}; }
    else if (t.kind == "channel") { t.track = {}; t.insert = {}; }
    else if (t.kind == "tempo")   { t.track = {}; t.channel = {}; t.insert = {}; }

    return t;
}

/** O mapa de andamento da curva de andamento: (tick, BPM) ligados por retas, com a tensão já virada em retas
    curtas (bake). Vazio sem a curva. Antes do primeiro ponto vale o primeiro; depois do último, o último. */
inline std::vector<std::pair<int, double>> tempoMap (const Project& p)
{
    std::vector<std::pair<int, double>> out;

    if (const auto* lane = p.laneFor (tempoTarget()))
        for (auto& pt : bake (pointsOf (*lane)))
            out.push_back ({ pt.t, (double) tempoRange().fromNormalised (pt.v) });

    return out;
}

/** (31/12, leva 38) Os segundos da música do começo até `tick`, pelo mapa de andamento, como o motor toca: entre dois
    pontos de BPM diferente ele faz rampa em degraus de 1/4 de tempo (até 100, ver MidiExport). Sem a curva, o BPM do
    projeto. Para o lado do modelo pôr o tempo do arquivo de áudio onde o motor põe o bloco (o corte, os takes). */
inline double songSeconds (const std::vector<std::pair<int, double>>& map, double bpm, double tick)
{
    if (map.empty())
        return ticksToSeconds (tick, bpm);

    double seconds = 0.0;
    auto piece = [&] (double from, double to, double bpm)   // o trecho [from, to) num BPM só, até `tick`
    {
        if (tick > from)
            seconds += ticksToSeconds (juce::jmin (to, tick) - from, bpm);
    };

    piece (0.0, map.front().first, map.front().second);

    for (size_t i = 0; i + 1 < map.size(); ++i)
    {
        const auto [t0, b0] = map[i];
        const auto [t1, b1] = map[i + 1];
        const int steps = b1 == b0 ? 1 : (int) juce::jlimit (1.0, 100.0, 4.0 * (t1 - t0) / ticksPerBeat);

        for (int k = 0; k < steps; ++k)
            piece (t0 + (t1 - t0) * (double) k / steps, t0 + (t1 - t0) * (double) (k + 1) / steps, b0 + (b1 - b0) * k / steps);
    }

    piece (map.back().first, std::numeric_limits<double>::max(), map.back().second);
    return seconds;
}

/** O mesmo, montando o mapa (para uma conta só; num laço, monte o mapa uma vez e use a de cima). */
inline double songSeconds (const Project& p, double tick)
{
    return songSeconds (tempoMap (p), p.bpm, tick);
}

/** (21/12, leva 45) A conta inversa: o tick (com fração) em que a música chega a `seconds`, pelo mapa de andamento. Para
    o lado do modelo pôr no tick certo o que vem em segundos (o ataque achado no arquivo de áudio). Sem a curva, o BPM
    do projeto. O mapa só anda para a frente, então a busca pela metade basta. */
inline double songTick (const std::vector<std::pair<int, double>>& map, double bpm, double seconds)
{
    if (map.empty() || ! (seconds > 0.0))
        return secondsToTicks (juce::jmax (0.0, seconds), bpm);

    double lo = 0.0, hi = (double) ticksPerBar4;

    while (songSeconds (map, bpm, hi) < seconds && hi < 1.0e12)
        hi *= 2.0;

    for (int i = 0; i < 60 && hi - lo > 1.0e-4; ++i)
    {
        const double mid = 0.5 * (lo + hi);
        (songSeconds (map, bpm, mid) < seconds ? lo : hi) = mid;
    }

    return 0.5 * (lo + hi);
}

/** (21/12, leva 44) Quanto o bloco toca, em segundos, pelo mapa de andamento (como o motor): o teto dos fades e da curva
    de ganho. Pelo BPM do projeto, com a curva em 60 e o projeto em 120, o bloco de 8 s contava 4 e o fade de 6 s
    encolhia. Sem a curva, o BPM do projeto. */
inline double itemSeconds (const Project& p, const PlaylistItem& i)
{
    if (p.laneFor (tempoTarget()) == nullptr)
        return ticksToSeconds (i.length, p.bpm);

    const double played = songSeconds (p, i.end()) - songSeconds (p, i.start);
    return std::isfinite (played) && played > 0.0 ? played : ticksToSeconds (i.length, p.bpm);
}

} // namespace whynot::automation
