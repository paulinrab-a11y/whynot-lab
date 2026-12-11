// Autoteste do export em FLAC (10/12; docs/fl-x-whynot-2026-12.md, "FLAC/OGG no export"):
// - project.exportFlac sai sem perdas: decodificado, é igual, amostra por amostra, ao WAV de 24 bits;
// - o arquivo é menor que o WAV; 16 bits e 44,1 kHz saem como pedido; 32 float e taxa estranha são recusados;
// - em segundo plano sai igual e não deixa o ".parcial.flac" para trás;
// - a janela de exportar com a aba FLAC (captura).

#include "SelfTestKit.h"
#include "../../ui/ExportDialogs.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

void runFlacExportSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    const auto& work = ctx.work;

    rep.section ("Exportar em FLAC (pesquisa FL x WHYNOT, 10/12)"_t);
    app.run ("project.new");

    // um som com o que um beat tem: grave e agudo, para o FLAC comprimir de verdade
    const auto file = work.getChildFile ("flac_fonte.wav");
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

    const auto folder = work.getChildFile ("flac");
    folder.createDirectory();
    const auto wavFile = folder.getChildFile ("beat.wav"), flacFile = folder.getChildFile ("beat.flac");
    wavFile.deleteFile();
    flacFile.deleteFile();

    const auto exportFlac = [&] (const juce::File& f, juce::var extra)
    {
        auto a = args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } });

        if (auto* o = extra.getDynamicObject())
            for (const auto& prop : o->getProperties())
                a.getDynamicObject()->setProperty (prop.name, prop.value);

        return app.run ("project.exportFlac", a);
    };

    // 1) sem perdas: igual ao WAV de 24 bits (48 kHz, o padrão dos dois)
    app.run ("project.exportWav", args ({ { "path", wavFile.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
    const auto flacRun = exportFlac (flacFile, juce::var());
    const auto wav = readWav (wavFile), flac = readWav (flacFile);
    rep.check (flacRun.ok && flac.valid && flacRun.value["path"].toString() == flacFile.getFullPathName(),
               "project.exportFlac grava o .flac"_t + (flacRun.ok ? juce::String() : ": " + flacRun.error));
    rep.check (wav.valid && flac.valid && wav.buffer.getNumSamples() == flac.buffer.getNumSamples() && maxDiff (wav, flac) == 0.0f,
               "sem perdas: o FLAC é igual ao WAV de 24 bits, amostra por amostra"_t);
    rep.check (flacFile.getSize() > 0 && flacFile.getSize() < wavFile.getSize(),
               "e o arquivo é menor ("_t + juce::String (flacFile.getSize() / 1024) + " KB contra " + juce::String (wavFile.getSize() / 1024) + " KB)");
    rep.check (! folder.getChildFile ("beat.parcial.flac").exists(), "não sobra o .parcial.flac"_t);

    // 2) 16 bits e 44,1 kHz como pedido
    {
        const auto f16 = folder.getChildFile ("beat16.flac");
        exportFlac (f16, args ({ { "bitDepth", 16 }, { "sampleRate", 44100 } }));
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f16));
        rep.check (r != nullptr && r->bitsPerSample == 16 && r->sampleRate == 44100.0, "16 bits e 44,1 kHz saem como pedido"_t);
    }

    // 3) o que o FLAC não guarda é recusado, sem arquivo
    const auto bad = folder.getChildFile ("ruim.flac");
    rep.check (! exportFlac (bad, args ({ { "bitDepth", 32 } })).ok && ! exportFlac (bad, args ({ { "sampleRate", 12345 } })).ok && ! bad.exists(),
               "32 float e taxa estranha são recusados, sem arquivo"_t);

    // 4) em segundo plano: igual ao de antes
    {
        const auto bg = folder.getChildFile ("fundo.flac");
        bg.deleteFile();
        const auto started = exportFlac (bg, args ({ { "background", true } }));
        const auto start = juce::Time::getMillisecondCounterHiRes();
        juce::var st;

        do
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            st = app.run ("export.status").value;
        }
        while (! (bool) st["finished"] && juce::Time::getMillisecondCounterHiRes() - start < 60000.0);

        rep.check (started.ok && (bool) st["ok"] && maxDiff (flac, readWav (bg)) == 0.0f && ! folder.getChildFile ("fundo.parcial.flac").exists(),
                   "em segundo plano sai igual, sem sobra"_t + ((bool) st["ok"] ? juce::String() : ": " + st["message"].toString()));
    }

    // 5) a janela de exportar na aba FLAC
    {
        theme::LookAndFeel laf;
        juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
        host.setLookAndFeel (&laf);
        ExportDialog dialog (app, ExportDialog::Format::flac);
        host.setSize (dialog.getWidth(), dialog.getHeight());
        host.addAndMakeVisible (dialog);
        const auto png = work.getChildFile ("exportar-flac.png");
        const auto image = dialog.createComponentSnapshot (dialog.getLocalBounds(), true, 1.0f);
        png.deleteFile();
        bool written = false;

        if (juce::FileOutputStream out (png); out.openedOk())
            written = juce::PNGImageFormat().writeImageToStream (image, out);

        rep.check (written && dialog.getHeight() > 250, "a aba FLAC do Exportar, com a taxa e os bits ("_t + png.getFileName() + ")");
        host.removeChildComponent (&dialog);
        host.setLookAndFeel (nullptr);
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
