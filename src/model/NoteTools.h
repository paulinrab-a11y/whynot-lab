#pragma once

#include "NoteCurves.h"
#include "Project.h"

#include <cmath>
#include <limits>
#include <algorithm>
#include <map>
#include <set>

/** As ferramentas de edição do piano roll que o FL tem e a comunidade pede (bloco 1, 22/10): legato,
    juntar, mudo, humanizar, levar para a escala e o carimbo de acorde. Funções puras sobre a lista de
    notas de uma raia: o comando pianoroll.transform e o autoteste usam as mesmas.
    `ids` vazio = todas as notas da raia. */
namespace whynot::notetools
{

inline bool picked (const std::set<int>& ids, const Note& n)   { return ids.empty() || ids.count (n.id) != 0; }

/** Legato (Ctrl+L): cada nota vai até o começo da nota seguinte (a primeira que começa depois dela).
    As notas de um acorde vão juntas até o próximo acorde; as do último começo ficam como estão. */
inline int legato (std::vector<Note>& notes, const std::set<int>& ids)
{
    std::vector<int> starts;

    for (auto& n : notes)
        if (picked (ids, n))
            starts.push_back (n.start);

    std::sort (starts.begin(), starts.end());
    int changed = 0;

    for (auto& n : notes)
    {
        if (! picked (ids, n))
            continue;

        const auto next = std::upper_bound (starts.begin(), starts.end(), n.start);

        if (next != starts.end() && *next - n.start != n.length)
        {
            n.length = *next - n.start;
            ++changed;
        }
    }

    return changed;
}

/** Cortar sobreposições (12/12): como o legato, só que nunca estica: a nota que passa do começo da seguinte termina
    nele, e a mais curta fica como está (o 808 gravado ao vivo, uma nota por vez). As notas de um acorde vão juntas.
    Devolve quantas foram cortadas. */
inline int trimOverlaps (std::vector<Note>& notes, const std::set<int>& ids)
{
    std::vector<int> starts;

    for (auto& n : notes)
        if (picked (ids, n))
            starts.push_back (n.start);

    std::sort (starts.begin(), starts.end());
    int changed = 0;

    for (auto& n : notes)
    {
        if (! picked (ids, n))
            continue;

        const auto next = std::upper_bound (starts.begin(), starts.end(), n.start);

        if (next != starts.end() && n.start + n.length > *next)
        {
            n.length = *next - n.start;
            ++changed;
        }
    }

    return changed;
}

/** Juntar (Ctrl+G): notas da mesma tecla que se encostam ou se cruzam viram uma só, com o começo, a força
    e o slide da primeira. Devolve os ids das notas que saíram. */
inline std::vector<int> glue (std::vector<Note>& notes, const std::set<int>& ids)
{
    std::vector<Note*> pickedNotes;

    for (auto& n : notes)
        if (picked (ids, n))
            pickedNotes.push_back (&n);

    std::stable_sort (pickedNotes.begin(), pickedNotes.end(), [] (const Note* a, const Note* b)
                      { return a->key != b->key ? a->key < b->key : a->start < b->start; });

    std::vector<int> removed;
    Note* current = nullptr;

    for (auto* n : pickedNotes)
    {
        if (current != nullptr && current->key == n->key && n->start <= current->end())
        {
            // as curvas de pitch e mod (26/10): a da primeira até onde a segunda começa, depois a da segunda
            const int offset = n->start - current->start;

            for (auto kind : { curves::Kind::pitch, curves::Kind::mod })
            {
                auto& mine = curves::of (*current, kind);
                const auto& theirs = curves::of (*n, kind);

                if (mine.empty() && theirs.empty())
                    continue;

                std::vector<CurvePoint> joined;

                for (auto& p : mine)
                    if (p.t < offset)
                        joined.push_back (p);

                if (offset > 0)
                    joined.push_back ({ offset - 1, curves::valueAt (mine, offset - 1) });

                for (auto& p : theirs.empty() ? std::vector<CurvePoint> { { 0, 0.0f } } : theirs)
                    joined.push_back ({ p.t + offset, p.v });

                curves::tidy (joined, kind);
                mine = std::move (joined);
            }

            current->length = juce::jmax (current->end(), n->end()) - current->start;
            removed.push_back (n->id);
            continue;
        }

        current = n;
    }

    std::erase_if (notes, [&removed] (const Note& n) { return std::find (removed.begin(), removed.end(), n.id) != removed.end(); });
    return removed;
}

/** Mudo (Alt+M) e tirar o mudo (Alt+Shift+M). Devolve quantas mudaram. */
inline int setMuted (std::vector<Note>& notes, const std::set<int>& ids, bool muted)
{
    int changed = 0;

    for (auto& n : notes)
        if (picked (ids, n) && n.muted != muted)
        {
            n.muted = muted;
            ++changed;
        }

    return changed;
}

/** Humanizar: cada nota anda até `timingTicks` para os lados e a força muda até `velocityAmount`, ao acaso.
    Nenhuma nota vai para antes do começo do padrão, nem (21/12, leva 44) passa do fim dele, se estava dentro: com
    `patternTicks`, a que ia até o fim andava para a frente e o padrão crescia um compasso. */
inline int humanize (std::vector<Note>& notes, const std::set<int>& ids, int timingTicks, int velocityAmount, juce::Random& rng,
                     int patternTicks = 0)
{
    int changed = 0;

    for (auto& n : notes)
    {
        if (! picked (ids, n))
            continue;

        const auto before = n;
        const int dt = timingTicks > 0 ? rng.nextInt (2 * timingTicks + 1) - timingTicks : 0;
        const int dv = velocityAmount > 0 ? rng.nextInt (2 * velocityAmount + 1) - velocityAmount : 0;
        const bool inside = patternTicks > 0 && n.end() <= patternTicks;
        n.start = juce::jmax (0, n.start + dt);

        if (inside)
        {
            n.start = juce::jmin (n.start, patternTicks - 1);
            n.length = juce::jmin (n.length, patternTicks - n.start);
        }

        n.velocity = juce::jlimit (1, 127, n.velocity + dv);

        if (! (n == before))
            ++changed;
    }

    return changed;
}

/** Strum (dedilhar, bloco 3, 23/10; elogiado no piano roll do Live): nas notas que começam juntas (um acorde),
    cada uma entra `stepTicks` depois da de baixo, da grave para a aguda, e o fim de cada uma fica onde estava.
    Devolve quantas mudaram. */
inline int strum (std::vector<Note>& notes, const std::set<int>& ids, int stepTicks)
{
    std::map<int, std::vector<Note*>> chords;   // por começo

    for (auto& n : notes)
        if (picked (ids, n))
            chords[n.start].push_back (&n);

    int changed = 0;

    for (auto& [start, list] : chords)
    {
        if (list.size() < 2)
            continue;

        std::sort (list.begin(), list.end(), [] (const Note* a, const Note* b) { return a->key < b->key; });

        for (size_t i = 1; i < list.size(); ++i)
        {
            auto& n = *list[i];
            const int end = n.end();
            n.start = start + juce::jmin ((int) i * juce::jmax (0, stepTicks), n.length - 1);
            n.length = juce::jmax (1, end - n.start);
            n.pitch = curves::from (n.pitch, n.start - start);   // a curva fica no tempo em que estava (26/10)
            n.mod = curves::from (n.mod, n.start - start);
            curves::tidy (n.pitch, curves::Kind::pitch);
            curves::tidy (n.mod, curves::Kind::mod);
            ++changed;
        }
    }

    return changed;
}

/** Arpejador (07/12; LMMS #3880 e pedidos de beatmakers, docs/pesquisa-comunidade-2026-12.md): cada acorde (notas que
    começam juntas) vira uma sequência de notas, uma a cada `rateTicks`, do começo do acorde até o fim da nota mais longa.
    mode: "up" (da grave para a aguda), "down", "upDown" (vai e volta sem repetir as pontas) ou "random" (do `rng`).
    `octaves` (1 a 4) repete o acorde oitavas acima; `gate` (0,1 a 1) é a fração do passo que cada nota soa.
    A força é a maior do acorde; curvas e slide não passam para as notas novas. Grupos com menos de 2 teclas (contando as
    oitavas) e notas mudas ficam como estão. Devolve os ids que saíram; `added` = quantas notas entraram. */
inline std::vector<int> arpeggiate (std::vector<Note>& notes, const std::set<int>& ids, int rateTicks, const juce::String& mode,
                                    int octaves, double gate, juce::Random& rng, int& added)
{
    added = 0;
    rateTicks = juce::jmax (1, rateTicks);
    octaves = juce::jlimit (1, 4, octaves);
    const int length = juce::jlimit (1, rateTicks, juce::roundToInt (rateTicks * juce::jlimit (0.1, 1.0, gate)));

    std::map<int, std::vector<const Note*>> chords;   // por começo
    int nextId = 1;

    for (auto& n : notes)
    {
        nextId = juce::jmax (nextId, n.id + 1);

        if (picked (ids, n) && ! n.muted)
            chords[n.start].push_back (&n);
    }

    std::set<int> gone;
    std::vector<Note> fresh;

    for (auto& [start, list] : chords)
    {
        std::vector<int> keys;
        int end = start, velocity = 1;

        for (auto* n : list)
        {
            end = juce::jmax (end, n->end());
            velocity = juce::jmax (velocity, n->velocity);

            for (int o = 0; o < octaves; ++o)
                if (n->key + 12 * o <= 127)
                    keys.push_back (n->key + 12 * o);
        }

        std::sort (keys.begin(), keys.end());
        keys.erase (std::unique (keys.begin(), keys.end()), keys.end());

        if (keys.size() < 2)
            continue;

        std::vector<int> order (keys);

        if (mode == "down")
            std::reverse (order.begin(), order.end());
        else if (mode == "upDown")
            order.insert (order.end(), keys.rbegin() + 1, keys.rend() - 1);

        for (auto* n : list)
            gone.insert (n->id);

        for (int t = start, i = 0; t < end; t += rateTicks, ++i)
        {
            Note n;
            n.id = nextId++;
            n.start = t;
            n.length = juce::jmin (length, end - t);
            n.key = mode == "random" ? keys[(size_t) rng.nextInt ((int) keys.size())] : order[(size_t) i % order.size()];
            n.velocity = velocity;
            fresh.push_back (n);
        }
    }

    std::vector<int> removed (gone.begin(), gone.end());
    notes.erase (std::remove_if (notes.begin(), notes.end(), [&gone] (const Note& n) { return gone.count (n.id) != 0; }), notes.end());
    added = (int) fresh.size();
    notes.insert (notes.end(), fresh.begin(), fresh.end());
    return removed;
}

/** Picotar (chop, 07/12; docs/fl-x-whynot-2026-12.md): cada nota vira repetições de `rateTicks`, da mesma tecla, até
    onde ela acabava (a última fica com o resto). `fade` de 0 a 1 baixa a força das repetições até (1 - fade) da
    original no fim: o rolo de hi-hat que some. No máximo 64 pedaços por nota. A primeira repetição fica com o id da
    nota; as outras ganham ids novos. Devolve quantas notas novas entraram. */
inline int chop (std::vector<Note>& notes, const std::set<int>& ids, int rateTicks, float fade)
{
    if (rateTicks < 1)
        return 0;

    int nextId = 1;

    for (auto& n : notes)
        nextId = juce::jmax (nextId, n.id + 1);

    std::vector<Note> extra;

    for (auto& n : notes)
    {
        if (! picked (ids, n) || n.length <= rateTicks)
            continue;

        // no máximo 64 pedaços: numa nota longa o passo cresce, para os pedaços cobrirem a nota inteira
        const int step = juce::jmax (rateTicks, (n.length + 63) / 64);
        const int pieces = (n.length + step - 1) / step;
        const int end = n.end();
        const auto original = n;

        for (int i = 0; i < pieces; ++i)
        {
            auto piece = original;
            piece.start = original.start + i * step;
            piece.length = juce::jmin (step, end - piece.start);
            piece.velocity = juce::jlimit (1, 127, juce::roundToInt (original.velocity * (1.0f - juce::jlimit (0.0f, 1.0f, fade) * (float) i / (float) juce::jmax (1, pieces - 1))));
            piece.pitch = curves::from (original.pitch, i * step);   // cada pedaço toca o trecho da curva que era dele
            piece.mod = curves::from (original.mod, i * step);
            curves::tidy (piece.pitch, curves::Kind::pitch);
            curves::tidy (piece.mod, curves::Kind::mod);

            if (i == 0)
            {
                n = piece;
            }
            else
            {
                piece.id = nextId++;
                extra.push_back (piece);
            }
        }
    }

    notes.insert (notes.end(), extra.begin(), extra.end());
    return (int) extra.size();
}

/** (29/12) A linha da grade mais perto de `t`; no meio do caminho, a da frente. O roundToInt do JUCE arredonda o .5
    para o par: duas notas a meio caminho caíam na mesma linha, uma delas para trás. */
inline int nearestGridLine (int t, int gridTicks)
{
    return (int) std::floor ((double) t / gridTicks + 0.5) * gridTicks;
}

/** Quantizar com força (10/12; docs/fl-x-whynot-2026-12.md 2.2): o início de cada nota anda `strength` (0 a 1) do
    caminho até a linha da grade mais perto; com `ends`, o fim também (a nota nunca fica menor que 1/4 da grade).
    strength 1 = encaixa de vez, 0,5 = metade do caminho (aperta sem perder o balanço). Devolve quantas notas mudaram. */
inline int quantize (std::vector<Note>& notes, const std::set<int>& ids, int gridTicks, float strength, bool ends, int patternTicks = 0)
{
    if (gridTicks < 1)
        return 0;

    const float k = juce::jlimit (0.0f, 1.0f, strength);
    const auto toward = [gridTicks, k] (int t) { return t + juce::roundToInt ((float) (nearestGridLine (t, gridTicks) - t) * k); };

    // (31/12) o começo nunca vai para o fim do padrão: a nota tocada um pouco antes do fim caía na linha do fim, fora
    // do padrão, e ele crescia um compasso (o loop de 4 virava de 5). Fica na última linha de dentro.
    const auto startToward = [&] (int t)
    {
        int line = nearestGridLine (t, gridTicks);

        while (patternTicks > 0 && line >= patternTicks && t < patternTicks && line - gridTicks >= 0)
            line -= gridTicks;

        return t + juce::roundToInt ((float) (line - t) * k);
    };

    int changed = 0;

    for (auto& n : notes)
    {
        if (! picked (ids, n))
            continue;

        const int start = juce::jmax (0, startToward (n.start));
        int length = ends ? juce::jmax (juce::jmax (1, gridTicks / 4), toward (n.end()) - start) : n.length;

        // (21/12, leva 44) e o fim também: a nota que ia até o fim do padrão (o 808 segurado até a volta) andava para
        // a frente com o começo, saía do padrão, e ele crescia um compasso. Ela continua terminando no fim.
        if (patternTicks > 0 && n.end() <= patternTicks && start < patternTicks)
            length = juce::jmin (length, patternTicks - start);

        if (start != n.start || length != n.length)
        {
            n.start = start;
            n.length = length;
            ++changed;
        }
    }

    return changed;
}

/** Flam (07/12): uma nota mais fraca da mesma tecla `gapTicks` antes de cada nota, com a força vezes `level` (0,1 a 1).
    Nota no começo do padrão não tem onde pôr o flam: ela anda `gapTicks` para frente. Devolve quantas notas entraram. */
inline int flam (std::vector<Note>& notes, const std::set<int>& ids, int gapTicks, float level)
{
    if (gapTicks < 1)
        return 0;

    int nextId = 1;

    for (auto& n : notes)
        nextId = juce::jmax (nextId, n.id + 1);

    std::vector<Note> extra;

    for (auto& n : notes)
    {
        if (! picked (ids, n))
            continue;

        if (n.start < gapTicks)
            n.start = gapTicks;   // a nota vai para frente e o flam fica no lugar dela

        Note grace;
        grace.id = nextId++;
        grace.key = n.key;
        grace.start = n.start - gapTicks;
        grace.length = gapTicks;
        grace.velocity = juce::jlimit (1, 127, juce::roundToInt (n.velocity * juce::jlimit (0.1f, 1.0f, level)));
        grace.muted = n.muted;
        extra.push_back (grace);
    }

    notes.insert (notes.end(), extra.begin(), extra.end());
    return (int) extra.size();
}

/** Forma da força (07/12, docs/fl-x-whynot-2026-12.md): a força das notas segue uma forma no tempo, a partir da mais
    forte delas (o topo fica, as outras caem até `depth`, de 0 a 1). Feita de novo, dá o mesmo resultado.
    - "up": crescendo, da primeira à última nota; "down": o contrário;
    - "wave": onda de período `periodTicks`, forte no começo de cada período (o tempo no hi-hat);
    - "random": cada nota cai um tanto ao acaso, até `depth`.
    Devolve quantas mudaram; forma desconhecida devolve -1 sem mexer. */
inline int shapeVelocity (std::vector<Note>& notes, const std::set<int>& ids, const juce::String& shape, float depth,
                          int periodTicks, juce::Random& rng, bool toPan = false)
{
    if (! juce::StringArray { "up", "down", "wave", "random" }.contains (shape))
        return -1;

    depth = juce::jlimit (0.0f, 1.0f, depth);
    int first = std::numeric_limits<int>::max(), last = 0, top = 1;

    for (auto& n : notes)
        if (picked (ids, n))
        {
            first = juce::jmin (first, n.start);
            last = juce::jmax (last, n.start);
            top = juce::jmax (top, n.velocity);
        }

    int changed = 0;

    for (auto& n : notes)
    {
        if (! picked (ids, n))
            continue;

        const float t = last > first ? (float) (n.start - first) / (float) (last - first) : 1.0f;
        float drop = 0.0f;   // 0 = a força do topo, 1 = cai `depth` inteiro

        if (shape == "up")          drop = 1.0f - t;
        else if (shape == "down")   drop = t;
        else if (shape == "wave")   drop = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) (n.start - first) / (float) juce::jmax (1, periodTicks));
        else                        drop = rng.nextFloat();

