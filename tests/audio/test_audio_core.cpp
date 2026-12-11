// Testes do núcleo de tempo real (sem JUCE): glide do 808, troca de objetos entre threads e o pitch bend do canal.
// Uso: whynot_audio_tests [arquivo.wav]  (grava o áudio do teste de glide para ouvir)

#include "../../src/audio/BlockSlices.h"
#include "../../src/audio/ChannelPitch.h"
#include "../../src/audio/Onsets.h"
#include "../../src/audio/PianoVoice.h"
#include "../../src/audio/RtObjectSlot.h"
#include "../../src/audio/RtRetainedSlot.h"
#include "../../src/audio/SampleVoice.h"
#include "../../src/audio/StopMark.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace whynot::audio;

static int failures = 0;

#define CHECK(cond, ...)                                              \
    do {                                                              \
        if (! (cond)) { ++failures; std::printf ("  FALHOU: " __VA_ARGS__); std::printf ("\n"); } \
        else          { std::printf ("  ok: " __VA_ARGS__); std::printf ("\n"); } \
    } while (false)

static constexpr double pi = 3.14159265358979323846;

static double keyToHz (double key) { return 440.0 * std::exp2 ((key - 69.0) / 12.0); }

// Frequência média por cruzamentos de zero subindo, entre os frames [from, to).
static double measureHz (const std::vector<float>& x, std::size_t from, std::size_t to, double rate)
{
    std::size_t first = 0, last = 0, crossings = 0;

    for (std::size_t i = from + 1; i < to; ++i)
    {
        if (x[i - 1] <= 0.0f && x[i] > 0.0f)
        {
            if (crossings == 0) first = i;
            last = i;
            ++crossings;
        }
    }

    return crossings < 2 ? 0.0 : (double) (crossings - 1) * rate / (double) (last - first);
}

static void writeWav (const std::string& path, const std::vector<float>& x, int rate)
{
    std::ofstream f (path, std::ios::binary);
    auto u32 = [&] (std::uint32_t v) { f.write (reinterpret_cast<const char*> (&v), 4); };
    auto u16 = [&] (std::uint16_t v) { f.write (reinterpret_cast<const char*> (&v), 2); };
    const auto dataBytes = (std::uint32_t) (x.size() * 2);
    f.write ("RIFF", 4); u32 (36 + dataBytes); f.write ("WAVEfmt ", 8);
    u32 (16); u16 (1); u16 (1); u32 ((std::uint32_t) rate); u32 ((std::uint32_t) rate * 2); u16 (2); u16 (16);
    f.write ("data", 4); u32 (dataBytes);

    for (float s : x)
        u16 ((std::uint16_t) (std::int16_t) std::lround (std::clamp (s, -1.0f, 1.0f) * 32767.0f));
}

static void testGlide (const char* wavPath)
{
    std::printf ("Glide do 808\n");

    constexpr double rate = 48000.0;
    constexpr int rootKey = 36; // Dó 1, ~65,4 Hz

    // "808" sintético: senoide com decaimento lento, 2 s.
    SampleData s;
    s.sampleRate = rate;
    s.rootKey = rootKey;
    s.channels.assign (1, std::vector<float> ((std::size_t) (2.0 * rate)));

    for (std::size_t i = 0; i < s.channels[0].size(); ++i)
    {
        const double t = (double) i / rate;
        s.channels[0][i] = (float) (0.9 * std::sin (2.0 * pi * keyToHz (rootKey) * t) * std::exp (-0.8 * t));
    }

    SampleVoice voice;
    voice.prepare (rate);
    VoiceParams p;
    p.glideMs = 80.0f;

    std::vector<float> out ((std::size_t) (1.2 * rate), 0.0f);
    float* chans[] = { out.data() };
    const int block = 256;
    const std::size_t slideAt = (std::size_t) (0.25 * rate);
    const std::size_t releaseAt = (std::size_t) (0.85 * rate);

    voice.noteOn (rootKey, 1.0f, false, p);

    for (std::size_t pos = 0; pos < out.size(); pos += block)
    {
        if (pos == (slideAt / block) * block)  voice.noteOn (rootKey + 7, 1.0f, true, p);   // slide uma quinta acima
        if (pos == (releaseAt / block) * block) voice.noteOff();

        float* blockChans[] = { chans[0] + pos };
        voice.render (s, blockChans, 1, (int) std::min<std::size_t> (block, out.size() - pos));
    }

    bool finite = true;
    float maxJump = 0.0f, peak = 0.0f;

    for (std::size_t i = 0; i < out.size(); ++i)
    {
        finite = finite && std::isfinite (out[i]);
        peak = std::max (peak, std::abs (out[i]));
        if (i > 0) maxJump = std::max (maxJump, std::abs (out[i] - out[i - 1]));
    }

    const double before = measureHz (out, (std::size_t) (0.05 * rate), (std::size_t) (0.24 * rate), rate);
    const double after  = measureHz (out, (std::size_t) (0.40 * rate), (std::size_t) (0.84 * rate), rate);
    const double expectBefore = keyToHz (rootKey);
    const double expectAfter  = keyToHz (rootKey + 7);

    // Maior salto possível de uma senoide de 98 Hz e amplitude 0,9 a 48 kHz ≈ 0,0115 por amostra.
    CHECK (finite, "sem NaN/Inf");
    CHECK (peak <= 1.0f, "pico %.3f <= 1", peak);
    CHECK (maxJump < 0.02f, "maior salto entre amostras %.4f < 0.02 (sem estalo no slide nem nas rampas)", maxJump);
    CHECK (std::abs (before - expectBefore) < 1.0, "antes do slide: %.2f Hz (esperado %.2f)", before, expectBefore);
    CHECK (std::abs (after - expectAfter) < 1.0, "depois do slide: %.2f Hz (esperado %.2f)", after, expectAfter);
    CHECK (std::abs (voice.currentKey() - (float) (rootKey + 7)) < 1.0e-3f || ! voice.isActive(), "glide termina exatamente na nota alvo");
    CHECK (! voice.isActive(), "voz desligou depois do release");

    const std::size_t tailStart = releaseAt + (std::size_t) (0.02 * rate);
    float tail = 0.0f;
    for (std::size_t i = tailStart; i < out.size(); ++i) tail = std::max (tail, std::abs (out[i]));
    CHECK (tail == 0.0f, "silêncio total 20 ms depois do noteOff (release de 15 ms)");

    if (wavPath != nullptr)
    {
        writeWav (wavPath, out, (int) rate);
        std::printf ("  WAV gravado em %s\n", wavPath);
    }
}

static SampleData makeSine (double rate, int rootKey, double seconds)
{
    SampleData s;
    s.sampleRate = rate;
    s.rootKey = rootKey;
    s.channels.assign (1, std::vector<float> ((std::size_t) (seconds * rate)));

    for (std::size_t i = 0; i < s.channels[0].size(); ++i)
        s.channels[0][i] = (float) (0.5 * std::sin (2.0 * pi * keyToHz (rootKey) * (double) i / rate));

    return s;
}

static void testInvalidParams()
{
    std::printf ("Parâmetros inválidos\n");

    const auto s = makeSine (48000.0, 36, 1.0);
    SampleVoice voice;
    voice.prepare (48000.0);

    VoiceParams bad;
    bad.gain = std::nanf ("");
    bad.glideMs = 1.0e12f;
    bad.attackMs = -5.0f;
    bad.releaseMs = std::numeric_limits<float>::infinity();
    bad.tuneSemis = std::nanf ("");
    bad.sustain = -3.0f;
    bad.decayMs = std::nanf ("");
    bad.pitchEnvSemis = std::numeric_limits<float>::infinity();
    bad.pitchEnvMs = 0.0f;
    bad.startFraction = 7.0f;

    std::vector<float> out (4800, 0.0f);
    float* chans[] = { out.data() };
    voice.noteOn (36, std::nanf (""), false, bad);
    voice.render (s, chans, 1, 2400);
    voice.noteOn (48, 1.0f, true, bad);
    float* rest[] = { out.data() + 2400 };
    voice.render (s, rest, 1, 2400);

    bool finite = true;
    for (float x : out) finite = finite && std::isfinite (x);

    CHECK (finite, "gain NaN, velocity NaN, afinação NaN, envelopes e início absurdos não geram NaN/Inf");
}

// Renderiza `seconds` em blocos de 256; `atBlock(pos)` roda antes de cada bloco (eventos de nota).
template <typename Events>
static std::vector<float> renderVoice (SampleVoice& voice, const SampleData& s, double rate, double seconds, Events atBlock)
{
    std::vector<float> out ((std::size_t) (seconds * rate), 0.0f);
    constexpr std::size_t block = 256;

    for (std::size_t pos = 0; pos < out.size(); pos += block)
    {
        atBlock (pos);
        float* chans[] = { out.data() + pos };
        voice.render (s, chans, 1, (int) std::min (block, out.size() - pos));
    }

    return out;
}

static float peakIn (const std::vector<float>& x, std::size_t from, std::size_t to)
{
    float p = 0.0f;
    for (std::size_t i = from; i < std::min (to, x.size()); ++i) p = std::max (p, std::abs (x[i]));
    return p;
}

static float maxJump (const std::vector<float>& x)
{
    float j = 0.0f;
    for (std::size_t i = 1; i < x.size(); ++i) j = std::max (j, std::abs (x[i] - x[i - 1]));
    return j;
}

static void testTuneAndPitchEnvelope()
{
    std::printf ("Afinação e queda de tom\n");

    constexpr double rate = 48000.0;
    const auto s = makeSine (rate, 36, 2.0);
    auto at = [] (double t) { return (std::size_t) (t * rate); };

    {
        SampleVoice voice;
        voice.prepare (rate);
        VoiceParams p;
        p.tuneSemis = 12.0f;
        voice.noteOn (36, 1.0f, false, p);
        const auto out = renderVoice (voice, s, rate, 0.6, [] (std::size_t) {});
        const double hz = measureHz (out, at (0.05), at (0.55), rate);
        CHECK (std::abs (hz - keyToHz (48)) < 0.5, "afinação +12: %.2f Hz (esperado %.2f)", hz, keyToHz (48));
    }

    {
        SampleVoice voice;
        voice.prepare (rate);
        VoiceParams p;
        p.tuneSemis = 0.5f;
        voice.noteOn (36, 1.0f, false, p);
        const auto out = renderVoice (voice, s, rate, 1.0, [] (std::size_t) {});
        const double hz = measureHz (out, at (0.05), at (0.95), rate);
        CHECK (std::abs (hz - keyToHz (36.5)) < 0.1, "afinação +50 cents: %.3f Hz (esperado %.3f)", hz, keyToHz (36.5));
    }

    {
        const auto mid = makeSine (rate, 60, 1.0);
        SampleVoice voice;
        voice.prepare (rate);
        VoiceParams p;
        p.pitchEnvSemis = 12.0f;
        p.pitchEnvMs = 100.0f;
        voice.noteOn (60, 1.0f, false, p);
        const auto out = renderVoice (voice, mid, rate, 0.6, [] (std::size_t) {});

        const double start = measureHz (out, 0, at (0.02), rate);
        const double settled = measureHz (out, at (0.15), at (0.55), rate);
        CHECK (start > keyToHz (60) * 1.3, "começo da nota acima do tom: %.1f Hz (nota %.1f Hz)", start, keyToHz (60));
        CHECK (std::abs (settled - keyToHz (60)) < 0.5, "depois de 150 ms chega à nota: %.2f Hz (esperado %.2f)", settled, keyToHz (60));
        CHECK (maxJump (out) < 0.05f, "queda de tom sem estalo (maior salto %.4f)", maxJump (out));
    }

    {
        // Slide durante a queda: a queda continua, não recomeça.
        const auto mid = makeSine (rate, 60, 1.0);
        SampleVoice voice;
        voice.prepare (rate);
        VoiceParams p;
        p.pitchEnvSemis = 12.0f;
        p.pitchEnvMs = 40.0f;
        p.glideMs = 1.0f;
        voice.noteOn (60, 1.0f, false, p);
        const auto out = renderVoice (voice, mid, rate, 0.4, [&] (std::size_t pos)
        {
            if (pos == 256 * 47) voice.noteOn (67, 1.0f, true, p);   // ~250 ms
        });
        const double after = measureHz (out, at (0.26), at (0.39), rate);
        CHECK (std::abs (after - keyToHz (67)) < 1.0, "slide depois da queda vai direto à nota nova: %.2f Hz (esperado %.2f)", after, keyToHz (67));
    }
}

