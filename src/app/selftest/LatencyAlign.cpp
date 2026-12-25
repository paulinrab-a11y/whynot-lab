// Latência no começo da exportação (25/12). O render do Tracktion descarta a latência do grafo no começo; quando ela
// não é múltiplo do bloco (512), o primeiro bloco era gravado sem o desconto (cmake/TracktionPatches.cmake): o que
// tocava no começo saía atrasado pela latência inteira (o kick no zero com um synth de 38 amostras) e a emenda com o
// segundo bloco pulava L amostras. Aqui: cada trilha na nota exata na mixagem, nos stems e no congelar, com latência
// num canal, no master, num grupo, menor e maior que um bloco; um seno contínuo sem emenda; e, sem latência, o hash
// do arquivo (para comparar com o de antes da correção). A reprodução ao vivo não passa por esse código.

#include "SelfTestKit.h"
#include "../../dsp/FxCatalog.h"
#include "../../engine/Projector.h"
#include "../../engine/SynthState.h"
#include "../../synth/Synth.h"

#include <cmath>
#include <vector>

namespace whynot::selftest
{

namespace
{
    constexpr double rate = 48000.0;

    // o primeiro ponto acima de 10% do pico do trecho [from, to)
    int onset (const juce::AudioBuffer<float>& x, int from, int to)
    {
        to = juce::jmin (to, x.getNumSamples());
        from = juce::jmax (0, from);
        float peak = 0.0f;

        for (int c = 0; c < x.getNumChannels(); ++c)
            for (int i = from; i < to; ++i)
                peak = juce::jmax (peak, std::abs (x.getSample (c, i)));

        for (int i = from; i < to; ++i)
            for (int c = 0; c < x.getNumChannels(); ++c)
                if (peak > 0.0f && std::abs (x.getSample (c, i)) >= 0.1f * peak)
                    return i;

        return -1;
    }

    // a latência que o efeito diz ter, a 48 kHz
    int effectLatency (const char* type)
    {
        auto proc = dsp::createProcessor (type);

        if (proc == nullptr)
            return -1;

        proc->prepare (rate, 512);
        return proc->latencySamples();
    }

    bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& b)
    {
        f.getParentDirectory().createDirectory();
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (f.createOutputStream().release());

        if (stream == nullptr)
            return false;

        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                .withSampleRate (rate)
                                                .withNumChannels (b.getNumChannels())
                                                .withBitsPerSample (32)
                                                .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        return w != nullptr && w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    // FNV-1a de 64 bits sobre os bytes de um bloco
    std::uint64_t fnv (const void* data, size_t size, std::uint64_t h = 1469598103934665603ull)
    {
        for (size_t i = 0; i < size; ++i)
            h = (h ^ static_cast<const std::uint8_t*> (data)[i]) * 1099511628211ull;

        return h;
    }

    // o hash do arquivo inteiro e o só das amostras (o cabeçalho pode trazer data ou outro dado que muda)
    juce::String hashes (const juce::File& f)
    {
        juce::MemoryBlock data;
        const auto audio = readWav (f);

        if (! f.loadFileAsData (data) || ! audio.valid)
            return "?";

        std::uint64_t h = 1469598103934665603ull;

        for (int c = 0; c < audio.buffer.getNumChannels(); ++c)
            h = fnv (audio.buffer.getReadPointer (c), sizeof (float) * (size_t) audio.buffer.getNumSamples(), h);

        return "arquivo " + juce::String::toHexString ((juce::int64) fnv (data.getData(), data.getSize())) + ", amostras "
               + juce::String::toHexString ((juce::int64) h);
    }
}

void runLatencyAlignSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    rep.section ("Latência no começo da exportação: cada trilha na nota exata (25/12)"_t);

    auto exportTo = [&] (const juce::String& name)
    {
        const auto file = ctx.work.getChildFile (name);
        app.run ("project.exportWav", args ({ { "path", file.getFullPathName() }, { "what", "pattern" } }));
        return file;
    };

    auto rawOnset = [&] (const juce::String& channel)
    {
        if (const auto* c = app.getModel().get().findChannel (channel))
        {
            const auto raw = readWav (app.getModel().resolveSample (c->samplePath));

            if (raw.valid && std::abs (raw.sampleRate - rate) < 1.0)
                return onset (raw.buffer, 0, 24000);
        }

        return -1;
    };

    auto mixerOf = [&] (const juce::String& channel)
    {
        const auto* c = app.getModel().get().findChannel (channel);
        return c != nullptr ? c->output : juce::String();
    };

