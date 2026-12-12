// Autoteste do declip por clipe (12/12; docs/fl-x-whynot-2026-12.md, seção 3):
// - um seno de 200 Hz estourado em 0,7 (WAV 16 bits, como a voz gravada no talo) tem os picos redesenhados: o erro
//   para o seno inteiro cai pelo menos 10 dB, e o pico volta a passar do teto;
// - um seno limpo (200 Hz e um 808 a 40 Hz no talo) não é mexido, amostra por amostra;
// - audio.declip num bloco: grava o WAV "_sem-clip" ao lado, o bloco passa a tocá-lo, o original fica igual; Ctrl+Z
//   volta ao original; um bloco sem estouro dá erro e não muda nada.

#include "SelfTestKit.h"
#include "../../dsp/Declip.h"

namespace whynot::selftest
{

namespace
{
    constexpr double rate = 48000.0;

    juce::AudioBuffer<float> sine (double hz, double amp, double seconds, float clipAt)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, juce::jlimit (-clipAt, clipAt, (float) (amp * std::sin (juce::MathConstants<double>::twoPi * hz * i / rate))));

        return b;
    }

    bool write16 (const juce::File& f, const juce::AudioBuffer<float>& b)
    {
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (f.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto writer = stream != nullptr ? wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate)
                                                                          .withNumChannels (1).withBitsPerSample (16))
                                        : nullptr;
        return writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    double errorDb (const juce::AudioBuffer<float>& x, const juce::AudioBuffer<float>& ref, double refGain = 1.0)
    {
        double e = 0.0;

        for (int i = 0; i < x.getNumSamples(); ++i)
            e += juce::square ((double) x.getSample (0, i) - refGain * ref.getSample (0, i));

        return 10.0 * std::log10 (e / x.getNumSamples() + 1.0e-20);
    }
}

void runDeclipSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    rep.section ("Declip: tirar o estouro do bloco (12/12)"_t);

    // o DSP: o estouro passa por um WAV de 16 bits (o teto fica num valor inteiro só)
    const auto folder = ctx.work.getChildFile ("declip");
    folder.createDirectory();
    const auto full = sine (200.0, 1.0, 1.0, 2.0f);
    const auto clippedFile = folder.getChildFile ("voz-estourada.wav");
    write16 (clippedFile, sine (200.0, 1.0, 1.0, 0.7f));
    const auto clipped = readWav (clippedFile);
    auto fixed = clipped.buffer;
    const auto st = dsp::declip::repair (fixed.getWritePointer (0), fixed.getNumSamples());
    const double before = errorDb (clipped.buffer, full), after = errorDb (fixed, full);
    rep.check (clipped.valid && st.runs >= 390 && after < before - 10.0 && fixed.getMagnitude (0, 0, fixed.getNumSamples()) > 0.9f,
               "seno de 200 Hz estourado em 0,7: "_t + juce::String (st.runs) + " picos redesenhados; o erro para o seno inteiro vai de "
                   + juce::String (before, 1) + " para " + juce::String (after, 1) + " dB; o pico volta a "
                   + juce::String (fixed.getMagnitude (0, 0, fixed.getNumSamples()), 2));

    auto clean = sine (200.0, 0.99, 0.5, 2.0f), sub = sine (40.0, 0.99, 0.5, 2.0f);
    const auto cleanCopy = clean, subCopy = sub;
    const auto a = dsp::declip::repair (clean.getWritePointer (0), clean.getNumSamples());
    const auto b = dsp::declip::repair (sub.getWritePointer (0), sub.getNumSamples());
    bool same = true;

    for (int i = 0; i < clean.getNumSamples(); ++i)
        same = same && clean.getSample (0, i) == cleanCopy.getSample (0, i) && sub.getSample (0, i) == subCopy.getSample (0, i);

    rep.check (a.runs == 0 && b.runs == 0 && same, "seno limpo de 200 Hz e 808 de 40 Hz no talo: nada é mexido, amostra por amostra"_t);

    // o comando num bloco da playlist
    app.run ("project.new");
    app.run ("transport.setSongMode", args ({ { "on", true } }));
    const auto item = app.run ("playlist.addItem", args ({ { "kind", "audio" }, { "path", clippedFile.getFullPathName() }, { "track", 1 }, { "start", 0 } }))
                          .value["item"].toString();
    const auto originalBytes = clippedFile.getSize();
    const auto done = app.run ("audio.declip", args ({ { "item", item } }));
    const auto* it = model.get().findItem (item);   // usado só até o próximo comando
    const auto played = it != nullptr ? readWav (juce::File (it->file)) : Audio();
    // o arquivo desceu gainDb para o pico novo caber no antigo: a referência desce junto
    const double playedError = played.valid ? errorDb (played.buffer, full, juce::Decibels::decibelsToGain ((double) done.value["gainDb"])) : 0.0;
    rep.check (done.ok && (int) done.value["runs"] >= 390 && it != nullptr && it->file.endsWith ("voz-estourada_sem-clip.wav")
                   && played.valid && playedError < errorDb (clipped.buffer, full, juce::Decibels::decibelsToGain ((double) done.value["gainDb"])) - 6.0 && clippedFile.getSize() == originalBytes,
               "audio.declip: "_t + juce::String ((int) done.value["runs"]) + " picos, o bloco toca o WAV _sem-clip ao lado (erro "
                   + juce::String (playedError, 1) + " dB, com " + juce::String ((double) done.value["gainDb"], 1)
                   + " dB de volume para o pico caber); o original fica igual");

    app.run ("edit.undo");
    const auto* back = model.get().findItem (item);
    const bool backToOriginal = back != nullptr && back->file.isEmpty();   // lido já: o addItem abaixo pode mover a lista
    const auto cleanFile = folder.getChildFile ("voz-limpa.wav");
    write16 (cleanFile, sine (200.0, 0.5, 0.5, 2.0f));
    const auto cleanItem = app.run ("playlist.addItem", args ({ { "kind", "audio" }, { "path", cleanFile.getFullPathName() }, { "track", 2 }, { "start", 0 } }))
                               .value["item"].toString();
    const auto none = app.run ("audio.declip", args ({ { "item", cleanItem } }));
    const auto* untouched = model.get().findItem (cleanItem);
    rep.check (backToOriginal && ! none.ok && untouched != nullptr && untouched->file.isEmpty()
                   && ! cleanFile.getSiblingFile ("voz-limpa_sem-clip.wav").existsAsFile(),
               "Ctrl+Z volta ao original; num bloco sem estouro, erro e nada muda ("_t + none.error + ")");
}

} // namespace whynot::selftest
