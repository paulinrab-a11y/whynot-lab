// Autoteste do controlador de pico (12/12; docs/fl-x-whynot-2026-12.md, seção 3, Peak Controller):
// - a conta: silêncio = 0, 0 dBFS = 1, -24 dBFS = metade; inverter; o processador mede o próprio som ou o sidechain e
//   não muda o som;
// - mixer.linkController liga um parâmetro de qualquer efeito nativo da trilha (corte do filtro, mistura do reverb);
//   recusa ligar a si mesmo, parâmetro que não existe e efeito que não é controlador;
// - no .wnl: toJson e toJsonReference iguais e voltam iguais; apagar o efeito ligado limpa a ligação;
// - a fila (20/12): 20 trocas seguidas sem áudio no meio, e a última chega ao render; controlador não move controlador;
// - no render (o motor de verdade): ruído alto e depois baixo, com o controlador ligado ao corte de um passa-baixas.
//   Ligado, o brilho da parte alta fica muito acima da parte baixa; desligado, as duas ficam iguais.

#include "SelfTestKit.h"
#include "../../dsp/Color.h"
#include "../../model/WnlFormat.h"

namespace whynot::selftest
{

namespace
{
    constexpr double pcRate = 48000.0;

    bool writeLoudThenQuiet (const juce::File& f, double seconds, double loudUntil)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * pcRate));
        juce::Random random (11);

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, (random.nextFloat() - 0.5f) * ((double) i / pcRate < loudUntil ? 1.0f : 0.01f));

        f.getParentDirectory().createDirectory();
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (f.createOutputStream().release());

        if (stream == nullptr)
            return false;

        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (pcRate).withNumChannels (1).withBitsPerSample (24));
        return w != nullptr && w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    double meanHz (const Audio& a, double from, double to)
    {
        double sum = 0.0;
        int n = 0;

        for (double t = from; t + 0.5 <= to; t += 0.5, ++n)
            sum += measureHz (a, t, t + 0.5);

        return n > 0 ? sum / n : 0.0;
    }
}

void runPeakControllerSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    using PC = dsp::PeakControllerProcessor;
    rep.section ("Controlador de pico: o envelope move qualquer parâmetro (12/12)"_t);

    // a conta e o processador
    {
        const float silent = PC::envelopeFor (0.0f, 0.0f, 1.0f, false), full = PC::envelopeFor (1.0f, 0.0f, 1.0f, false);
        const float half = PC::envelopeFor (dsp::dbToGain (-24.0f), 0.0f, 1.0f, false), inverted = PC::envelopeFor (1.0f, 0.0f, 1.0f, true);

        PC pc;
        pc.prepare (pcRate, 512);
        std::vector<float> l (512, 0.5f), r (512, 0.5f), side (512, 0.0f);
        const auto copy = l;
        dsp::AudioBlock block { l.data(), r.data(), 512 };
        pc.process (block);
        const float own = pc.meter (0);
        pc.setParam (PC::source, 1.0f);
        dsp::AudioBlock sideBlock { l.data(), r.data(), 512, side.data(), side.data() };

        for (int i = 0; i < 200; ++i)   // 2 s de sidechain em silêncio: a soltura leva o envelope a zero
            pc.process (sideBlock);

        const float fromSide = pc.meter (0);
        rep.check (silent == 0.0f && full == 1.0f && std::abs (half - 0.5f) < 0.001f && inverted == 0.0f && std::abs (own - 0.875f) < 0.05f && fromSide < 0.01f
                       && l == copy,
                   "a conta: silêncio 0, 0 dBFS 1, -24 dBFS "_t + juce::String (half, 2) + ", invertido 0; o próprio som a -6 dBFS leva a "
                       + juce::String (own, 2) + " (0,875 com o ataque completo), o sidechain em silêncio a " + juce::String (fromSide, 3) + ", e o som passa igual");
    }

    // pelo app: o controlador e o filtro na trilha de um ruído alto e depois baixo
    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 140.0 } }));
    app.run ("transport.setSongMode", args ({ { "on", true } }));
    const double songEnd = 4.0 * ticksToSeconds (ticksPerBar4, 140.0);   // 6,86 s
    const double loudUntil = songEnd / 2.0;
    const auto noiseFile = ctx.work.getChildFile ("pico-ruido.wav");
    writeLoudThenQuiet (noiseFile, 7.0, loudUntil);
    const auto added = app.run ("playlist.addItem", args ({ { "path", noiseFile.getFullPathName() }, { "track", 1 }, { "start", 0 },
                                                            { "length", 4 }, { "unit", "bars" } }));
    const auto* ch = model.get().findChannel (added.value["ref"].toString());
    const auto mx = ch != nullptr ? ch->output : juce::String();
    const auto peak = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "peak" } })).value["insert"].toString();
    const auto filter = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "filter" } })).value["insert"].toString();
    const auto reverb = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "reverb" } })).value["insert"].toString();
    auto filterParams = new juce::DynamicObject();
    filterParams->setProperty ("cutoff", 1000);
    filterParams->setProperty ("slope", 1);
    app.run ("mixer.setInsertParam", args ({ { "track", mx }, { "insert", filter }, { "params", juce::var (filterParams) } }));
    app.run ("mixer.setInsertBypass", args ({ { "track", mx }, { "insert", reverb }, { "on", true } }));

    auto link = [&] (const juce::String& insert, const char* param, juce::var min, juce::var max)
    {
        return app.run ("mixer.linkController", args ({ { "track", mx }, { "controller", peak }, { "insert", insert }, { "param", param },
                                                        { "min", min }, { "max", max } }));
    };

    const auto toCutoff = link (filter, "cutoff", 200, 8000);
    const auto toReverb = link (reverb, "mix", 0, 60);   // qualquer efeito nativo: a mistura do reverb também
    const auto self = link (peak, "sensitivity", -6, 6);
    const auto unknown = link (filter, "naoexiste", 0, 1);
    const auto notController = app.run ("mixer.linkController", args ({ { "track", mx }, { "controller", filter }, { "insert", reverb },
                                                                        { "param", "mix" } }));
    const auto targetsOf = [&] (const Project& p) {
        const auto* m = p.findMixer (mx);
        const auto* ins = m != nullptr ? m->findInsert (peak) : nullptr;
        return ins != nullptr ? ins->targets : std::vector<MacroLink> {};
    };
    const auto targets = targetsOf (model.get());
    rep.check (added.ok && toCutoff.ok && toReverb.ok && ! self.ok && ! unknown.ok && ! notController.ok && targets.size() == 2,
               "mixer.linkController liga o corte do filtro e a mistura do reverb; recusa a si mesmo, parâmetro que não existe e "
               "efeito que não é controlador ("_t + juce::String ((int) targets.size()) + " ligações)"
                   + (toCutoff.ok ? juce::String() : ": " + toCutoff.error));

    // .wnl
    {
        const auto json = wnl::toJson (model.get());
        Project back;
        const bool read = wnl::fromJson (json, back).wasOk();
        rep.check (json.contains ("\"targets\"") && json == wnl::toJsonReference (model.get()) && read && targetsOf (back) == targets,
                   "no .wnl: as ligações vão no controlador, toJson e toJsonReference iguais, e voltam iguais"_t);
    }

    // o render
    auto render = [&] (const juce::String& name)
    {
        const auto file = ctx.work.getChildFile (name);
        app.run ("project.exportWav", args ({ { "path", file.getFullPathName() }, { "what", "song" } }));
        return readWav (file);
    };

    // a fila (20/12): 20 trocas seguidas da lista sem bloco de áudio no meio (mais que as 7 que cabem em trânsito); a
    // última, ligada, tem de chegar ao render. Um controlador não move outro (dois que se movessem se segurariam).
    for (int i = 0; i < 20; ++i)
        app.run ("mixer.linkController", args ({ { "track", mx }, { "controller", peak }, { "insert", filter }, { "param", "cutoff" },
                                                 { "remove", i % 2 == 0 } }));

    const auto peak2 = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "peak" } })).value["insert"].toString();
    const auto peakToPeak = link (peak2, "sensitivity", -6, 6);
    app.run ("mixer.removeInsert", args ({ { "track", mx }, { "insert", peak2 } }));
    rep.check (! peakToPeak.ok && targetsOf (model.get()).size() == 2,
               "um controlador não move outro controlador; depois de 20 trocas seguidas, as 2 ligações continuam"_t);
    const auto linkedAudio = render ("pico-ligado.wav");
    const double linkedLoud = meanHz (linkedAudio, 0.5, loudUntil - 0.2), linkedQuiet = meanHz (linkedAudio, loudUntil + 0.6, songEnd - 0.2);
    app.run ("mixer.linkController", args ({ { "track", mx }, { "controller", peak }, { "insert", filter }, { "param", "cutoff" }, { "remove", true } }));
    const auto freeAudio = render ("pico-desligado.wav");
    const double freeLoud = meanHz (freeAudio, 0.5, loudUntil - 0.2), freeQuiet = meanHz (freeAudio, loudUntil + 0.6, songEnd - 0.2);
    const double linkedRatio = linkedLoud / juce::jmax (1.0, linkedQuiet), freeRatio = freeLoud / juce::jmax (1.0, freeQuiet);
    rep.check (linkedAudio.valid && freeAudio.valid && linkedRatio > 3.0 && std::abs (freeRatio - 1.0) < 0.25,
               "no render (depois das 20 trocas), o corte segue o nível: ligado, o brilho da parte alta é "_t + juce::String (linkedRatio, 1) + " vezes o da baixa ("
                   + juce::String (linkedLoud, 0) + " contra " + juce::String (linkedQuiet, 0) + " cruzamentos/s); desligado, "
                   + juce::String (freeRatio, 2) + " vez");

    // apagar o efeito ligado limpa a ligação; Ctrl+Z volta
    app.run ("mixer.removeInsert", args ({ { "track", mx }, { "insert", reverb } }));
    const bool cleaned = targetsOf (model.get()).empty();
    app.run ("edit.undo");
    rep.check (cleaned && targetsOf (model.get()).size() == 1, "apagar o reverb limpa a ligação dele; Ctrl+Z traz os dois de volta"_t);
}

} // namespace whynot::selftest