        // pan (12/12, o LFO no pan): de +depth (direita, drop 0) a -depth (esquerda, drop 1); "up" vai da esquerda à direita
        auto& field = toPan ? n.pan : n.velocity;
        const int v = toPan ? juce::jlimit (-100, 100, juce::roundToInt (100.0f * depth * (1.0f - 2.0f * drop)))
                            : juce::jlimit (1, 127, juce::roundToInt ((float) top * (1.0f - depth * drop)));

        if (v != field)
        {
            field = v;
            ++changed;
        }
    }

    return changed;
}

/** A nota da escala mais perto de `key` (empate: a de baixo). */
inline int nearestInScale (int key, int scaleRoot, const std::vector<int>& degrees)
{
    auto inScale = [&] (int k)
    {
        const int d = ((k - scaleRoot) % 12 + 12) % 12;
        return std::find (degrees.begin(), degrees.end(), d) != degrees.end();
    };

    for (int distance = 0; distance < 12; ++distance)
    {
        if (key - distance >= 0 && inScale (key - distance))     return key - distance;
        if (key + distance <= 127 && inScale (key + distance))   return key + distance;
    }

    return key;
}

/** Levar para a escala: cada nota fora da escala vai para a nota da escala mais perto. */
inline int toScale (std::vector<Note>& notes, const std::set<int>& ids, int scaleRoot, const std::vector<int>& degrees)
{
    int changed = 0;

    for (auto& n : notes)
    {
        if (! picked (ids, n))
            continue;

        const int k = nearestInScale (n.key, scaleRoot, degrees);

        if (k != n.key)
        {
            n.key = k;
            ++changed;
        }
    }

    return changed;
}

