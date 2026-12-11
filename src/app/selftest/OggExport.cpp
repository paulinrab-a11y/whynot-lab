// Autoteste do export em OGG Vorbis (10/12; docs/fl-x-whynot-2026-12.md, "FLAC/OGG no export"):
// - project.exportOgg sai perto do WAV (com perda: a diferença fica bem abaixo do som) e bem menor que ele;
// - qualidade maior dá arquivo maior; 44,1 kHz sai como pedido; qualidade e taxa fora da faixa são recusadas;
// - em segundo plano sai igual ao direto e não deixa o ".parcial.ogg" para trás;
// - a janela de exportar com a aba OGG (captura).

#include "SelfTestKit.h"
#include "../../ui/ExportDialogs.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

void runOggExportSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    const auto& work = ctx.work;

    rep.section ("Exportar em OGG Vorbis (pesquisa FL x WHYNOT, 10/12)"_t);
    app.run ("project.new");

    const auto file = work.getChildFile ("ogg_fonte.wav");
    {
        constexpr double rate = 48000.0;
        juce::AudioBuffer<float> buf (1, (int) (2.0 * rate));

        for (int i = 0; i < buf.getNumSamples(); ++i)
            buf.setSample (0, i, (float) (0.4 * std::sin (juce::MathConstants<double>::twoPi * 110.0 * i / rate)
                                          + 0.1 * std::sin (juce::MathConstants<double>::twoPi * 3520.0 * i / rate)));

        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        rep.check (writer != nullptr && writer->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples()), "WAV de teste"_t);
    }

    const auto added = app.run ("channel.addSampler", args ({ { "path", file.getFullPathName() }, { "name", "Fonte" }, { "rootKey", 60 }, { "detectRoot", false } }));
    const auto id = added.value["channel"].toString();
    app.run ("pianoroll.addNotes", args ({ { "channel", id }, { "notes", juce::Array<juce::var> { noteVar (0, 4, 60, false) } }, { "unit", "beats" } }));

    const auto folder = work.getChildFile ("ogg");
    folder.createDirectory();
    const auto wavFile = folder.getChildFile ("beat.wav"), oggFile = folder.getChildFile ("beat.ogg");
    wavFile.deleteFile();
    oggFile.deleteFile();

    const auto exportOgg = [&] (const juce::File& f, juce::var extra)
    {
        auto a = args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } });

        if (auto* o = extra.getDynamicObject())
            for (const auto& prop : o->getProperties())
                a.getDynamicObject()->setProperty (prop.name, prop.value);

        return app.run ("project.exportOgg", a);
    };

    // 1) perto do WAV e bem menor que ele
    app.run ("project.exportWav", args ({ { "path", wavFile.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
    const auto oggRun = exportOgg (oggFile, juce::var());
    const auto wav = readWav (wavFile), ogg = readWav (oggFile);
    rep.check (oggRun.ok && ogg.valid && oggRun.value["path"].toString() == oggFile.getFullPathName(),
               "project.exportOgg grava o .ogg"_t + (oggRun.ok ? juce::String() : ": " + oggRun.error));

    double errorDb = 0.0;

    if (wav.valid && ogg.valid)
    {
        const int n = juce::jmin (wav.buffer.getNumSamples(), ogg.buffer.getNumSamples());
        double signal = 0.0, error = 0.0;

        for (int ch = 0; ch < juce::jmin (wav.buffer.getNumChannels(), ogg.buffer.getNumChannels()); ++ch)
            for (int i = 0; i < n; ++i)
            {
                const double s = wav.buffer.getSample (ch, i), d = s - ogg.buffer.getSample (ch, i);
                signal += s * s;
                error += d * d;
            }

        errorDb = 10.0 * std::log10 ((error + 1.0e-20) / (signal + 1.0e-20));
    }

    rep.check (wav.valid && ogg.valid && std::abs (wav.buffer.getNumSamples() - ogg.buffer.getNumSamples()) < 2048 && errorDb < -25.0,
               "com perda, mas perto do WAV: a diferença fica "_t + juce::String (errorDb, 1) + " dB abaixo do som");
    rep.check (oggFile.getSize() > 0 && oggFile.getSize() * 4 < wavFile.getSize(),
               "e o arquivo é bem menor ("_t + juce::String (oggFile.getSize() / 1024) + " KB contra " + juce::String (wavFile.getSize() / 1024) + " KB)");
    rep.check (! folder.getChildFile ("beat.parcial.ogg").exists(), "não sobra o .parcial.ogg"_t);

    // 2) qualidade e taxa
    {
        const auto low = folder.getChildFile ("q4.ogg"), high = folder.getChildFile ("q9.ogg");
        exportOgg (low, args ({ { "quality", 4 }, { "sampleRate", 44100 } }));
        exportOgg (high, args ({ { "quality", 9 } }));
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (low));
        rep.check (r != nullptr && r->sampleRate == 44100.0, "44,1 kHz sai como pedido"_t);
        rep.check (low.getSize() > 0 && high.getSize() > low.getSize(),
                   "qualidade 9 dá arquivo maior que a 4 ("_t + juce::String (high.getSize() / 1024) + " KB contra " + juce::String (low.getSize() / 1024) + " KB)");
    }

    const auto bad = folder.getChildFile ("ruim.ogg");
    rep.check (! exportOgg (bad, args ({ { "quality", 11 } })).ok && ! exportOgg (bad, args ({ { "quality", 3.5 } })).ok
                   && ! exportOgg (bad, args ({ { "sampleRate", 12345 } })).ok && ! bad.exists(),
               "qualidade 11 ou 3,5 e taxa estranha são recusadas, sem arquivo"_t);

    // 3) em segundo plano: igual ao direto (o mesmo render e o mesmo codificador)
    {
        const auto bg = folder.getChildFile ("fundo.ogg");
        bg.deleteFile();
        const auto started = exportOgg (bg, args ({ { "background", true } }));
        const auto start = juce::Time::getMillisecondCounterHiRes();
        juce::var st;

        do
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            st = app.run ("export.status").value;
        }
        while (! (bool) st["finished"] && juce::Time::getMillisecondCounterHiRes() - start < 60000.0);

        rep.check (started.ok && (bool) st["ok"] && maxDiff (ogg, readWav (bg)) == 0.0f && ! folder.getChildFile ("fundo.parcial.ogg").exists(),
                   "em segundo plano sai igual, sem sobra"_t + ((bool) st["ok"] ? juce::String() : ": " + st["message"].toString()));
    }

    // 4) a janela de exportar na aba OGG
    {
        theme::LookAndFeel laf;
        juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
        host.setLookAndFeel (&laf);
        ExportDialog dialog (app, ExportDialog::Format::ogg);
        host.setSize (dialog.getWidth(), dialog.getHeight());
        host.addAndMakeVisible (dialog);
        const auto png = work.getChildFile ("exportar-ogg.png");
        const auto image = dialog.createComponentSnapshot (dialog.getLocalBounds(), true, 1.0f);
        png.deleteFile();
        bool written = false;

        if (juce::FileOutputStream out (png); out.openedOk())
            written = juce::PNGImageFormat().writeImageToStream (image, out);

        rep.check (written && dialog.getHeight() > 250, "a aba OGG do Exportar, com a qualidade e a taxa ("_t + png.getFileName() + ")");
        host.removeChildComponent (&dialog);
        host.setLookAndFeel (nullptr);
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
