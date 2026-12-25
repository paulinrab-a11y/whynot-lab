// Autoteste "beat inteiro" (24/12, noite da 1.0): o caminho de um produtor do começo ao fim, procurando perda de dados e
// diferença de som. Monta um beat com kit, 808 com slide, synth, sampler, dois padrões, playlist com áudio, mixer com
// efeitos e A/B, e automação. Depois: desfazer tudo e refazer tudo, salvar numa pasta com acento, reabrir, exportar
// WAV e MP3, reabrir de novo. Variações: sample que sumiu do disco, pasta do OneDrive (só se a máquina tiver uma) e um
// .wnl gravado pela 0.1.0 (o fixture do MCP, de 23/10). Em cada volta compara o projeto (o .wnl em texto) e o som.

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"

namespace whynot::selftest
{

namespace
{
    /** Um seno curto que vai sumindo, em WAV 24 bits, para o sampler e o bloco de áudio. */
    bool writeTone (const juce::File& f, double hz, double seconds)
    {
        const double rate = 48000.0;
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate)
                                   * (1.0f - (float) i / (float) b.getNumSamples()));

        f.getParentDirectory().createDirectory();
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (f.createOutputStream().release());

        if (stream == nullptr)
            return false;

        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        return w != nullptr && w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    /** A primeira linha diferente entre dois .wnl em texto, para o relatório dizer o que se perdeu. */
    juce::String firstDifference (const juce::String& a, const juce::String& b)
    {
        if (a == b)
            return "iguais";

        juce::StringArray la, lb;
        la.addLines (a);
        lb.addLines (b);

        for (int i = 0; i < juce::jmax (la.size(), lb.size()); ++i)
            if (la[i] != lb[i])
                return "linha " + juce::String (i + 1) + ": [" + la[i].trim().substring (0, 90) + "] x [" + lb[i].trim().substring (0, 90) + "]";

        return "só o fim de linha";
    }

    /** O fixture do MCP: um .wnl gravado pela 0.1.0. Sobe a partir do .exe (build/whynot_lab_artefacts/Release). */
    juce::File oldBetaFixture()
    {
        auto dir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();

        for (int i = 0; i < 7 && dir.exists(); ++i, dir = dir.getParentDirectory())
            if (const auto f = dir.getChildFile ("mcp/test/fixtures/demo-mixagem.wnl"); f.existsAsFile())
                return f;

        return {};
    }

    /** O .wnl sem as linhas "path" e, à parte, o nome do arquivo de cada uma. Um sample do kit que sumiu da pasta do
        projeto é religado ao kit instalado (o caminho muda, o arquivo é o mesmo): isso não é perda. */
    std::pair<juce::String, juce::StringArray> splitPaths (const juce::String& json)
    {
        juce::StringArray lines, names;
        lines.addLines (json);

        for (int i = lines.size(); --i >= 0;)
            if (lines[i].trimStart().startsWith ("\"path\":"))
            {
                names.insert (0, lines[i].replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false).upToFirstOccurrenceOf ("\"", false, false));
                lines.remove (i);
            }

        return { lines.joinIntoString ("\n"), names };
    }

    int countOf (const juce::var& json, const char* key)
    {
        const auto v = json[key];
        return v.isArray() ? v.size() : -1;
    }

    juce::String utf8 (const char* s)   { return juce::String (juce::CharPointer_UTF8 (s)); }
}

void runBeatInteiroSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    auto json = [&] { return wnl::toJson (model.get()); };

    const auto base = ctx.work.getChildFile ("beat-inteiro");
    base.deleteRecursively();
    const auto renders = base.getChildFile ("render");
    const auto sounds = base.getChildFile ("sons soltos");
    const auto toneFile = sounds.getChildFile ("tom do sampler.wav");
    const auto clipFile = sounds.getChildFile ("clipe de voz.wav");
    writeTone (toneFile, 220.0, 0.8);
    writeTone (clipFile, 440.0, 1.5);

    auto render = [&] (const juce::String& name)
    {
        const auto f = renders.getChildFile (name);
        f.getParentDirectory().createDirectory();
        app.run ("project.exportWav", args ({ { "path", f.getFullPathName() } }));
        return readWav (f);
    };
    auto seconds = [] (const Audio& a) { return a.valid ? a.buffer.getNumSamples() / a.sampleRate : 0.0; };
    auto sameSound = [&] (const Audio& a, const Audio& b, const juce::String& what)
    {
        const bool lengths = a.valid && b.valid && a.buffer.getNumSamples() == b.buffer.getNumSamples();
        const float diff = lengths ? maxDiff (a, b) : 1.0f;
        rep.check (lengths && diff < 1.0e-4f,
                   what + ": o som sai igual (diferença máxima "_t + juce::String (diff, 6) + ", "
                       + juce::String (a.valid ? a.buffer.getNumSamples() : -1) + " x "
                       + juce::String (b.valid ? b.buffer.getNumSamples() : -1) + " amostras)");
    };

    //==========================================================================
    rep.section ("Beat inteiro: montar o beat (24/12, noite da 1.0)"_t);

    app.run ("project.new");
    const auto fresh = json();
    std::vector<std::pair<juce::String, juce::String>> steps;   // comando e o .wnl logo depois dele
    int refused = 0;
    juce::String refusedList;

    auto step = [&] (const juce::String& cmd, const juce::var& a = {}) -> CommandResult
    {
        const auto r = app.run (cmd, a);

        if (r.ok)
            steps.push_back ({ cmd, json() });
        else
        {
            ++refused;
            refusedList << cmd << " (" << r.error << ") ";
        }

        return r;
    };

    step ("transport.setBpm", args ({ { "bpm", 92.0 } }));
    step ("project.setKey", args ({ { "root", "A" }, { "scale", "minor" } }));

    const auto kick = channelId (model.get(), "Kick"), hat = channelId (model.get(), "Hat"),
               clap = channelId (model.get(), "Clap"), b808 = channelId (model.get(), "808");
    step ("steps.setGrid", args ({ { "channel", kick }, { "grid", "x.....x...x....." } }));
    step ("steps.setGrid", args ({ { "channel", hat }, { "grid", "x.x.x.x.x.3.x.x." } }));
    step ("steps.setGrid", args ({ { "channel", clap }, { "grid", "....x.......x..." } }));
    const auto bass = step ("pianoroll.addNotes", args ({ { "channel", b808 }, { "unit", "beats" },
                                                          { "notes", juce::Array<juce::var> { noteVar (0, 1.5, 33, false), noteVar (1.5, 1, 40, true),
                                                                                              noteVar (3, 1, 36, false) } } }));

    const auto synth = step ("channel.addSynth").value["channel"].toString();
    step ("pianoroll.addNotes", args ({ { "channel", synth }, { "unit", "beats" },
                                        { "notes", juce::Array<juce::var> { noteVar (0, 2, 57, false), noteVar (0, 2, 60, false), noteVar (0, 2, 64, false),
                                                                            noteVar (2, 2, 55, false), noteVar (2, 2, 59, false), noteVar (2, 2, 62, false) } } }));

    const auto sampler = step ("channel.addSampler", args ({ { "path", toneFile.getFullPathName() }, { "name", utf8 ("Tom ção") }, { "detectRoot", false } }))
                             .value["channel"].toString();
    step ("pianoroll.addNotes", args ({ { "channel", sampler }, { "unit", "beats" },
                                        { "notes", juce::Array<juce::var> { noteVar (0.5, 0.5, 60, false), noteVar (2.5, 0.5, 67, false) } } }));

    const auto firstPattern = model.get().currentPattern;
    step ("pattern.add");
    const auto secondPattern = model.get().currentPattern;
    step ("steps.setGrid", args ({ { "channel", kick }, { "grid", "x.x...x.x.x....." } }));
    step ("steps.setGrid", args ({ { "channel", hat }, { "grid", "xxxxxxxx4.xxxxxx" } }));
    step ("pattern.select", args ({ { "pattern", firstPattern } }));

    step ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "unit", "bars" }, { "ref", firstPattern } }));
    step ("playlist.addItem", args ({ { "track", 1 }, { "start", 1 }, { "unit", "bars" }, { "ref", secondPattern } }));
    step ("playlist.addItem", args ({ { "track", 1 }, { "start", 2 }, { "unit", "bars" }, { "ref", firstPattern } }));
    const auto clip = step ("playlist.addItem", args ({ { "track", 2 }, { "start", 1 }, { "unit", "bars" }, { "path", clipFile.getFullPathName() } }));

    if (const auto clipId = clip.value["item"].toString(); clipId.isNotEmpty())
        step ("audio.setProperties", args ({ { "item", clipId }, { "gainDb", -4.0 }, { "fadeIn", 0.05 }, { "fadeOut", 0.2 } }));

    const auto* bassChannel = model.get().findChannel (b808);
    const auto bassTrack = bassChannel != nullptr ? bassChannel->output : juce::String();
    const auto bus = step ("mixer.addTrack", args ({ { "name", utf8 ("Bateria ção") } })).value["track"].toString();
    step ("channel.setOutput", args ({ { "channel", kick }, { "track", bus } }));
    step ("channel.setOutput", args ({ { "channel", clap }, { "track", bus } }));
    const auto comp = step ("mixer.addInsert", args ({ { "track", bus }, { "type", "comp" } })).value["insert"].toString();
    step ("mixer.setInsertParam", args ({ { "track", bus }, { "insert", comp }, { "param", "threshold" }, { "value", -12.0 } }));
    step ("mixer.insertAB", args ({ { "track", bus }, { "insert", comp }, { "action", "toggle" } }));
    step ("mixer.setInsertParam", args ({ { "track", bus }, { "insert", comp }, { "param", "threshold" }, { "value", -24.0 } }));
    const auto reverb = step ("mixer.addInsert", args ({ { "track", masterTrackId }, { "type", "reverb" } })).value["insert"].toString();
    step ("mixer.setInsertParam", args ({ { "track", masterTrackId }, { "insert", reverb }, { "param", "decay" }, { "value", 1.2 } }));
    step ("mixer.addInsert", args ({ { "track", bassTrack }, { "type", "sat" } }));
    step ("mixer.setVolume", args ({ { "track", bus }, { "db", -3.0 } }));
    step ("mixer.setPan", args ({ { "track", bassTrack }, { "pan", -0.2 } }));

    const auto lane = step ("automation.addLane", args ({ { "target", args ({ { "kind", "mixer" }, { "track", bus }, { "param", "volume" } }) } }))
                          .value["lane"].toString();
    step ("automation.setPoints", args ({ { "lane", lane }, { "unit", "bars" },
                                          { "points", juce::Array<juce::var> { args ({ { "t", 0 }, { "value", -18.0 } }),
                                                                               args ({ { "t", 2 }, { "value", 0.0 }, { "tension", 0.4 } }),
                                                                               args ({ { "t", 3 }, { "value", -6.0 } }) } } }));
    step ("transport.setSongMode", args ({ { "on", true } }));

    rep.check (refused == 0, "todos os passos do beat foram aceitos ("_t + juce::String ((int) steps.size()) + " passos)"
                                 + (refused == 0 ? juce::String() : ": " + refusedList));

    const auto* bassNotes = model.get().currentPatternPtr() != nullptr ? model.get().currentPatternPtr()->notesFor (b808) : nullptr;
    rep.check (bass.ok && bassNotes != nullptr && bassNotes->size() == 3 && (*bassNotes)[1].slide && model.get().findChannel (sampler) != nullptr
                   && model.get().findChannel (synth) != nullptr && model.get().playlistItems.size() == 4 && ! model.get().automation.empty(),
               "o beat tem 808 com slide, synth, sampler, 4 blocos e automação"_t);

    const auto built = json();
    rep.check (built == wnl::toJsonReference (model.get()), "o .wnl do beat é o mesmo pelo caminho rápido e pelo de referência"_t);
    const auto soundBuilt = render ("montado.wav");
    rep.check (soundBuilt.valid && peakIn (soundBuilt, 0.0, seconds (soundBuilt)) > 0.05f,
               "o beat montado tem som ("_t + juce::String (seconds (soundBuilt), 2) + " s)");
    rep.check (json() == built, "exportar não muda o projeto"_t);

    //==========================================================================
    rep.section ("Beat inteiro: desfazer tudo e refazer tudo"_t);
    {
        auto& commands = app.getCommands();
        std::vector<juce::String> undone;   // o .wnl depois de cada Ctrl+Z

        for (int guard = 0; commands.canUndo() && guard < 500; ++guard)
        {
            if (! app.run ("edit.undo").ok)
                break;

            undone.push_back (json());
        }

        rep.check (! undone.empty() && undone.back() == fresh,
                   "Ctrl+Z até o fim volta ao projeto novo ("_t + juce::String ((int) undone.size()) + " passos; "
                       + firstDifference (fresh, undone.empty() ? built : undone.back()) + ")");

        // cada passo do beat tem de aparecer no caminho de volta, na ordem (um comando que não desfaz some daqui)
        size_t at = 0;
        juce::String missing;

        for (int i = (int) steps.size() - 2; i >= 0; --i)
        {
            const auto it = std::find (undone.begin() + (std::ptrdiff_t) at, undone.end(), steps[(size_t) i].second);

            if (it == undone.end())
            {
                if (missing.isEmpty())
                    missing = steps[(size_t) i].first + " (passo " + juce::String (i + 1) + ")";

                continue;
            }

            at = (size_t) (it - undone.begin());
        }

        rep.check (missing.isEmpty(), "cada passo do beat volta no Ctrl+Z, na ordem"_t
                                          + (missing.isEmpty() ? juce::String() : ": faltou o estado depois de " + missing));

        int redone = 0;

        for (int guard = 0; commands.canRedo() && guard < 500; ++guard, ++redone)
            if (! app.run ("edit.redo").ok)
                break;

        rep.check (json() == built, "Ctrl+Y até o fim devolve o beat inteiro ("_t + juce::String (redone) + " passos; " + firstDifference (built, json()) + ")");
        sameSound (soundBuilt, render ("refeito.wav"), "depois de desfazer e refazer tudo"_t);
    }

    //==========================================================================
    rep.section ("Beat inteiro: salvar numa pasta com acento e reabrir"_t);

    const auto folder = base.getChildFile (utf8 ("Beats do João — ação ñ 2026"));
    folder.createDirectory();
    const auto file = folder.getChildFile (utf8 ("Música nº1 çãé.wnl"));
    const auto saved = app.run ("project.save", args ({ { "path", file.getFullPathName() } }));
    rep.check (saved.ok && file.existsAsFile(), "salvou em "_t + file.getFileName() + (saved.ok ? juce::String() : ": " + saved.error));

    const auto afterSave = json();
    app.run ("project.new");
    const auto opened = app.run ("project.open", args ({ { "path", file.getFullPathName() } }));
    const auto reopened = json();
    rep.check (opened.ok && reopened == afterSave, "reaberto, o projeto é o mesmo que foi salvo ("_t + firstDifference (afterSave, reopened) + ")"
                                                       + (opened.ok ? juce::String() : ": " + opened.error));
    sameSound (soundBuilt, render ("reaberto.wav"), "reaberto"_t);

    //==========================================================================
    rep.section ("Beat inteiro: exportar WAV e MP3 e reabrir de novo"_t);
    {
        const auto wavOut = folder.getChildFile (utf8 ("Música nº1 final.wav"));
        const auto mp3Out = folder.getChildFile (utf8 ("Música nº1 final.mp3"));
        const auto w = app.run ("project.exportWav", args ({ { "path", wavOut.getFullPathName() } }));
        const auto m = app.run ("project.exportMp3", args ({ { "path", mp3Out.getFullPathName() } }));
        const auto wav = readWav (wavOut), mp3 = readWav (mp3Out);
        sameSound (soundBuilt, wav, "WAV final com acento no nome"_t);

        rep.check (m.ok && mp3.valid && std::abs (seconds (mp3) - seconds (wav)) < 0.1,
                   "MP3 com a duração do WAV ("_t + juce::String (seconds (mp3), 3) + " x " + juce::String (seconds (wav), 3) + " s)"
                       + (m.ok ? juce::String() : ": " + m.error));
        const float rmsGap = mp3.valid && wav.valid ? std::abs (rmsDb (mp3) - rmsDb (wav)) : 99.0f;
        const float peakGap = mp3.valid && wav.valid ? std::abs (peakDb (mp3) - peakDb (wav)) : 99.0f;
        rep.check (rmsGap < 0.5f && peakGap < 1.5f, "MP3 com o nível do WAV (RMS "_t + juce::String (rmsGap, 2) + " dB, pico "
                                                        + juce::String (peakGap, 2) + " dB de diferença)");
        rep.check (w.ok && json() == reopened, "exportar WAV e MP3 não mexe no projeto"_t);

        app.run ("project.new");
        app.run ("project.open", args ({ { "path", file.getFullPathName() } }));
        rep.check (json() == afterSave, "reaberto de novo depois do export: igual ("_t + firstDifference (afterSave, json()) + ")");
        sameSound (soundBuilt, render ("reaberto-2.wav"), "reaberto de novo"_t);
    }

    //==========================================================================
    rep.section ("Beat inteiro: sample que sumiu do disco"_t);
    {
        // some com os WAVs que o projeto usa (os soltos e os que o salvar copiou para a pasta dele)
        juce::Array<juce::File> hidden;

        for (const auto& f : base.findChildFiles (juce::File::findFiles, true, "*.wav"))
            if (! f.isAChildOf (renders) && f.getParentDirectory() != folder)
                if (const auto away = f.withFileExtension ("escondido"); f.moveFileTo (away))
                    hidden.add (away);

        app.run ("project.new");
        const auto withHole = app.run ("project.open", args ({ { "path", file.getFullPathName() } }));
        const auto [expected, expectedNames] = splitPaths (afterSave);
        const auto [got, gotNames] = splitPaths (json());
        rep.check (withHole.ok && model.get().findChannel (sampler) != nullptr && got == expected && gotNames == expectedNames,
                   "abre sem os samples ("_t + juce::String (hidden.size()) + " escondidos) e o projeto continua o mesmo, fora o caminho ("
                       + firstDifference (expected, got) + "; arquivos " + gotNames.joinIntoString (", ") + ")"
                       + (withHole.ok ? juce::String() : ": " + withHole.error));

        const auto resaved = folder.getChildFile ("sem os samples.wnl");
        const auto resave = app.run ("project.save", args ({ { "path", resaved.getFullPathName() } }));
        const auto* ch = model.get().findChannel (sampler);
        const auto sampleName = ch != nullptr ? ch->samplePath.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false) : juce::String();
        rep.check (resave.ok && sampleName.isNotEmpty() && resaved.loadFileAsString().contains (sampleName) && model.get().playlistItems.size() == 4,
                   "salvar sem os samples guarda o caminho deles ("_t + sampleName + ") e os 4 blocos");

        for (const auto& away : hidden)
            away.moveFileTo (away.withFileExtension ("wav"));

        app.run ("project.new");
        app.run ("project.open", args ({ { "path", resaved.getFullPathName() } }));
        sameSound (soundBuilt, render ("samples-de-volta.wav"), "os samples voltaram: o projeto salvo sem eles toca como antes"_t);
    }

    //==========================================================================
    rep.section ("Beat inteiro: pasta do OneDrive"_t);
    {
        const auto oneDrivePath = juce::SystemStats::getEnvironmentVariable ("OneDrive", {});

        if (oneDrivePath.isEmpty() || ! juce::File (oneDrivePath).isDirectory())
            rep.check (true, "pulado: esta máquina não tem OneDrive (o CI não tem)"_t);
        else
        {
            const auto there = juce::File (oneDrivePath).getChildFile ("WHYNOT autoteste " + juce::Uuid().toString().substring (0, 8));
            const auto f = there.getChildFile (utf8 ("Música no OneDrive.wnl"));
            app.run ("project.new");
            app.run ("project.open", args ({ { "path", file.getFullPathName() } }));
            const auto s = app.run ("project.save", args ({ { "path", f.getFullPathName() } }));
            const auto savedThere = json();
            app.run ("project.new");
            const auto o = app.run ("project.open", args ({ { "path", f.getFullPathName() } }));
            rep.check (s.ok && o.ok && json() == savedThere, "salvar e reabrir no OneDrive: igual ("_t + firstDifference (savedThere, json()) + ")"
                                                                 + (s.ok ? juce::String() : ": " + s.error) + (o.ok ? juce::String() : ": " + o.error));
            sameSound (soundBuilt, render ("onedrive.wav"), "aberto do OneDrive"_t);
            app.run ("project.new");
            there.deleteRecursively();   // só a pasta que o teste criou
        }
    }

    //==========================================================================
    rep.section ("Beat inteiro: projeto da 0.1.0 (fixture de 23/10)"_t);
    {
        const auto fixture = oldBetaFixture();

        if (! fixture.existsAsFile())
            rep.check (true, "pulado: o fixture mcp/test/fixtures/demo-mixagem.wnl não está acima deste .exe"_t);
        else
        {
            const auto old = base.getChildFile ("beta antiga").getChildFile ("demo-mixagem.wnl");
            old.getParentDirectory().createDirectory();
            fixture.copyFileTo (old);
            const auto raw = juce::JSON::parse (old.loadFileAsString());

            app.run ("project.new");
            const auto o = app.run ("project.open", args ({ { "path", old.getFullPathName() } }));
            const auto& p = model.get();
            int inserts = 0, rawInserts = 0;

            for (const auto& t : p.mixer)
                inserts += (int) t.inserts.size();

            if (const auto mixer = raw["mixer"]["tracks"]; mixer.isArray())
                for (int i = 0; i < mixer.size(); ++i)
                    rawInserts += juce::jmax (0, countOf (mixer[i], "inserts"));

            rep.check (o.ok && (int) p.channels.size() == countOf (raw, "channels") && (int) p.patterns.size() == countOf (raw, "patterns")
                           && (int) p.mixer.size() == countOf (raw["mixer"], "tracks") && inserts == rawInserts,
                       "abre o .wnl da 0.1.0 com tudo: "_t + juce::String ((int) p.channels.size()) + " canais, " + juce::String ((int) p.patterns.size())
                           + " padrões, " + juce::String ((int) p.mixer.size()) + " faixas e " + juce::String (inserts) + " efeitos (no arquivo: "
                           + juce::String (countOf (raw, "channels")) + ", " + juce::String (countOf (raw, "patterns")) + ", "
                           + juce::String (countOf (raw["mixer"], "tracks")) + ", " + juce::String (rawInserts) + ")" + (o.ok ? juce::String() : ": " + o.error));

            // salvar copia para a pasta nova os samples que estavam fora dela: compara com o projeto logo depois de salvar
            const auto again = old.getSiblingFile ("demo-mixagem salvo de novo.wnl");
            app.run ("project.save", args ({ { "path", again.getFullPathName() } }));
            const auto first = json();
            app.run ("project.new");
            app.run ("project.open", args ({ { "path", again.getFullPathName() } }));
            rep.check (json() == first, "salvo pela versão de hoje e reaberto: igual ("_t + firstDifference (first, json()) + ")");

            bool pathsKept = true;
            juce::String lost;
            const auto againText = again.loadFileAsString();

            if (const auto chans = raw["channels"]; chans.isArray())
                for (int i = 0; i < chans.size(); ++i)
                    if (const auto path = chans[i]["sample"]["path"].toString(); path.isNotEmpty())
                        if (const auto name = path.fromLastOccurrenceOf ("/", false, false); ! againText.contains (name))
                        {
                            pathsKept = false;
                            lost << name << " ";
                        }

            rep.check (pathsKept, "os samples da 0.1.0 (que não estão nesta pasta) continuam no arquivo salvo de novo"_t
                                      + (pathsKept ? juce::String() : ": sumiu " + lost));
        }
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