/** Espelhar as teclas (08/12, como o "flip" do FL): a grave vira a aguda, em torno do meio entre a mais grave e
    a mais aguda das notas escolhidas, então nenhuma sai da faixa. Devolve quantas mudaram. */
inline int flipKeys (std::vector<Note>& notes, const std::set<int>& ids)
{
    int lo = 128, hi = -1;

    for (auto& n : notes)
        if (picked (ids, n))
        {
            lo = juce::jmin (lo, n.key);
            hi = juce::jmax (hi, n.key);
        }

    int changed = 0;

    for (auto& n : notes)
        if (picked (ids, n) && lo + hi - n.key != n.key)
        {
            n.key = lo + hi - n.key;
            ++changed;
        }

    return changed;
}

/** Espelhar no tempo: a frase toca de trás para frente dentro do trecho que ela ocupa (o fim da última vira o
    começo da primeira). Shortcut: as curvas de pitch e mod da nota não viram junto; inverter quando alguém pedir. */
/** Rarear (12/12): das notas escolhidas, fica um começo a cada `every`, a partir do `offset` (as notas do mesmo começo,
    um acorde, contam como um); as outras saem. Para afinar o hi-hat cheio ou o riff corrido. Devolve os ids que saíram. */
inline std::vector<int> thin (std::vector<Note>& notes, const std::set<int>& ids, int every, int offset)
{
    std::set<int> starts;

    for (auto& n : notes)
        if (picked (ids, n))
            starts.insert (n.start);

    std::set<int> keep;
    int index = 0;

    for (int start : starts)
        if (index++ % every == offset)
            keep.insert (start);

    std::vector<int> removed;

    for (auto& n : notes)
        if (picked (ids, n) && keep.count (n.start) == 0)
            removed.push_back (n.id);

    notes.erase (std::remove_if (notes.begin(), notes.end(), [&] (const Note& n) { return picked (ids, n) && keep.count (n.start) == 0; }),
                 notes.end());
    return removed;
}

