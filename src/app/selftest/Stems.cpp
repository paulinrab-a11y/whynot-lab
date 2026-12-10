// Autoteste da separação de stems por IA (item 30 da pesquisa, 06/12). Um áudio curto feito aqui (bumbo, baixo,
// uma nota e chiado, 3 s a 48 kHz) passa pelo caminho inteiro com um separador de mentira (faixas de frequência):
// a thread, os 4 WAVs ao lado do original, a playlist (raias novas, o original mudo, um passo de desfazer), o
// reaproveitar, o cancelar sem deixar arquivo e as recusas. Com o modelo de verdade na pasta de dados do usuário,
// separa o mesmo áudio com a IA e mede o tempo. Dono: frente Stems (extra-stems).

#include "SelfTestKit.h"

namespace whynot::selftest
{

namespace
{
    constexpr double mixRate = 48000.0;
    constexpr double mixSeconds = 3.0;

    bool writeMix (const juce::File& file)
    {
        const int n = (int) (mixRate * mixSeconds);
        juce::AudioBuffer<float> b (2, n);
        juce::Random rng (30);

        for (int i = 0; i < n; ++i)
        {
            const double t = i / mixRate;
            const double beat = std::fmod (t, 0.5);
            const double kick = std::sin (juce::MathConstants<double>::twoPi * 55.0 * beat) * std::exp (-beat * 12.0);
            const double bass = 0.3 * std::sin (juce::MathConstants<double>::twoPi * 82.4 * t);
            const double lead = 0.2 * std::sin (juce::MathConstants<double>::twoPi * 440.0 * t);
            const double hat = beat > 0.25 && beat < 0.3 ? 0.1 * (rng.nextFloat() * 2.0f - 1.0f) : 0.0;
            b.setSample (0, i, (float) (0.5 * kick + bass + lead + hat));
            b.setSample (1, i, (float) (0.5 * kick + bass + 0.7 * lead + hat));
        }

        file.deleteFile();
        std::unique_ptr<juce::OutputStream> out (file.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (mixRate).withNumChannels (2).withBitsPerSample (24));
        return w != nullptr && w->writeFromAudioSampleBuffer (b, 0, n);
    }

    bool noneExist (const juce::Array<juce::File>& files)
    {
        for (auto& f : files)
            if (f.exists() || f.withFileExtension (".wav.part").exists())
                return false;

        return true;
    }

    int countTracksNamed (const Project& p, const juce::String& suffix)
    {
        return (int) std::count_if (p.playlistTracks.begin(), p.playlistTracks.end(), [&] (const PlaylistTrack& t) { return t.name.endsWith (suffix); });
    }
}

void runStemsSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    rep.section ("Separação de stems por IA (06/12)"_t);

    app.run ("project.new");
    app.run ("playlist.clear");
    auto* s = app.stems();
    rep.check (s != nullptr, "o app tem o separador de stems");

    if (s == nullptr)
        return;

    const auto folder = ctx.work.getChildFile ("stems");
    folder.createDirectory();
    const auto mix = folder.getChildFile ("mix.wav");
    rep.check (writeMix (mix), "áudio sintético de 3 s a 48 kHz gravado"_t);
    const auto stemFiles = StemSeparator::stemFilesFor (mix);
    rep.check (stemFiles.size() == 4 && stemFiles[0].getFileName() == "mix (voz).wav" && stemFiles[3].getFileName() == "mix (resto).wav",
               "os stems ficam ao lado do original: \"mix (voz).wav\" ... \"mix (resto).wav\"");

    // sem modelo na pasta de dados do teste: recusa e não grava nada
    {
        const auto r = app.run ("audio.separateStems", args ({ { "path", mix.getFullPathName() } }));
        rep.check (! r.ok && r.error.isNotEmpty() && noneExist (stemFiles), "sem o modelo, recusa com motivo (" + r.error + ")");
        const auto st = app.run ("audio.stemsStatus");
        rep.check (st.ok && ! (bool) st.value["modelReady"], "audio.stemsStatus diz que o modelo não está baixado"_t);
    }

    rep.check (! app.run ("audio.separateStems", args ({ { "path", "relativo.wav" } })).ok
                   && ! app.run ("audio.separateStems", args ({ { "item", "nao-existe" } })).ok
                   && ! app.run ("audio.separateStems").ok,
               "recusa caminho relativo, bloco que não existe e pedido sem item nem path"_t);