static void testDecaySustain()
{
    std::printf ("Decaimento e sustentação\n");

    constexpr double rate = 48000.0;
    const auto s = makeSine (rate, 36, 2.0);   // amplitude 0,5
    auto at = [] (double t) { return (std::size_t) (t * rate); };

    {
        SampleVoice voice;
        voice.prepare (rate);
        VoiceParams p;
        p.attackMs = 0.0f;
        p.sustain = 0.0f;
        p.decayMs = 200.0f;
        voice.noteOn (36, 1.0f, false, p);   // nota segurada: só o decaimento termina a voz
        const auto out = renderVoice (voice, s, rate, 1.0, [] (std::size_t) {});

        const float level = 20.0f * std::log10 (peakIn (out, at (0.19), at (0.21)) / 0.5f);
        CHECK (level > -63.0f && level < -57.0f, "aos 200 ms o som está a %.1f dB (esperado ~-60 dB)", level);
        CHECK (! voice.isActive(), "sem sustentação a voz termina sozinha, mesmo com a nota segurada");
        CHECK (peakIn (out, at (0.4), out.size()) == 0.0f, "silêncio total depois de 400 ms");
        CHECK (maxJump (out) < 0.01f, "decaimento sem estalo (maior salto %.4f)", maxJump (out));
    }

    {
        SampleVoice voice;
        voice.prepare (rate);
        VoiceParams p;
        p.sustain = 0.5f;
        p.decayMs = 100.0f;
        voice.noteOn (36, 1.0f, false, p);
        const auto out = renderVoice (voice, s, rate, 0.7, [&] (std::size_t pos)
        {
            if (pos == 256 * 117) voice.noteOff();   // ~624 ms
        });

        const float held = peakIn (out, at (0.4), at (0.5));
        CHECK (std::abs (held - 0.25f) < 0.0025f, "sustentação em 50%%: pico %.4f (esperado 0,25)", held);
        CHECK (peakIn (out, at (0.65), out.size()) == 0.0f, "release depois do sustain termina em 15 ms");
        CHECK (maxJump (out) < 0.01f, "sem estalo no decaimento nem no release (maior salto %.4f)", maxJump (out));
    }

    {
        // noteOff no meio do decaimento: a rampa de saída parte do nível atual.
        SampleVoice voice;
        voice.prepare (rate);
        VoiceParams p;
        p.sustain = 0.0f;
        p.decayMs = 1000.0f;
        voice.noteOn (36, 1.0f, false, p);
        const auto out = renderVoice (voice, s, rate, 0.4, [&] (std::size_t pos)
        {
            if (pos == 256 * 30) voice.noteOff();   // 160 ms
        });

        CHECK (! voice.isActive() && peakIn (out, at (0.2), out.size()) == 0.0f, "noteOff durante o decaimento: release normal");
        CHECK (maxJump (out) < 0.01f, "sem estalo ao soltar no meio do decaimento (maior salto %.4f)", maxJump (out));
    }

    {
        // Slide com outro sustain no meio do decaimento: o envelope segue o da nota que toca.
        SampleVoice voice;
        voice.prepare (rate);
        VoiceParams p;
        p.sustain = 0.2f;
        p.decayMs = 400.0f;
        voice.noteOn (36, 1.0f, false, p);
        VoiceParams louder = p;
        louder.sustain = 0.9f;
        const auto out = renderVoice (voice, s, rate, 1.2, [&] (std::size_t pos)
        {
            if (pos == 256 * 19) voice.noteOn (38, 1.0f, true, louder);   // ~100 ms
        });

        CHECK (maxJump (out) < 0.01f, "slide com sustain novo não salta o volume (maior salto %.4f)", maxJump (out));
        CHECK (std::abs (peakIn (out, at (1.0), at (1.15)) - 0.1f) < 0.002f, "continua indo ao sustain da nota original (pico %.4f, esperado 0,1)",
               peakIn (out, at (1.0), at (1.15)));
    }
}

// Ajuste de mínimos quadrados de uma senoide de frequência conhecida: 10·log10(sinal/resíduo).
static double sineSnrDb (const std::vector<float>& x, std::size_t from, std::size_t to, double hz, double rate)
{
    double ss = 0, sc = 0, cc = 0, xs = 0, xc = 0;

    for (std::size_t i = from; i < to; ++i)
    {
        const double s = std::sin (2.0 * pi * hz * (double) i / rate), c = std::cos (2.0 * pi * hz * (double) i / rate);
        ss += s * s; cc += c * c; sc += s * c; xs += x[i] * s; xc += x[i] * c;
    }

    const double det = ss * cc - sc * sc;
    const double a = (xs * cc - xc * sc) / det, b = (xc * ss - xs * sc) / det;
    double sig = 0, err = 0;

    for (std::size_t i = from; i < to; ++i)
    {
        const double fit = a * std::sin (2.0 * pi * hz * (double) i / rate) + b * std::cos (2.0 * pi * hz * (double) i / rate);
        sig += fit * fit;
        err += ((double) x[i] - fit) * ((double) x[i] - fit);
    }

    return 10.0 * std::log10 (sig / std::max (err, 1.0e-30));
}

static void testInterpolationQuality()
{
    std::printf ("Qualidade da leitura fora do tom (Hermite)\n");

    constexpr double outRate = 48000.0;

    auto render = [] (double srcRate, double toneHz, int key, float tune, double seconds)
    {
        SampleData s;
        s.sampleRate = srcRate;
        s.rootKey = 60;
        s.channels.assign (1, std::vector<float> ((std::size_t) (2.0 * srcRate)));

        for (std::size_t i = 0; i < s.channels[0].size(); ++i)
            s.channels[0][i] = (float) (0.5 * std::sin (2.0 * pi * toneHz * (double) i / srcRate));

        SampleVoice voice;
        voice.prepare (outRate);
        VoiceParams p;
        p.attackMs = 0.0f;
        p.tuneSemis = tune;
        voice.noteOn (key, 1.0f, false, p);
        std::vector<float> out ((std::size_t) (seconds * outRate), 0.0f);

        for (std::size_t pos = 0; pos < out.size(); pos += 256)
        {
            float* chans[] = { out.data() + pos };
            voice.render (s, chans, 1, (int) std::min<std::size_t> (256, out.size() - pos));
        }

        return std::make_pair (out, s);
    };

    {
        const auto [out, s] = render (44100.0, 3000.0, 67, 0.0f, 0.5);
        const double snr = sineSnrDb (out, 960, out.size() - 256, 3000.0 * std::exp2 (7.0 / 12.0), outRate);
        CHECK (snr > 55.0, "3 kHz a 44,1 kHz uma quinta acima: sinal/erro %.1f dB (linear dava 43 dB)", snr);
    }

    {
        const auto [out, s] = render (44100.0, 200.0, 72, 0.0f, 0.5);
        const double snr = sineSnrDb (out, 960, out.size() - 256, 400.0, outRate);
        // Acima do tom a leitura é a sinc da tabela (sem aliasing): o erro fica perto de -90 dB (a mesma com 128
        // ou 256 fases: vem do ganho 1 de cada linha da tabela, não da interpolação). O Hermite sozinho dava
        // 131 dB aqui, mas dobrava os agudos (revisão de 22/10). Os dois estão muito abaixo do audível.
        CHECK (snr > 85.0, "808 de 200 Hz uma oitava acima: sinal/erro %.1f dB (linear dava 90; o Hermite, 131)", snr);
    }

    {
        // No tom original e na mesma taxa a leitura é exata: frac = 0 devolve a própria amostra.
        const auto [out, s] = render (48000.0, 1000.0, 60, 0.0f, 0.1);
        bool same = true;

        for (std::size_t i = 1; i < 4000; ++i)
            same = same && out[i] == s.channels[0][i];

        CHECK (same, "no tom original, na mesma taxa, o sample sai bit a bit igual");
    }
}

static void testChokeFade()
{
    std::printf ("Corte rápido (choke)\n");

    constexpr double rate = 48000.0;
    const auto s = makeSine (rate, 36, 2.0);   // amplitude 0,5
    SampleVoice voice;
    voice.prepare (rate);
    VoiceParams p;
    p.releaseMs = 300.0f;   // o release normal é longo; o corte não usa ele
    voice.noteOn (36, 1.0f, false, p);
    const std::size_t cutAt = 256 * 20;   // ~107 ms
    const auto out = renderVoice (voice, s, rate, 0.3, [&] (std::size_t pos) { if (pos == cutAt) voice.fadeOut (3.0f); });

    const float after = peakIn (out, cutAt + (std::size_t) (0.0035 * rate), out.size());
    CHECK (after == 0.0f && ! voice.isActive(), "fadeOut de 3 ms: silêncio total 3,5 ms depois do corte (o release era de 300 ms)");
    CHECK (maxJump (out) < 0.01f, "o corte não estala (maior salto %.4f)", maxJump (out));

    SampleVoice idle;
    idle.prepare (rate);
    idle.fadeOut (3.0f);
    CHECK (! idle.isActive(), "fadeOut numa voz parada não faz nada");
}

static void testStartOffset()
{
    std::printf ("Início do sample\n");

    constexpr double rate = 48000.0;
    SampleData ramp;
    ramp.sampleRate = rate;
    ramp.rootKey = 60;
    ramp.channels.assign (1, std::vector<float> ((std::size_t) rate));

    for (std::size_t i = 0; i < ramp.channels[0].size(); ++i)
        ramp.channels[0][i] = (float) i / (float) ramp.channels[0].size();

    auto firstSample = [&] (float startFraction)
    {
        SampleVoice voice;
        voice.prepare (rate);
        VoiceParams p;
        p.attackMs = 0.0f;
        p.startFraction = startFraction;
        voice.noteOn (60, 1.0f, false, p);
        std::vector<float> out (64, 0.0f);
        float* chans[] = { out.data() };
        voice.render (ramp, chans, 1, 64);
        return out[0];
    };

    CHECK (std::abs (firstSample (0.0f)) < 1.0e-6f, "sem início: lê do começo (%.4f)", firstSample (0.0f));
    CHECK (std::abs (firstSample (0.5f) - 0.5f) < 1.0e-3f, "início em 50%%: primeira amostra %.4f", firstSample (0.5f));

    SampleVoice voice;
    voice.prepare (rate);
    VoiceParams p;
    p.startFraction = 0.99f;
    voice.noteOn (60, 1.0f, false, p);
    const auto out = renderVoice (voice, ramp, rate, 0.05, [] (std::size_t) {});
    bool finite = true;
    for (float x : out) finite = finite && std::isfinite (x);
    CHECK (finite && ! voice.isActive(), "início em 99%%: toca o resto e termina, sem passar do fim");
}

static void testLongGlideIsSmooth()
{
    std::printf ("Glide longo (1,5 s)\n");

    constexpr double rate = 48000.0;
    const auto s = makeSine (rate, 36, 4.0);
    SampleVoice voice;
    voice.prepare (rate);

    VoiceParams p;
    p.glideMs = 1500.0f;

    std::vector<float> scratch (256, 0.0f);
    float* chans[] = { scratch.data() };

    voice.noteOn (36, 1.0f, false, p);
    voice.render (s, chans, 1, 256);
    voice.noteOn (48, 1.0f, true, p);   // uma oitava acima, devagar

    std::vector<float> keys;

    for (int b = 0; b < 300; ++b)
    {
        voice.render (s, chans, 1, 256);
        keys.push_back (voice.currentKey());
    }

    const float expectedStep = 12.0f * 256.0f / (float) std::lround (1.5 * rate);
    float worst = 0.0f;
    bool monotonic = true;

    for (std::size_t i = 1; i < keys.size(); ++i)
    {
        const float step = keys[i] - keys[i - 1];
        monotonic = monotonic && step >= 0.0f;
        if (keys[i] < 48.0f) // ignora o último bloco, que termina o glide no meio
            worst = std::max (worst, std::abs (step - expectedStep));
    }

    CHECK (monotonic, "o tom só sobe durante o glide");
    CHECK (keys.back() == 48.0f, "termina exatamente na nota 48");
    CHECK (worst < expectedStep * 0.01f, "passos de tom por bloco iguais até o fim (desvio máx. %.6f, passo %.6f)", worst, expectedStep);
}

struct Counted
{
    static inline std::atomic<int> alive { 0 };
    int value = 0;
    explicit Counted (int v) : value (v) { ++alive; }
    ~Counted() { --alive; }
};

// Um 808 de teste: seno de 65,4 Hz (C2) que cai com constante de 0,8 s.
static SampleData makeDecaying808 (double rate, double seconds)
{
    SampleData s;
    s.sampleRate = rate;
    s.rootKey = 36;
    s.channels.assign (1, std::vector<float> ((std::size_t) (seconds * rate)));

    for (std::size_t i = 0; i < s.channels[0].size(); ++i)
    {
        const double t = (double) i / rate;
        s.channels[0][i] = (float) (0.8 * std::exp (-t / 0.8) * std::sin (2.0 * pi * keyToHz (36) * t));
    }

    return s;
}

static float maxJumpIn (const std::vector<float>& x, std::size_t from, std::size_t to)
{
    float j = 0.0f;
    for (std::size_t i = std::max<std::size_t> (from, 1); i < std::min (to, x.size()); ++i) j = std::max (j, std::abs (x[i] - x[i - 1]));
    return j;
}