    auto addInsert = [&] (const juce::String& track, const char* type)
    {
        return app.run ("mixer.addInsert", args ({ { "track", track }, { "type", type } })).ok;
    };

    struct Mode { const char* name; bool kickAtStep4; bool stems; };
    const Mode modes[] = {
        { "kick + synth (latência do synth no canal)", false, true },
        { "kick + clap sem latência", false, false },
        { "kick + clap, denoise no canal do clap (múltiplo do bloco)", false, false },
        { "kick + clap, limiter no master", false, false },
        { "kick + clap, denoise num grupo (múltiplo do bloco)", false, false },
        { "kick no passo 4 + clap, limiter no master", true, false },
        { "kick + clap, denoise no master (múltiplo do bloco)", false, false },
        { "kick + clap, limiter no canal do clap", false, true },
        { "kick + clap, limiter e denoise no master (maior que um bloco)", false, false },
        { "kick + clap, limiter e denoise no canal do clap (maior que um bloco)", false, true },
    };

    for (int mode = 0; mode < (int) std::size (modes); ++mode)
    {
        app.run ("project.new");
        const auto kick = channelId (app.getModel().get(), "Kick"), clap = channelId (app.getModel().get(), "Clap"),
                   hat = channelId (app.getModel().get(), "Hat");
        setGrid (app, hat, "................");
        setGrid (app, clap, "................");

        int pos = 0, expected = -1;   // onde a outra trilha deve começar: a nota mais o começo do som dela
        juce::String latency;
        bool ready = true;

        if (mode == 0)
        {
            const auto sy = app.run ("channel.addSynth", args ({ { "name", "Alinhar" } })).value["channel"].toString();
            const int noteTick = ticksPerBar4 / 2;
            app.run ("pianoroll.addNotes", args ({ { "channel", sy }, { "notes", juce::Array<juce::var> {
                args ({ { "t", noteTick }, { "len", ticksPerBeat }, { "key", 60 } }) } } }));
            pos = (int) std::llround (ticksToSeconds (noteTick, app.getModel().get().bpm) * rate);

            // o mesmo synth tocado direto: a saída já vem atrasada pela latência dele
            if (const auto* ch = app.getModel().get().findChannel (sy))
            {
                synth::Synth direct;
                direct.setAll (synthstate::valuesFor (*ch, app.getModel().get().bpm));
                direct.prepare (rate, 512);
                juce::AudioBuffer<float> out (2, 24000);
                const synth::Event on { 0, synth::Event::Type::noteOn, 60, 100.0f / 127.0f };

                for (int at = 0; at < out.getNumSamples(); at += 512)
                    direct.process (out.getWritePointer (0, at), out.getWritePointer (1, at), juce::jmin (512, out.getNumSamples() - at),
                                    at == 0 ? &on : nullptr, at == 0 ? 1 : 0);

                const int lat = direct.latencySamples();
                expected = onset (out, 0, out.getNumSamples()) - lat;
                latency = "synth " + juce::String (lat);
            }
        }
        else
        {
            setGrid (app, clap, "........x.......");
            pos = (int) std::llround (ticksToSeconds (8 * ticksPerStep, app.getModel().get().bpm) * rate);
            expected = rawOnset (clap);
            const auto clapMixer = mixerOf (clap);

            switch (mode)
            {
                case 1: latency = "nenhuma"; break;
                case 2: ready = addInsert (clapMixer, "denoise"); latency = "denoise " + juce::String (effectLatency ("denoise")); break;
                case 3:
                case 5: ready = addInsert ("mx_master", "limiter"); latency = "limiter " + juce::String (effectLatency ("limiter")); break;
                case 4:
                {
                    const auto group = app.run ("mixer.group", args ({ { "tracks", juce::Array<juce::var> { clapMixer } } })).value["track"].toString();
                    ready = addInsert (group, "denoise");
                    latency = "denoise " + juce::String (effectLatency ("denoise"));
                    break;
                }
                case 6: ready = addInsert ("mx_master", "denoise"); latency = "denoise " + juce::String (effectLatency ("denoise")); break;
                case 7: ready = addInsert (clapMixer, "limiter"); latency = "limiter " + juce::String (effectLatency ("limiter")); break;
                case 8:
                case 9:
                {
                    const auto where = mode == 8 ? juce::String ("mx_master") : clapMixer;
                    ready = addInsert (where, "limiter") && addInsert (where, "denoise");
                    latency = "limiter e denoise " + juce::String (effectLatency ("limiter") + effectLatency ("denoise"));
                    break;
                }
                default: break;
            }
        }

        // o kick sozinho sai da diferença entre o render com ele e o render sem ele (o mesmo grafo)
        const int kickPos = modes[mode].kickAtStep4 ? (int) std::llround (ticksToSeconds (4 * ticksPerStep, app.getModel().get().bpm) * rate) : 0;
        const int kickRaw = rawOnset (kick);
        setGrid (app, kick, modes[mode].kickAtStep4 ? "....x..........." : "x...............");
        const auto withKickFile = exportTo ("latencia-" + juce::String (mode) + "-com-kick.wav");
        const auto withKick = readWav (withKickFile);

        // os stems da mesma mixagem, com o kick: cada um na nota exata também
        juce::String stemsText;
        bool stemsOk = true;

        if (modes[mode].stems)
        {
            const auto folder = ctx.work.getChildFile ("latencia-" + juce::String (mode) + "-stems");
            folder.deleteRecursively();
            const auto stems = app.run ("project.exportStems", args ({ { "folder", folder.getFullPathName() }, { "what", "pattern" } }));
            int found = 0;

            if (auto* list = stems.value["files"].getArray())
                for (auto& f : *list)
                {
                    const auto stem = readWav (juce::File (f["path"].toString()));

                    if (! stem.valid)
                        continue;

                    const int k = onset (stem.buffer, 0, 24000), o = onset (stem.buffer, pos - 4800, pos + 24000);

                    // o stem que soa no começo é o do kick; o que soa na nota é o da outra trilha
                    if (k >= 0)
                    {
                        stemsOk = stemsOk && k - kickRaw == 0;
                        stemsText << " kick " << juce::String (k - kickRaw);
                        ++found;
                    }
                    else if (o >= 0)
                    {
                        stemsOk = stemsOk && o - pos - expected == 0;
                        stemsText << " outra " << juce::String (o - pos - expected);
                        ++found;
                    }
                }

            stemsOk = stemsOk && found >= 2;
            stemsText = "; stems:" + stemsText;
        }

        setGrid (app, kick, "................");
        const auto noKick = readWav (exportTo ("latencia-" + juce::String (mode) + "-sem-kick.wav"));
        int kickAt = -9999, otherAt = -9999;

        if (withKick.valid && noKick.valid && withKick.buffer.getNumSamples() == noKick.buffer.getNumSamples())
        {
            juce::AudioBuffer<float> kickOnly;
            kickOnly.makeCopyOf (withKick.buffer);

            for (int c = 0; c < kickOnly.getNumChannels(); ++c)
                kickOnly.addFrom (c, 0, noKick.buffer, c, 0, kickOnly.getNumSamples(), -1.0f);

            const int k = onset (kickOnly, kickPos, kickPos + 24000), o = onset (noKick.buffer, pos - 4800, pos + 24000);

            if (k >= 0 && kickRaw >= 0)
                kickAt = k - kickPos - kickRaw;

            if (o >= 0 && expected >= 0)
                otherAt = o - pos - expected;
        }

        rep.check (ready && kickAt == 0 && otherAt == 0 && stemsOk,
                   "mixagem, "_t + juce::String::fromUTF8 (modes[mode].name) + " (latência: "_t + latency + "): o kick "
                       + juce::String (kickAt) + " e a outra trilha " + juce::String (otherAt) + " amostras depois da nota (meta 0)"
                       + stemsText);

        // sem latência, o arquivo de hoje e o de antes da correção têm de ser o mesmo, byte a byte
        if (mode == 1)
        {
            setGrid (app, kick, "x...............");
            const auto again = exportTo ("latencia-1-de-novo.wav");
            rep.lines.add ("  medida, sem meta: sem latência, o exportado: "_t + hashes (withKickFile) + "; exportado de novo: "
                           + hashes (again) + " (compare com o run sem a correção)");
            setGrid (app, kick, "................");
        }
    }