    // o caminho inteiro com o separador de mentira
    s->setBackendForTest (StemSeparator::bandSplit);
    const auto added = app.run ("playlist.addItem", args ({ { "path", mix.getFullPathName() }, { "track", 1 }, { "start", 0 } }));
    const auto itemId = added.value["item"].toString();
    rep.check (added.ok && itemId.isNotEmpty(), "o áudio está na playlist, na raia 1"_t);
    const auto original = model.get().findItem (itemId) != nullptr ? *model.get().findItem (itemId) : PlaylistItem();
    const int tracksBefore = (int) model.get().playlistTracks.size();
    const int itemsBefore = (int) model.get().playlistItems.size();

    const auto run = app.run ("audio.separateStems", args ({ { "item", itemId }, { "wait", true }, { "timeoutSeconds", 60 } }));
    rep.check (run.ok && run.value["state"].toString() == "done", "audio.separateStems com wait acaba em done (" + juce::JSON::toString (run.value, true) + ")");
    app.finishStems (5000);

    bool filesOk = true, sumOk = false;
    juce::String sumText;
    const auto source = readWav (mix);
    juce::AudioBuffer<float> sum;

    for (auto& f : stemFiles)
    {
        const auto a = readWav (f);
        filesOk = filesOk && a.valid && a.sampleRate == 44100.0 && a.buffer.getNumChannels() == 2
                  && std::abs (a.buffer.getNumSamples() - (int) (44100 * mixSeconds)) <= 1;

        if (! a.valid)
            continue;

        if (sum.getNumSamples() == 0)
        {
            sum.setSize (2, a.buffer.getNumSamples());
            sum.clear();
        }

        for (int ch = 0; ch < 2; ++ch)
            sum.addFrom (ch, 0, a.buffer, ch, 0, juce::jmin (sum.getNumSamples(), a.buffer.getNumSamples()));
    }

    rep.check (filesOk, "4 WAVs estéreo a 44,1 kHz com a duração do original"_t);

    // a soma dos stems volta ao original (o separador de mentira soma exato; sobra o resample e os 24 bits)
    if (source.valid && sum.getNumSamples() > 0)
    {
        Audio summed;
        summed.buffer = sum;
        summed.sampleRate = 44100.0;
        summed.valid = true;
        sumOk = std::abs (peakDb (summed) - peakDb (source)) < 0.5f && std::abs (rmsDb (summed) - rmsDb (source)) < 0.3f
                && std::abs (measureHz (summed, 0.5, 2.5) - measureHz (source, 0.5, 2.5)) < 0.015 * measureHz (source, 0.5, 2.5);   // cruzamentos de zero num mix: o resample mexe uns Hz
        sumText = juce::String::formatted (" (pico %.2f/%.2f dB, RMS %.2f/%.2f dB, %.1f/%.1f Hz)", peakDb (summed), peakDb (source),
                                           rmsDb (summed), rmsDb (source), measureHz (summed, 0.5, 2.5), measureHz (source, 0.5, 2.5));
    }

    rep.check (sumOk, "a soma dos 4 stems tem o pico, o RMS e a frequência do original"_t + sumText);

    {
        const auto& p = model.get();
        const auto* now = p.findItem (itemId);
        int placed = 0;

        for (auto& it : p.playlistItems)
            if (it.id != itemId && it.kind == "audio" && it.start == original.start && it.length == original.length)
                ++placed;

        rep.check ((int) p.playlistTracks.size() == tracksBefore + 4 && countTracksNamed (p, "(stem)") == 4
                       && p.playlistTracks[1].name == "Voz (stem)" && p.playlistTracks[4].name == "Resto (stem)",
                   "4 raias novas logo abaixo do original: Voz, Bateria, Baixo e Resto (stem)");
        rep.check (placed == 4 && now != nullptr && now->muted, "os 4 stems no mesmo lugar e tamanho do bloco, e o original mudo");
    }

    rep.check (app.run ("edit.undo").ok && (int) model.get().playlistTracks.size() == tracksBefore
                   && (int) model.get().playlistItems.size() == itemsBefore && model.get().findItem (itemId) != nullptr
                   && ! model.get().findItem (itemId)->muted,
               "um Ctrl+Z tira os stems e as raias e desfaz o mudo");