/** Embaralhar as teclas (12/12): as notas escolhidas trocam de tecla entre si, ao acaso, sem sair do lugar no tempo
    (as fatias de um beat trocam de ordem: o flip do sample no trap e no funk). A força e a duração ficam com a nota.
    Com duas teclas diferentes ou mais, nunca devolve a mesma ordem. Devolve quantas mudaram de tecla. */
inline int shuffleKeys (std::vector<Note>& notes, const std::set<int>& ids, juce::Random& random)
{
    std::vector<Note*> chosen;
    std::vector<int> keys;

    for (auto& n : notes)
        if (picked (ids, n))
        {
            chosen.push_back (&n);
            keys.push_back (n.key);
        }

    auto shuffled = keys;

    for (int attempt = 0; attempt < 16 && shuffled == keys; ++attempt)   // a mesma ordem não conta como embaralhar
        for (size_t i = shuffled.size(); i > 1; --i)
            std::swap (shuffled[i - 1], shuffled[(size_t) random.nextInt ((int) i)]);

    int changed = 0;

    for (size_t i = 0; i < chosen.size(); ++i)
    {
        changed += chosen[i]->key != shuffled[i] ? 1 : 0;
        chosen[i]->key = shuffled[i];
    }

    return changed;
}

/** Duração igual (12/12): cada nota escolhida passa a durar `length` ticks (o staccato do pluck, o 808 de um tempo).
    O começo não muda. Devolve quantas mudaram. */
