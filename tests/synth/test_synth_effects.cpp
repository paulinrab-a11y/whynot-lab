// Delay e reverb do WHYNOT Synth com memória só quando ligados (25/12). Cada cena toca duas vezes: como antes
// (Synth::setAlwaysPrepareEffects: os dois com memória desde o prepare) e como agora; o som tem de sair igual
// amostra por amostra. A thread de áudio (process) não pode alocar: o operator new deste executável conta.
// Sem JUCE.

#include "../../src/synth/Synth.h"
#include "../../src/synth/SynthPresets.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <thread>
#include <vector>

using namespace whynot::synth;

namespace
{
    thread_local bool counting = false;
    std::atomic<int> allocations { 0 };
}

void* operator new (std::size_t n)
{
    if (counting)
        allocations.fetch_add (1);

    if (void* p = std::malloc (n > 0 ? n : 1))
        return p;

    throw std::bad_alloc();
}

void operator delete (void* p) noexcept              { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }

static int failures = 0;

#define CHECK(cond, ...)                                              \
    do {                                                              \
        if (! (cond)) { ++failures; std::printf ("  FALHOU: " __VA_ARGS__); std::printf ("\n"); } \
        else          { std::printf ("  ok: " __VA_ARGS__); std::printf ("\n"); } \
    } while (false)

namespace
{
    constexpr int block = 256;

    /** O que acontece antes de um bloco: valores novos (como o app: prepareEffectsFor e setAll) ou um prepare novo. */
    struct Change
    {
        int block = 0;
        std::vector<float> values;   // vazio: só o prepare
        double newRate = 0.0;        // > 0: prepare com o áudio parado
    };

    struct Take
    {
        std::vector<float> l, r;
        int allocations = 0, missing = 0;
        bool delayAtStart = false, reverbAtStart = false;
    };

    Take play (bool always, double rate, const std::vector<float>& start, const std::vector<Change>& changes, int blocks)
    {
        Synth::setAlwaysPrepareEffects (always);
        const int missing0 = Synth::missingEffectBlocks();
        Take t;
        Synth s;
        s.prepareEffectsFor (start);   // antes do prepare: só guarda o pedido (o prepare dá a memória)
        s.setAll (start);
        s.prepare (rate, block);
        t.delayAtStart = s.delayReady();
        t.reverbAtStart = s.reverbReady();
        std::vector<float> l (block), r (block);

        for (int b = 0; b < blocks; ++b)
        {
            for (auto& c : changes)
                if (c.block == b)
                {
                    if (c.newRate > 0.0)
                        s.prepare (c.newRate, block);

                    if (! c.values.empty())
                    {
                        s.prepareEffectsFor (c.values);
                        s.setAll (c.values);
                    }
                }

            // um acorde a cada 40 blocos, solto 10 blocos depois: o resto é a cauda do delay e do reverb
            Event events[4];
            int n = 0;

            if (b % 40 == 0)
                for (int key : { 48, 55, 60 })
                    events[n++] = { 0, Event::Type::noteOn, key + (b / 40) % 5, 0.8f };
            else if (b % 40 == 10)
                events[n++] = { 0, Event::Type::allNotesOff, 0, 0.0f };

            counting = true;
            const int a0 = allocations.load();
            s.process (l.data(), r.data(), block, events, n);
            t.allocations += allocations.load() - a0;
            counting = false;

            t.l.insert (t.l.end(), l.begin(), l.end());
            t.r.insert (t.r.end(), r.begin(), r.end());
        }

        t.missing = Synth::missingEffectBlocks() - missing0;
        Synth::setAlwaysPrepareEffects (false);
        return t;
    }

    float maxDiff (const Take& a, const Take& b)
    {
        if (a.l.size() != b.l.size())
            return 1.0e9f;

        float worst = 0.0f;

        for (size_t i = 0; i < a.l.size(); ++i)
            worst = std::max ({ worst, std::abs (a.l[i] - b.l[i]), std::abs (a.r[i] - b.r[i]) });

        return worst;
    }

    float peak (const Take& t)
    {
        float p = 0.0f;

        for (size_t i = 0; i < t.l.size(); ++i)
            p = std::max ({ p, std::abs (t.l[i]), std::abs (t.r[i]) });

        return p;
    }

    std::vector<float> with (std::vector<float> v, std::initializer_list<std::pair<int, float>> set)
    {
        for (auto& [i, x] : set)
            v[(size_t) i] = x;

        return v;
    }