    // Congelar: a trilha do kick com latência vira um WAV; o kick no zero tem de estar no zero do arquivo
    {
        app.run ("project.new");
        const auto kick = channelId (app.getModel().get(), "Kick");
        setGrid (app, channelId (app.getModel().get(), "Hat"), "................");
        setGrid (app, channelId (app.getModel().get(), "Clap"), "................");
        setGrid (app, kick, "x...............");
        const int kickRaw = rawOnset (kick);
        const auto mx = mixerOf (kick);
        juce::String text;
        bool ok = kickRaw >= 0;

        for (const char* type : { "limiter", "denoise" })   // 153, depois 153 + 1024 (maior que um bloco)
        {
            addInsert (mx, type);
            app.run ("channel.setFrozen", args ({ { "channel", kick }, { "on", false } }));
            app.run ("channel.setFrozen", args ({ { "channel", kick }, { "on", true } }));
            // o arquivo congelado é do formato próprio do Tracktion (.freeze), não WAV
            const auto file = app.getProjector().freezeFileFor (mx);
            int at = -1;
            juce::String why = file == juce::File() ? "não congelou"_t : (file.existsAsFile() ? juce::String() : juce::String ("sem arquivo"));
            int expectedAt = kickRaw;   // o começo do kick na taxa do arquivo (o congelar grava na taxa do dispositivo)

            if (std::unique_ptr<juce::AudioFormatReader> reader (app.getEngine().getAudioFileFormatManager().getFrozenFileFormat()
                                                                     ->createReaderFor (file.createInputStream().release(), true));
                reader != nullptr && reader->sampleRate > 0)
            {
                expectedAt = (int) std::lround (kickRaw * reader->sampleRate / rate);
                juce::AudioBuffer<float> frozen ((int) reader->numChannels, (int) juce::jmin<juce::int64> (24000, reader->lengthInSamples));
                reader->read (&frozen, 0, frozen.getNumSamples(), 0, true, true);
                at = onset (frozen, 0, frozen.getNumSamples());
                why = juce::String (reader->sampleRate) + " Hz, " + juce::String (reader->lengthInSamples) + " amostras, pico "
                      + juce::String (frozen.getMagnitude (0, frozen.getNumSamples()), 4);
            }
            else if (why.isEmpty())
                why = "não li ("_t + juce::String (file.getSize()) + " bytes)";
            ok = ok && at >= 0 && std::abs (at - expectedAt) <= 1;   // ±1 da conversão de taxa
            text << (text.isEmpty() ? "" : ", ") << "com " << type << " " << (at >= 0 ? juce::String (at - expectedAt) : "?") << " [" << why << "]";
        }

        app.run ("channel.setFrozen", args ({ { "channel", kick }, { "on", false } }));
        rep.check (ok, "congelar o kick com latência na trilha: ele fica no zero do arquivo ("_t + text + " amostras; meta 0, ±1 da conversão de taxa)"_t);
    }

