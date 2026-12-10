#include "PresetBuilder.h"

// Os 5 gêneros que o Ideias ganhou depois dos presets (house, afrobeats, reggaeton, plugg, jersey club):
// timbres próprios de cada um e, nos presets que já existiam, a marca dos gêneros novos em que eles servem.
// Sem isso o Ideias não tinha som nenhum para sugerir nesses gêneros (synth.listPresets voltava vazio).

namespace whynot::synth::presets
{

namespace
{
    struct Tag
    {
        const char* id;
        std::uint32_t genres;
    };

    // Presets que já existiam e combinam com os gêneros novos. Escolhidos pelo timbre:
    // plugg = sinos, kalimba e pads de vidro do trap mais doce; house = órgão, stabs, pads largos e baixo
    // pluckado; afrobeats = marimba, madeira, flauta e teclado quente; reggaeton = leads e plucks de pop,
    // metais em golpe e grave redondo; jersey club = vozes picadas, stabs curtos e 808 com clique.
    const Tag tags[] = {
        // 808
        { "808-trap-melodico",   PLUGG | REGGAETON | JERSEY },
        { "808-boom-longo",      PLUGG | REGGAETON | JERSEY },
        { "808-macio-rnb",       PLUGG | HOUSE | AFRO },
        { "808-pop-redondo",     PLUGG | HOUSE | AFRO | REGGAETON },
        { "808-brilhante",       PLUGG | HOUSE | REGGAETON | JERSEY },
        { "808-escuro",          HOUSE },
        { "808-rnb-longo",       AFRO },
        { "808-bumbo-afinado",   AFRO },
        { "808-clique",          REGGAETON | JERSEY },
        { "808-tom",             JERSEY },
        // Baixo
        { "3osc-sub",            PLUGG | REGGAETON | JERSEY },
        { "baixo-sub-seno",      PLUGG | HOUSE | AFRO | REGGAETON },
        { "baixo-pop-sub",       PLUGG | AFRO | REGGAETON | JERSEY },
        { "baixo-sub-quadrado",  PLUGG | REGGAETON | JERSEY },
        { "baixo-sint-80",       HOUSE },
        { "baixo-pop-pluckado",  HOUSE },
        { "baixo-pluck-fm",      HOUSE },
        { "baixo-rnb-redondo",   HOUSE | AFRO },
        { "baixo-fm-eletrico",   HOUSE },
        { "baixo-fm-grave",      AFRO },
        { "baixo-pluck",         AFRO },
        { "baixo-fm-trap",       REGGAETON },
        { "baixo-wavetable-sync", JERSEY },
        // Keys
        { "keys-cristal-rnb",    PLUGG },
        { "keys-ep-brilhante",   PLUGG | HOUSE },
        { "keys-vibrafone",      PLUGG | AFRO },
        { "piano-eletrico-trap", PLUGG | JERSEY },
        { "keys-vidro",          PLUGG | JERSEY },
        { "keys-orgao-drawbar",  HOUSE },
        { "keys-stab-pop",       HOUSE | REGGAETON | JERSEY },
        { "keys-piano-synth",    HOUSE | REGGAETON },
        { "piano-pop-brilhante", HOUSE | REGGAETON },
        { "keys-neo-soul",       HOUSE | AFRO },
        { "keys-marimba",        AFRO | REGGAETON },
        { "keys-ep-fm",          AFRO },
        { "keys-palheta-brilhante", AFRO },
        { "keys-brilho-trap",    JERSEY },
        // Pad
        { "pad-etereo",          PLUGG },
        { "pad-cristal",         PLUGG },
        { "pad-vidro",           PLUGG | JERSEY },
        { "pad-sinos",           PLUGG },
        { "pad-coral",           PLUGG },
        { "pad-analogico",       HOUSE | REGGAETON },
        { "pad-pwm",             HOUSE },
        { "pad-sweep",           HOUSE },
        { "pad-abrindo",         HOUSE },
        { "pad-quente",          HOUSE | AFRO },
        { "pad-ensolarado",      AFRO },
        { "pad-analogico-quente", AFRO },
        { "pad-coro-rnb",        AFRO },
        { "pad-pop-largo",       REGGAETON | JERSEY },
        { "pad-escuro-trap",     REGGAETON },
        { "pad-pulsante",        REGGAETON | JERSEY },
        { "pad-voz-trap",        JERSEY },
        // Lead
        { "lead-flauta",         PLUGG | AFRO },
        { "lead-ocarina",        PLUGG },
        { "lead-sino-mono",      PLUGG },
        { "lead-glide-rnb",      PLUGG },
        { "lead-sync-suave",     PLUGG | HOUSE },
        { "lead-pop-brilhante",  HOUSE | REGGAETON | JERSEY },
        { "lead-supersaw",       HOUSE | REGGAETON },
        { "lead-vocal",          HOUSE | JERSEY },
        { "lead-plucado",        HOUSE },
        { "lead-sopro",          AFRO },
        { "lead-suave-rnb",      AFRO },
        { "lead-assobio",        AFRO },
        { "lead-vogal-aberta",   AFRO | JERSEY },
        { "lead-chiclete",       REGGAETON | JERSEY },
        { "lead-trap-glide",     REGGAETON },
        { "lead-pop-serra-mono", REGGAETON },
        { "lead-pulso-trap",     JERSEY },
        // Pluck
        { "pluck-kalimba",       PLUGG | AFRO | REGGAETON },
        { "pluck-cristal",       PLUGG },
        { "pluck-gota",          PLUGG },
        { "pluck-sino-rnb",      PLUGG },
        { "pluck-arpa-vidro",    PLUGG },
        { "pluck-supersaw",      HOUSE | REGGAETON | JERSEY },
        { "pluck-pop-brilhante", HOUSE | REGGAETON | JERSEY },
        { "pluck-fm-vitreo",     HOUSE },
        { "pluck-piano-eletrico", HOUSE },
        { "pluck-vocal",         HOUSE | JERSEY },
        { "pluck-marimba-trap",  AFRO | REGGAETON },
        { "pluck-madeira-pop",   AFRO },
        { "pluck-violao",        AFRO },
        { "pluck-harpa",         AFRO },
        { "pluck-agogo",         AFRO },
        { "pluck-sync",          JERSEY },
        { "pluck-trap",          JERSEY },
        // Arpejo
        { "arp-cristal-trap",    PLUGG },
        { "arp-sino",            PLUGG },
        { "arp-fm-sino",         PLUGG | HOUSE | AFRO },
        { "arp-vidro-pop",       PLUGG | AFRO },
        { "arp-suave-rnb",       PLUGG | AFRO },
        { "seq-gate-16",         HOUSE | JERSEY },
        { "seq-portao-largo",    HOUSE },
        { "arp-digital",         HOUSE },
        { "arp-supersaw-pop",    HOUSE | REGGAETON | JERSEY },
        { "arp-cristal-pop",     AFRO | REGGAETON },
        { "arp-pluck-trap",      REGGAETON | JERSEY },
        { "seq-trap-8",          REGGAETON | JERSEY },
        // Sino
        { "celesta",             PLUGG },
        { "sino-pop-doce",       PLUGG | REGGAETON },
        { "sino-cristal-trap",   PLUGG | JERSEY },
        { "caixinha-musica",     PLUGG | JERSEY },
        { "sino-vibra",          PLUGG | AFRO },
        { "sino-suave-rnb",      PLUGG | AFRO },
        { "sino-vidro",          HOUSE | REGGAETON },
        { "glockenspiel",        HOUSE | AFRO | REGGAETON },
        { "sino-faisca",         HOUSE | JERSEY },
        { "sino-tubular",        HOUSE },
        { "agogo-duplo",         AFRO },
        { "sino-trap",           REGGAETON | JERSEY },
        // Metais
        { "brass-pop-brilhante", REGGAETON },
        { "brass-stab",          REGGAETON | JERSEY },
        { "brass-80",            REGGAETON | JERSEY },
        { "trompa-trap",         REGGAETON },
        { "brass-trap-curto",    JERSEY },
        { "metais-baile",        JERSEY },
    };
}

void addNewGenres (std::vector<Preset>& out)
{
    for (auto& t : tags)
        for (auto& p : out)
            if (p.id == t.id)
                p.genres |= t.genres;

    //==========================================================================
    // House
    out.push_back (B ("orgao-house", "Órgão House", "keys", HOUSE | POP,
                      "Órgão de tabela com clique no ataque e soltura curta: o golpe de acorde do house.")
                       .wt (0, orgao, 40, -6).lp (6500, 0, false)
                       .amp (0.5f, 250, 55, 120).reverb (30, 1.2f, 14).build());

    out.push_back (B ("stab-house", "Stab House", "keys", HOUSE,
                      "Quatro serras num golpe de filtro bem curto, com sala: o stab no contratempo.")
                       .va (0, Wave::saw, -6).unison (0, 4, 15, 90).lp (1800, 10, false).fenv (2.5f, 0.5f, 180, 5, 150)
                       .amp (0.5f, 260, 0, 150).reverb (35, 1.4f, 16).build());

    out.push_back (B ("baixo-house", "Baixo House", "bass", HOUSE,
                      "Seno com uma serra que abre no ataque, curto e mono: o grave do contratempo.")
                       .va (0, Wave::sine, -4).va (1, Wave::saw, -14).lp (650, 15, true).keyTrack (40)
                       .fenv (2.0f, 0.5f, 120, 10, 80).amp (0.5f, 320, 55, 80).mono (20).build());

    //==========================================================================
    // Afrobeats
    out.push_back (B ("pluck-afro-madeira", "Pluck Afro Madeira", "pluck", AFRO | POP,
                      "Madeira afinada com eco de colcheia: o toque de guitarra e marimba do afrobeats.")
                       .fm (0, FmAlgo::twoOp, 3, 30, 2, 0, 3, 0, 120, 0, 0, -6).va (1, Wave::sine, -9).noFilter()
                       .amp (0.5f, 500, 0, 250, 70).delay (d8, 22, 12).build());

    out.push_back (B ("keys-afro-quente", "Keys Afro Quente", "keys", AFRO | RNB,
                      "Piano elétrico de FM macio, com um seno por baixo: acordes abertos e quentes.")
                       .fm (0, FmAlgo::twoOp, 1, 30, 2, 0, 3, 0, 700, 30, 0, -6).va (1, Wave::sine, -12)
                       .lp (4200, 0, false).amp (1, 1800, 30, 400, 65).velAmp (60).build());

    out.push_back (B ("lead-afro-sopro", "Lead Afro Sopro", "lead", AFRO,
                      "Seno com sopro de ruído e vibrato que chega devagar: uma flauta que canta a melodia.")
                       .va (0, Wave::sine, -6).noise (1, 70, -26, 20).lp (3500, 0, false)
                       .amp (25, 400, 90, 200).mono (30).vibrato (15, 5.0f, 300).reverb (40, 1.8f, 18).build());

    //==========================================================================
    // Reggaeton
    out.push_back (B ("lead-dembow", "Lead Dembow", "lead", REGGAETON | POP,
                      "Quadrada larga e brilhante, com eco pontuado: o lead que responde a voz no reggaeton.")
                       .va (0, Wave::pulse, -6, 50).unison (0, 2, 8, 40).lp (4500, 5, false)
                       .amp (1, 500, 80, 150).mono (35).delay (d8Dot, 20, 12).build());

    out.push_back (B ("pluck-dembow", "Pluck Dembow", "pluck", REGGAETON,
                      "FM curto de razão 2 com seno: o pluck de marimba eletrônica das levadas de dembow.")
                       .fm (0, FmAlgo::twoOp, 2, 35, 2, 0, 3, 0, 150, 0, 0, -6).va (1, Wave::sine, -8).noFilter()
                       .amp (0.5f, 350, 0, 180, 75).reverb (30, 1.2f, 15).build());

    //==========================================================================
    // Plugg
    out.push_back (B ("sino-plugg", "Sino Plugg", "bell", PLUGG | TRAP,
                      "Sino de FM brilhante com eco pontuado longo e sala grande: as melodias sonhadoras do plugg.")
                       .fm (0, FmAlgo::twoOp, 3.5f, 22, 2, 0, 3, 0, 1200, 10, 0, -6).va (1, Wave::sine, -10).noFilter()
                       .amp (0.5f, 2200, 0, 900, 70).delay (d8Dot, 30, 20).reverb (50, 2.5f, 22).build());

    out.push_back (B ("pad-plugg-sonho", "Pad Plugg Sonho", "pad", PLUGG | RNB,
                      "Tabela de vidro aberta em quatro vozes, ataque lento e sala longa: o fundo de nuvem do plugg.")
                       .wt (0, vidro, 40, -8).unison (0, 4, 14, 90).lp (3000, 5, false)
                       .amp (400, 1500, 80, 1200).reverb (60, 3.0f, 28).build());

    //==========================================================================
    // Jersey club
    out.push_back (B ("vox-jersey", "Vox Jersey", "vox", JERSEY,
                      "Vogal curta e aberta, cortada no ataque: a voz picada que repete no jersey club.")
                       .wt (0, vogais, 60, -6).lp (4000, 10, false).amp (0.5f, 180, 0, 80).build());

    out.push_back (B ("lead-jersey", "Lead Jersey", "lead", JERSEY | TRAP,
                      "Três serras com o filtro estalando e soltura curta: notas picadas que cabem entre os bumbos.")
                       .va (0, Wave::saw, -6).unison (0, 3, 10, 60).lp (3000, 10, false).fenv (2.0f, 0.5f, 120, 20, 100)
                       .amp (0.5f, 200, 40, 80).mono (10).build());
}

} // namespace whynot::synth::presets