    /** Toca a cena dos dois jeitos e confere: igual, sem alocar no process, sem efeito ligado sem memória. */
    void scene (const std::string& name, double rate, const std::vector<float>& start, const std::vector<Change>& changes,
                int blocks = 200, bool expectSaving = false)
    {
        const auto before = play (true, rate, start, changes, blocks);
        const auto now = play (false, rate, start, changes, blocks);
        const float diff = maxDiff (before, now);
        CHECK (diff == 0.0f && peak (now) > 0.01f, "%s: igual ao de antes amostra por amostra (diferença máxima %g, pico %.3f)",
               name.c_str(), (double) diff, (double) peak (now));
        CHECK (now.allocations == 0 && before.allocations == 0, "%s: o process não aloca (%d agora, %d antes)",
               name.c_str(), now.allocations, before.allocations);
        CHECK (now.missing == 0, "%s: a thread de áudio nunca achou efeito ligado sem memória (%d blocos)", name.c_str(), now.missing);

        if (expectSaving)
            CHECK (! now.delayAtStart && ! now.reverbAtStart && before.delayAtStart && before.reverbAtStart,
                   "%s: começa sem a memória do delay e do reverb", name.c_str());
    }

    const Preset* presetWith (bool effects)
    {
        for (auto& p : allPresets())
        {
            const bool d = p.values[(size_t) P::dlyOn] >= 0.5f, r = p.values[(size_t) P::revOn] >= 0.5f;

            if (effects ? (d && r) : (! d && ! r))
                return &p;
        }

        return nullptr;
    }
}