inline int setLengths (std::vector<Note>& notes, const std::set<int>& ids, int length)
{
    int changed = 0;

    for (auto& n : notes)
        if (picked (ids, n) && n.length != length)
        {
            n.length = length;
            ++changed;
        }

    return changed;
}

/** Esticar no tempo (12/12): começo e duração multiplicados por `factor`, a partir do começo da primeira nota escolhida
    (2 = meia velocidade, o half-time; 0,5 = dobro). As curvas de pitch e mod esticam junto. Devolve quantas mudaram. */
inline int stretch (std::vector<Note>& notes, const std::set<int>& ids, double factor)
{
    int first = std::numeric_limits<int>::max();

    for (auto& n : notes)
        if (picked (ids, n))
            first = juce::jmin (first, n.start);

    int changed = 0;

    for (auto& n : notes)
        if (picked (ids, n))
        {
            n.start = first + juce::roundToInt ((n.start - first) * factor);
            n.length = juce::jmax (1, juce::roundToInt (n.length * factor));

            for (auto* curve : { &n.pitch, &n.mod })
                for (auto& point : *curve)
                    point.t = juce::roundToInt (point.t * factor);

            ++changed;
        }

    return factor == 1.0 ? 0 : changed;
}

inline int flipTime (std::vector<Note>& notes, const std::set<int>& ids)
{
    int first = std::numeric_limits<int>::max(), last = 0;

    for (auto& n : notes)
        if (picked (ids, n))
        {
            first = juce::jmin (first, n.start);
            last = juce::jmax (last, n.end());
        }

    int changed = 0;

    for (auto& n : notes)
        if (picked (ids, n) && first + last - n.end() != n.start)
        {
            n.start = first + last - n.end();
            ++changed;
        }

    return changed;
}