static void testLoopPoints()
{
    std::printf ("Laço com pontos de loop (nota mais longa que o sample)\n");

    constexpr double rate = 48000.0;
    const auto s = makeDecaying808 (rate, 1.0);
    const auto& src = s.channels[0];

    // O maior salto do próprio sample no trecho do laço: a régua do "sem estalo".
    auto naturalJump = [&] (double from, double to)
    {
        return maxJumpIn (src, (std::size_t) (from * rate), (std::size_t) (to * rate));
    };

    auto looped = [&] (float start, float end, float xfadeMs, int key, double seconds, std::size_t releaseAt, bool oneShot)
    {
        SampleVoice voice;
        voice.prepare (rate);
        VoiceParams p;
        p.loop = true;
        p.loopStart = start;
        p.loopEnd = end;
        p.loopXfadeMs = xfadeMs;
        p.releaseMs = 30.0f;
        voice.noteOn (key, 1.0f, false, p);
        const auto out = renderVoice (voice, s, rate, seconds, [&] (std::size_t pos)
        {
            if (pos == releaseAt)
            {
                if (oneShot) voice.leaveLoop();
                else         voice.noteOff();
            }
        });
        return std::make_pair (out, voice.isActive());
    };

    {
        // Laço de 0,5 a 0,9 do sample com 20 ms de crossfade, nota de 3 s num sample de 1 s.
        const std::size_t releaseAt = 256 * (std::size_t) (3.0 * rate / 256);
        const auto [out, stillActive] = looped (0.5f, 0.9f, 20.0f, 36, 3.3, releaseAt, false);
        bool finite = true;
        for (float x : out) finite = finite && std::isfinite (x);

        const float late = peakIn (out, (std::size_t) (2.4 * rate), (std::size_t) (2.6 * rate));
        const float natural = naturalJump (0.45, 0.9);
        const float jump = maxJumpIn (out, (std::size_t) (0.9 * rate), releaseAt);
        CHECK (finite, "sem NaN/Inf");
        CHECK (late > 0.15f, "aos 2,5 s (sample de 1 s) ainda soa: pico %.3f", late);
        CHECK (jump <= natural * 1.25f, "as voltas do laço não estalam: maior salto %.5f, o do próprio sample %.5f", jump, natural);
        CHECK (! stillActive && peakIn (out, releaseAt + (std::size_t) (0.035 * rate), out.size()) == 0.0f,
               "a nota solta sai pelo release (30 ms), dentro do laço, e a voz desliga");

        const double hz = measureHz (out, (std::size_t) (1.2 * rate), (std::size_t) (2.8 * rate), rate);
        CHECK (std::abs (hz - keyToHz (36)) < 0.5, "o tom no laço é o do sample: %.2f Hz (%.2f)", hz, keyToHz (36));
    }

    {
        // Pontos fora de fase (o laço não tem períodos inteiros): o crossfade evita o estalo...
        const auto [out, active] = looped (0.5f, 0.8037f, 30.0f, 36, 2.5, (std::size_t) -1, false);
        const float jump = maxJumpIn (out, (std::size_t) (0.8 * rate), out.size());
        const float natural = naturalJump (0.45, 0.81);
        CHECK (active && jump <= natural * 1.3f, "laço fora de fase com crossfade: maior salto %.5f (sample %.5f)", jump, natural);

        // ...que sem crossfade aparece, e a régua do teste pega.
        const auto [hard, active2] = looped (0.5f, 0.8037f, 0.0f, 36, 2.5, (std::size_t) -1, false);
        const float hardJump = maxJumpIn (hard, (std::size_t) (0.8 * rate), hard.size());
        CHECK (active2 && hardJump > natural * 3.0f, "o mesmo laço sem crossfade salta %.4f (a régua acha o estalo)", hardJump);
    }

    {
        // Uma quinta acima: o laço segue o tom e continua sem estalo.
        const auto [out, active] = looped (0.5f, 0.9f, 20.0f, 43, 3.0, (std::size_t) -1, false);
        const double hz = measureHz (out, (std::size_t) (1.0 * rate), (std::size_t) (2.9 * rate), rate);
        const float jump = maxJumpIn (out, (std::size_t) (0.6 * rate), out.size());
        const float natural = naturalJump (0.45, 0.9) * (float) std::exp2 (7.0 / 12.0);   // lido mais rápido, salta mais
        CHECK (active && std::abs (hz - keyToHz (43)) < 0.8, "laço numa quinta acima: %.2f Hz (%.2f)", hz, keyToHz (43));
        CHECK (jump <= natural * 1.3f, "e sem estalo (maior salto %.5f, régua %.5f)", jump, natural);
    }

    {
        // Canal one-shot: soltar a nota sai do laço e o sample toca até o fim, sem salto.
        const std::size_t releaseAt = 256 * (std::size_t) (1.5 * rate / 256);
        const auto [out, stillActive] = looped (0.5f, 0.9f, 20.0f, 36, 2.5, releaseAt, true);
        int lastSound = 0;
        for (std::size_t i = 0; i < out.size(); ++i) if (out[i] != 0.0f) lastSound = (int) i;
        const double endsAt = lastSound / rate;
        // Até 1 ms antes do fim: o fim do arquivo corta seco, como sempre num one-shot (o sample de teste não acaba em silêncio).
        const float jump = maxJumpIn (out, (std::size_t) (0.9 * rate), (std::size_t) lastSound - 48);
        const float natural = naturalJump (0.45, 1.0);
        std::size_t at = 0; float big = 0.0f;
        for (std::size_t i = 1; i < out.size(); ++i) if (std::abs (out[i] - out[i - 1]) > big) { big = std::abs (out[i] - out[i - 1]); at = i; }
        std::printf ("  (maior salto em %.4f s; fim em %.4f s)\n", at / rate, endsAt);
        CHECK (! stillActive && endsAt > 1.5 && endsAt < 1.5 + 0.55, "solto no laço, toca o resto do sample e termina (em %.3f s)", endsAt);
        CHECK (jump <= natural * 1.25f, "sair do laço não salta (maior salto %.5f, sample %.5f)", jump, natural);
    }

    {
        // Laço curto demais (menos de 16 amostras) ou que o início já passou: a nota acaba no fim do sample.
        const auto [tiny, tinyActive] = looped (0.5f, 0.5001f, 20.0f, 36, 1.3, (std::size_t) -1, false);
        CHECK (! tinyActive && peakIn (tiny, (std::size_t) (1.01 * rate), tiny.size()) == 0.0f, "laço de 4 amostras fica desligado");

        SampleVoice voice;
        voice.prepare (rate);
        VoiceParams p;
        p.loop = true;
        p.loopStart = 0.2f;
        p.loopEnd = 0.4f;
        p.startFraction = 0.6f;
        voice.noteOn (36, 1.0f, false, p);
        renderVoice (voice, s, rate, 1.0, [] (std::size_t) {});
        CHECK (! voice.isActive(), "início depois do fim do laço: toca até o fim, sem laço");

        VoiceParams bad;
        bad.loop = true;
        bad.loopStart = std::numeric_limits<float>::quiet_NaN();
        bad.loopEnd = std::numeric_limits<float>::infinity();
        bad.loopXfadeMs = -5.0f;
        SampleVoice v2;
        v2.prepare (rate);
        v2.noteOn (36, 1.0f, false, bad);
        const auto out = renderVoice (v2, s, rate, 0.5, [] (std::size_t) {});
        bool finite = true;
        for (float x : out) finite = finite && std::isfinite (x);
        CHECK (finite, "pontos NaN e infinitos não geram NaN/Inf");
    }

    {
        // Um slide no meio do laço continua o laço (o 808 que desliza segurado).
        SampleVoice voice;
        voice.prepare (rate);
        VoiceParams p;
        p.loop = true;
        p.loopStart = 0.5f;
        p.loopEnd = 0.9f;
        voice.noteOn (36, 1.0f, false, p);
        const auto out = renderVoice (voice, s, rate, 2.5, [&] (std::size_t pos) { if (pos == 256 * 234) voice.noteOn (41, 1.0f, true, p); });
        const double hz = measureHz (out, (std::size_t) (1.6 * rate), (std::size_t) (2.4 * rate), rate);
        CHECK (voice.isLooping() && std::abs (hz - keyToHz (41)) < 0.6, "slide segurado no laço: %.2f Hz (%.2f), ainda no laço", hz, keyToHz (41));
    }
}

// Um beat de teste a 120 BPM, 2 compassos (4 s): kick nos tempos 1 e 3, caixa no 2 e no 4,
// chimbal nos contratempos de colcheia. 16 batidas, uma a cada 0,25 s, com silêncio entre elas.
static std::vector<float> makeTestBeat (double rate, std::vector<double>& hits)
{
    std::vector<float> x ((std::size_t) (4.0 * rate), 0.0f);
    std::uint32_t noise = 12345u;
    auto white = [&noise] { noise = noise * 1664525u + 1013904223u; return (float) ((double) (noise >> 8) / 8388608.0 - 1.0); };
    hits.clear();

    for (int i = 0; i < 16; ++i)
    {
        const double t0 = 0.25 * i;
        const auto start = (std::size_t) std::lround (t0 * rate);
        hits.push_back ((double) start);
        const int kind = i % 2 == 1 ? 2 : (i % 4 == 0 ? 0 : 1);   // 0 kick, 1 caixa, 2 chimbal
        double phase = 0.0;

        for (std::size_t j = 0; j < (std::size_t) (0.2 * rate) && start + j < x.size(); ++j)
        {
            const double t = (double) j / rate;
            float v = 0.0f;

            if (kind == 0)
            {
                phase += 2.0 * pi * (50.0 + 100.0 * std::exp (-t / 0.03)) / rate;
                v = (float) (0.9 * std::exp (-t / 0.05) * std::sin (phase));
            }
            else if (kind == 1)
            {
                v = (float) (0.6 * std::exp (-t / 0.04)) * white();
            }
            else
            {
                v = (float) (0.25 * std::exp (-t / 0.015)) * white();
            }

            x[start + j] += v;
        }
    }

    return x;
}

static void testSlicesAndOnsets()
{
    std::printf ("Fatias (região) e ataques\n");

    constexpr double rate = 48000.0;

    {
        // Fatia de 0,25 a 0,50 de um seno de 1 s: começa no começo dela, acaba no fim dela, sem estalo.
        const auto s = makeSine (rate, 60, 1.0);
        const auto& src = s.channels[0];
        SampleVoice voice;
        voice.prepare (rate);
        VoiceParams p;
        p.attackMs = 0.0f;
        p.regionStart = 0.25f;
        p.regionEnd = 0.5f;
        p.loop = true;          // a fatia ignora o laço
        p.loopStart = 0.3f;
        p.loopEnd = 0.4f;
        voice.noteOn (60, 1.0f, false, p);
        const auto out = renderVoice (voice, s, rate, 0.4, [] (std::size_t) {});
        const auto first = (std::size_t) std::lround (0.25 * (double) (src.size() - 1));
        int lastSound = -1;
        for (std::size_t i = 0; i < out.size(); ++i) if (out[i] != 0.0f) lastSound = (int) i;
        const double length = (lastSound + 1) / rate;
        bool finite = true;
        for (float v : out) finite = finite && std::isfinite (v);

        CHECK (std::abs (out[1] - src[first + 1]) < 6.0e-3f, "a fatia começa no começo dela (%.4f, fonte %.4f; 0,25 amostra antes)", out[1], src[first + 1]);
        CHECK (std::abs (length - 0.25) < 0.001 && ! voice.isActive(), "e acaba no fim dela, sem laço: %.4f s (0,2500)", length);
        const float natural = (float) (0.5 * 2.0 * pi * keyToHz (60) / rate);   // o maior salto do próprio seno
        CHECK (finite && maxJump (out) <= natural * 1.02f, "sai pelo fade de 4 ms, sem estalo (maior salto %.4f, o do seno %.4f)", maxJump (out), natural);

        // Uma oitava acima, a mesma fatia dura a metade e o fade ainda chega a zero no fim.
        SampleVoice up;
        up.prepare (rate);
        up.noteOn (72, 1.0f, false, p);
        const auto outUp = renderVoice (up, s, rate, 0.3, [] (std::size_t) {});
        int lastUp = -1;
        for (std::size_t i = 0; i < outUp.size(); ++i) if (outUp[i] != 0.0f) lastUp = (int) i;
        const float tail = std::abs (outUp[(std::size_t) std::max (0, lastUp)]);
        CHECK (std::abs ((lastUp + 1) / rate - 0.125) < 0.001 && tail < 0.01f, "uma oitava acima: %.4f s (0,1250), última amostra %.4f",
               (lastUp + 1) / rate, tail);
    }

    {
        std::vector<double> hits;
        const auto beat = makeTestBeat (rate, hits);
        const auto medium = detectOnsets (beat.data(), beat.size(), rate, Sensitivity::medium);
        const auto dull = detectOnsets (beat.data(), beat.size(), rate, Sensitivity::dull);
        const auto sharp = detectOnsets (beat.data(), beat.size(), rate, Sensitivity::sharp);

        // A batida do começo é o começo da primeira fatia: os ataques são as outras 15.
        double worst = 0.0;
        bool all = medium.size() == hits.size() - 1;

        for (std::size_t i = 0; all && i < medium.size(); ++i)
            worst = std::max (worst, std::abs (medium[i] - hits[i + 1]) / rate * 1000.0);

        CHECK (all && worst <= 3.0, "beat de 16 batidas: %zu ataques depois do começo (médio), o mais longe a %.2f ms da batida", medium.size(), worst);
        CHECK (dull.size() <= medium.size() && medium.size() <= sharp.size(), "suave <= médio <= forte: %zu, %zu, %zu", dull.size(), medium.size(), sharp.size());

        const auto slices = sliceStarts (medium, beat.size(), 0.02 * rate);
        CHECK (slices.size() == 16 && slices.front() == 0.0f && std::is_sorted (slices.begin(), slices.end()),
               "16 fatias em ordem, a primeira no começo");

        std::vector<float> silence ((std::size_t) rate, 0.0f);
        CHECK (detectOnsets (silence.data(), silence.size(), rate, Sensitivity::sharp).empty(), "silêncio não tem ataque");

        const auto tone = makeSine (rate, 45, 1.0);
        CHECK (detectOnsets (tone.channels[0].data(), tone.channels[0].size(), rate, Sensitivity::sharp).empty(),
               "um tom constante não tem ataque");
        CHECK (detectOnsets (nullptr, 0, rate, Sensitivity::medium).empty() && detectOnsets (beat.data(), 10, rate, Sensitivity::medium).empty(),
               "entrada vazia ou curta não quebra");
    }
}

