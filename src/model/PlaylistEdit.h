#pragma once

// Edição de blocos da playlist que mais de um comando usa (voz na playlist, 27/10): o corte da ferramenta
// Cortar (playlist.splitItem), o picotar (playlist.chopItem), o corte dos takes (takes::split) e a edição por
// trecho de tempo (cortar na agulha, apagar o trecho puxando o resto, abrir espaço). Mexe só no modelo: quem
// chama é o comando, um passo de desfazer.

#include "Project.h"
#include "NoteCurves.h"
#include "../automation/AutomationTarget.h"

#include <algorithm>
#include <map>
#include <set>
#include <vector>

namespace whynot::playlistedit
{

/** Corta `item` em `at` (ticks da playlist, já conferido dentro do bloco) e devolve o pedaço da direita, que o
    chamador põe na playlist com um id novo. O da direita continua de onde o primeiro parou: o áudio pelo
    offsetSeconds (esticado, o arquivo anda 1 / stretch por segundo da playlist), o padrão pelo patternOffset.

    Os fades das alças ficam nas pontas de fora (bug de 26/10: os dois pedaços herdavam os dois fades, e o som
    afundava no ponto do corte). O da esquerda guarda o fade de entrada e o da direita o de saída; no ponto do
    corte nenhum dos dois tem fade, e o som continua amostra por amostra. Cada fade cabe no pedaço dele. */
inline PlaylistItem splitAt (const Project& p, PlaylistItem& item, int at)
{
    PlaylistItem right = item;
    right.start = at;
    right.length = item.end() - at;

    if (item.kind == "audio")
    {
        // (31/12, leva 38) os segundos pelo mapa de andamento, como o motor põe o bloco: com a curva de andamento, o
        // BPM do projeto cortava o arquivo no lugar errado, e o pedaço da direita repetia ou pulava um trecho
        const double cutSeconds = automation::songSeconds (p, at) - automation::songSeconds (p, item.start);
        right.offsetSeconds = roundToMicroseconds (item.offsetSeconds + item.fileSeconds (cutSeconds));
        right.fadeIn = 0.0;
        right.fadeOut = juce::jmin (item.fadeOut, automation::songSeconds (p, item.end()) - automation::songSeconds (p, at));
        item.fadeOut = 0.0;
        item.fadeIn = juce::jmin (item.fadeIn, cutSeconds);

        // (29/12) a curva de ganho conta do começo do bloco: o da direita a vê a partir do corte, e o da esquerda
        // acaba no valor que ela tinha ali (os dois pedaços herdavam a curva inteira, contada de novo do zero)
        if (! item.gainCurve.empty())
        {
            const int cut = juce::roundToInt (cutSeconds * 1000.0);
            right.gainCurve = curves::from (item.gainCurve, cut);
            const float there = curves::valueAt (item.gainCurve, cut);
            item.gainCurve.erase (std::remove_if (item.gainCurve.begin(), item.gainCurve.end(), [cut] (const CurvePoint& pt) { return pt.t >= cut; }),
                                  item.gainCurve.end());
            item.gainCurve.push_back ({ cut, there });
        }
    }
    else
    {
        right.patternOffset = item.patternOffset + (at - item.start);
    }

    item.length = at - item.start;
    return right;
}

/** Corta em `at` todos os blocos que passam por ele (ou só os de `only`, se não for vazio). Devolve os ids dos
    pedaços da direita, na ordem da playlist. Um bloco que começa ou acaba em `at` não é cortado. */
inline juce::StringArray cutAt (Project& p, int at, const std::set<juce::String>& only = {})
{
    juce::StringArray rights;
    const size_t count = p.playlistItems.size();   // os pedaços novos vão para o fim e não são vistos de novo

    for (size_t i = 0; i < count; ++i)
    {
        auto& item = p.playlistItems[i];

        if (at <= item.start || at >= item.end() || (! only.empty() && only.count (item.id) == 0))
            continue;

        auto right = splitAt (p, item, at);
        right.id = makeId ("it");
        rights.add (right.id);
        p.playlistItems.push_back (right);   // `item` pode mudar de endereço daqui em diante
    }

    return rights;
}

/** (29/12) O valor da curva em `t`, pela conta do motor (com a tensão). */
inline float laneValueAt (const AutomationLane& lane, int t)
{
    std::vector<automation::Point> pts;

    for (auto& pt : lane.points)
        pts.push_back ({ pt.t, pt.v, pt.tension });

    return automation::positionAt (pts, t, 0.0f);
}

/** (31/12, leva 39) O trecho com tensão que passa por `cut` vira retas curtas que seguem a curva (o bake, erro abaixo de
    1% do knob), como no replaceRange. Abrir ou apagar espaço corta a curva ali e põe pontos de emenda de tensão 0: sem
    isso, o resto do trecho curvo virava reta (um riser de filtro abria muito antes). */
inline void bakeAcross (AutomationLane& lane, int cut)
{
    auto& pts = lane.points;

    for (size_t i = 0; i + 1 < pts.size(); ++i)
    {
        if (! (pts[i].t < cut && cut < pts[i + 1].t && std::abs (pts[i].tension) >= 1.0e-4f))
            continue;

        const auto piece = automation::bake ({ { pts[i].t, pts[i].v, pts[i].tension }, { pts[i + 1].t, pts[i + 1].v, 0.0f } });
        std::vector<AutomationPoint> between;

        for (size_t k = 1; k + 1 < piece.size(); ++k)
            between.push_back ({ piece[k].t, piece[k].v, 0.0f });

        pts[i].tension = 0.0f;
        pts.insert (pts.begin() + (std::ptrdiff_t) i + 1, between.begin(), between.end());
        return;
    }
}

/** O que um trecho de tempo mexeu: blocos cortados, apagados e deslocados. */
struct SpaceEdit
{
    int cut = 0, removed = 0, moved = 0;
};

/** Apaga o trecho [from, to) da música inteira e puxa o que vem depois para a esquerda (ripple), como apagar
    um pedaço da fita: os blocos que atravessam as bordas são cortados nelas, o que fica dentro sai, e o que
    vem depois (blocos, marcadores e pontos de automação) anda `to - from` para trás. */
inline SpaceEdit removeSpace (Project& p, int from, int to)
{
    SpaceEdit e;

    if (to <= from)
        return e;

    const int gap = to - from;
    e.cut = cutAt (p, from).size() + cutAt (p, to).size();
    const auto before = p.playlistItems.size();
    std::erase_if (p.playlistItems, [from, to] (const PlaylistItem& i) { return i.start >= from && i.end() <= to; });
    e.removed = (int) (before - p.playlistItems.size());

    for (auto& i : p.playlistItems)
        if (i.start >= to)
            i.start -= gap, ++e.moved;

    std::erase_if (p.markers, [from, to] (const Marker& m) { return m.t >= from && m.t < to; });

    for (auto& m : p.markers)
        if (m.t >= to)
            m.t -= gap;

    for (auto& lane : p.automation)
    {
        // (29/12) pontos de emenda: antes do trecho a curva soa como antes, e depois dele continua do valor que tinha
        // em `to` (só apagar os pontos fazia a curva ir em rampa por cima do corte). (31/12) A emenda tem tensão 0: o
        // trecho curvo que ela corta vira retas antes, e o que fica soa como antes.
        bakeAcross (lane, from - 1);
        bakeAcross (lane, to);
        const bool hasPoints = ! lane.points.empty();
        const float beforeCut = hasPoints ? laneValueAt (lane, from - 1) : 0.0f, atEnd = hasPoints ? laneValueAt (lane, to) : 0.0f;
        const bool pointAtEnd = std::any_of (lane.points.begin(), lane.points.end(), [to] (const AutomationPoint& pt) { return pt.t == to; });

        std::erase_if (lane.points, [from, to] (const AutomationPoint& pt) { return pt.t >= from - 1 && pt.t < to; });

        for (auto& pt : lane.points)
            if (pt.t >= to)
                pt.t -= gap;

        if (hasPoints)
        {
            if (from > 0)
                lane.points.push_back ({ from - 1, beforeCut, 0.0f });

            if (! pointAtEnd)
                lane.points.push_back ({ from, atEnd, 0.0f });

            std::stable_sort (lane.points.begin(), lane.points.end(), [] (const AutomationPoint& a, const AutomationPoint& b) { return a.t < b.t; });
        }

        // os clips andam junto; o que tinha origem ou cópia no trecho apagado se solta (os pontos ficam)
        for (auto& clip : lane.clips)
        {
            const int span = clip.to - clip.from;
            std::erase_if (clip.copies, [from, to, span] (int s) { return s < to && s + span > from; });

            for (auto& s : clip.copies)
                if (s >= to)
                    s -= gap;

            if (clip.from >= to)
                clip.from -= gap, clip.to -= gap;
        }

        std::erase_if (lane.clips, [from, to] (const AutomationClip& clip) { return clip.copies.empty() || (clip.from < to && clip.to > from); });
    }

    // o punch anda junto (playlist fatia 6, 27/10 noite): a ponta dentro do trecho vai para a borda dele; se a
    // faixa inteira estava no trecho, ela some com ele e o punch desliga (fica um passo em `from`)
    auto shift = [from, to, gap] (int t) { return t >= to ? t - gap : t > from ? from : t; };
    p.punchIn = shift (p.punchIn);
    p.punchOut = shift (p.punchOut);

    if (p.punchOut <= p.punchIn)
    {
        p.punchOn = false;
        p.punchOut = p.punchIn + ticksPerStep;
    }

    return e;
}

/** Abre um espaço vazio de `length` ticks em `at`: os blocos que passam por `at` são cortados ali, e tudo o
    que começa em `at` ou depois (blocos, marcadores e pontos de automação) anda `length` para a frente.
    Devolve false sem mexer em nada se algum bloco passaria do fim da linha do tempo. */
inline bool insertSpace (Project& p, int at, int length, SpaceEdit& e)
{
    for (auto& i : p.playlistItems)
        if (i.end() > at && i.end() + length > maxTimelineTicks)
            return false;

    e.cut = cutAt (p, at).size();

    for (auto& i : p.playlistItems)
        if (i.start >= at)
            i.start += length, ++e.moved;

    for (auto& m : p.markers)
        if (m.t >= at)
            m.t += length;

    for (auto& lane : p.automation)
    {
        // (29/12) a curva para em `at` e fica parada no espaço novo; o resto anda junto (antes o trecho que passava
        // por `at` esticava, e a curva antes de `at` mudava). (31/12) O trecho curvo que passa por `at` vira retas antes:
        // o ponto de emenda tem tensão 0, e o resto da curva virava reta.
        bakeAcross (lane, at);
        const bool crosses = std::any_of (lane.points.begin(), lane.points.end(), [at] (const AutomationPoint& pt) { return pt.t < at; })
                             && std::any_of (lane.points.begin(), lane.points.end(), [at] (const AutomationPoint& pt) { return pt.t > at; });
        const bool pointAt = std::any_of (lane.points.begin(), lane.points.end(), [at] (const AutomationPoint& pt) { return pt.t == at; });
        const float here = crosses || pointAt ? laneValueAt (lane, at) : 0.0f;

        for (auto& pt : lane.points)
            if (pt.t >= at)
                pt.t += length;

        if (crosses || pointAt)
        {
            if (crosses && ! pointAt)
                lane.points.push_back ({ at + length, here, 0.0f });

            lane.points.push_back ({ at, here, 0.0f });
            std::stable_sort (lane.points.begin(), lane.points.end(), [] (const AutomationPoint& a, const AutomationPoint& b) { return a.t < b.t; });
        }

        // os clips andam junto; o que passa por `at` se solta (os pontos ficam)
        for (auto& clip : lane.clips)
        {
            const int span = clip.to - clip.from;
            std::erase_if (clip.copies, [at, span] (int s) { return s < at && s + span > at; });

            for (auto& s : clip.copies)
                if (s >= at)
                    s += length;

            if (clip.from >= at)
                clip.from += length, clip.to += length;
        }

        std::erase_if (lane.clips, [at] (const AutomationClip& clip) { return clip.copies.empty() || (clip.from < at && clip.to > at); });
    }

    // o punch anda junto (playlist fatia 6): a ponta em `at` ou depois vai para a frente; um espaço aberto no meio
    // da faixa a alarga, como o trecho que ela cobre
    if (p.punchIn >= at)
        p.punchIn = juce::jmin (maxTimelineTicks, p.punchIn + length);

    if (p.punchOut > at)
        p.punchOut = juce::jmin (maxTimelineTicks, p.punchOut + length);

    return true;
}

/** O ganho de um fade de entrada no ponto `alpha` (0 = começo, 1 = fim) para cada curva (FadeCurve), como o
    motor toca: a reta, a rápida (um quarto de seno, a de mesma potência), a lenta e a em S. O de saída é o espelho. */
inline float fadeCurveGain (int curve, float alpha) noexcept
{
    const float a = juce::jlimit (0.0f, 1.0f, alpha);
    constexpr float halfPi = juce::MathConstants<float>::halfPi;

    return curve == fadeCurveConvex ? std::sin (a * halfPi)
         : curve == fadeCurveConcave ? 1.0f - std::cos (a * halfPi)
         : curve == fadeCurveS ? (1.0f - a) * (1.0f - std::cos (a * halfPi)) + a * std::sin (a * halfPi)
         : a;
}

/** O crossfade automático de um bloco de áudio, em segundos da playlist: quando dois áudios que tocam se
    sobrepõem na mesma raia, o que acaba desce e o que começa sobe durante a sobra, com a curva de mesma
    potência. Um bloco inteiro dentro de outro é camada, não crossfade. */
struct Crossfade
{
    double in = 0.0, out = 0.0;
};

inline Crossfade autoCrossfade (const Project& p, const PlaylistItem& item)
{
    Crossfade x;

    if (item.kind != "audio" || ! p.itemSounds (item))
        return x;

    // (21/12, leva 45) a sobra em segundos de música, pelo mapa de andamento (o motor usa estes segundos direto): pelo
    // BPM do projeto, com a curva mais lenta, o fade acabava antes do fim da sobra e os dois tocavam cheios juntos
    const auto map = automation::tempoMap (p);
    const auto sec = [&] (int tick) { return automation::songSeconds (map, p.bpm, tick); };

    for (auto& o : p.playlistItems)
    {
        if (o.id == item.id || o.kind != "audio" || o.track != item.track || ! p.itemSounds (o))
            continue;

        if (o.start > item.start && o.start < item.end() && o.end() > item.end())   // o outro entra no fim deste
            x.out = juce::jmax (x.out, sec (item.end()) - sec (o.start));

        if (item.start > o.start && item.start < o.end() && item.end() > o.end())   // este entra no fim do outro
            x.in = juce::jmax (x.in, sec (o.end()) - sec (item.start));
    }

    const double length = sec (item.end()) - sec (item.start);
    x.in = juce::jmin (x.in, length);
    x.out = juce::jmin (x.out, length - x.in);
    return x;
}

/** O autoCrossfade de todos os blocos de uma vez, na ordem de p.playlistItems (desempenho, 29/10). Dá o mesmo
    resultado, bit a bit, sem comparar cada bloco com todos os outros: agrupa os áudios que tocam por raia, em ordem
    de início, e cada bloco só olha os vizinhos que podem se sobrepor a ele. Com a voz picotada (centenas de blocos
    numa raia) a conta de um em um era O(n²) vezes as raias, e roda a cada mudança do projeto, na playlist e no motor. */
inline std::vector<Crossfade> autoCrossfades (const Project& p)
{
    const auto& items = p.playlistItems;
    std::vector<Crossfade> result (items.size());
    const auto map = automation::tempoMap (p);   // (21/12, leva 45) como no autoCrossfade
    const auto sec = [&] (int tick) { return automation::songSeconds (map, p.bpm, tick); };
    std::map<juce::String, bool> laneOn;   // laneSounds percorre as raias: uma vez por raia
    std::vector<int> order;

    for (size_t k = 0; k < items.size(); ++k)
    {
        const auto& item = items[k];

        if (item.kind != "audio" || item.muted)
            continue;

        auto lane = laneOn.find (item.track);

        if (lane == laneOn.end())
            lane = laneOn.emplace (item.track, p.laneSounds (item.track)).first;

        if (lane->second)
            order.push_back ((int) k);
    }

    // por raia e depois por início (a ordem entre iguais não muda o máximo)
    std::sort (order.begin(), order.end(), [&] (int a, int b)
    {
        const auto& x = items[(size_t) a];
        const auto& y = items[(size_t) b];
        return x.track != y.track ? x.track < y.track : x.start < y.start;
    });

    std::vector<int> maxEnd (order.size());

    for (size_t from = 0; from < order.size();)
    {
        size_t to = from;

        while (to < order.size() && items[(size_t) order[to]].track == items[(size_t) order[from]].track)
            ++to;

        // o maior fim até cada posição da raia: para trás, onde ele não passa do início, nada mais se sobrepõe
        for (size_t k = from; k < to; ++k)
            maxEnd[k] = k > from ? juce::jmax (maxEnd[k - 1], items[(size_t) order[k]].end()) : items[(size_t) order[k]].end();

        for (size_t k = from; k < to; ++k)
        {
            const auto& item = items[(size_t) order[k]];
            Crossfade x;

            // o outro entra no fim deste: começa depois do início dele e antes do fim (estão logo depois, na ordem)
            for (size_t j = k + 1; j < to && items[(size_t) order[j]].start < item.end(); ++j)
            {
                const auto& o = items[(size_t) order[j]];

                if (o.id != item.id && o.start > item.start && o.end() > item.end())
                    x.out = juce::jmax (x.out, sec (item.end()) - sec (o.start));
            }

            // este entra no fim do outro: o outro começa antes (estritamente), então está antes, na ordem
            for (size_t j = k; j-- > from && maxEnd[j] > item.start;)
            {
                const auto& o = items[(size_t) order[j]];

                if (o.id != item.id && item.start > o.start && item.start < o.end() && item.end() > o.end())
                    x.in = juce::jmax (x.in, sec (o.end()) - sec (item.start));
            }

            const double length = sec (item.end()) - sec (item.start);
            x.in = juce::jmin (x.in, length);
            x.out = juce::jmin (x.out, length - x.in);
            result[(size_t) order[k]] = x;
        }

        from = to;
    }

    return result;
}

} // namespace whynot::playlistedit