/** Limitar a uma faixa: a nota fora de [low, high] anda de oitava em oitava até cair dentro (a nota continua a
    mesma, só a oitava muda). A faixa precisa de pelo menos uma oitava (high - low >= 11). */
inline int limitRange (std::vector<Note>& notes, const std::set<int>& ids, int low, int high)
{
    jassert (high - low >= 11);
    int changed = 0;

    for (auto& n : notes)
    {
        if (! picked (ids, n))
            continue;

        int k = n.key;

        while (k < low)   k += 12;
        while (k > high)  k -= 12;

        if (k != n.key)
        {
            n.key = k;
            ++changed;
        }
    }

    return changed;
}

/** Um acorde do carimbo: id (usado no app) e nome na tela. */
struct ChordShape { const char* id; const char* label; };

inline const std::vector<ChordShape>& chordShapes()
{
    // os da escala primeiro: montam o acorde com as notas do tom do projeto (como o carimbo do FL)
    static const std::vector<ChordShape> list {
        { "scale3", "Tríade da escala" },
        { "scale7", "Da escala, com 7ª" },
        { "scale9", "Da escala, com 9ª" },
        { "maj",    "Maior" },
        { "min",    "Menor" },
        { "power",  "Quinta (power)" },
        { "sus2",   "Sus2" },
        { "sus4",   "Sus4" },
        { "maj7",   "Maior com 7ª maior" },
        { "min7",   "Menor com 7ª" },
        { "dom7",   "Com 7ª (dominante)" },
        { "dim",    "Diminuto" },
        { "oct",    "Oitava" },
    };

    return list;
}