// Fatia 5 (revisão de 22/10): aliasing ao subir o tom, rampa da força no slide e a voz roubada.

static SampleData makeTone (double rate, double hz, double seconds, int rootKey = 60, float amp = 0.5f)
{
    SampleData s;
    s.sampleRate = rate;
    s.rootKey = rootKey;
    s.channels.assign (1, std::vector<float> ((std::size_t) (seconds * rate)));

    for (std::size_t i = 0; i < s.channels[0].size(); ++i)
        s.channels[0][i] = (float) (amp * std::sin (2.0 * pi * hz * (double) i / rate));

    return s;
}

static double rmsOf (const std::vector<float>& x, std::size_t from, std::size_t to)
{
    double sum = 0.0;
    to = std::min (to, x.size());
    for (std::size_t i = from; i < to; ++i) sum += (double) x[i] * x[i];
    return to > from ? std::sqrt (sum / (double) (to - from)) : 0.0;
}

static double dbOf (double v) { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

/** O que o Hermite sozinho dava nessa razão (a régua do "antes"): lê o tom inteiro no passo `r`. */
static std::vector<float> hermiteOnly (const SampleData& s, double r, std::size_t n)
{
    std::vector<float> out (n, 0.0f);
    const auto& x = s.channels[0];
    const auto len = (std::int64_t) x.size();
    double pos = 0.0;

    for (std::size_t i = 0; i < n && (std::int64_t) pos + 2 < len; ++i, pos += r)
    {
        const auto i0 = (std::int64_t) pos;
        const float f = (float) (pos - (double) i0);
        const float xm1 = x[(std::size_t) std::max<std::int64_t> (0, i0 - 1)], x0 = x[(std::size_t) i0], x1 = x[(std::size_t) i0 + 1], x2 = x[(std::size_t) i0 + 2];
        const float c1 = 0.5f * (x1 - xm1), c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        out[i] = ((c3 * f + c2) * f + c1) * f + x0;
    }

    return out;
}

static std::vector<float> playHeld (const SampleData& s, double outRate, int key, double seconds, float attackMs = 0.0f)
{
    SampleVoice voice;
    voice.prepare (outRate);
    VoiceParams p;
    p.attackMs = attackMs;
    voice.noteOn (key, 1.0f, false, p);
    return renderVoice (voice, s, outRate, seconds, [] (std::size_t) {});
}

static void testAntiAliasing()
{
    std::printf ("Sem aliasing ao subir o tom (mipmaps e sinc janelada)\n");

    constexpr double rate = 48000.0;
    const std::size_t from = (std::size_t) (0.05 * rate), to = (std::size_t) (0.45 * rate);
    const double full = 0.5 / std::sqrt (2.0);   // RMS do seno de amplitude 0,5

    {
        // Um chimbal sete semitons acima: o agudo de 18 kHz vai a 27 kHz, acima do Nyquist (24 kHz). Tem que sumir.
        auto s = makeTone (rate, 18000.0, 1.0);
        buildMipmaps (s);
        const double r = std::exp2 (7.0 / 12.0);
        const double after = dbOf (rmsOf (playHeld (s, rate, 67, 0.5), from, to) / full);
        const double before = dbOf (rmsOf (hermiteOnly (s, r, to), from, to) / full);
        CHECK (after < -60.0, "18 kHz sete semitons acima (27 kHz, acima do Nyquist): sobra %.1f dB (só o Hermite: %.1f dB)", after, before);
        CHECK (before > after + 30.0, "o aliasing caiu %.1f dB", before - after);
    }
    {
        // O que cabe passa: 6 kHz sete semitons acima vira 8,99 kHz com o mesmo volume.
        auto s = makeTone (rate, 6000.0, 1.0);
        buildMipmaps (s);
        const auto out = playHeld (s, rate, 67, 0.5);
        const double level = dbOf (rmsOf (out, from, to) / full);
        const double hz = measureHz (out, from, to, rate);
        CHECK (std::abs (level) < 0.3 && std::abs (hz - 6000.0 * std::exp2 (7.0 / 12.0)) < 2.0,
               "6 kHz sete semitons acima: %.1f Hz com %.2f dB (o que cabe abaixo do Nyquist passa)", hz, level);
    }
    {
        // Um sample de 96 kHz numa saída de 48 (razão 2 no tom original): 30 kHz some, 10 kHz fica.
        auto hi = makeTone (96000.0, 30000.0, 1.0);
        auto lo = makeTone (96000.0, 10000.0, 1.0);
        buildMipmaps (hi);
        buildMipmaps (lo);
        const double gone = dbOf (rmsOf (playHeld (hi, rate, 60, 0.5), from, to) / full);
        const double kept = dbOf (rmsOf (playHeld (lo, rate, 60, 0.5), from, to) / full);
        const double before = dbOf (rmsOf (hermiteOnly (hi, 2.0, to), from, to) / full);
        CHECK (gone < -60.0 && std::abs (kept) < 0.3, "96 kHz tocado a 48: 30 kHz sobra %.1f dB (Hermite: %.1f dB), 10 kHz fica em %.2f dB",
               gone, before, kept);
    }
    {
        // O Bell duas oitavas acima (razão 4, nível 2): 8 kHz iria a 32 kHz e some; 4 kHz vai a 16 kHz e fica.
        auto hi = makeTone (rate, 8000.0, 2.0, 60);
        auto lo = makeTone (rate, 4000.0, 2.0, 60);
        buildMipmaps (hi);
        buildMipmaps (lo);
        const double gone = dbOf (rmsOf (playHeld (hi, rate, 84, 0.5), from, to) / full);
        const auto keptOut = playHeld (lo, rate, 84, 0.5);
        const double kept = dbOf (rmsOf (keptOut, from, to) / full);
        CHECK (gone < -60.0 && std::abs (kept) < 0.5 && std::abs (measureHz (keptOut, from, to, rate) - 16000.0) < 5.0,
               "duas oitavas acima: 8 kHz (32 kHz) sobra %.1f dB; 4 kHz vira 16 kHz com %.2f dB", gone, kept);
    }
    {
        // No tom original nada muda: os níveis existem, mas a leitura continua o Hermite, bit a bit.
        auto with = makeSine (rate, 48, 0.5);
        auto without = with;
        buildMipmaps (with);
        CHECK (with.mips.size() == 4 && playHeld (with, rate, 48, 0.4) == playHeld (without, rate, 48, 0.4) && playHeld (with, rate, 41, 0.4) == playHeld (without, rate, 41, 0.4),
               "no tom original e abaixo: o mesmo som, bit a bit, com ou sem os níveis (%zu níveis)", with.mips.size());

        SampleData longOne;
        longOne.sampleRate = rate;
        longOne.channels.assign (2, std::vector<float> ((std::size_t) (31.0 * rate), 0.0f));
        buildMipmaps (longOne);
        CHECK (longOne.mips.empty(), "sample de 31 s fica sem níveis (a memória quase dobraria)");
    }
    {
        // Um glide que atravessa o tom original (razão 1) não estala na troca do Hermite para a sinc.
        auto s = makeSine (rate, 48, 2.0);
        buildMipmaps (s);
        SampleVoice voice;
        voice.prepare (rate);
        VoiceParams p;
        p.glideMs = 300.0f;
        voice.noteOn (46, 1.0f, false, p);
        const auto out = renderVoice (voice, s, rate, 1.2, [&] (std::size_t pos) { if (pos == 256 * 40) voice.noteOn (51, 1.0f, true, p); });
        const float natural = (float) (0.5 * 2.0 * pi * keyToHz (51) / rate);
        const float jump = maxJumpIn (out, 256 * 40 - 480, out.size());   // depois do ataque da primeira nota
        CHECK (jump <= natural * 1.02f, "glide de A#2 a D#3 passando pelo tom original: maior salto %.5f (régua %.5f)", jump, natural);
    }
    {
        // O custo: uma voz sete semitons acima, 10 s de áudio.
        auto s = makeTone (rate, 1000.0, 12.0);
        buildMipmaps (s);
        SampleVoice voice;
        voice.prepare (rate);
        voice.noteOn (67, 1.0f, false, VoiceParams {});
        std::vector<float> out (512);
        float* chans[] = { out.data() };
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < (int) (10.0 * rate / 512); ++b) { std::fill (out.begin(), out.end(), 0.0f); voice.render (s, chans, 1, 512); }
        const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
        CHECK (ms < 1000.0, "custo: 10 s de uma voz acima do tom em %.1f ms (%.2f%% de um núcleo)", ms, ms / 100.0);
    }
}

static void testSlideVelocityAndSteal()
{
    std::printf ("Força no slide e voz roubada, sem estalo\n");

    constexpr double rate = 48000.0;

    {
        // Slide de força 1 para força 0,3: o volume chega numa rampa de 5 ms, sem degrau.
        const auto s = makeSine (rate, 36, 2.0);
        SampleVoice voice;
        voice.prepare (rate);
        VoiceParams p;
        p.glideMs = 80.0f;
        voice.noteOn (36, 1.0f, false, p);
        const std::size_t at = 256 * 40;
        const auto out = renderVoice (voice, s, rate, 0.6, [&] (std::size_t pos) { if (pos == at) voice.noteOn (38, 0.3f, true, p); });
        const float natural = (float) (0.5 * 2.0 * pi * keyToHz (38) / rate);
        const float before = peakIn (out, at - 4800, at), later = peakIn (out, at + 2400, at + 7200);
        const float jump = maxJumpIn (out, at - 480, at + 9600);   // em volta do slide (o ataque da nota fica de fora)
        CHECK (jump <= natural * 1.1f, "slide de força 1 para 0,3: maior salto %.5f (o do seno %.5f)", jump, natural);
        CHECK (std::abs (later / before - 0.3f) < 0.02f, "e o volume chega a 0,3 do de antes (%.3f)", later / before);
    }
    {
        // Voz roubada: a mesma voz recebe uma nota nova no meio do seno; o som velho sai em 3 ms.
        const auto s = makeSine (rate, 55, 2.0);
        SampleVoice voice;
        voice.prepare (rate);
        VoiceParams p;
        p.attackMs = 1.0f;
        voice.noteOn (55, 1.0f, false, p);
        const std::size_t at = 256 * 37 + 0;   // um ponto qualquer do ciclo
        const auto out = renderVoice (voice, s, rate, 0.3, [&] (std::size_t pos) { if (pos == at) voice.noteOn (55, 1.0f, false, p); });
        const float natural = (float) (0.5 * 2.0 * pi * keyToHz (55) / rate);
        CHECK (maxJump (out) <= natural * 2.05f, "voz roubada no meio do ciclo: maior salto %.5f (o do seno %.5f; velho saindo + novo entrando)", maxJump (out), natural);
        bool finite = true;
        for (float v : out) finite = finite && std::isfinite (v);
        CHECK (finite && voice.isActive(), "e a nota nova segue tocando");
    }
}

static void testSlotAcrossThreads()
{
    std::printf ("Troca de objetos entre a thread de mensagem e a de áudio\n");

    {
        RtObjectSlot<Counted> slot;
        std::atomic<bool> running { true };
        std::atomic<int> lastSeen { -1 };
        std::atomic<bool> wentBackwards { false };

        std::thread audio ([&]
        {
            int previous = -1;

            while (running.load())
            {
                if (const auto* c = slot.current())
                {
                    if (c->value < previous) wentBackwards = true;
                    previous = c->value;
                    lastSeen = c->value;
                }
            }
        });

        constexpr int total = 5000;
        int published = 0;

        while (published < total)
        {
            std::unique_ptr<const Counted> next = std::make_unique<Counted> (published);

            while (! slot.publish (next))
                std::this_thread::yield();

            ++published;
        }

        while (lastSeen.load() != total - 1)
            std::this_thread::yield();

        running = false;
        audio.join();
        slot.collectGarbage();

        CHECK (! wentBackwards.load(), "a thread de áudio nunca viu um objeto mais antigo depois de um mais novo");
        CHECK (lastSeen.load() == total - 1, "a thread de áudio chegou ao último objeto publicado (%d)", lastSeen.load());
        CHECK (Counted::alive.load() == 1, "só o objeto ativo continua vivo antes de destruir o slot (%d)", Counted::alive.load());
    }

    CHECK (Counted::alive.load() == 0, "nenhum vazamento depois de destruir o slot (%d vivos)", Counted::alive.load());
}

//==============================================================================
// Troca de sample com vozes soando (10/11): o sample velho só vai para o descarte quando nenhuma voz o lê.

