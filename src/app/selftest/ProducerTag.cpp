// Autoteste da tag de produtor do projeto (item 31 da docs/pesquisa.md, 07/12):
// - project.setProducerTag: recusa arquivo que não existe e ligar sem arquivo, escolher o arquivo já liga, desfazer;
// - o MP3 exportado (project.exportMp3, direto e em segundo plano) leva a tag no começo e a cada N compassos, no
//   volume pedido, e sai limpo com ela desligada; ligada e sem o arquivo, a exportação recusa;
// - o .wnl guarda a tag, e um caminho de rede vindo de um .wnl de terceiros é descartado;
// - a aba MP3 do Exportar com a tag, numa captura sem janela (tag-mp3-dialogo.png).

#include "SelfTestKit.h"
#include "../../engine/Mp3Encoder.h"
#include "../../ui/ExportDialogs.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    // a tag de teste: bipe de 1 kHz, 0,5 s, 48 kHz, meia escala
    bool writeBeep (const juce::File& file)
    {
        const double rate = 48000.0;
        juce::AudioBuffer<float> tone (1, (int) (0.5 * rate));

        for (int i = 0; i < tone.getNumSamples(); ++i)
            tone.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / rate));

        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto writer = stream != nullptr ? wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate)
                                                                                                        .withNumChannels (1)
                                                                                                        .withBitsPerSample (24))
                                        : nullptr;
        return writer != nullptr && writer->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples());
    }

    float dbIn (const Audio& a, double t0, double t1)   { return juce::Decibels::gainToDecibels (peakIn (a, t0, t1), -200.0f); }

    juce::var waitExport (AppController& app, double maxSeconds)
    {
        const auto start = juce::Time::getMillisecondCounterHiRes();
        juce::var st;

        do
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            st = app.run ("export.status").value;
        }
        while (! (bool) st["finished"] && juce::Time::getMillisecondCounterHiRes() - start < maxSeconds * 1000.0);

        return st;
    }
}

void runProducerTagSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto folder = ctx.work.getChildFile ("TagProdutor");
    folder.deleteRecursively();
    folder.createDirectory();

    rep.section ("Tag de produtor no MP3 (item 31)"_t);

    if (! mp3EncoderAvailable())
    {
        rep.check (false, "sem o codificador de MP3 neste build: a tag de produtor não testada"_t);
        return;
    }

    const auto tag = folder.getChildFile ("minha tag.wav");
    rep.check (writeBeep (tag), "uma tag de teste: bipe de 1 kHz, 0,5 s"_t);

    // 120 BPM em 4/4: um compasso = 2 s; 8 compassos de silêncio na playlist = 16 s
    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120 } }));
    app.run ("pattern.add");
    app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "length", 8 }, { "unit", "bars" } }));

    rep.check (! app.run ("project.setProducerTag", args ({ { "on", true } })).ok, "ligar a tag sem arquivo é recusado"_t);
    rep.check (! app.run ("project.setProducerTag", args ({ { "path", folder.getChildFile ("nao.wav").getFullPathName() } })).ok,
               "uma tag que não existe é recusada"_t);
    rep.check (! app.run ("project.setProducerTag", args ({ { "path", "\\\\servidor\\tags\\tag.wav" } })).ok,
               "uma tag num caminho de rede é recusada"_t);

    const auto set = app.run ("project.setProducerTag", args ({ { "path", tag.getFullPathName() }, { "everyBars", 2 }, { "gainDb", 0 } }));
    const auto& t = model.get().producerTag;
    rep.check (set.ok && t.on && juce::File (t.path) == tag && t.everyBars == 2 && juce::approximatelyEqual (t.gainDb, 0.0f),
               "escolher o arquivo liga a tag, a cada 2 compassos, 0 dB"_t + (set.ok ? juce::String() : ": " + set.error));

    // o MP3 direto: a tag aos 0, 4, 8 e 12 s (2 compassos a 120 BPM), silêncio entre elas
    const auto mp3 = folder.getChildFile ("com tag.mp3");
    const auto exported = app.run ("project.exportMp3", args ({ { "path", mp3.getFullPathName() }, { "what", "song" } }));
    const auto a = readWav (mp3);
    const float at0 = dbIn (a, 0.05, 0.5), at4 = dbIn (a, 4.05, 4.5), at8 = dbIn (a, 8.05, 8.5), at12 = dbIn (a, 12.05, 12.5);
    const float gap1 = dbIn (a, 0.75, 3.85), gap2 = dbIn (a, 4.75, 7.85);
    rep.check (exported.ok && a.valid && at0 > -12.0f && at4 > -12.0f && at8 > -12.0f && at12 > -12.0f && gap1 < -50.0f && gap2 < -50.0f,
               "a tag no MP3 no começo e a cada 2 compassos: 0 s ("_t + juce::String (at0, 1) + " dBFS), 4 s (" + juce::String (at4, 1)
                   + "), 8 s (" + juce::String (at8, 1) + "), 12 s (" + juce::String (at12, 1) + "); entre elas "_t
                   + juce::String (juce::jmax (gap1, gap2), 1) + " dBFS" + (exported.ok ? juce::String() : ": " + exported.error));

    // a cada 4 compassos e 12 dB mais baixa, em segundo plano (o caminho do diálogo)
    app.run ("project.setProducerTag", args ({ { "everyBars", 4 }, { "gainDb", -12 } }));
    const auto mp3b = folder.getChildFile ("tag baixa.mp3");
    const auto started = app.run ("project.exportMp3", args ({ { "path", mp3b.getFullPathName() }, { "what", "song" }, { "background", true } }));
    const auto st = started.ok ? waitExport (app, 90.0) : juce::var();
    const auto b = readWav (mp3b);
    const float b0 = dbIn (b, 0.05, 0.5), b4 = dbIn (b, 3.9, 7.85), b8 = dbIn (b, 8.05, 8.5);
    rep.check (started.ok && (bool) st["ok"] && b.valid && std::abs ((at0 - b0) - 12.0f) < 1.5f && b4 < -50.0f && b8 > -30.0f,
               "a cada 4 compassos e a -12 dB (segundo plano): 0 s a "_t + juce::String (b0, 1) + " dBFS (" + juce::String (at0 - b0, 1)
                   + " dB abaixo), nada aos 4 s (" + juce::String (b4, 1) + "), de novo aos 8 s (" + juce::String (b8, 1) + ")"
                   + (started.ok ? juce::String() : ": " + started.error));

    // desfazer volta a 2 compassos e 0 dB
    app.run ("edit.undo");
    rep.check (model.get().producerTag.everyBars == 2 && juce::approximatelyEqual (model.get().producerTag.gainDb, 0.0f),
               "desfazer volta a tag de antes"_t);

    // o .wnl guarda a tag
    const auto wnl = folder.getChildFile ("com tag.wnl");
    app.run ("project.save", args ({ { "path", wnl.getFullPathName() } }));
    const auto saved = model.get().producerTag;
    app.run ("project.new");
    app.run ("project.open", args ({ { "path", wnl.getFullPathName() } }));
    rep.check (model.get().producerTag == saved && model.get().producerTag.on,
               "o .wnl guarda a tag (ligada, o arquivo, os compassos e o volume)"_t);

    // um .wnl de terceiros com a tag num caminho de rede: o caminho é descartado
    {
        auto text = wnl.loadFileAsString();
        const auto escaped = tag.getFullPathName().replace ("\\", "\\\\");
        const auto evil = folder.getChildFile ("rede.wnl");
        evil.replaceWithText (text.replace (escaped, "\\\\\\\\servidor\\\\tags\\\\tag.wav"));
        app.run ("project.open", args ({ { "path", evil.getFullPathName() } }));
        rep.check (text.contains (escaped) && model.get().producerTag.path.isEmpty() && ! model.get().producerTag.on,
                   "a tag num caminho de rede vinda de um .wnl é descartada"_t);
        app.run ("project.open", args ({ { "path", wnl.getFullPathName() } }));
    }

    // a aba MP3 do Exportar com a tag ligada, sem janela
    {
        theme::LookAndFeel laf;
        juce::Component host;
        host.setLookAndFeel (&laf);
        ExportDialog dialog (app, ExportDialog::Format::mp3);
        host.setSize (dialog.getWidth(), dialog.getHeight());
        host.addAndMakeVisible (dialog);
        const auto png = folder.getChildFile ("tag-mp3-dialogo.png");
        const auto image = dialog.createComponentSnapshot (dialog.getLocalBounds(), true, 1.0f);
        png.deleteFile();
        bool written = false;

        if (juce::FileOutputStream out (png); out.openedOk())
            written = juce::PNGImageFormat().writeImageToStream (image, out);

        rep.check (written && dialog.getHeight() > 250, "a aba MP3 do Exportar com a tag ("_t + png.getFileName() + ")");
        host.removeChildComponent (&dialog);
        host.setLookAndFeel (nullptr);
    }

    // ligada e sem o arquivo: o MP3 não sai sem a proteção
    const auto moved = folder.getChildFile ("tag movida.wav");
    tag.moveFileTo (moved);
    const auto missing = app.run ("project.exportMp3", args ({ { "path", folder.getChildFile ("sem arquivo.mp3").getFullPathName() }, { "what", "song" } }));
    rep.check (! missing.ok && missing.error.contains ("tag"), "tag ligada sem o arquivo: o MP3 é recusado com o motivo"_t);

    // desligada: o MP3 sai limpo
    app.run ("project.setProducerTag", args ({ { "on", false } }));
    const auto clean = folder.getChildFile ("sem tag.mp3");
    const auto off = app.run ("project.exportMp3", args ({ { "path", clean.getFullPathName() }, { "what", "song" } }));
    const auto c = readWav (clean);
    rep.check (off.ok && c.valid && dbIn (c, 0.0, 14.0) < -50.0f,
               "desligada, o MP3 sai sem a tag ("_t + juce::String (dbIn (c, 0.0, 14.0), 1) + " dBFS)" + (off.ok ? juce::String() : ": " + off.error));

    app.run ("project.new");
}

} // namespace whynot::selftest
