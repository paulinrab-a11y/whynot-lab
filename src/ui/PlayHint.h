#pragma once

// O play que não toca nada (12/12, a primeira hora no app): quando o iniciante aperta espaço e não ouve nada, o pé da
// tela diz por quê e o que fazer. Função pura do projeto; vazio = deve tocar alguma coisa.

#include "../model/Project.h"
#include "../common/Text.h"

namespace whynot
{

namespace playhint
{
    /** O padrão tem alguma batida ou nota que toca (de um canal fora do mudo)? */
    inline bool patternSounds (const Project& p, const Pattern& pat)
    {
        for (auto& ch : p.channels)
        {
            if (ch.mute)
                continue;

            if (auto it = pat.steps.find (ch.id); it != pat.steps.end())
                if (std::any_of (it->second.begin(), it->second.end(), [] (const Step& s) { return s.on; }))
                    return true;

            if (const auto* notes = pat.notesFor (ch.id))
                if (std::any_of (notes->begin(), notes->end(), [] (const Note& n) { return ! n.muted; }))
                    return true;
        }

        return false;
    }

    inline bool hasContent (const Project& p, const Pattern& pat)   // com os canais no mudo também
    {
        for (auto& [id, steps] : pat.steps)
            if (std::any_of (steps.begin(), steps.end(), [] (const Step& s) { return s.on; }))
                return true;

        for (auto& [id, notes] : pat.notes)
            if (! notes.empty())
                return true;

        return false;
    }
}

inline juce::String silentPlayHint (const Project& p)
{
    if (p.songMode)
    {
        if (std::none_of (p.playlistItems.begin(), p.playlistItems.end(), [] (const PlaylistItem& i) { return ! i.muted; }))
        {
            const auto* pat = p.currentPatternPtr();
            return pat != nullptr && playhint::hasContent (p, *pat)
                ? "A playlist está vazia: no SONG nada toca. Aperte PAT para ouvir o padrão, ou arraste o padrão para a playlist."_t
                : "O projeto está vazio: abra um beat em Arquivo > Abrir exemplo, ou faça um no channel rack (no modo PAT)."_t;
        }

        return {};
    }

    const auto* pat = p.currentPatternPtr();

    if (pat == nullptr || playhint::patternSounds (p, *pat))
        return {};

    if (playhint::hasContent (p, *pat))
        return "Os canais deste padrão estão no mudo (ou as notas): tire o mudo no channel rack para ouvir."_t;

    return "Este padrão está vazio: clique nos quadradinhos do channel rack, ou abra um beat em Arquivo > Abrir exemplo."_t;
}

} // namespace whynot