struct Tracked
{
    static inline std::atomic<int> alive { 0 };
    static inline std::atomic<bool> destroyedInUse { false };
    int value = 0;
    mutable std::atomic<int> users { 0 };   // vozes lendo este objeto (só a thread de áudio mexe)
    explicit Tracked (int v) : value (v) { ++alive; }
    ~Tracked() { if (users.load() != 0) destroyedInUse = true; --alive; }
};

static void testRetainedSlot()
{
    std::printf ("Troca de sample com vozes soando: o velho fica até a última voz acabar\n");

    {
        RtRetainedSlot<Counted> slot;
        const int before = Counted::alive.load();
        std::unique_ptr<const Counted> a = std::make_unique<Counted> (1), b = std::make_unique<Counted> (2), c = std::make_unique<Counted> (3);
        const auto* pa = a.get();
        const auto* pb = b.get();

        CHECK (slot.publish (a) && slot.current() == pa && slot.numRetiredObjects() == 0, "o primeiro objeto entra sem aposentar ninguém");
        CHECK (slot.publish (b) && slot.current() == pb && slot.numRetiredObjects() == 1 && slot.newestRetired() == pa,
               "a troca aposenta o antigo em vez de mandá-lo para o descarte");

        slot.releaseUnused ([] (const Counted*) { return true; });
        slot.collectGarbage();
        CHECK (Counted::alive.load() == before + 3 && pa->value == 1, "em uso, o antigo continua vivo e legível depois da coleta");

        CHECK (slot.publish (c) && slot.numRetiredObjects() == 1 && slot.current() != pb && slot.numRetiredObjects() == 2 && slot.newestRetired() == pb,
               "outra troca: dois aposentados, o mais novo é o que acabou de sair");

        slot.releaseUnused ([pa] (const Counted* x) { return x == pa; });
        slot.collectGarbage();
        CHECK (Counted::alive.load() == before + 2 && slot.numRetiredObjects() == 1 && slot.newestRetired() == pa,
               "só o aposentado sem uso foi apagado (na thread de mensagem); o que tem voz ficou");

        // preso por uma voz, o antigo conta no limite, mas as trocas seguintes continuam entrando
        int accepted = 0;

        for (int i = 0; i < 20; ++i)
        {
            std::unique_ptr<const Counted> next = std::make_unique<Counted> (100 + i);

            if (slot.publish (next))
                ++accepted;

            slot.current();
            slot.releaseUnused ([pa] (const Counted* x) { return x == pa; });
        }

        CHECK (accepted == 20 && slot.numRetiredObjects() == 1, "com um aposentado preso, as trocas seguintes continuam entrando (%d de 20)", accepted);

        accepted = 0;

        for (int i = 0; i < 20; ++i)   // o áudio parado: nada é consumido
        {
            std::unique_ptr<const Counted> next = std::make_unique<Counted> (200 + i);

            if (slot.publish (next))
                ++accepted;
        }

        CHECK (accepted > 0 && accepted < (int) RtRetainedSlot<Counted>::queueSize, "com o áudio parado o publish recusa em vez de estourar (%d aceitos)", accepted);

        slot.current();
        slot.releaseUnused ([] (const Counted*) { return false; });
        slot.collectGarbage();
        CHECK (Counted::alive.load() == before + 1, "soltos todos, só o ativo continua vivo (%d)", Counted::alive.load() - before);
    }

    CHECK (Counted::alive.load() == 0, "nenhum vazamento depois de destruir o slot (%d vivos)", Counted::alive.load());

    // Duas threads de verdade: a de mensagem troca o sample 5.000 vezes; a de áudio começa uma nota por bloco no
    // sample atual, deixa as vozes lerem o sample em que nasceram até acabar e tira as de dois samples atrás.
    {
        RtRetainedSlot<Tracked> slot;
        std::atomic<bool> running { true };
        std::atomic<int> lastSeen { -1 };
        std::atomic<bool> wrongRead { false }, noteOnOldSample { false };
        std::atomic<int> notesStarted { 0 }, blocksWithSample { 0 }, maxRetired { 0 };

        std::thread audio ([&]
        {
            struct Voice { const Tracked* sample = nullptr; int value = 0, blocksLeft = 0; };
            std::array<Voice, 32> voices {};
            const Tracked* last = nullptr;
            std::uint32_t seed = 12345;
            int next = 0;

            auto stop = [] (Voice& v) { v.sample->users.fetch_sub (1); v.sample = nullptr; };

            auto block = [&] (bool startNote)
            {
                const auto* cur = slot.current();

                if (cur != last)   // a troca: quem lê o sample de antes segue; os mais velhos saem logo
                {
                    for (auto& v : voices)
                        if (v.sample != nullptr && v.sample != last && v.sample != cur)
                            v.blocksLeft = std::min (v.blocksLeft, 1);

                    last = cur;
                }

                if (cur != nullptr && startNote)   // uma nota por bloco, sempre no sample atual: nenhuma é descartada
                {
                    auto& v = voices[(size_t) (next++ % 32)];

                    if (v.sample != nullptr)
                        stop (v);   // voz roubada

                    seed = seed * 1664525u + 1013904223u;
                    v.sample = cur;
                    v.value = cur->value;
                    v.blocksLeft = 1 + (int) ((seed >> 16) % 40);
                    cur->users.fetch_add (1);
                    notesStarted.fetch_add (1);
                    blocksWithSample.fetch_add (1);

                    if (cur->value < lastSeen.load())
                        noteOnOldSample = true;

                    lastSeen = cur->value;
                }

                for (auto& v : voices)   // o "render": cada voz lê o sample em que nasceu
                {
                    if (v.sample == nullptr)
                        continue;

                    if (v.sample->value != v.value)
                        wrongRead = true;

                    if (--v.blocksLeft <= 0)
                        stop (v);
                }

                slot.releaseUnused ([&voices] (const Tracked* r)
                {
                    for (auto& v : voices)
                        if (v.sample == r)
                            return true;

                    return false;
                });

                maxRetired = std::max (maxRetired.load(), slot.numRetiredObjects());
            };

            while (running.load())
                block (true);

            for (int i = 0; i < 64; ++i)   // as últimas vozes acabam
                block (false);
        });

        constexpr int total = 5000;

        for (int published = 0; published < total; ++published)
        {
            std::unique_ptr<const Tracked> next = std::make_unique<Tracked> (published);

            while (! slot.publish (next))
                std::this_thread::yield();
        }

        while (lastSeen.load() != total - 1)
            std::this_thread::yield();

        running = false;
        audio.join();
        slot.collectGarbage();

        CHECK (! Tracked::destroyedInUse.load(), "nenhum sample foi apagado com uma voz ainda lendo (5.000 trocas, duas threads)");
        CHECK (! wrongRead.load(), "cada voz leu até o fim o sample em que nasceu");
        CHECK (notesStarted.load() == blocksWithSample.load() && ! noteOnOldSample.load(),
               "nenhuma nota esperou a troca: todas começaram no bloco em que chegaram, no sample atual (%d notas)", notesStarted.load());
        CHECK (maxRetired.load() < (int) RtRetainedSlot<Tracked>::queueSize, "a lista de aposentados nunca encheu (máximo %d de %d)", maxRetired.load(), (int) RtRetainedSlot<Tracked>::queueSize);
        CHECK (Tracked::alive.load() == 1, "com as vozes caladas, só o sample ativo continua vivo (%d)", Tracked::alive.load());
    }

    CHECK (Tracked::alive.load() == 0, "nenhum vazamento depois de destruir o slot (%d vivos)", Tracked::alive.load());
}

//==============================================================================
// Bloco maior que o buffer de rascunho (10/11): processa em pedaços, sem alocar e sem desistir.

struct ToyEvent { int sampleOffset = 0; float value = 0.0f; };

/** Um motor de brinquedo com a mesma forma do synth: eventos com a posição no bloco, estado que atravessa blocos. */
struct ToyEngine
{
    float z[2] {}, gain = 1.0f;
    long clock = 0;
    std::vector<long> eventTimes;

    void render (float* l, float* r, int n) noexcept
    {
        for (int i = 0; i < n; ++i, ++clock)
        {
            const float x = gain * (float) std::sin (0.01 * (double) clock);
            l[i] = z[0] = z[0] * 0.95f + x;
            r[i] = z[1] = z[1] * 0.90f - x;
        }
    }

    void process (float* l, float* r, int n, const ToyEvent* events, int numEvents)
    {
        int position = 0;

        for (int e = 0; e < numEvents; ++e)
        {
            const int when = std::clamp (events[e].sampleOffset, position, n);
            render (l + position, r + position, when - position);
            position = when;
            gain = events[e].value;
            eventTimes.push_back (clock);
        }

        render (l + position, r + position, n - position);
    }
};

static void testBlockSlices()
{
    std::printf ("Bloco maior que o rascunho: em pedaços, igual ao bloco inteiro\n");

    {
        std::vector<std::pair<int, int>> calls;
        forEachSlice (1000, 64, [&] (int offset, int n) { calls.push_back ({ offset, n }); });
        bool contiguous = true;
        int covered = 0;

        for (auto& c : calls)
        {
            contiguous = contiguous && c.first == covered && c.second >= 1 && c.second <= 64;
            covered += c.second;
        }

        CHECK (contiguous && covered == 1000 && calls.size() == 16 && calls.back().second == 40, "1000 amostras em pedaços de até 64: 16 pedaços seguidos, o último com 40");

        calls.clear();
        forEachSlice (512, 512, [&] (int offset, int n) { calls.push_back ({ offset, n }); });
        forEachSlice (100, 512, [&] (int offset, int n) { calls.push_back ({ offset, n }); });
        CHECK (calls.size() == 2 && calls[0] == std::make_pair (0, 512) && calls[1] == std::make_pair (0, 100), "o bloco que cabe no rascunho é uma chamada só, com o bloco inteiro (o caso normal não muda)");

        calls.clear();
        forEachSlice (100, 0, [&] (int offset, int n) { calls.push_back ({ offset, n }); });
        forEachSlice (0, 64, [&] (int offset, int n) { calls.push_back ({ offset, n }); });
        forEachSlice (-5, 64, [&] (int offset, int n) { calls.push_back ({ offset, n }); });
        CHECK (calls.empty(), "rascunho sem tamanho ou bloco vazio: nenhuma chamada (e nenhum laço sem fim)");
    }

    // O synth numa trilha mono: left é o buffer, right é o rascunho (64), o bloco tem 1000 e eventos espalhados.
    {
        const std::vector<ToyEvent> blockEvents { { 0, 0.5f }, { 63, 1.0f }, { 64, 0.25f }, { 64, 0.75f }, { 500, 0.1f }, { 999, 0.9f } };
        constexpr int num = 1000, blocksToRun = 3;

        ToyEngine whole, sliced;
        std::vector<float> wl ((size_t) num * blocksToRun), wr (wl.size()), sl (wl.size()), sr (wl.size()), scratch (64);
        bool allEventsTaken = true;

        for (int b = 0; b < blocksToRun; ++b)
        {
            auto events = blockEvents;
            whole.process (wl.data() + b * num, wr.data() + b * num, num, events.data(), (int) events.size());

            float* left = sl.data() + b * num;
            int cursor = 0;

            forEachSlice (num, (int) scratch.size(), [&] (int offset, int n)
            {
                const int first = cursor;
                const int count = takeSliceEvents (events.data(), (int) events.size(), cursor, offset, n, offset + n >= num, &ToyEvent::sampleOffset);
                sliced.process (left + offset, scratch.data(), n, events.data() + first, count);
                std::copy (scratch.begin(), scratch.begin() + n, sr.begin() + b * num + offset);
            });

            allEventsTaken = allEventsTaken && cursor == (int) events.size();
        }

        CHECK (wl == sl && wr == sr, "o motor em pedaços de 64 dá o mesmo som, bit a bit, que o bloco de 1000 inteiro (3 blocos, com estado)");
        CHECK (allEventsTaken && whole.eventTimes == sliced.eventTimes && whole.eventTimes.size() == blockEvents.size() * blocksToRun,
               "cada evento vale na mesma amostra e na mesma ordem (%d eventos)", (int) sliced.eventTimes.size());
        CHECK (wl != wr, "os dois lados saem diferentes: o direito nunca é o próprio esquerdo (era o som dobrado)");
    }

    // Eventos fora de ordem ou além do bloco: nenhum se perde, e a posição fica dentro do pedaço.
    {
        std::vector<ToyEvent> events { { 700, 1.0f }, { 10, 2.0f }, { 5000, 3.0f }, { -4, 4.0f } };
        int cursor = 0, taken = 0;
        bool inRange = true;

        forEachSlice (1000, 256, [&] (int offset, int n)
        {
            const int first = cursor;
            const int count = takeSliceEvents (events.data(), (int) events.size(), cursor, offset, n, offset + n >= 1000, &ToyEvent::sampleOffset);

            for (int i = first; i < first + count; ++i)
                inRange = inRange && events[(size_t) i].sampleOffset >= 0 && events[(size_t) i].sampleOffset < n;

            taken += count;
        });

        CHECK (taken == 4 && cursor == 4 && inRange, "eventos fora de ordem ou além do fim: todos entregues, com a posição dentro do pedaço");
    }

    // O efeito numa trilha mono: copia o pedaço para o rascunho, processa os dois, fica o esquerdo.
    {
        constexpr int num = 1000;
        std::vector<float> input ((size_t) num);

        for (int i = 0; i < num; ++i)
            input[(size_t) i] = (float) std::sin (0.05 * i);

        auto fx = [] (float& state, float* l, float* r, int n)   // um passa-baixas com estado, mono somado
        {
            for (int i = 0; i < n; ++i)
            {
                state = state * 0.9f + 0.05f * (l[i] + r[i]);
                l[i] = r[i] = state;
            }
        };

        auto whole = input, sliced = input;
        std::vector<float> big ((size_t) num), small (128);
        float s1 = 0.0f, s2 = 0.0f;

        std::copy (whole.begin(), whole.end(), big.begin());
        fx (s1, whole.data(), big.data(), num);

        forEachSlice (num, (int) small.size(), [&] (int offset, int n)
        {
            std::copy (sliced.begin() + offset, sliced.begin() + offset + n, small.begin());
            fx (s2, sliced.data() + offset, small.data(), n);
        });

        CHECK (whole == sliced && sliced != input, "efeito em trilha mono com bloco de 1000 e rascunho de 128: processa tudo, igual ao rascunho grande");
    }
}