    // de novo: os WAVs já existem e são mais novos que o original, então volta na hora
    {
        const auto again = app.run ("audio.separateStems", args ({ { "path", mix.getFullPathName() }, { "wait", true } }));
        rep.check (again.ok && again.value["state"].toString() == "done" && (bool) again.value["reused"], "separar de novo reaproveita os WAVs");
        app.finishStems (5000);
        rep.check (countTracksNamed (model.get(), "(stem)") == 4, "pelo navegador (path), os stems entram em raias novas no fim");
    }

    // cancelar no meio: nada fica gravado, e uma segunda separação é recusada enquanto a primeira roda
    for (auto& f : stemFiles)
        f.deleteFile();

    s->setBackendForTest ([] (const std::vector<float>&, const std::vector<float>&, stems::StemAudio&, const stems::Progress& progress)
    {
        for (int i = 0; i < 6000; ++i)   // até 60 s: dá tempo de ver o progresso numa máquina carregada
        {
            if (! progress ((float) i / 6000.0f))
                return juce::String ("cancelado");

            juce::Thread::sleep (10);
        }

        return juce::String ("o cancelar não chegou"_t);
    });

    rep.check (app.run ("audio.separateStems", args ({ { "path", mix.getFullPathName() } })).ok, "uma separação longa começa sem esperar"_t);
    // a thread é de prioridade baixa (de propósito) e ainda lê o WAV antes do 1º progresso; com a CPU disputada ela fica
    // segundos sem rodar (medido: ~10x menos CPU que uma normal, buracos de 1 s). Espera o progresso aparecer, até 30 s
    for (const auto until = juce::Time::getMillisecondCounter() + 30000;
         (double) app.run ("audio.stemsStatus").value["progress"] <= 0.0 && juce::Time::getMillisecondCounter() < until;)
        juce::Thread::sleep (10);

    const auto busy = app.run ("audio.separateStems", args ({ { "path", mix.getFullPathName() } }));
    const auto during = app.run ("audio.stemsStatus");
    rep.check (! busy.ok && during.value["state"].toString() == "separating" && (double) during.value["progress"] > 0.0,
               "durante a separação: a segunda é recusada e o status mostra o progresso ("_t + during.value["state"].toString() + ", "
                   + juce::String ((double) during.value["progress"], 3) + (busy.ok ? ", a segunda foi aceita)" : ")"));
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    app.run ("audio.cancelStems");
    app.finishStems (5000);
    const auto cancelMs = juce::Time::getMillisecondCounterHiRes() - t0;
    rep.check (app.run ("audio.stemsStatus").value["state"].toString() == "cancelled" && noneExist (stemFiles) && cancelMs < 2000,
               "cancelar para em " + juce::String (juce::roundToInt (cancelMs)) + " ms e não deixa WAV nem .part"_t);

    s->setBackendForTest (nullptr);

    // a IA de verdade, se o modelo estiver na pasta de dados do usuário (o pacote não traz o modelo)
    const auto userModel = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                               .getChildFile ("WHYNOT LAB").getChildFile ("Modelos").getChildFile ("ggml-model-htdemucs-4s-f16.bin");
    StemSeparator real (userModel);

    if (! StemSeparator::engineBuilt() || ! real.modelReady() || ! juce::SystemStats::hasAVX2())
    {
        rep.lines.add ("  (pulado: modelo de verdade não está em "_t + userModel.getFullPathName() + ", ou o motor não entrou no build)"_t);
        rep.flush();
        return;
    }

    rep.check (real.separate (mix).isEmpty() && real.waitUntilIdle (600000), "o HTDemucs separa o áudio sintético"_t);
    const auto st = real.status();
    rep.check (st.state == StemSeparator::State::done, "a separação com o modelo acaba em done ("_t + st.error + ")");
    rep.lines.add ("  tempo com o modelo de verdade: " + juce::String (st.seconds, 1) + " s para " + juce::String (mixSeconds, 0) + " s de áudio"_t);

    // num mix sem voz, o stem de baixo tem mais energia que o de voz
    const auto bass = readWav (stemFiles[2]), voice = readWav (stemFiles[0]), drums = readWav (stemFiles[1]);
    rep.check (bass.valid && drums.valid && voice.valid && rmsDb (bass) > rmsDb (voice), "o stem de baixo tem mais energia que o de voz num mix sem voz");

    for (auto& f : stemFiles)
        f.deleteFile();

    rep.flush();
}

} // namespace whynot::selftest