    // A emenda do primeiro com o segundo bloco: um seno contínuo desde o zero, com um synth parado no projeto (a
    // latência dele, 38, entra no grafo). A segunda diferença de um seno de 100 Hz não passa de A·(2π·100/48000)²;
    // um pulo de L amostras na emenda dá um degrau milhares de vezes maior.
    {
        app.run ("project.new");
        const auto kick = channelId (app.getModel().get(), "Kick");
        setGrid (app, channelId (app.getModel().get(), "Hat"), "................");
        setGrid (app, channelId (app.getModel().get(), "Clap"), "................");
        app.run ("channel.addSynth", args ({ { "name", "Parado" } }));

        constexpr float amp = 0.25f;
        constexpr double hz = 100.0;
        juce::AudioBuffer<float> sine (1, (int) rate * 2);

        for (int i = 0; i < sine.getNumSamples(); ++i)
            sine.setSample (0, i, amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));

        const auto sineFile = ctx.work.getChildFile ("latencia-seno.wav");
        const bool wrote = writeWav (sineFile, sine)
                           && app.run ("channel.setSample", args ({ { "channel", kick }, { "path", sineFile.getFullPathName() },
                                                                      { "detectRoot", false } })).ok;
        setGrid (app, kick, "x...............");
        const auto out = readWav (exportTo ("latencia-seno-exportado.wav"));
        const double bound = amp * std::pow (juce::MathConstants<double>::twoPi * hz / rate, 2.0);
        double worst = 0.0;
        int worstAt = -1;

        if (out.valid)
            for (int i = 256; i < juce::jmin (4096, out.buffer.getNumSamples() - 1); ++i)
            {
                const double d2 = std::abs ((double) out.buffer.getSample (0, i + 1) - 2.0 * out.buffer.getSample (0, i)
                                            + out.buffer.getSample (0, i - 1));

                if (d2 > worst)
                {
                    worst = d2;
                    worstAt = i;
                }
            }

        rep.check (wrote && out.valid && worst <= 4.0 * bound,
                   "seno contínuo desde o zero com a latência do synth no grafo: sem emenda entre o 1º e o 2º bloco (maior degrau "_t
                       + juce::String (worst, 7) + " na amostra " + juce::String (worstAt) + "; o seno chega a "
                       + juce::String (bound, 7) + ", meta até 4 vezes)");
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