//==============================================================================
// Parar a prévia (10/11): o pedido de parar vale para o que já existia, não para a prévia seguinte.

static void testStopMark()
{
    std::printf ("Parar a prévia e tocar outra em seguida\n");

    {
        StopMark mark;
        CHECK (! mark.covers (1), "sem pedido nenhum, a primeira prévia toca");

        mark.request (1);   // stop() com a prévia 1 tocando
        CHECK (mark.covers (1) && ! mark.covers (2), "stop() e play() antes do próximo bloco: a prévia velha para, a nova nasce sem fade-out");

        mark.request (3);   // stop() com a 3 ainda pendente: vale para a 2, que é a que soa
        CHECK (mark.covers (2) && mark.covers (3) && ! mark.covers (4), "o pedido cobre tudo o que foi entregue até ele, e nada depois");

        mark.request (0xffffffffu);
        CHECK (mark.covers (0xfffffffeu) && mark.covers (0xffffffffu) && ! mark.covers (1), "segue certo quando o contador de ids dá a volta");
    }

    // Duas threads: a de mensagem faz stop() e play() colados, 20.000 vezes; a de áudio vê os dois de uma vez.
    {
        StopMark mark;
        std::atomic<std::uint32_t> currentId { 0 }, acked { 0 };
        std::atomic<int> bornStopped { 0 }, stopsSeen { 0 };
        std::atomic<bool> running { true };

        std::thread audio ([&]
        {
            std::uint32_t playing = 0;
            bool stopping = false;

            while (running.load())
            {
                const auto id = currentId.load();

                if (id == 0)
                    continue;

                if (id != playing)   // prévia nova: começa do zero
                {
                    playing = id;
                    stopping = false;

                    if (mark.covers (playing))
                        bornStopped.fetch_add (1);

                    acked = id;
                }
                else if (! stopping && mark.covers (playing))
                {
                    stopping = true;
                    stopsSeen.fetch_add (1);
                }
            }
        });

        constexpr std::uint32_t total = 20000;

        for (std::uint32_t id = 1; id <= total; ++id)
        {
            if (id > 1)
                mark.request (id - 1);   // stop(): para o que foi entregue até agora...

            currentId = id;              // ...e play() logo em seguida

            while (acked.load() != id)
                std::this_thread::yield();
        }

        const int before = stopsSeen.load();
        mark.request (total);

        while (stopsSeen.load() == before)
            std::this_thread::yield();

        running = false;
        audio.join();

        CHECK (bornStopped.load() == 0, "nenhuma das 20.000 prévias nasceu em fade-out (%d)", bornStopped.load());
        CHECK (stopsSeen.load() > before, "e o stop() de verdade chega à prévia que está tocando");
    }
}

//==============================================================================
// WHYNOT Piano (21/10): o começo do sample na memória e o resto por um anel que uma thread enche.

// Uma zona sintética: senoide estéreo (esquerda e direita com fases diferentes) de `frames` quadros.
static PianoZone sineZone (double hz, int root, std::int64_t frames, std::int64_t headFrames, std::vector<float>& full)
{
    PianoZone z;
    z.rootKey = root;
    z.loKey = 0;
    z.hiKey = 127;
    z.sampleRate = 44100.0;
    z.totalFrames = frames;
    z.velTrack = 0.0f;   // volume cheio em qualquer força
    full.assign ((std::size_t) frames * 2, 0.0f);

    for (std::int64_t i = 0; i < frames; ++i)
    {
        full[(std::size_t) i * 2] = (float) (0.5 * std::sin (2.0 * pi * hz * (double) i / 44100.0));
        full[(std::size_t) i * 2 + 1] = (float) (0.5 * std::cos (2.0 * pi * hz * (double) i / 44100.0));
    }

    // o começo fica em 16 bits, como no app; o resto vem do "arquivo" (full), em float
    z.head.resize ((std::size_t) std::min (frames, headFrames) * 2);

    for (std::size_t i = 0; i < z.head.size(); ++i)
        z.head[i] = (std::int16_t) std::lround (full[i] * 32767.0f);

    return z;
}

// Uma passada do streamer, como a do app: planFill/finishFill copiando do "arquivo".
static void serviceStream (VoiceStream& stream, const PianoSet& set, StreamCursor& cursor, const std::vector<std::vector<float>>& files)
{
    int zone = -1;
    std::int64_t from = 0, to = 0;

    while (planFill (stream, set, cursor, 4096, zone, from, to))
    {
        for (auto f = from; f < to; ++f)
        {
            auto* d = stream.slot (f);
            d[0] = files[(std::size_t) zone][(std::size_t) f * 2];
            d[1] = files[(std::size_t) zone][(std::size_t) f * 2 + 1];
        }

        finishFill (stream, cursor, to);
    }
}

static void testPianoStreaming()
{
    std::printf ("WHYNOT Piano: começo na memória e o resto pelo anel\n");

    std::vector<std::vector<float>> files (3);
    PianoSet set;
    set.zones.push_back (sineZone (440.0, 69, 3 * 44100, 16384, files[0]));   // 3 s, o começo com 0,37 s
    set.zones.push_back (sineZone (220.0, 57, 2 * 44100, 4096, files[1]));    // começo curto: o anel entra cedo
    set.zones.push_back (sineZone (110.0, 45, 44100, 4096, files[2]));        // um release só da tecla 60, sem keytrack
    set.zones[2].release = true;
    set.zones[2].loKey = set.zones[2].hiKey = 60;
    set.zones[2].keyTrack = 0.0f;
    set.buildTables();

    CHECK (set.attackFor (69, 100) == 0 && set.attackFor (0, 1) == 0 && set.attackFor (128, 100) == -1,
           "a tabela acha a zona de ataque pela tecla e pela força");
    CHECK (set.releases[60][0] == 2 && set.releases[60][1] == -1 && set.releases[61][0] == -1,
           "a tabela de releases guarda só as teclas da zona");

    // 1) streamer numa thread de verdade, a voz noutra, no tom original e na mesma taxa: a saída é o sample
    {
        VoiceStream stream;
        PianoVoice voice;
        voice.prepare (44100.0);
        std::atomic<bool> running { true };
        StreamCursor cursor;

        std::thread streamer ([&]
        {
            while (running.load())
            {
                serviceStream (stream, set, cursor, files);
                std::this_thread::sleep_for (std::chrono::microseconds (500));
            }
        });

        voice.start (set, 0, 69, 1.0f, 0.0f, 1.0f, stream, 1);
        std::vector<float> left ((std::size_t) 3 * 44100, 0.0f), right (left.size(), 0.0f);
        std::uint32_t underruns = 0;
        const int block = 256;

        for (std::size_t pos = 0; pos + block <= left.size() && voice.isActive(); pos += block)
        {
            float* out[] = { left.data() + pos, right.data() + pos };
            voice.render (set, stream, out, 2, block, underruns);
            std::this_thread::sleep_for (std::chrono::microseconds (200));   // bem mais rápido que o tempo real
        }

        running = false;
        streamer.join();

        // depois da entrada de 1 ms: o começo (16 bits) e o resto (anel) batem com o sample
        float worstHead = 0.0f, worstStream = 0.0f;

        for (std::size_t i = 200; i < 16384; ++i)
            worstHead = std::max (worstHead, std::abs (left[i] - files[0][i * 2]));

        for (std::size_t i = 16384; i < 2 * 44100; ++i)
            worstStream = std::max (worstStream, std::max (std::abs (left[i] - files[0][i * 2]), std::abs (right[i] - files[0][i * 2 + 1])));

        CHECK (underruns == 0, "o anel nunca faltou com o streamer numa thread ao lado (%u faltas)", underruns);
        CHECK (worstHead < 1.0e-4f, "o começo em 16 bits sai igual ao sample (erro máx. %.2g)", (double) worstHead);
        CHECK (worstStream < 1.0e-6f, "o resto, vindo do anel, sai igual ao sample nos dois lados (erro máx. %.2g)", (double) worstStream);
    }

    // 2) sem streamer: depois do começo falta dado; a voz toca silêncio, conta as faltas e não trava
    {
        VoiceStream stream;
        PianoVoice voice;
        voice.prepare (44100.0);
        voice.start (set, 0, 69, 1.0f, 0.0f, 1.0f, stream, 7);
        std::vector<float> left (44100, 0.0f), right (44100, 0.0f);
        float* out[] = { left.data(), right.data() };
        std::uint32_t underruns = 0;
        voice.render (set, stream, out, 2, 44100, underruns);

        float lateMax = 0.0f;
        for (std::size_t i = 20000; i < 44100; ++i)
            lateMax = std::max (lateMax, std::abs (left[i]));

        CHECK (underruns > 20000 && lateMax == 0.0f, "sem o anel, depois do começo sai silêncio e as faltas são contadas (%u)", underruns);
    }

    // 3) uma oitava acima a frequência dobra (o mesmo sample lido mais rápido)
    {
        VoiceStream stream;
        PianoVoice voice;
        StreamCursor cursor;
        voice.prepare (44100.0);
        voice.start (set, 0, 81, 1.0f, 0.0f, 1.0f, stream, 3);
        std::vector<float> left (44100, 0.0f), right (44100, 0.0f);
        std::uint32_t underruns = 0;

        for (std::size_t pos = 0; pos + 512 <= left.size() && voice.isActive(); pos += 512)
        {
            serviceStream (stream, set, cursor, files);
            float* out[] = { left.data() + pos, right.data() + pos };
            voice.render (set, stream, out, 2, 512, underruns);
        }

        const double hz = measureHz (left, 1000, 40000, 44100.0);
        CHECK (std::abs (hz - 880.0) < 1.0 && underruns == 0, "uma oitava acima: %.2f Hz (esperado 880)", hz);
    }

    // 4) soltar: some em -80 dB no tempo pedido; a voz para e o anel também
    {
        VoiceStream stream;
        PianoVoice voice;
        StreamCursor cursor;
        voice.prepare (44100.0);
        voice.start (set, 0, 69, 1.0f, 0.0f, 1.0f, stream, 4);
        std::vector<float> left (44100, 0.0f), right (44100, 0.0f);
        std::uint32_t underruns = 0;
        int stoppedAt = -1;

        for (int pos = 0; pos + 64 <= 44100; pos += 64)
        {
            if (pos == 4416)
                voice.release (0.1f);   // até -60 dB em 0,1 s: -80 dB em ~0,133 s

            serviceStream (stream, set, cursor, files);
            float* out[] = { left.data() + pos, right.data() + pos };
            voice.render (set, stream, out, 2, 64, underruns);

            if (! voice.isActive() && stoppedAt < 0)
                stoppedAt = pos;
        }

        const double after = (stoppedAt - 4416) / 44100.0;
        CHECK (stoppedAt > 0 && after > 0.11 && after < 0.16 && stream.currentJob() == 0,
               "soltar com 0,1 s: a voz acaba %.3f s depois e libera o anel", after);
    }

    // 5) a mesma voz recomeça com outra zona: os dados velhos do anel não vazam para a nota nova
    {
        VoiceStream stream;
        PianoVoice voice;
        StreamCursor cursor;
        voice.prepare (44100.0);
        voice.start (set, 0, 69, 1.0f, 0.0f, 1.0f, stream, 10);
        std::vector<float> scratchL (32768, 0.0f), scratchR (32768, 0.0f);
        std::uint32_t underruns = 0;

        for (int pos = 0; pos + 512 <= 32768; pos += 512)
        {
            serviceStream (stream, set, cursor, files);
            float* out[] = { scratchL.data() + pos, scratchR.data() + pos };
            voice.render (set, stream, out, 2, 512, underruns);
        }

        // a zona 1 tem só 4096 quadros de começo, e o anel ainda guarda a zona 0 até bem depois disso
        voice.start (set, 1, 57, 1.0f, 0.0f, 1.0f, stream, 11);
        std::vector<float> left (44100, 0.0f), right (44100, 0.0f);
        underruns = 0;

        for (int pos = 0; pos + 512 <= 44100; pos += 512)
        {
            if (pos >= 8192)   // as primeiras 16 voltas sem o streamer: falta dado depois do começo
                serviceStream (stream, set, cursor, files);

            float* out[] = { left.data() + pos, right.data() + pos };
            voice.render (set, stream, out, 2, 512, underruns);
        }

        float worstHead = 0.0f, staleMax = 0.0f, worstAfter = 0.0f;

        for (std::size_t i = 200; i < 4090; ++i)
            worstHead = std::max (worstHead, std::abs (left[i] - files[1][i * 2]));

        for (std::size_t i = 4100; i < 8192; ++i)
            staleMax = std::max (staleMax, std::abs (left[i]));

        for (std::size_t i = 8704; i < 44032; ++i)   // da segunda volta com o streamer até o último bloco
            worstAfter = std::max (worstAfter, std::abs (left[i] - files[1][i * 2]));

        CHECK (worstHead < 1.0e-4f, "a nota nova começa com o sample dela (erro máx. %.2g)", (double) worstHead);
        CHECK (staleMax == 0.0f && underruns > 3000,
               "sem o streamer, o resto da nota anterior não vaza: sai silêncio (pico %.2g, %u faltas)", (double) staleMax, underruns);
        CHECK (worstAfter < 1.0e-6f, "com o streamer de volta, o anel segue da posição da voz (erro máx. %.2g)", (double) worstAfter);
    }

    // 6) release sem keytrack: toca no tom gravado em qualquer tecla da zona
    {
        VoiceStream stream;
        PianoVoice voice;
        StreamCursor cursor;
        voice.prepare (44100.0);
        voice.start (set, set.releases[60][0], 60, 1.0f, 0.0f, 1.0f, stream, 20);
        std::vector<float> left (40000, 0.0f), right (40000, 0.0f);
        std::uint32_t underruns = 0;

        for (int pos = 0; pos + 500 <= 40000; pos += 500)
        {
            serviceStream (stream, set, cursor, files);
            float* out[] = { left.data() + pos, right.data() + pos };
            voice.render (set, stream, out, 2, 500, underruns);
        }

        const double hz = measureHz (left, 1000, 40000, 44100.0);
        CHECK (std::abs (hz - 110.0) < 0.5 && underruns == 0, "release na tecla 60 sem keytrack: %.2f Hz (gravado em 110)", hz);
    }

    // 7) a 48 kHz o sample de 44,1 kHz sai no mesmo tom
    {
        VoiceStream stream;
        PianoVoice voice;
        StreamCursor cursor;
        voice.prepare (48000.0);
        voice.start (set, 0, 69, 1.0f, 0.0f, 1.0f, stream, 30);
        std::vector<float> left (48000, 0.0f), right (48000, 0.0f);
        std::uint32_t underruns = 0;

        for (int pos = 0; pos + 480 <= 48000; pos += 480)
        {
            serviceStream (stream, set, cursor, files);
            float* out[] = { left.data() + pos, right.data() + pos };
            voice.render (set, stream, out, 2, 480, underruns);
        }

        const double hz = measureHz (left, 1000, 47000, 48000.0);
        const double snr = sineSnrDb (left, 1000, 47000, 440.0, 48000.0);
        CHECK (std::abs (hz - 440.0) < 0.5 && snr > 60.0 && underruns == 0,
               "a 48 kHz: %.2f Hz (esperado 440), sinal/ruído %.1f dB", hz, snr);
    }
}

