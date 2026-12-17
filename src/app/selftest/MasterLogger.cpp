// Autoteste do gravador do master (23/12, leva 23): os últimos 60 s do que sai do master, salvos num WAV com um clique.
// - o app liga o gravador ao abrir, com memória para 60 s;
// - pelo Medidor escondido do fim do master: o som não muda e a memória guarda os últimos 60 s, amostra por amostra;
// - salvar: WAV de 24 bits com os dois lados iguais ao que tocou; sem som ainda, recusa sem criar arquivo;
// - outra taxa da placa zera a memória (o que estava lá é de outro relógio);
// - o comando record.saveMaster e a ação na paleta (achada por "master").

#include "SelfTestKit.h"
#include "../../dsp/Master.h"
#include "../../record/MasterLog.h"
#include "../../ui/CommandPalette.h"
#include "../../ui/Theme.h"

#include <cmath>

namespace whynot::selftest
{

namespace
{
    float leftAt (int64_t i)    { return 0.6f * (float) std::sin (0.013 * (double) i); }
    float rightAt (int64_t i)   { return -0.3f * (float) std::sin (0.021 * (double) i + 0.5); }
}

void runMasterLoggerSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    rep.section ("Gravador do master: os últimos 60 s num WAV, com um clique (23/12)"_t);

    auto* live = app.masterLog();
    rep.check (live != nullptr && live->logger().isOn()
                   && (live->logger().capacitySeconds() >= record::MasterLog::seconds || live->logger().sampleRate() > 48000.0),
               "o app liga o gravador do master ao abrir ("_t + juce::String (live != nullptr ? live->logger().capacitySeconds() : 0.0, 1)
                   + " s de memória a " + juce::String (live != nullptr ? live->logger().sampleRate() : 0.0, 0) + " Hz)");

    constexpr double rate = 48000.0;
    constexpr int block = 512;
    record::MasterLog log;
    log.start();
    juce::String error;
    const auto folder = ctx.work.getChildFile ("gravador-master");
    folder.deleteRecursively();
    rep.check (record::MasterLog::save (log.logger(), folder, 60.0, error) == juce::File() && error.isNotEmpty()
                   && folder.findChildFiles (juce::File::findFiles, false).isEmpty(),
               "sem som ainda: recusa sem criar arquivo ("_t + error + ")");

    // 70 s pelo Medidor escondido: o som passa igual e a memória fica com os últimos 60
    {
        dsp::MeterProcessor meter;
        meter.prepare (rate, block);
        meter.setSink (&log);
        std::vector<float> l (block), r (block);
        int changed = 0;
        const auto total = (int64_t) (70.0 * rate);

        for (int64_t at = 0; at < total; at += block)
        {
            for (int i = 0; i < block; ++i)
            {
                l[(size_t) i] = leftAt (at + i);
                r[(size_t) i] = rightAt (at + i);
            }

            dsp::AudioBlock audio { l.data(), r.data(), block };
            meter.process (audio);

            for (int i = 0; i < block; ++i)
                changed += l[(size_t) i] != leftAt (at + i) || r[(size_t) i] != rightAt (at + i) ? 1 : 0;
        }

        meter.setSink (nullptr);
        const auto end = (total + block - 1) / block * block;
        const auto got = log.logger().snapshot (60.0);
        int bad = got.getNumChannels() == 2 ? 0 : 1;

        for (int i = 0; bad == 0 && i < got.getNumSamples(); ++i)
        {
            const auto source = end - got.getNumSamples() + i;
            bad += got.getSample (0, i) != leftAt (source) || got.getSample (1, i) != rightAt (source) ? 1 : 0;
        }

        rep.check (changed == 0 && got.getNumSamples() == (int) (60.0 * rate) && bad == 0,
                   "70 s pelo fim do master: o som não muda ("_t + juce::String (changed) + " amostras mexidas) e a memória tem os últimos "
                       + juce::String (got.getNumSamples() / rate, 2) + " s, iguais amostra por amostra (" + juce::String (bad) + " diferentes)");
    }

    // salvar 2 s: o WAV tem os dois lados do fim do que tocou
    {
        const auto file = record::MasterLog::save (log.logger(), folder, 2.0, error);
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> reader (file == juce::File() ? nullptr : formats.createReaderFor (file));
        juce::AudioBuffer<float> back;
        float worst = 1.0f;

        if (reader != nullptr && reader->numChannels == 2)
        {
            back.setSize (2, (int) reader->lengthInSamples);
            reader->read (&back, 0, back.getNumSamples(), 0, true, true);
            const auto fromMemory = log.logger().snapshot (2.0);
            worst = 0.0f;

            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < back.getNumSamples() && back.getNumSamples() == fromMemory.getNumSamples(); ++i)
                    worst = std::max (worst, std::abs (back.getSample (ch, i) - fromMemory.getSample (ch, i)));
        }

        rep.check (reader != nullptr && reader->bitsPerSample == 24 && std::abs ((double) reader->lengthInSamples / reader->sampleRate - 2.0) < 0.001
                       && worst < 1.0e-6f && file.getFileName().startsWith ("Master "),
                   "salvar 2 s: "_t + file.getFileName() + ", 24 bits, os dois lados iguais à memória (erro "
                       + juce::String (worst, 8) + ")");
    }

    // a placa mudou de taxa: a memória zera
    {
        log.prepare (44100.0);
        std::vector<float> l (block, 0.1f), r (block, 0.1f);
        log.push (l.data(), r.data(), block);
        rep.check (std::abs (log.logger().sampleRate() - 44100.0) < 0.5 && log.logger().availableSeconds() < 0.05,
                   "a placa mudou para 44,1 kHz: a memória recomeça ("_t + juce::String (log.logger().availableSeconds(), 3) + " s)");
    }

    // o comando: com a placa tocando há som na memória; sem placa, recusa
    {
        const bool hasSound = live != nullptr && live->logger().availableSeconds() >= 0.5;
        const auto res = app.run ("record.saveMaster", args ({ { "seconds", 1.0 } }));
        const juce::File file (res.ok ? res.value["path"].toString() : juce::String());
        rep.check (hasSound ? res.ok && file.existsAsFile() && (double) res.value["seconds"] > 0.4
                            : ! res.ok && res.error.isNotEmpty(),
                   hasSound ? "record.saveMaster: "_t + juce::String ((double) res.value["seconds"], 2) + " s em " + file.getFileName()
                            : "record.saveMaster sem som na memória (sem placa no autoteste): recusa ("_t + res.error + ")");

        if (res.ok)
            file.deleteFile();
    }

    // a tela: a ação na paleta, por "master"
    {
        theme::LookAndFeel laf;
        juce::Component stage;   // fora da área de trabalho
        stage.setLookAndFeel (&laf);
        stage.setSize (1280, 420);
        CommandPalette palette (app);
        stage.addChildComponent (palette);
        palette.open();
        palette.setQuery ("60 s do master");
        juce::StringArray found;

        for (int i = 0; i < palette.numResults(); ++i)
            found.add (palette.resultId (i));

        rep.check (found.contains ("record.saveMaster"), "na paleta, \"60 s do master\" acha a ação ("_t + found.joinIntoString (", ") + ")");
        stage.removeChildComponent (&palette);
        stage.setLookAndFeel (nullptr);
    }

    folder.deleteRecursively();
}

} // namespace whynot::selftest