/** As teclas do acorde `id` com o baixo em `rootKey`. Nos acordes da escala, o baixo vai para a nota da
    escala mais perto e as outras sobem de terça em terça dentro da escala. Teclas fora de 0 a 127 saem. */
inline std::vector<int> chordKeys (const juce::String& id, int rootKey, int scaleRoot, const std::vector<int>& degrees)
{
    std::vector<int> intervals;

    if (id.startsWith ("scale"))
    {
        const int size = id == "scale9" ? 5 : id == "scale7" ? 4 : 3;

        if (degrees.size() >= 12)   // escala cromática: sem terças da escala, vai a maior
            intervals = std::vector<int> { 0, 4, 7, 11, 14 };
        else
        {
            const int bass = nearestInScale (rootKey, scaleRoot, degrees);
            const int bassDegree = ((bass - scaleRoot) % 12 + 12) % 12;
            const int count = (int) degrees.size();
            const int index = (int) (std::find (degrees.begin(), degrees.end(), bassDegree) - degrees.begin());
            std::vector<int> keys;

            for (int i = 0; i < size; ++i)
            {
                const int step = index + 2 * i;
                const int k = bass - bassDegree + degrees[(size_t) (step % count)] + 12 * (step / count);

                if (k >= 0 && k <= 127)
                    keys.push_back (k);
            }

            return keys;
        }

        intervals.resize ((size_t) size);
    }
    else if (id == "maj")    intervals = { 0, 4, 7 };
    else if (id == "min")    intervals = { 0, 3, 7 };
    else if (id == "power")  intervals = { 0, 7, 12 };
    else if (id == "sus2")   intervals = { 0, 2, 7 };
    else if (id == "sus4")   intervals = { 0, 5, 7 };
    else if (id == "maj7")   intervals = { 0, 4, 7, 11 };
    else if (id == "min7")   intervals = { 0, 3, 7, 10 };
    else if (id == "dom7")   intervals = { 0, 4, 7, 10 };
    else if (id == "dim")    intervals = { 0, 3, 6 };
    else if (id == "oct")    intervals = { 0, 12 };
    else                     intervals = { 0 };

    std::vector<int> keys;

    for (int i : intervals)
        if (rootKey + i >= 0 && rootKey + i <= 127)
            keys.push_back (rootKey + i);

    return keys;
}

/** Virar acorde (23/12): em cada começo, a nota mais grave das escolhidas vira o baixo do acorde `shape`; as
    outras teclas entram com o mesmo começo, duração e força. Tecla que já toca naquele começo não repete.
    Devolve quantas notas entraram. */
inline int toChords (std::vector<Note>& notes, const std::set<int>& ids, const juce::String& shape, int scaleRoot,
                     const std::vector<int>& degrees)
{
    std::map<int, Note> bassAt;   // começo -> a nota mais grave escolhida
    int nextId = 1;

    for (const auto& n : notes)
    {
        nextId = juce::jmax (nextId, n.id + 1);

        if (ids.empty() || ids.count (n.id) != 0)
            if (auto it = bassAt.find (n.start); it == bassAt.end() || n.key < it->second.key)
                bassAt[n.start] = n;
    }

    int added = 0;

    for (const auto& [start, bass] : bassAt)
    {
        const auto keys = chordKeys (shape, bass.key, scaleRoot, degrees);

        for (size_t i = 1; i < keys.size(); ++i)
        {
            const bool there = std::any_of (notes.begin(), notes.end(),
                                            [&] (const Note& n) { return n.start == start && n.key == keys[i]; });

            if (there)
                continue;

            Note chordNote = bass;
            chordNote.id = nextId++;
            chordNote.key = keys[i];
            notes.push_back (chordNote);
            ++added;
        }
    }

    return added;
}

} // namespace whynot::notetools