//==============================================================================
// Pitch bend e mod wheel no sampler e no WHYNOT Piano (27/10): o desvio de tom do canal (ChannelPitch.h).

// Como o sampler faz: o canal (ChannelPitch) e uma voz, em blocos de 256; `atBlock` manda os eventos do bloco.
template <typename Events>
static std::vector<float> renderBent (SampleVoice& voice, ChannelPitch& channel, const SampleData& s, double rate,
                                      double seconds, Events atBlock)
{
    std::vector<float> out ((std::size_t) (seconds * rate), 0.0f);
    constexpr std::size_t block = 256;
    float offsets[block];

    for (std::size_t pos = 0; pos < out.size(); pos += block)
    {
        atBlock (pos);
        const int n = (int) std::min (block, out.size() - pos);
        float* chans[] = { out.data() + pos };
        voice.render (s, chans, 1, n, channel.fill (offsets, n) ? offsets : nullptr);
    }

    return out;
}

static double wheelSemis (int wheel, double range) { return (wheel - 8192) / 8192.0 * range; }

static void testPitchWheel()
{
    std::printf ("Pitch bend e mod wheel no sampler e no piano (27/10)\n");

    constexpr double rate = 48000.0;
    constexpr int root = 57;   // Lá 2, 220 Hz
    const auto tone = makeTone (rate, keyToHz (root), 2.0, root, 0.5f);
    const auto steady = [] (const std::vector<float>& x) { return measureHz (x, (std::size_t) (0.2 * rate), (std::size_t) (0.9 * rate), rate); };

    // 1) em descanso o canal não manda nada: a voz soa bit a bit igual à de sempre
    {
        ChannelPitch ch;
        ch.prepare (rate);
        ch.pitchWheel (8192);
        ch.controller (1, 0);
        float buf[16];
        CHECK (! ch.fill (buf, 16) && ch.atRest(), "wheel no meio e roda em 0: nenhum desvio (fill devolve false)");

        SampleVoice a, b;
        a.prepare (rate);
        b.prepare (rate);
        VoiceParams p;
        p.pitchEnvSemis = 12.0f;
        p.tuneSemis = 0.37f;
        a.noteOn (root + 3, 0.9f, false, p);
        b.noteOn (root + 3, 0.9f, false, p);
        const auto plain = renderVoice (a, tone, rate, 0.5, [] (std::size_t) {});
        const auto viaChannel = renderBent (b, ch, tone, rate, 0.5, [] (std::size_t) {});
        CHECK (plain == viaChannel, "bend em 0: a saída é bit a bit a de antes (queda de tom e afinação incluídas)");
    }

    // 2) +2 st no alcance padrão = a nota 2 st acima, em Hz
    {
        ChannelPitch ch;
        ch.prepare (rate);
        ch.setRange (2.0f);
        SampleVoice bent, up;
        bent.prepare (rate);
        up.prepare (rate);
        VoiceParams p;
        const int wheel = 16383;   // o curves::toWheel de +2 st em ±2
        const auto out = renderBent (bent, ch, tone, rate, 1.0, [&] (std::size_t pos) {
            if (pos == 0) { ch.pitchWheel (wheel); ch.noteStarts (true); bent.noteOn (root, 1.0f, false, p); } });
        up.noteOn (root + 2, 1.0f, false, p);
        const auto ref = renderVoice (up, tone, rate, 1.0, [] (std::size_t) {});
        const double hz = steady (out), hzRef = steady (ref), expect = keyToHz (root + wheelSemis (wheel, 2.0));
        CHECK (std::abs (hz - expect) < 0.05, "+2 st: %.3f Hz (esperado %.3f; o wheel de 14 bits fica 0,02 cent abaixo)", hz, expect);
        CHECK (std::abs (hz - hzRef) < 0.05, "a nota com +2 st soa como a nota 2 st acima: %.3f e %.3f Hz", hz, hzRef);
        CHECK (maxJump (out) < 0.03f, "sem salto de amplitude (maior salto %.4f)", maxJump (out));
    }

    // 3) o bend no meio da nota: rampa de 5 ms, sem salto, e chega ao tom pedido
    {
        ChannelPitch ch;
        ch.prepare (rate);
        float buf[512];
        ch.pitchWheel (16383);
        ch.fill (buf, 512);
        const int ramp = (int) std::lround (ChannelPitch::rampMs * 0.001 * rate);
        CHECK (buf[0] > 0.0f && buf[0] < 0.05f && std::abs (buf[ramp / 2 - 1] - 1.0f) < 0.02f && buf[ramp - 1] == (float) wheelSemis (16383, 2.0)
                   && buf[511] == buf[ramp - 1],
               "o valor novo chega numa rampa reta de %d amostras (5 ms) e para exato no alvo", ramp);

        ch.pitchWheel (8192);   // de volta ao meio; no meio dessa rampa, outro valor parte de onde ela está
        ch.fill (buf, 10);
        const float mid = buf[9];
        ch.pitchWheel (0);
        ch.fill (buf, 1);
        CHECK (buf[0] < mid && mid - buf[0] < 0.02f, "um valor novo no meio da rampa parte de onde ela está (%.4f -> %.4f)", mid, buf[0]);

        SampleVoice v;
        v.prepare (rate);
        VoiceParams p;
        ChannelPitch c2;
        c2.prepare (rate);
        const auto out = renderBent (v, c2, tone, rate, 1.0, [&] (std::size_t pos) {
            if (pos == 0) { c2.noteStarts (true); v.noteOn (root, 1.0f, false, p); }
            if (pos == 256 * 40) c2.pitchWheel (0); });   // -2 st com a nota soando
        const double hz = measureHz (out, (std::size_t) (0.4 * rate), (std::size_t) (0.95 * rate), rate);
        CHECK (std::abs (hz - keyToHz (root - 2)) < 0.05, "-2 st no meio da nota: %.3f Hz (esperado %.3f)", hz, keyToHz (root - 2));
        CHECK (maxJump (out) < 0.03f, "sem salto de amplitude no bend do meio (maior salto %.4f)", maxJump (out));

        // a nota nova pula a rampa: começa já no valor do canal
        ch.reset();
        ch.pitchWheel (0);
        ch.noteStarts (false);
        ch.fill (buf, 1);
        CHECK (buf[0] == -2.0f, "a nota que chega junto com o valor começa nele, sem deslizar (%.3f)", buf[0]);
        ch.reset();
        CHECK (ch.atRest(), "reset (transporte parado, CC 121): o tom volta ao meio na hora");
    }

    // 4) o alcance: do canal e do RPN 0 que o MIDI exportado manda
    {
        ChannelPitch ch;
        ch.prepare (rate);
        ch.setRange (7.0f);
        ch.pitchWheel (0);
        ch.noteStarts (true);
        float buf[4];
        ch.fill (buf, 4);
        CHECK (buf[0] == -7.0f, "alcance do canal 7: o wheel todo para baixo = -7 st (%.3f)", buf[0]);

        for (auto [cc, value] : { std::pair { 101, 0 }, { 100, 0 }, { 6, 12 }, { 38, 0 }, { 101, 127 }, { 100, 127 } })
            ch.controller (cc, value);

        ch.noteStarts (false);
        ch.fill (buf, 4);
        CHECK (ch.getRange() == 12.0f && buf[0] == -12.0f, "o RPN 0 (CC 101/100 = 0, CC 6 = 12) troca o alcance: -12 st (%.3f)", buf[0]);
        ch.controller (101, 0);
        ch.controller (100, 1);   // RPN 1 (afinação fina): não é o alcance
        ch.controller (6, 3);
        CHECK (ch.getRange() == 12.0f, "outro RPN não mexe no alcance");
        for (auto [cc, value] : { std::pair { 101, 0 }, { 100, 0 }, { 99, 1 }, { 98, 8 }, { 6, 5 } })
            ch.controller (cc, value);
        CHECK (ch.getRange() == 12.0f, "um NRPN depois do RPN 0 (sem o nulo) não vira alcance");
        ch.setRange (std::numeric_limits<float>::quiet_NaN());
        CHECK (ch.getRange() == ChannelPitch::defaultRange, "alcance NaN vira o padrão (2)");
        ch.setRange (99.0f);
        CHECK (ch.getRange() == ChannelPitch::maxRange, "alcance limitado a 24");

        SampleVoice v;
        v.prepare (rate);
        ChannelPitch c2;
        c2.prepare (rate);

        for (auto [cc, value] : { std::pair { 101, 0 }, { 100, 0 }, { 6, 12 }, { 38, 0 } })
            c2.controller (cc, value);

        VoiceParams p;
        const auto out = renderBent (v, c2, tone, rate, 1.0, [&] (std::size_t pos) {
            if (pos == 0) { c2.pitchWheel (16383); c2.noteStarts (true); v.noteOn (root, 1.0f, false, p); } });
        const double hz = steady (out), expect = keyToHz (root + wheelSemis (16383, 12.0));
        CHECK (std::abs (hz - expect) < 0.1, "+12 st pelo RPN: %.3f Hz (esperado %.3f, a oitava acima)", hz, expect);
    }

    // 5) o mod wheel (CC1): vibrato de 5,5 Hz, ±0,5 st com a roda toda, proporcional à roda
    {
        ChannelPitch ch;
        ch.prepare (rate);
        ch.controller (1, 127);
        ch.noteStarts (true);
        std::vector<float> lfo ((std::size_t) rate);
        ch.fill (lfo.data(), (int) lfo.size());
        float lo = 0.0f, hi = 0.0f;
        int ups = 0;

        for (std::size_t i = 1; i < lfo.size(); ++i)
        {
            lo = std::min (lo, lfo[i]);
            hi = std::max (hi, lfo[i]);
            ups += lfo[i - 1] <= 0.0f && lfo[i] > 0.0f;
        }

        CHECK (std::abs (hi - 0.5f) < 1.0e-3f && std::abs (lo + 0.5f) < 1.0e-3f && lfo[0] == 0.0f,
               "roda toda: o tom vai de %.3f a %.3f st, começando no tom da nota", lo, hi);
        CHECK (ups == 6, "5,5 Hz: %d subidas em 1 s (a do começo e mais 5)", ups);

        ch.controller (1, 64);
        ch.fill (lfo.data(), (int) lfo.size());
        hi = 0.0f;
        for (std::size_t i = (std::size_t) rate / 10; i < lfo.size(); ++i) hi = std::max (hi, lfo[i]);
        CHECK (std::abs (hi - 0.5f * 64.0f / 127.0f) < 2.0e-3f, "meia roda, meio vibrato (%.3f st)", hi);

        ch.controller (1, 0);
        ch.fill (lfo.data(), 512);
        CHECK (ch.atRest(), "a roda volta a 0: o canal volta ao descanso (e a voz ao caminho de antes)");

        // na voz: a frequência média continua a da nota
        SampleVoice v;
        v.prepare (rate);
        ChannelPitch c2;
        c2.prepare (rate);
        VoiceParams p;
        const auto out = renderBent (v, c2, tone, rate, 1.5, [&] (std::size_t pos) {   // antes do fim do sample (sem fade)
            if (pos == 0) { c2.controller (1, 127); c2.noteStarts (true); v.noteOn (root, 1.0f, false, p); } });
        const double hz = measureHz (out, 0, (std::size_t) (2.0 / 5.5 * rate), rate);   // 2 ciclos inteiros do LFO
        CHECK (std::abs (hz - keyToHz (root)) < 0.15, "com vibrato a nota continua no tom dela, em média: %.3f Hz", hz);
        CHECK (maxJump (out) < 0.03f, "sem salto de amplitude no vibrato (maior salto %.4f)", maxJump (out));
    }

    // 5b) depois de um bend, o wheel no meio devolve a nota ao tom dela (e o canal ao descanso)
    {
        SampleVoice v;
        v.prepare (rate);
        ChannelPitch c2;
        c2.prepare (rate);
        VoiceParams p;
        bool rest = false;
        const auto out = renderBent (v, c2, tone, rate, 1.0, [&] (std::size_t pos) {
            if (pos == 0) { c2.pitchWheel (16383); c2.noteStarts (true); v.noteOn (root, 1.0f, false, p); }
            if (pos == 256 * 40) c2.pitchWheel (8192);
            if (pos == 256 * 60) rest = c2.atRest(); });
        const double hz = measureHz (out, (std::size_t) (0.4 * rate), (std::size_t) (0.95 * rate), rate);
        CHECK (rest && std::abs (hz - keyToHz (root)) < 0.05, "o wheel de volta ao meio: a nota volta a %.3f Hz e o canal ao descanso", hz);
    }

    // 5c) uma fatia com bend subindo no fade do fim ainda sai em zero, sem corte seco
    {
        SampleVoice v;
        v.prepare (rate);
        ChannelPitch c2;
        c2.prepare (rate);
        VoiceParams p;
        p.regionStart = 0.0f;
        p.regionEnd = 0.05f;   // 0,1 s do sample: o fade de 4 ms começa perto de 4560 amostras
        std::vector<float> out (8192, 0.0f);
        float offsets[64];

        for (std::size_t pos = 0; pos < out.size(); pos += 64)
        {
            if (pos == 0) { c2.noteStarts (true); v.noteOn (root, 1.0f, false, p); }
            if (pos == 4544) { c2.setRange (12.0f); c2.pitchWheel (16383); }   // +12 st bem no começo do fade
            float* chans[] = { out.data() + pos };
            v.render (tone, chans, 1, 64, c2.fill (offsets, 64) ? offsets : nullptr);
        }

        std::size_t last = 0;
        for (std::size_t i = 0; i < out.size(); ++i) if (out[i] != 0.0f) last = i;
        const float tail = peakIn (out, last - 7, last + 1);   // o seno vai a 0,5: o envelope no fim é tail / 0,5
        CHECK (! v.isActive() && tail < 0.02f, "fatia com bend subindo no fade: as últimas 8 amostras vão até %.4f (sem corte seco)", tail);
    }

    // 6) o glide do 808 (mono, slide) com o bend: a nota de chegada mais o bend
    {
        const auto sub = makeTone (rate, keyToHz (36), 2.0, 36, 0.8f);
        ChannelPitch ch;
        ch.prepare (rate);
        SampleVoice v;
        v.prepare (rate);
        VoiceParams p;
        p.glideMs = 80.0f;
        const auto out = renderBent (v, ch, sub, rate, 1.0, [&] (std::size_t pos) {
            if (pos == 0) { ch.noteStarts (true); v.noteOn (36, 1.0f, false, p); }
            if (pos == 256 * 20) { ch.pitchWheel (16383); ch.noteStarts (false); v.noteOn (43, 1.0f, true, p); } });
        const double hz = measureHz (out, (std::size_t) (0.4 * rate), (std::size_t) (0.95 * rate), rate);
        const double expect = keyToHz (43 + wheelSemis (16383, 2.0));
        CHECK (std::abs (hz - expect) < 0.05, "slide de 36 a 43 com +2 st: %.3f Hz (esperado %.3f)", hz, expect);
        CHECK (maxJump (out) < 0.03f, "sem salto de amplitude no slide com bend (maior salto %.4f)", maxJump (out));
    }

    // 7) WHYNOT Piano: a mesma conta; a zona sem keytrack (o martelo) não dobra; em descanso, igual ao de antes
    {
        std::vector<float> full, fullHammer;
        PianoSet set;
        set.zones.push_back (sineZone (440.0, 69, 44100, 44100, full));   // tudo na memória: sem streamer
        set.zones.push_back (sineZone (440.0, 69, 44100, 44100, fullHammer));
        set.zones[1].keyTrack = 0.0f;
        set.buildTables();

        auto play = [&] (int zone, int key, const float* offset)
        {
            PianoVoice v;
            VoiceStream stream;
            v.prepare (rate);
            v.start (set, zone, key, 1.0f, 0.0f, 1.0f, stream, 1);
            std::vector<float> l ((std::size_t) (0.8 * rate)), r (l.size());
            std::uint32_t miss = 0;

            for (std::size_t pos = 0; pos < l.size(); pos += 256)
            {
                float* outs[] = { l.data() + pos, r.data() + pos };
                v.render (set, stream, outs, 2, (int) std::min<std::size_t> (256, l.size() - pos), miss, offset);
            }

            return l;
        };

        std::vector<float> plus2 (256, (float) wheelSemis (16383, 2.0)), zeros (256, 0.0f);
        const auto bent = play (0, 69, plus2.data());
        const auto up = play (0, 71, nullptr);
        const double hz = measureHz (bent, 4800, 33600, rate), hzUp = measureHz (up, 4800, 33600, rate);
        CHECK (std::abs (hz - hzUp) < 0.05 && std::abs (hz - keyToHz (69 + wheelSemis (16383, 2.0))) < 0.05,
               "piano +2 st: %.3f Hz, a tecla 2 acima: %.3f Hz", hz, hzUp);
        CHECK (play (0, 69, zeros.data()) == play (0, 69, nullptr), "piano com desvio 0: bit a bit o de antes");
        CHECK (play (1, 69, plus2.data()) == play (1, 69, nullptr), "a zona sem keytrack (o martelo) não dobra");
    }
}