int main()
{
    std::printf ("Delay e reverb do synth com memória só quando ligados (25/12)\n");

    auto base = defaultValues();
    base[(size_t) P::env (0, eSustain)] = 80.0f;
    const auto off = with (base, { { P::dlyOn, 0.0f }, { P::revOn, 0.0f } });
    // Os parâmetros de cada efeito mudam junto com o "ligado", nunca com ele desligado: aí o som sai igual ao de
    // antes. Mexer com ele desligado e depois ligar é o único caso diferente (abaixo, só informado).
    const auto delayOnly = with (off, { { P::dlyOn, 1.0f }, { P::dlyMix, 40.0f }, { P::dlyFb, 50.0f } });
    const auto both = with (delayOnly, { { P::revOn, 1.0f }, { P::revMix, 40.0f }, { P::revDecay, 3.0f } });

    scene ("desligados (o padrão)", 48000.0, off, {}, 120, true);
    scene ("ligados desde o começo", 48000.0, both, {});
    scene ("ligar no meio tocando", 48000.0, off, { { 30, delayOnly }, { 70, both } });
    scene ("desligar e religar", 48000.0, both, { { 50, off }, { 90, both }, { 130, delayOnly }, { 160, both } });

    const auto* plain = presetWith (false);
    const auto* wet = presetWith (true);

    if (plain != nullptr && wet != nullptr)
        scene ("trocar de preset (" + plain->id + " para " + wet->id + " e de volta)", 48000.0, plain->values,
               { { 60, wet->values }, { 140, plain->values } });
    else
        CHECK (false, "achar um preset sem delay e reverb e outro com os dois");

    // Mexer no mix e no decay do reverb com ele desligado e só depois ligar: antes, o reverb deslizava dos valores
    // da montagem para os novos (~20 ms); agora ele nasce com os novos. Melhor, mas não igual: só informa.
    {
        const auto tweakedOff = with (delayOnly, { { P::revMix, 40.0f }, { P::revDecay, 3.0f } });
        const std::vector<Change> changes { { 30, tweakedOff }, { 70, both } };
        const float diff = maxDiff (play (true, 48000.0, off, changes, 200), play (false, 48000.0, off, changes, 200));
        std::printf ("  (informativo) mexer no reverb desligado e depois ligar: diferença máxima %g para o de antes (sem o deslize)\n",
                     (double) diff);
    }

    // troca de taxa com o áudio parado: os efeitos ligados ganham memória na taxa nova
    scene ("ligados, 44,1 para 96 kHz", 44100.0, both, { { 80, {}, 96000.0 } }, 220);
    scene ("ligar no meio e depois 44,1 para 96 kHz", 44100.0, off, { { 40, both }, { 100, {}, 96000.0 }, { 150, off } }, 220);

    // A trava contra esquecer: ligar pelo setParam sem prepareEffectsFor deixa o delay mudo e conta (não aloca).
    {
        const int missing0 = Synth::missingEffectBlocks();
        Synth s;
        s.setAll (off);
        s.prepare (48000.0, block);
        s.setParam (P::dlyOn, 1.0f);
        std::vector<float> l (block), r (block);
        counting = true;
        const int a0 = allocations.load();

        for (int b = 0; b < 4; ++b)
            s.process (l.data(), r.data(), block);

        const int got = allocations.load() - a0;
        counting = false;
        const int missed = Synth::missingEffectBlocks() - missing0;
        CHECK (missed == 4 && got == 0 && ! s.delayReady(), "ligado sem prepareEffectsFor: mudo, contado (%d blocos) e sem alocar (%d)", missed, got);
    }

    // Duas threads, como no app. (1) Uma toca sem parar; a outra liga e desliga como o applyChannel
    // (prepareEffectsFor e setAll). A ordem release/acquire garante que quem vê "ligado" vê a memória (ARM).
    // (2) prepare numa thread (render, troca de taxa) e applyChannel na outra ao mesmo tempo, com o áudio parado:
    // a trava e o pedido guardado garantem a memória para o primeiro bloco.
    {
        const int missing0 = Synth::missingEffectBlocks();
        Synth s;
        s.setAll (off);
        s.prepare (48000.0, block);
        std::atomic<bool> stop { false };
        int audioAllocations = 0;
        bool finite = true;

        std::thread audio ([&]
        {
            std::vector<float> l (block), r (block);
            counting = true;

            for (int b = 0; ! stop.load() || b < 200; ++b)
            {
                const int a0 = allocations.load();
                Event e { 0, Event::Type::noteOn, 48 + b % 12, 0.8f };
                s.process (l.data(), r.data(), block, &e, b % 20 == 0 ? 1 : 0);
                audioAllocations += allocations.load() - a0;
                finite = finite && std::isfinite (l[0]) && std::isfinite (r[block - 1]);
            }

            counting = false;
        });

        for (int i = 0; i < 300; ++i)
        {
            const auto& v = i % 3 == 0 ? off : (i % 3 == 1 ? delayOnly : both);
            s.prepareEffectsFor (v);
            s.setAll (v);
            std::this_thread::yield();
        }

        stop.store (true);
        audio.join();
        const int missed = Synth::missingEffectBlocks() - missing0;
        CHECK (missed == 0 && audioAllocations == 0 && finite,
               "duas threads, ligando e desligando 300 vezes com o áudio tocando: %d blocos sem memória, %d alocações no process",
               missed, audioAllocations);
    }

    {
        const int missing0 = Synth::missingEffectBlocks();
        int notReady = 0;

        for (int i = 0; i < 200; ++i)
        {
            Synth s;
            s.setAll (off);

            if (i % 2 == 1)
                s.prepare (44100.0, block);   // metade já preparada (troca de taxa), metade nunca

            std::thread render ([&] { s.prepare (i % 4 < 2 ? 48000.0 : 96000.0, block); });
            s.prepareEffectsFor (both);
            s.setAll (both);
            render.join();

            std::vector<float> l (block), r (block);
            s.process (l.data(), r.data(), block);
            notReady += (s.delayReady() && s.reverbReady()) ? 0 : 1;
        }

        const int missed = Synth::missingEffectBlocks() - missing0;
        CHECK (missed == 0 && notReady == 0, "prepare numa thread e applyChannel na outra, 200 vezes: %d sem memória no 1º bloco, %d blocos contados",
               notReady, missed);
    }

    // A latência informada ao motor (que compensa os canais) já vale no primeiro prepare de um synth novo, ligado ou
    // não, e não muda no segundo. 25/12: ela era somada antes de o saturador calcular a dele, e saía 0.
    for (const auto* values : { &off, &both })
    {
        Synth s;
        s.prepareEffectsFor (*values);
        s.setAll (*values);
        s.prepare (48000.0, block);
        const int first = s.latencySamples();
        s.prepare (48000.0, block);
        const int second = s.latencySamples();
        CHECK (first > 0 && second == first, "latência de um synth novo %s: %d amostras no 1º prepare, %d no 2º",
               values == &off ? "com os efeitos desligados" : "com delay e reverb ligados", first, second);
    }

    std::printf ("\n%s\n", failures == 0 ? "TODOS OS TESTES PASSARAM" : (std::to_string (failures) + " TESTE(S) FALHARAM").c_str());
    return failures == 0 ? 0 : 1;
}
