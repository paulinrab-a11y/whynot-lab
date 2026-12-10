// Autoteste do gravador de entrada sempre ligado (07/12; docs/fl-x-whynot-2026-12.md item 3, o "audio logger"):
// - desligado, record.captureAudio recusa; ligado sem som, também;
// - a entrada empurrada pelo mesmo caminho da placa (InputRecorder::pushInput) vira, no captureAudio, um WAV com
//   exatamente os últimos segundos (amostra por amostra), num canal de áudio novo, num bloco do tamanho certo;
// - passando da capacidade, a memória dá a volta e entrega só o que ainda está nela (capacidade menos 1 s de folga);
// - Ctrl+Z tira o canal e o bloco; desligar volta a recusar;
// - as duas ações na paleta de comandos (busca "gravador") e a captura dela.

#include "SelfTestKit.h"
#include "../../record/RecordEngine.h"
#include "../../ui/CommandPalette.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    // um sinal que se conhece em qualquer ponto: a amostra i vale isto (exato em 24 bits)
    float signalAt (int64_t i) noexcept   { return (float) ((i % 1000) - 500) / 1024.0f; }

    struct Feeder
    {
        RecordEngine& rec;
        int64_t pushed = 0;

        void push (double seconds, double rate)
        {
            const int total = (int) std::llround (seconds * rate);
            juce::AudioBuffer<float> block (1, 480);

            for (int done = 0; done < total;)
            {
                const int n = juce::jmin (480, total - done);

                for (int i = 0; i < n; ++i)
                    block.setSample (0, i, signalAt (pushed + i));

                const float* ptr[1] { block.getReadPointer (0) };
                rec.input().pushInput (ptr, 1, n, pushed);
                pushed += n;
                done += n;
            }
        }
    };

    /** O WAV tem as últimas `frames` amostras empurradas? Devolve quantas diferem (-1: não abriu). */
    int mismatches (const juce::File& file, int64_t pushed, int& frames)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        frames = reader != nullptr ? (int) reader->lengthInSamples : -1;

        if (reader == nullptr)
            return -1;

        juce::AudioBuffer<float> audio ((int) reader->numChannels, frames);
        reader->read (&audio, 0, frames, 0, true, true);
        int bad = 0;

        for (int i = 0; i < frames; ++i)
            bad += std::abs (audio.getSample (0, i) - signalAt (pushed - frames + i)) > 1.0e-5f ? 1 : 0;

        return bad;
    }
}

void runAudioLoggerSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Gravador de entrada sempre ligado (pesquisa FL x WHYNOT, 07/12)"_t);

    auto* rec = app.recorder();
    rep.check (rec != nullptr, "o app tem gravador"_t);

    if (rec == nullptr)
        return;

    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    app.run ("record.setLogger", args ({ { "on", false } }));
    rep.check (! app.run ("record.captureAudio").ok, "desligado: não há o que salvar"_t);

    auto state = app.run ("record.setLogger", args ({ { "on", true }, { "seconds", 10 } }));
    const double rate = rec->input().logger().sampleRate();
    rep.check (state.ok && (bool) state.value["on"] && std::abs ((double) state.value["seconds"] - 10.0) < 0.01,
               "ligado, com 10 s de memória ("_t + juce::String ((double) state.value["seconds"], 2) + " s a "
                   + juce::String (rate, 0) + " Hz)");
    rep.check (! app.run ("record.captureAudio").ok, "ligado mas sem som ainda: recusa sem criar nada"_t);

    // 3 s de entrada; salvar os últimos 2
    Feeder feed { *rec };
    feed.push (3.0, rate);
    const auto channelsBefore = model.get().channels.size();
    auto res = app.run ("record.captureAudio", args ({ { "seconds", 2.0 }, { "at", 960 * 4 } }));
    const auto* ch = res.ok ? model.get().findChannel (res.value["channel"].toString()) : nullptr;
    const auto* item = res.ok ? model.get().findItem (res.value["item"].toString()) : nullptr;
    int frames = 0;
    const int bad = ch != nullptr ? mismatches (juce::File (ch->samplePath), feed.pushed, frames) : -1;
    rep.check (res.ok && std::abs ((double) res.value["seconds"] - 2.0) < 1.0e-6 && bad == 0 && frames == (int) std::llround (2.0 * rate),
               "salvou os últimos 2 s, amostra por amostra ("_t + juce::String (frames) + " amostras, " + juce::String (bad) + " diferentes)"
                   + (res.ok ? juce::String() : ": " + res.error));
    rep.check (ch != nullptr && ch->isAudio() && item != nullptr && item->kind == "audio" && item->ref == ch->id
                   && item->start == 960 * 4 && item->length == juce::roundToInt (secondsToTicks (2.0, 120.0))
                   && model.get().channels.size() == channelsBefore + 1,
               "um canal de áudio novo e um bloco de 2 s no compasso 2, numa raia livre"_t);

    // passa da capacidade: a memória dá a volta e entrega o que ainda tem (10 s menos 1 s de folga)
    feed.push (14.0, rate);
    res = app.run ("record.captureAudio", args ({ { "seconds", 60.0 } }));
    ch = res.ok ? model.get().findChannel (res.value["channel"].toString()) : nullptr;
    const int badWrap = ch != nullptr ? mismatches (juce::File (ch->samplePath), feed.pushed, frames) : -1;
    rep.check (res.ok && std::abs ((double) res.value["seconds"] - 9.0) < 1.0e-6 && badWrap == 0,
               "depois de 17 s numa memória de 10: os últimos 9 s, certos depois da volta ("_t
                   + juce::String ((double) res.value["seconds"], 2) + " s, " + juce::String (badWrap) + " diferentes)");

    app.run ("edit.undo");
    rep.check (model.get().channels.size() == channelsBefore + 1, "Ctrl+Z tira o canal e o bloco do último salvo"_t);

    app.run ("record.setLogger", args ({ { "on", false } }));
    feed.push (1.0, rate);
    rep.check (! app.run ("record.captureAudio").ok && ! (bool) app.run ("record.setLogger").value["on"],
               "desligado de novo: recusa e não guarda mais"_t);

    // a tela: as duas ações na paleta (Ctrl+Shift+P), achadas por "gravador"
    {
        theme::LookAndFeel laf;
        juce::Component stage;   // fora da área de trabalho: não rouba o foco de ninguém
        stage.setLookAndFeel (&laf);
        stage.setSize (1280, 420);
        CommandPalette palette (app);
        stage.addChildComponent (palette);
        palette.open();
        palette.setQuery ("gravador");
        juce::StringArray found;

        for (int i = 0; i < palette.numResults(); ++i)
            found.add (palette.resultId (i));

        rep.check (found.contains ("record.logger") && found.contains ("record.captureAudio") && ! found.contains ("record.setLogger"),
                   "na paleta, \"gravador\" acha as duas ações, sem o comando de estado ("_t + found.joinIntoString (", ") + ")");

        const auto png = ctx.work.getChildFile ("gravador-sempre-ligado.png");
        const auto image = juce::SoftwareImageType().convert (stage.createComponentSnapshot (stage.getLocalBounds(), true, 1.0f));
        png.deleteFile();
        bool saved = false;

        if (juce::FileOutputStream out (png); out.openedOk())
            saved = juce::PNGImageFormat().writeImageToStream (image, out);

        rep.check (saved, "captura da paleta com as ações do gravador (gravador-sempre-ligado.png)"_t);
        stage.removeChildComponent (&palette);
        stage.setLookAndFeel (nullptr);
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