// Filtro passa-baixa da voz (10/12): aberto não muda nada; fechado corta o agudo; ressonância no máximo e voz
// roubada com o filtro fechado continuam finitas e sem salto.
static void testVoiceLfo()
{
    std::printf ("LFO da voz do sampler\n");

    constexpr double rate = 48000.0;
    SampleData s;
    s.sampleRate = rate;
    s.rootKey = 60;
    s.channels.assign (1, std::vector<float> ((std::size_t) rate));

    for (std::size_t i = 0; i < s.channels[0].size(); ++i)
        s.channels[0][i] = (float) (0.5 * std::sin (2.0 * pi * 440.0 * (double) i / rate) + 0.3 * std::sin (2.0 * pi * 6000.0 * (double) i / rate));

    auto play = [&] (VoiceParams p)
    {
        SampleVoice voice;
        voice.prepare (rate);
        return renderVoice (voice, s, rate, 0.5, [&] (std::size_t pos) { if (pos == 0) voice.noteOn (60, 1.0f, false, p); });
    };

    const VoiceParams plain;
    bool same = true;

    for (int target = 0; target <= 3; ++target)
    {
        VoiceParams zero;
        zero.lfoTarget = target;
        zero.lfoHz = 7.0f;
        zero.lfoAmount = 0.0f;
        same = same && play (plain) == play (zero);
    }

    CHECK (same, "quantidade 0 (em qualquer alvo): a mesma saída, amostra por amostra");

    VoiceParams trem;
    trem.lfoTarget = 2;
    trem.lfoHz = 10.0f;
    trem.lfoAmount = 1.0f;
    const auto t = play (trem);
    // no vale do seno (fase 3/4 = 75 ms) o volume chega a zero; no pico (25 ms) fica cheio
    const float peakTop = peakIn (t, 1100, 1300), peakValley = peakIn (t, 3550, 3650);
    CHECK (peakValley < peakTop * 0.05f, "volume 100%%: o vale some (%.4f contra %.4f no pico)", peakValley, peakTop);

    bool finite = true;

    for (int target = 1; target <= 3; ++target)
    {
        VoiceParams wild;
        wild.lfoTarget = target;
        wild.lfoHz = 20.0f;
        wild.lfoAmount = 1.0f;
        wild.filterReso = 1.0f;
        wild.filterHz = 300.0f;
        const auto out = play (wild);
        for (float v : out) finite = finite && std::isfinite (v);
        finite = finite && peakIn (out, 0, out.size()) < 20.0f;
    }

    CHECK (finite, "20 Hz com quantidade 100%% e ressonância 1, nos três alvos: finito e sem estouro");

    VoiceParams bad;
    bad.lfoTarget = 99;
    bad.lfoHz = std::numeric_limits<float>::quiet_NaN();
    bad.lfoAmount = 5.0f;
    const auto clean = sanitized (bad);
    CHECK (clean.lfoTarget == 3 && clean.lfoHz == 5.0f && clean.lfoAmount == 1.0f, "valores fora da faixa e NaN são corrigidos");
}

static void testVoiceFilter()
{
    std::printf ("Filtro da voz do sampler\n");

    constexpr double rate = 48000.0;
    SampleData s;
    s.sampleRate = rate;
    s.rootKey = 60;
    s.channels.assign (1, std::vector<float> ((std::size_t) rate));

    for (std::size_t i = 0; i < s.channels[0].size(); ++i)
        s.channels[0][i] = (float) (0.5 * std::sin (2.0 * pi * 6000.0 * (double) i / rate));

    auto play = [&] (VoiceParams p)
    {
        SampleVoice voice;
        voice.prepare (rate);
        return renderVoice (voice, s, rate, 0.5, [&] (std::size_t pos) { if (pos == 0) voice.noteOn (60, 1.0f, false, p); });
    };

    VoiceParams open;
    VoiceParams same = open;
    same.filterHz = 20000.0f;
    same.filterReso = 0.0f;
    CHECK (play (open) == play (same), "corte 20000 Hz e ressonância 0: a mesma saída, amostra por amostra");

    VoiceParams closed;
    closed.filterHz = 600.0f;
    const float before = peakIn (play (open), 4800, 24000), after = peakIn (play (closed), 4800, 24000);
    CHECK (after < before * 0.03f, "corte em 600 Hz: 6 kHz caem mais de 30 dB (%.4f -> %.4f)", before, after);

    VoiceParams wild;
    wild.filterHz = 6000.0f;
    wild.filterReso = 1.0f;
    const auto loud = play (wild);
    bool finite = true;
    for (float v : loud) finite = finite && std::isfinite (v);
    CHECK (finite && peakIn (loud, 0, loud.size()) < 20.0f, "ressonância 1 em cima do tom: finita (pico %.2f)", peakIn (loud, 0, loud.size()));

    // voz roubada: a cauda sai pelo filtro em que estava, a nota nova começa com o filtro vazio
    SampleVoice voice;
    voice.prepare (rate);
    const auto stolen = renderVoice (voice, s, rate, 0.5, [&] (std::size_t pos)
    {
        if (pos == 0)            voice.noteOn (60, 1.0f, false, closed);
        if (pos == 256 * 40)     voice.noteOn (60, 1.0f, false, closed);
    });
    CHECK (maxJump (stolen) < 0.05f, "nota nova roubando a voz com o filtro fechado: sem salto (%.4f)", maxJump (stolen));
}

int main (int argc, char* argv[])
{
    testGlide (argc > 1 ? argv[1] : nullptr);
    testInvalidParams();
    testLongGlideIsSmooth();
    testTuneAndPitchEnvelope();
    testDecaySustain();
    testStartOffset();
    testInterpolationQuality();
    testChokeFade();
    testLoopPoints();
    testSlicesAndOnsets();
    testAntiAliasing();
    testSlideVelocityAndSteal();
    testSlotAcrossThreads();
    testRetainedSlot();
    testBlockSlices();
    testStopMark();
    testPianoStreaming();
    testPitchWheel();
    testVoiceFilter();
    testVoiceLfo();

    std::printf (failures == 0 ? "\nTODOS OS TESTES PASSARAM\n" : "\n%d TESTE(S) FALHARAM\n", failures);
    return failures == 0 ? 0 : 1;
}
