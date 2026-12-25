// Autoteste do salvar fora da tela (fluidez N3 e N4, 23/12): o Ctrl+S tira a foto e volta na hora, o disco fica na
// fila. Confere a foto fiel, a troca atômica, o aviso de erro de disco, o fechar que espera, dois salvamentos que não
// se cruzam e o asterisco que só sai depois de gravar. Mede a tela parada antes (salvar esperando o disco) e depois
// (só a foto), no projeto grande da seção de fluidez.

#include "SelfTestKit.h"
#include "../../common/FileWrite.h"
#include "../../model/WnlFormat.h"
#include "../../engine/UserMix.h"
#include "../../library/ProjectIndex.h"
#include "../../library/ProjectLibrary.h"
#include "../../library/SoundTags.h"
#include "../../record/RecordEngine.h"

#include <algorithm>
#include <atomic>
#include <thread>
#include <vector>

namespace whynot::selftest
{

namespace
{
    double nowMs()   { return juce::Time::getMillisecondCounterHiRes(); }

    double median (std::vector<double> v)
    {
        std::sort (v.begin(), v.end());
        return v.empty() ? 0.0 : v[v.size() / 2];
    }

    juce::String ms (double v)   { return juce::String (v, 1) + " ms"; }

    /** O passo `index` do primeiro canal, como está no arquivo gravado. */
    bool stepInFile (const juce::File& f, const juce::String& channel, int index)
    {
        Project p;

        if (wnl::load (f, p).failed())
            return false;

        for (auto& pat : p.patterns)
            if (pat.id == p.currentPattern)
                if (auto it = pat.steps.find (channel); it != pat.steps.end())
                    return index < (int) it->second.size() && it->second[(size_t) index].on;

        return false;
    }

    /** O passo `index` do canal no projeto aberto. */
    bool stepInModel (const Project& p, const juce::String& channel, int index)
    {
        for (auto& pat : p.patterns)
            if (pat.id == p.currentPattern)
                if (auto it = pat.steps.find (channel); it != pat.steps.end())
                    return index < (int) it->second.size() && it->second[(size_t) index].on;

        return false;
    }
}

void runBackgroundSaveSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    const auto folder = ctx.work.getChildFile ("salvar-fundo");
    folder.createDirectory();

    std::vector<std::pair<juce::String, bool>> notices;
    auto previousNotice = app.onNotice;
    app.onNotice = [&notices] (const juce::String& t, bool err) { notices.emplace_back (t, err); };

    const auto setStep = [&] (const juce::String& channel, int index, bool on)
    {
        app.run ("steps.set", args ({ { "channel", channel }, { "index", index }, { "on", on } }));
    };

    //--------------------------------------------------------------------------
    rep.section ("Salvar fora da tela: foto, asterisco, ordem e espera"_t);
    {
        app.run ("project.new");
        const auto file = folder.getChildFile ("Foto.wnl");
        const auto channel = model.get().channels.front().id;
        rep.check (app.run ("project.save", args ({ { "path", file.getFullPathName() } })).ok && file.existsAsFile(),
                   "project.save (síncrono) grava e volta com o resultado"_t);
        rep.check (! model.dirty, "depois do project.save o asterisco saiu"_t);

        // foto fiel: o passo ligado antes do Ctrl+S vai; o ligado logo depois não vai e o projeto segue "não salvo"
        setStep (channel, 3, true);
        rep.check (app.saveProjectInBackground().wasOk(), "Ctrl+S volta na hora"_t);
        rep.check (model.dirty, "logo depois do Ctrl+S o asterisco ainda está (nada gravado ainda)"_t);
        setStep (channel, 5, true);
        app.waitForSaves();
        rep.check (stepInFile (file, channel, 3) && ! stepInFile (file, channel, 5),
                   "o arquivo é a foto do Ctrl+S: o passo 4 foi, o 6 (ligado depois) não"_t);
        rep.check (model.dirty, "mexeu durante o salvar: o asterisco fica"_t);

        // dois Ctrl+S seguidos: o segundo grava depois do primeiro, nunca no meio
        bool on6 = false;
        for (auto& pat : model.get().patterns)
            if (pat.id == model.get().currentPattern)
                if (auto it = pat.steps.find (channel); it != pat.steps.end() && it->second.size() > 5)
                    on6 = it->second[5].on;
        rep.check (on6, "o passo 6 continua ligado no projeto aberto"_t);

        notices.clear();
        app.saveProjectInBackground();
        setStep (channel, 7, true);
        app.saveProjectInBackground();
        app.waitForSaves();
        int saved = 0;
        for (auto& n : notices)
            saved += n.first == "Salvo"_t ? 1 : 0;
        rep.check (saved == 2 && stepInFile (file, channel, 5) && stepInFile (file, channel, 7),
                   "dois Ctrl+S seguidos: os dois avisam \"Salvo\" e o arquivo final tem o segundo"_t);
        rep.check (! model.dirty, "nada mudou depois do último Ctrl+S: o asterisco saiu"_t);

        // sem trava nenhuma: o arquivo sem sobras de temporário na pasta
        rep.check (folder.findChildFiles (juce::File::findFiles, false, "*.tmp").isEmpty()
                       && folder.findChildFiles (juce::File::findFiles, false, "*temp*").isEmpty(),
                   "a troca atômica não deixa temporário na pasta"_t);
    }

    //--------------------------------------------------------------------------
    rep.section ("Salvar fora da tela: erro de disco avisa e não estraga o arquivo"_t);
    {
        const auto file = folder.getChildFile ("Foto.wnl");
        const auto before = file.loadFileAsString();
        const auto channel = model.get().channels.front().id;
        setStep (channel, 9, true);
        notices.clear();

        // arquivo que não aceita ser trocado: só leitura no Windows (um leitor do JUCE abre com FILE_SHARE_DELETE e o
        // ReplaceFile passa por cima dele); fora dele, a troca é na pasta, então a pasta fica só leitura
       #if JUCE_WINDOWS
        const auto locked = file;
       #else
        const auto locked = folder;
       #endif
        // antes de julgar: a mesma troca atômica do salvar, num arquivo de sonda preso do mesmo jeito, tem de falhar
        {
            const auto probe = folder.getChildFile ("sonda-presa.wnl");
            probe.replaceWithText ("antes");
           #if JUCE_WINDOWS
            const auto probeLock = probe;
           #else
            const auto probeLock = folder;
           #endif
            probeLock.setReadOnly (true, false);
            bool wrote = false;
            {
                juce::TemporaryFile temp (probe);
                wrote = temp.getFile().replaceWithText ("depois") && temp.overwriteTargetFileWithTemporary();
            }
            probeLock.setReadOnly (false, false);
            rep.check (! wrote && probe.loadFileAsString() == "antes",
                       "a falha simulada barra mesmo a troca atômica (sem isso o resto desta seção não prova nada)"_t);
            probe.deleteFile();
        }

        locked.setReadOnly (true, false);
        // o arquivo só leitura a checagem de destino já pega antes da fila: o erro volta na hora e a tela mostra;
        // o erro que só aparece no meio da gravação (a fila avisa depois) é o do disco cheio, mais abaixo
        const auto started = app.saveProjectInBackground();
        app.waitForSaves();
        locked.setReadOnly (false, false);

        const bool warned = std::any_of (notices.begin(), notices.end(), [] (auto& n) { return n.second; });
        rep.check (started.failed() || warned, "o erro de disco aparece (na volta do Ctrl+S ou como aviso de erro)"_t);
        rep.check (model.dirty, "com erro o asterisco fica"_t);
        rep.check (file.loadFileAsString() == before, "o arquivo de antes ficou inteiro"_t);

        rep.check (app.run ("project.save").ok && ! model.dirty && stepInFile (file, channel, 9),
                   "solto o arquivo, salvar de novo grava"_t);
    }

    //--------------------------------------------------------------------------
    rep.section ("Salvar fora da tela: fechar e abrir outro esperam o salvar"_t);
    {
        const auto file = folder.getChildFile ("Fechar.wnl");
        app.run ("project.new");
        const auto channel = model.get().channels.front().id;
        app.run ("project.save", args ({ { "path", file.getFullPathName() } }));
        setStep (channel, 11, true);
        app.saveProjectInBackground();
        app.run ("project.new");   // como o "Salvar alterações?" ao fechar: espera a fila antes de trocar
        rep.check (stepInFile (file, channel, 11), "abrir outro logo depois do Ctrl+S: o salvar terminou antes"_t);
        rep.check (! app.isSaving(), "nada ficou na fila"_t);
    }

    //--------------------------------------------------------------------------
    rep.section ("Salvar fora da tela: disco travado não prende a troca de projeto"_t);
    {
        const auto file = folder.getChildFile ("Fechar.wnl");
        app.run ("project.open", args ({ { "path", file.getFullPathName() } }));
        const auto channel = model.get().channels.front().id;
        setStep (channel, 12, true);

        const int before = app.switchProjectWaitMs;
        app.switchProjectWaitMs = 300;
        app.delaySavesForTest (2000);   // o disco lento de mentira, na frente do Ctrl+S
        app.saveProjectInBackground();

        const auto t0 = nowMs();
        const auto blocked = app.run ("project.new");
        const double waited = nowMs() - t0;
        rep.check (! blocked.ok && blocked.error.contains ("Ainda salvando"_t) && model.file == file,
                   "project.new com o salvar preso: erro \"ainda salvando\" e o projeto fica o mesmo"_t);
        rep.check (waited < 1500, "desistiu no prazo: "_t + ms (waited));
        rep.check (app.run ("project.open", args ({ { "path", file.getFullPathName() } })).ok == false && model.file == file,
                   "project.open com o salvar preso também não troca"_t);

        app.switchProjectWaitMs = before;
        app.waitForSaves();
        rep.check (! model.dirty && stepInFile (file, channel, 12), "solto o disco, o salvar termina e o asterisco sai"_t);
        rep.check (app.run ("project.new").ok, "depois disso, project.new troca"_t);
    }

    //--------------------------------------------------------------------------
    rep.section ("Salvar fora da tela: ajuste de plugin durante o salvar"_t);
    {
        // o estado de plugin marca o asterisco sem model.changed(): a volta do salvar não pode apagar a marca
        const auto file = folder.getChildFile ("Plugin.wnl");
        app.run ("project.new");
        app.run ("project.save", args ({ { "path", file.getFullPathName() } }));

        app.delaySavesForTest (300);   // a fila segurada: o ajuste chega no meio do "Salvando..."
        app.saveProjectInBackground();
        app.pluginStateTouched();      // o que o plugin.setParam da IA e a janela do plugin chamam
        app.waitForSaves();
        rep.check (model.dirty, "mexer num plugin durante o Ctrl+S: depois do \"Salvo\" o asterisco continua"_t);

        // dois Ctrl+S, só o plugin mudou entre eles, e o segundo falha: a marca não pode ter sumido no primeiro
        app.run ("project.save");
        app.delaySavesForTest (300);
        app.saveProjectInBackground();
        app.pluginStateTouched();
        file.setReadOnly (true, false);
        const auto second = app.saveProjectInBackground();
        app.waitForSaves();
        file.setReadOnly (false, false);
        rep.check (second.failed() && model.dirty, "dois Ctrl+S, só o plugin mudou e o segundo falhou: o asterisco fica"_t);

        // a IA ajusta o plugin com um salvar na fila e logo pede outra coisa que espera a fila (project.save)
        app.run ("project.save");
        app.delaySavesForTest (300);
        app.saveProjectInBackground();
        app.pluginStateTouched();
        app.makeAutosaveDue();
        app.serviceAutosave (true);    // o autosave junto lê os plugins
        app.waitForSaves();
        rep.check (model.dirty, "ajuste de plugin com Ctrl+S e autosave na fila: o asterisco continua"_t);
        app.run ("project.save");
        rep.check (! model.dirty, "salvar de novo, sem nada no meio, tira o asterisco"_t);
    }

    //--------------------------------------------------------------------------
    rep.section ("Salvar fora da tela: arquivo preso um instante (antivírus) e a checagem no meio"_t);
    {
        // outro programa (antivírus, indexador) abre o .wnl sem deixar apagar; o FileOutputStream do JUCE compartilha
        // só leitura. Começa depois da checagem do Ctrl+S, como o antivírus que abre o arquivo recém-gravado.
        const auto held = folder.getChildFile ("Preso.wnl");
        app.run ("project.new");
        app.run ("project.save", args ({ { "path", held.getFullPathName() } }));
        const auto ch = model.get().channels.front().id;
#if JUCE_WINDOWS   // no Mac um arquivo aberto não impede a troca (rename): só o Windows tem esse preso
        const auto hold = [&held] (int ms, juce::WaitableEvent& opened)
        {
            return std::thread ([&held, ms, &opened] { juce::FileOutputStream s (held); opened.signal(); juce::Thread::sleep (ms); });
        };
        const auto errors = [&notices] { juce::StringArray e; for (auto& n : notices) if (n.second) e.add (n.first); return e.joinIntoString (" | "); };
        const auto salvos = [&notices] { int k = 0; for (auto& n : notices) k += n.first == "Salvo"_t ? 1 : 0; return k; };

        // a. preso 1,5 s logo depois da checagem: a troca insiste e grava
        setStep (ch, 4, true);
        notices.clear();
        app.delaySavesForTest (200);
        const auto ra = app.saveProjectInBackground();
        juce::WaitableEvent openedA;
        auto ta = hold (1500, openedA);
        openedA.wait (2000);
        app.waitForSaves();
        ta.join();
        rep.check (ra.wasOk() && stepInFile (held, ch, 4) && ! model.dirty && errors().isEmpty(),
                   "preso por 1,5 s depois do Ctrl+S: a troca insiste, grava e tira o asterisco ["_t + errors() + "]");

        // b. dois Ctrl+S com o arquivo preso entre eles: a checagem do segundo não recusa (a fila decide e insiste)
        setStep (ch, 8, true);
        notices.clear();
        app.delaySavesForTest (200);
        const auto r1 = app.saveProjectInBackground();
        juce::WaitableEvent openedB;
        auto tb = hold (1500, openedB);
        openedB.wait (2000);
        setStep (ch, 9, true);
        const auto r2 = app.saveProjectInBackground();   // a checagem dele roda com o arquivo preso e o 1º na fila
        app.waitForSaves();
        tb.join();
        rep.check (r1.wasOk() && r2.wasOk() && salvos() == 2 && stepInFile (held, ch, 8) && stepInFile (held, ch, 9) && ! model.dirty,
                   "dois Ctrl+S com o arquivo preso no meio: os dois gravam, sem recusa na hora ["_t + r2.getErrorMessage() + errors() + "]");

        // c. preso de vez: depois de insistir, avisa o erro; o asterisco fica e o arquivo de antes continua inteiro
        const auto before = held.loadFileAsString();
        setStep (ch, 6, true);
        notices.clear();
        app.delaySavesForTest (200);
        const auto rc = app.saveProjectInBackground();
        juce::WaitableEvent openedC;
        auto tc = hold (5000, openedC);
        openedC.wait (2000);
        app.waitForSaves();
        const auto errorC = errors();
        tc.join();
        rep.check (rc.wasOk() && errorC.isNotEmpty() && model.dirty && held.loadFileAsString() == before,
                   "preso de vez: avisa o erro, o asterisco fica e o arquivo de antes ficou inteiro ["_t + errorC + "]");
        // a falha soltou a contagem do arquivo: sem nada na fila, a checagem na hora volta a sondar e recusa o preso
        juce::WaitableEvent openedE;
        auto te = hold (300, openedE);
        openedE.wait (2000);
        const auto re = app.saveProjectInBackground();
        te.join();
        app.waitForSaves();
        rep.check (re.failed(), "depois da falha, com o arquivo preso e nada na fila, o Ctrl+S recusa na hora ["_t + re.getErrorMessage() + "]");
        rep.check (app.run ("project.save").ok && stepInFile (held, ch, 6), "solto, salvar de novo grava"_t);

#endif
        // d. só leitura com um salvar do mesmo arquivo na fila: ainda recusa na hora
        app.delaySavesForTest (200);
        app.saveProjectInBackground();
        held.setReadOnly (true, false);
        const auto rd = app.saveProjectInBackground();
        app.waitForSaves();
        held.setReadOnly (false, false);
        rep.check (rd.failed() && rd.getErrorMessage().contains ("leitura"_t),
                   "só leitura com outro salvar do mesmo arquivo na fila: recusa na hora, com o motivo"_t);
        app.run ("project.save");
    }

    //--------------------------------------------------------------------------
    rep.section ("Gravação conferida (common/FileWrite.h): disco cheio e troca que falha"_t);
    {
        const auto f = folder.getChildFile ("conferido.json");
        const auto leftovers = [&folder] { return folder.findChildFiles (juce::File::findFiles, false, "conferido (*").size(); };
        const juce::String oldText ("{\"antes\": 1}"), newText (juce::String::repeatedString ("{\"depois\": 2}\n", 50));
        f.replaceWithText (oldText, false, false, nullptr);
        juce::MemoryBlock before, now;
        f.loadFileAsData (before);

        // disco cheio no meio: o arquivo de antes fica byte a byte, nada sobra (o caminho de todos)
        stopWritingAtForTest = 100;
        const auto cut = writeTextChecked (f, newText);
        stopWritingAtForTest = -1;
        now.reset();   // o loadFileAsData do JUCE acrescenta ao bloco
        f.loadFileAsData (now);
        rep.check (cut.outcome == CheckedWrite::writeFailed && now == before && leftovers() == 0,
                   "escrita cortada: avisa, o arquivo de antes fica byte a byte e o parcial sai"_t);

        // writeTextFile (favoritos, atalhos, índice, combos, cache de sons, configurações): com o disco cheio não grava
        // no lugar, que deixaria o arquivo pela metade
        stopWritingAtForTest = 100;
        const bool wroteCut = writeTextFile (f, newText);
        stopWritingAtForTest = -1;
        now.reset();   // o loadFileAsData do JUCE acrescenta ao bloco
        f.loadFileAsData (now);
        rep.check (! wroteCut && now == before && leftovers() == 0,
                   "writeTextFile com a escrita cortada: devolve falso e o arquivo de antes fica byte a byte"_t);

        // troca recusada (arquivo aberto sem liberar a troca): writeTextFile grava no lugar, como antes
        replaceForTest = [] (const juce::File&, const juce::File&) { return false; };
        const bool wroteLocked = writeTextFile (f, newText);
        replaceForTest = nullptr;
        rep.check (wroteLocked && f.loadFileAsString() == newText && leftovers() == 0,
                   "writeTextFile com a troca recusada: grava no lugar e não deixa sobra"_t);

        // a troca falha no meio (1176): writeFileChecked deixa o novo em "(recuperado)"; writeTextFile põe no lugar
        f.replaceWithText (oldText, false, false, nullptr);
        replaceForTest = [] (const juce::File&, const juce::File& target) { target.deleteFile(); return false; };
        const auto lost = writeTextChecked (f, newText);
        replaceForTest = nullptr;
        rep.check (lost.outcome == CheckedWrite::recovered && lost.recoveredAt.getFileName() == "conferido (recuperado).json"
                       && lost.recoveredAt.loadFileAsString() == newText,
                   "a troca falha no meio: o novo fica em \"(recuperado)\", nunca apagado"_t);
        lost.recoveredAt.deleteFile();

        f.replaceWithText (oldText, false, false, nullptr);
        replaceForTest = [] (const juce::File&, const juce::File& target) { target.deleteFile(); return false; };
        const bool wroteLost = writeTextFile (f, newText);
        replaceForTest = nullptr;
        rep.check (wroteLost && f.loadFileAsString() == newText && leftovers() == 0,
                   "writeTextFile com a troca falhando no meio: o texto vai para o lugar e a cópia ao lado sai"_t);

        // troca recusada e a gravação no lugar também falha (arquivo só leitura): o de antes fica, a cópia boa fica ao lado
        f.replaceWithText (oldText, false, false, nullptr);
        f.setReadOnly (true, false);
        replaceForTest = [] (const juce::File&, const juce::File&) { return false; };
        const bool wroteNowhere = writeTextFile (f, newText);
        replaceForTest = nullptr;
        f.setReadOnly (false, false);
        const auto keptCopy = folder.getChildFile ("conferido (recuperado).json");
        rep.check (! wroteNowhere && f.loadFileAsString() == oldText && keptCopy.loadFileAsString() == newText
                       && folder.findChildFiles (juce::File::findFiles, false, "conferido*(gravando*").isEmpty(),
                   "troca recusada e o lugar também não aceita: devolve falso, o de antes fica e o novo fica em \"(recuperado)\""_t);
        keptCopy.deleteFile();

        // sem nada no caminho: grava, sem sobra
        const auto fine = writeTextChecked (f, oldText);
        rep.check (fine.wasOk() && f.loadFileAsString() == oldText && leftovers() == 0, "sem problema: grava e não deixa sobra"_t);
        f.deleteFile();
    }

    //--------------------------------------------------------------------------
    rep.section ("Sobra \"(gravando ...)\" de uma gravação interrompida: fora das listas, nunca apagada sozinha"_t);
    {
        rep.check (isWriteLeftover (folder.getChildFile ("Beat (gravando 0a1b2c3d).wnl"))
                       && isWriteLeftover (folder.getChildFile ("Beat (gravando 0a1b2c3d)2.wnlcombo"))
                       && ! isWriteLeftover (folder.getChildFile ("Beat (gravando).wnl"))
                       && ! isWriteLeftover (folder.getChildFile ("Beat (gravando xyz).wnl"))
                       && ! isWriteLeftover (folder.getChildFile ("Beat.wnl")),
                   "o nome da sobra é reconhecido, e só ele"_t);

        rep.check (! isWriteLeftover (folder.getChildFile ("Voz (gravando 20261225).wnl"))
                       && isWriteLeftover (folder.getChildFile ("Voz.wnl (gravando 2026122a).tmp")),
                   "um projeto com data no nome (\"Voz (gravando 20261225).wnl\") não é sobra; o código com letra é"_t);
        bool allHaveLetter = true;
        for (int i = 0; i < 2000; ++i)
            allHaveLetter = allHaveLetter && writeTempCode().containsAnyOf ("abcdef");
        const auto tempName = writeTempFor (folder.getChildFile ("Beat.wnl"));
        rep.check (allHaveLetter && tempName.hasFileExtension ("tmp") && leftoverOriginal (tempName) == folder.getChildFile ("Beat.wnl"),
                   "o temporário novo sempre tem letra no código e termina em .tmp (o \"Abrir um autosave\" filtra *.wnl) ["_t
                       + tempName.getFileName() + "]");

        // mover sem passar por cima: o moveFileTo do JUCE apagaria o destino
        {
            const auto a = folder.getChildFile ("mover-a.txt"), b = folder.getChildFile ("mover-b.txt");
            a.replaceWithText ("a"); b.replaceWithText ("b");
            const bool refused = ! moveWithoutReplacing (a, b);
            rep.check (refused && a.loadFileAsString() == "a" && b.loadFileAsString() == "b",
                       "mover para um nome que já existe recusa e não apaga nenhum dos dois"_t);
            a.deleteFile(); b.deleteFile();
        }

        const auto root = folder.getChildFile ("sobras");
        root.deleteRecursively();
        const auto dir = root.getChildFile ("Beat");
        dir.createDirectory();
        app.run ("project.new");
        const auto beat = dir.getChildFile ("Beat.wnl");
        app.run ("project.save", args ({ { "path", beat.getFullPathName() } }));
        const auto hourAgo = juce::Time::getCurrentTime() - juce::RelativeTime::hours (1);
        const auto put = [&] (const juce::String& name, bool whole, bool old)
        {
            const auto f = dir.getChildFile (name);
            if (whole) beat.copyFileTo (f);
            else f.replaceWithText (beat.loadFileAsString().substring (0, 200), false, false, nullptr);
            if (old) f.setLastModificationTime (hourAgo);
            return f;
        };

        // um "(recuperado)" que já existe não é tocado: o novo vai para "(recuperado)(2)"
        const auto existing = dir.getChildFile ("Beat (recuperado).wnl");
        existing.replaceWithText (beat.loadFileAsString() + "\n", false, false, nullptr);
        juce::MemoryBlock existingBytes;
        existing.loadFileAsData (existingBytes);
        const auto whole = put ("Beat (gravando 0a1b2c3d).wnl", true, true);       // inteira e velha, nome da beta de 25/12
        const auto wholeNew = put ("Solo.wnl (gravando 1a2b3c4d).tmp", true, true);  // inteira e velha, nome de agora
        const auto half = put ("Meio (gravando 1234567a).wnl", false, true);        // pela metade: não é cópia inteira
        const auto fresh = put ("Nova.wnl (gravando 8765432b).tmp", true, false);   // nova: pode ser outra janela gravando
        const auto dated = put ("Voz (gravando 20261225).wnl", true, true);         // projeto do usuário com data no nome

        const auto listed = library::findProjects ({ root });
        juce::StringArray names;
        for (auto& f : listed)
            names.add (f.getFileName());
        names.sort (true);
        rep.check (names.joinIntoString ("|") == "Beat (recuperado)(2).wnl|Beat (recuperado).wnl|Beat.wnl|Solo (recuperado).wnl|Voz (gravando 20261225).wnl",
                   "a lista de projetos: sem sobras, as inteiras velhas como \"(recuperado)\", o projeto com data intacto ["_t
                       + names.joinIntoString (", ") + "]");
        juce::MemoryBlock existingNow;
        existing.loadFileAsData (existingNow);
        rep.check (existingNow == existingBytes && ! whole.exists() && ! wholeNew.exists() && dated.existsAsFile(),
                   "o \"(recuperado)\" que já existia ficou byte a byte; as inteiras saíram do nome de sobra"_t);
        rep.check (half.existsAsFile() && fresh.existsAsFile(), "a pela metade e a nova ficam onde estão, nenhuma apagada"_t);

       #if JUCE_WINDOWS
        // outra janela recuperando ao mesmo tempo (a trava entre processos é dela): esta não faz nada nesta passada
        {
            const auto busy = put ("Trava (gravando 0a1b2c3e).wnl", true, true);
            std::atomic<int> step { 0 };
            std::thread other ([&step]
            {
                juce::InterProcessLock lock ("whynot-lab-recuperar-sobras");
                const bool got = lock.enter (2000);
                step = got ? 1 : 2;
                while (step.load() < 3)
                    juce::Thread::sleep (5);
            });
            while (step.load() == 0)
                juce::Thread::sleep (5);
            const auto kept = recoverWriteLeftover (busy, [] (const juce::File&) { return true; });
            const bool skipped = step.load() == 1 && kept == juce::File() && busy.existsAsFile();
            step = 3;
            other.join();
            const auto later = recoverWriteLeftover (busy, [] (const juce::File&) { return true; });
            rep.check (skipped && later.getFileName() == "Trava (recuperado).wnl",
                       "com a trava de outra janela, a sobra fica para a próxima passada; sem ela, é recuperada"_t);
        }
       #endif

        // cadeias de efeito: a sobra não vira uma cadeia na lista
        const auto previousMix = usermix::presetsFile().getParentDirectory();
        usermix::setDataFolder (root);
        usermix::chainsFolder().createDirectory();
        beat.copyFileTo (usermix::chainsFolder().getChildFile ("Voz.wnl"));
        beat.copyFileTo (usermix::chainsFolder().getChildFile ("Voz (gravando 0a1b2c3d).wnl"));
        const auto chains = usermix::chainNames();
        usermix::setDataFolder (previousMix);
        rep.check (chains.size() == 1 && chains[0] == "Voz", "a lista de cadeias não mostra a sobra ["_t + chains.joinIntoString (", ") + "]");

        // combos: a sobra de um .wnlcombo (nome da beta de 25/12) não vira um combo. Com o arquivo do combo ao lado ela já
        // sairia como nome repetido; o caso que conta é a sobra sozinha (o combo sumiu do lugar)
        {
            const auto data = root.getChildFile ("dados");
            data.createDirectory();
            {
                library::ProjectLibrary lib ({ app.getEngine(), app.getSampleCache(), &app.getPluginCatalog(), data, {}, {}, {}, nullptr });
                lib.createCombo ("Set");
            }
            const auto set = data.getChildFile ("combos").getChildFile ("Set.wnlcombo");
            const auto leftover = set.getSiblingFile ("Set (gravando 0a1b2c3d).wnlcombo");
            set.moveFileTo (leftover);
            library::ProjectLibrary lib ({ app.getEngine(), app.getSampleCache(), &app.getPluginCatalog(), data, {}, {}, {}, nullptr });
            juce::StringArray combos;
            for (auto& c : lib.combos())
                combos.add (c.name);
            rep.check (leftover.existsAsFile() && combos.isEmpty(), "a lista de combos não mostra a sobra, nem a apaga ["_t + combos.joinIntoString (", ") + "]");
        }

        // rodízio das sobras do autosave: as 5 mais novas ficam; uma mais velha só sai com autosave inteiro mais novo
        {
            const auto autos = root.getChildFile ("autosave");
            autos.createDirectory();
            const auto now = juce::Time::getCurrentTime();
            juce::Array<juce::File> leftovers;
            for (int i = 0; i < 7; ++i)
            {
                const auto f = autos.getChildFile ("Beat - autosave " + juce::String (i) + ".wnl (gravando " + juce::String (i) + "a2b3c4d).tmp");
                f.replaceWithText ("x");
                f.setLastModificationTime (now - juce::RelativeTime::hours (7 - i));   // 0 = a mais velha
                leftovers.add (f);
            }
            const auto count = [&autos] { return autos.findChildFiles (juce::File::findFiles, false, "*(gravando*").size(); };
            const int noWhole = pruneWriteLeftovers (leftovers, juce::Time());
            const int wholeOlder = pruneWriteLeftovers (leftovers, now - juce::RelativeTime::hours (10));
            const int afterNoWhole = count();
            const int wholeNewer = pruneWriteLeftovers (leftovers, now);
            rep.check (noWhole == 0 && wholeOlder == 0 && afterNoWhole == 7 && wholeNewer == 2 && count() == 5
                           && ! leftovers[0].exists() && ! leftovers[1].exists() && leftovers[2].existsAsFile(),
                       "rodízio das sobras: sem autosave inteiro mais novo nada sai; com ele, só as mais velhas que as 5 mais novas"_t);
        }
        root.deleteRecursively();

        // atalhos: a falha ao gravar avisa (era calada)
        notices.clear();
        stopWritingAtForTest = 0;
        app.shortcutsChanged();
        stopWritingAtForTest = -1;
        const bool warnedKeys = std::any_of (notices.begin(), notices.end(), [] (auto& n) { return n.second && n.first.contains ("atalhos"_t); });
        rep.check (app.getKeyMap().getFile() != juce::File() && warnedKeys, "atalhos que não gravam: o erro aparece"_t);
    }

    //--------------------------------------------------------------------------
    rep.section ("Presets, cadeias e etiquetas com a troca falhando de vez (1176) e o tempo de gravar"_t);
    {
        const auto lostInSwap = [] (const juce::File&, const juce::File& target) { target.deleteFile(); return false; };
        const auto data = folder.getChildFile ("dados-conferidos");
        data.createDirectory();
        const auto noCopies = [&data] { return data.findChildFiles (juce::File::findFiles, true, "*(recuperado)*").isEmpty()
                                            && data.findChildFiles (juce::File::findFiles, true, "*(gravando*").isEmpty(); };

        // presets: depois de um 1176 que não passa, o preset está no arquivo que o app lê, não num "(recuperado)"
        const auto previousMix = usermix::presetsFile().getParentDirectory();
        usermix::setDataFolder (data);
        juce::String id;
        usermix::savePreset ("comp", "Antes", { { "threshold", -10.0f } }, id);
        replaceForTest = lostInSwap;
        const auto savedLost = usermix::savePreset ("comp", "Depois", { { "threshold", -20.0f } }, id);
        replaceForTest = nullptr;
        const auto names = [] { juce::StringArray n; for (auto& p : usermix::presetsFor ("comp")) n.add (p.name); return n; }();
        rep.check (savedLost.wasOk() && names.contains ("Antes") && names.contains ("Depois") && noCopies(),
                   "presets com o 1176 de vez: os dois ficam no meus-presets.json, sem cópia ao lado ["_t + names.joinIntoString (", ") + "]");

        // o tempo de gravar com 200 presets (a tela espera): meta 50 ms
        std::map<juce::String, float> params;
        for (int k = 0; k < 12; ++k)
            params["param" + juce::String (k)] = (float) k * 0.37f;
        for (int k = 0; k < 200; ++k)
            usermix::savePreset ("comp", "Preset " + juce::String (k), params, id);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto timed = usermix::savePreset ("comp", "Preset 200", params, id);
        const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
        rep.check (timed.wasOk() && ms < 50.0, "gravar com 200 presets leva "_t + juce::String (ms, 1) + " ms (meta: 50 ms)");
        usermix::setDataFolder (previousMix);

        // etiquetas: o mesmo
        auto& tags = soundtags::Store::get();
        const auto previousTags = tags.file().getParentDirectory();
        tags.setFolder (data);
        const auto sound = data.getChildFile ("som.wav");
        tags.change ({ sound }, { "antes" }, {});
        replaceForTest = lostInSwap;
        const bool taggedLost = tags.change ({ sound }, { "depois" }, {});
        replaceForTest = nullptr;
        tags.setFolder (data);   // relê do disco
        const auto labels = tags.of (sound).labels;
        rep.check (taggedLost && labels.contains ("antes") && labels.contains ("depois") && noCopies(),
                   "etiquetas com o 1176 de vez: as duas ficam no tags-sons.json, sem cópia ao lado ["_t + labels.joinIntoString (", ") + "]");

        if (previousTags != juce::File())
            tags.setFolder (previousTags);
    }

    //--------------------------------------------------------------------------
    rep.section ("Salvar: a troca falha no meio com o arquivo antigo já fora (ReplaceFile, erro 1176)"_t);
    {
        // o que o ReplaceFile sem cópia faz no erro 1176: tira o arquivo antigo e não põe o novo no lugar
        const auto lostInSwap = [] (const juce::File&, const juce::File& target) { target.deleteFile(); return false; };
        const auto f = folder.getChildFile ("Some.wnl");
        app.run ("project.new");
        app.run ("project.save", args ({ { "path", f.getFullPathName() } }));
        const auto ch = model.get().channels.front().id;
        const auto recovered = [&folder] { return folder.findChildFiles (juce::File::findFiles, false, "Some (recuperado)*.wnl"); };

        setStep (ch, 3, true);
        notices.clear();
        replaceForTest = lostInSwap;
        app.saveProjectInBackground();
        app.waitForSaves();
        replaceForTest = nullptr;

        juce::String error;
        for (auto& n : notices)
            if (n.second)
                error << n.first;

        const auto kept = folder.getChildFile ("Some (recuperado).wnl");
        rep.check (kept.existsAsFile() && stepInFile (kept, ch, 3),
                   "Ctrl+S: o arquivo antigo saiu na troca e o projeto novo ficou ao lado, em \"Some (recuperado).wnl\""_t);
        rep.check (error.contains (kept.getFullPathName()) && model.dirty,
                   "o erro diz onde o projeto está e o asterisco fica ["_t + error + "]");
        rep.check (folder.findChildFiles (juce::File::findFiles, false, "*(gravando*").isEmpty(),
                   "nenhum temporário \"(gravando ...)\" sobrou na pasta"_t);
        rep.check (app.run ("project.save").ok && stepInFile (f, ch, 3) && ! model.dirty,
                   "salvar de novo põe o projeto no lugar"_t);

        // o salvar direto, sem insistir: o mesmo caminho do autosave e de salvar como modelo
        Project direct = model.get();
        replaceForTest = lostInSwap;
        const auto r = wnl::save (direct, f, false);
        replaceForTest = nullptr;
        rep.check (r.failed() && recovered().size() == 2 && r.getErrorMessage().contains ("recuperado"_t),
                   "salvar direto (autosave, modelo): o mesmo, num segundo \"recuperado\" ["_t + r.getErrorMessage() + "]");

        // o arquivo antigo no lugar (falha comum de troca): o temporário sai e nada de "recuperado" novo
        rep.check (wnl::save (direct, f, false).wasOk(), "o arquivo volta com um salvar normal"_t);
        replaceForTest = [] (const juce::File&, const juce::File&) { return false; };
        const auto r2 = wnl::save (direct, f, false);
        replaceForTest = nullptr;
        rep.check (r2.failed() && recovered().size() == 2 && f.existsAsFile()
                       && folder.findChildFiles (juce::File::findFiles, false, "*(gravando*").isEmpty(),
                   "troca que falha com o antigo no lugar: ele fica, o temporário sai, nenhum \"recuperado\""_t);

        // disco cheio no meio da gravação do temporário: nada vai para o lugar, o .wnl de antes fica byte a byte
        juce::MemoryBlock before, after;   // o projeto aberto continua sendo o de f (o salvar direto gravou a mesma foto)
        f.loadFileAsData (before);
        setStep (ch, 11, true);
        notices.clear();
        stopWritingAtForTest = 100;
        app.saveProjectInBackground();
        app.waitForSaves();
        stopWritingAtForTest = -1;
        f.loadFileAsData (after);
        const bool warned = std::any_of (notices.begin(), notices.end(), [] (auto& n) { return n.second; });
        rep.check (after == before && model.dirty && warned,
                   "disco cheio no meio: o projeto de antes fica byte a byte, o erro aparece e o asterisco fica"_t);
        rep.check (folder.findChildFiles (juce::File::findFiles, false, "*(gravando*").isEmpty(),
                   "disco cheio no meio: o temporário pela metade sai da pasta"_t);
        rep.check (app.run ("project.save").ok && stepInFile (f, ch, 11) && ! model.dirty, "com espaço, salvar de novo grava"_t);

        for (auto& k : recovered())
            k.deleteFile();
    }

    //--------------------------------------------------------------------------
    rep.section ("Salvar fora da tela: sem perda de projeto"_t);
    {
        // fechar o app no meio do Ctrl+S: o fim do AppController espera o disco, e o arquivo sai com a foto
        const auto file = folder.getChildFile ("Meio.wnl");
        juce::String channel;
        double t0 = 0;
        {
            AppController closing (true, ctx.data);
            closing.run ("project.new");
            closing.run ("project.save", args ({ { "path", file.getFullPathName() } }));
            channel = closing.getModel().get().channels.front().id;
            closing.run ("steps.set", args ({ { "channel", channel }, { "index", 2 }, { "on", true } }));
            closing.delaySavesForTest (800);   // disco lento: o fechar chega com o Ctrl+S ainda na fila
            closing.saveProjectInBackground();
            t0 = nowMs();
        }
        const double closeMs = nowMs() - t0;
        rep.check (stepInFile (file, channel, 2) && closeMs >= 700,
                   "fechar o app no meio do Ctrl+S: o fechar esperou "_t + ms (closeMs) + " e o arquivo tem a foto");

        // disco cheio: a pasta recusa arquivo novo, como o disco sem espaço recusa o temporário
        const auto full = folder.getChildFile ("Cheio");
        full.createDirectory();
        const auto fullFile = full.getChildFile ("Cheio.wnl");
        app.run ("project.new");
        app.run ("project.save", args ({ { "path", fullFile.getFullPathName() } }));
        const auto ch = model.get().channels.front().id;
        const auto before = fullFile.loadFileAsString();
        setStep (ch, 4, true);

        const auto refuseNewFiles = [&full] (bool refuse)
        {
           #if JUCE_WINDOWS
            const auto user = juce::SystemStats::getLogonName();
            juce::StringArray a { "icacls", full.getFullPathName() };
            a.addArray (refuse ? juce::StringArray { "/deny", user + ":(WD,AD)" } : juce::StringArray { "/remove:d", user });
            juce::ChildProcess p;
            return p.start (a, 0) && p.waitForProcessToFinish (15000) && p.getExitCode() == 0;
           #else
            return full.setReadOnly (refuse, false);
           #endif
        };
        const bool denied = refuseNewFiles (true);
        const auto probe = full.getChildFile ("sonda.txt");
        const bool probeRefused = ! probe.replaceWithText ("x");
        probe.deleteFile();
        rep.check (denied && probeRefused, "disco cheio simulado: a pasta recusa arquivo novo"_t);

        notices.clear();
        rep.check (app.saveProjectInBackground().wasOk(), "Ctrl+S com o disco cheio volta na hora"_t);
        app.makeAutosaveDue();
        app.serviceAutosave (true);   // o autosave junto não pode piorar nada
        app.waitForSaves();
        const bool warned = std::any_of (notices.begin(), notices.end(), [] (auto& n) { return n.second; });
        Project reloaded;
        rep.check (warned && model.dirty, "disco cheio: aviso de erro e o asterisco fica"_t);
        rep.check (fullFile.loadFileAsString() == before && wnl::load (fullFile, reloaded).wasOk(),
                   "disco cheio: o arquivo de antes ficou inteiro e abre"_t);

        refuseNewFiles (false);
        rep.check (app.run ("project.save").ok && ! model.dirty && stepInFile (fullFile, ch, 4),
                   "com espaço de volta, salvar grava o que estava na tela"_t);

        // autosave junto do Ctrl+S, nas duas ordens: o projeto fica no arquivo dele, com tudo, e o autosave abre
        const auto both = folder.getChildFile ("Junto.wnl");
        app.run ("project.new");
        app.run ("project.save", args ({ { "path", both.getFullPathName() } }));
        const auto bc = model.get().channels.front().id;
        setStep (bc, 6, true);
        app.saveProjectInBackground();
        app.makeAutosaveDue();
        const auto auto1 = app.serviceAutosave (true);
        setStep (bc, 8, true);
        app.makeAutosaveDue();
        const auto auto2 = app.serviceAutosave (true);
        app.saveProjectInBackground();
        app.waitForSaves();
        rep.check (stepInFile (both, bc, 6) && stepInFile (both, bc, 8) && ! model.dirty && model.file == both,
                   "autosave e Ctrl+S juntos: o projeto tem as duas mudanças, continua no arquivo dele e sem asterisco"_t);
        rep.check (auto1.existsAsFile() && stepInFile (auto1, bc, 6) && auto2 == juce::File(),
                   "Ctrl+S e depois autosave: o autosave gravou e abre; o segundo, com o primeiro na fila, não empilhou"_t);

        // a outra ordem: autosave e depois Ctrl+S, sem nada pendente
        setStep (bc, 9, true);
        app.makeAutosaveDue();
        const auto auto3 = app.serviceAutosave (true);
        app.saveProjectInBackground();
        app.waitForSaves();
        rep.check (auto3.existsAsFile() && stepInFile (auto3, bc, 9) && stepInFile (both, bc, 9) && ! model.dirty && model.file == both,
                   "autosave e depois Ctrl+S: os dois gravaram, o projeto no arquivo dele e sem asterisco"_t);
        rep.check (folder.findChildFiles (juce::File::findFiles, false, "*temp*").isEmpty(),
                   "nenhum temporário ficou na pasta"_t);
    }

    //--------------------------------------------------------------------------
    rep.section ("Abrir fora da tela (N5)"_t);
    {
        const auto a = folder.getChildFile ("AbrirA.wnl");
        const auto b = folder.getChildFile ("AbrirB.wnl");
        app.run ("project.new");
        const auto chA = model.get().channels.front().id;
        setStep (chA, 1, true);
        app.run ("project.save", args ({ { "path", a.getFullPathName() } }));
        app.run ("project.new");
        setStep (model.get().channels.front().id, 2, true);
        app.run ("project.save", args ({ { "path", b.getFullPathName() } }));

        bool called = false;
        auto got = juce::Result::fail ("nada");
        app.openProjectInBackground (a, [&] (const juce::Result& r) { got = r; called = true; });
        rep.check (model.file == b && ! called, "abrir pela tela volta na hora; o projeto ainda é o de antes"_t);
        app.waitForSaves();
        rep.check (called && got.wasOk() && model.file == a && ! model.dirty && stepInFile (a, chA, 1),
                   "terminada a leitura, o projeto aberto é o pedido, sem asterisco"_t);

        auto first = juce::Result::ok(), second = juce::Result::fail ("nada");
        app.openProjectInBackground (b, [&] (const juce::Result& r) { first = r; });
        app.openProjectInBackground (a, [&] (const juce::Result& r) { second = r; });
        app.waitForSaves();
        rep.check (first.failed() && second.wasOk() && model.file == a, "dois abrir seguidos: vale o último, o primeiro não troca"_t);
        rep.check (stepInModel (model.get(), chA, 1) && ! stepInModel (model.get(), chA, 2),
                   "dois abrir seguidos: o projeto é só o último, sem nada do primeiro"_t);

        // abrir logo depois do Ctrl+S: o salvar grava no arquivo dele, e só depois o outro projeto entra
        setStep (chA, 3, true);
        app.saveProjectInBackground();
        auto third = juce::Result::fail ("nada");
        app.openProjectInBackground (b, [&] (const juce::Result& r) { third = r; });
        app.waitForSaves();
        rep.check (third.wasOk() && stepInFile (a, chA, 3) && model.file == b,
                   "abrir logo depois do Ctrl+S: o projeto de antes foi gravado inteiro e só depois trocou"_t);

        auto missing = juce::Result::ok();
        app.openProjectInBackground (folder.getChildFile ("Nao existe.wnl"), [&] (const juce::Result& r) { missing = r; });
        app.waitForSaves();
        rep.check (missing.failed() && model.file == b, "abrir arquivo que não existe: erro e o projeto fica"_t);

        // falha ao ler: o projeto aberto fica inteiro, com o que estava na tela
        const auto chB = model.get().channels.front().id;
        setStep (chB, 10, true);
        const auto shown = model.get();
        const auto broken = folder.getChildFile ("Quebrado.wnl");
        broken.replaceWithText ("{ isto não é um projeto");
        auto unreadable = juce::Result::ok();
        app.openProjectInBackground (broken, [&] (const juce::Result& r) { unreadable = r; });
        app.waitForSaves();
        rep.check (unreadable.failed() && model.file == b && model.get() == shown && model.dirty,
                   "arquivo estragado: erro, e o projeto aberto ficou igual e ainda com o asterisco"_t);

        // mexeu no projeto aberto durante a leitura do outro: não troca (a edição não some sem aviso)
        auto edited = juce::Result::ok();
        app.delaySavesForTest (200);
        app.openProjectInBackground (a, [&] (const juce::Result& r) { edited = r; });
        setStep (chB, 11, true);
        app.waitForSaves();
        rep.check (edited.failed() && edited.getErrorMessage().contains ("mexeu"_t) && model.file == b
                       && stepInModel (model.get(), chB, 11) && model.dirty,
                   "mexer durante o abrir: não troca, avisa, e a edição continua na tela com o asterisco"_t);
        app.run ("project.save");

        // tocar durante o abrir: a música segue enquanto lê, e a troca para o transporte
        app.play();
        const bool playing = app.isPlaying();
        auto whilePlaying = juce::Result::fail ("nada");
        app.delaySavesForTest (200);
        app.openProjectInBackground (a, [&] (const juce::Result& r) { whilePlaying = r; });
        const bool stillPlaying = app.isPlaying();
        app.waitForSaves();
        rep.check (stillPlaying == playing && whilePlaying.wasOk() && model.file == a && ! app.isPlaying(),
                   "tocar durante o abrir: não para enquanto lê; na troca para e abre o pedido"_t);

        // fechar a janela (o app) durante o abrir: não troca no meio do fechar e nada é gravado por cima
        const auto aBefore = a.loadFileAsString();
        bool doneOnClose = false;
        auto onClose = juce::Result::ok();
        {
            AppController closing (true, ctx.data);
            closing.run ("project.new");
            closing.delaySavesForTest (300);
            closing.openProjectInBackground (a, [&] (const juce::Result& r) { onClose = r; doneOnClose = true; });
        }
        rep.check (doneOnClose && onClose.failed() && a.loadFileAsString() == aBefore,
                   "fechar o app durante o abrir: o abrir desiste, avisa a volta e o arquivo fica intacto"_t);

        auto overtaken = juce::Result::ok();
        app.delaySavesForTest (300);
        app.openProjectInBackground (a, [&] (const juce::Result& r) { overtaken = r; });
        app.run ("project.new");
        rep.check (overtaken.failed() && model.file != a, "novo projeto pedido depois: o abrir que estava na fila não troca"_t);

        //----------------------------------------------------------------------
        // Revisão da #250: o modelo nunca troca com volta de salvar, autosave ou gravação pendente
        const auto bBefore = b.loadFileAsString();
        auto aGood = a.loadFileAsString();
        // cada caso começa do A e do B certos: um defeito num caso não esconde os seguintes
        const auto openA = [&]
        {
            if (! stepInFile (a, chA, 1))
                a.replaceWithText (aGood, false, false, nullptr);   // sem trocar \n por \r\n: a comparação é byte a byte

            if (b.loadFileAsString() != bBefore)
                b.replaceWithText (bBefore, false, false, nullptr);

            app.run ("project.open", args ({ { "path", a.getFullPathName() } }));
            const bool ok = model.file == a && stepInModel (model.get(), chA, 1);
            aGood = ok ? a.loadFileAsString() : aGood;
            rep.check (ok, "abre o A para o próximo caso da revisão"_t);
            return ok;
        };

        // 1. abrir B e Ctrl+S no A antes de B terminar: o A fica no arquivo dele, B intacto, e o Ctrl+S seguinte não troca nada
        if (openA())
        {
            setStep (chA, 5, true);
            app.delaySavesForTest (200);
            auto r = juce::Result::ok();
            app.openProjectInBackground (b, [&] (const juce::Result& x) { r = x; });
            app.saveProjectInBackground();
            app.waitForSaves();
            rep.check (r.failed() && r.getErrorMessage().contains ("salvar"_t) && model.file == a && stepInModel (model.get(), chA, 5)
                           && stepInFile (a, chA, 5) && b.loadFileAsString() == bBefore && ! model.dirty,
                       "abrir B e Ctrl+S no A no meio: não troca, avisa, A gravado no arquivo dele e B intacto"_t);
            setStep (chA, 7, true);
            app.run ("project.save");
            rep.check (stepInFile (a, chA, 7) && b.loadFileAsString() == bBefore,
                       "o Ctrl+S seguinte grava o A no A, e o B continua intacto"_t);

            // o mesmo com o project.save da IA (síncrono)
            setStep (chA, 5, false);
            app.delaySavesForTest (200);
            auto rs = juce::Result::ok();
            app.openProjectInBackground (b, [&] (const juce::Result& x) { rs = x; });
            const bool savedSync = app.run ("project.save").ok;
            rep.check (savedSync && rs.failed() && model.file == a && ! stepInFile (a, chA, 5) && stepInModel (model.get(), chA, 7)
                           && b.loadFileAsString() == bBefore,
                       "abrir B e project.save da IA no meio: não troca, o A gravado no A, B intacto"_t);
        }

        // 2 (e ajuste 3 da segunda leitura). Autosave de rotina durante a leitura: espera, a troca acontece, e o
        // autosave volta a contar depois (antes entrava na fila e recusava a troca com um aviso falso)
        if (openA())
        {
            setStep (chA, 12, true);
            app.run ("project.save");
            app.delaySavesForTest (200);
            auto r = juce::Result::fail ("nada");
            app.openProjectInBackground (b, [&] (const juce::Result& x) { r = x; });
            rep.check (app.isSaving() && ! app.isOnlyOpening(), "com um salvar na fila, a espera do fechar diz \"salvando\""_t);
            app.makeAutosaveDue();
            const auto during = app.serviceAutosave (true);
            app.waitForSaves();
            rep.check (during == juce::File() && r.wasOk() && model.file == b,
                       "autosave de rotina durante a leitura: espera, e o abrir troca sem aviso falso"_t);
            setStep (model.get().channels.front().id, 13, true);
            const auto after = app.serviceAutosave (true);   // sem makeAutosaveDue: o prazo ficou vencido
            app.waitForSaves();
            rep.check (after.existsAsFile() && after.getFileName().startsWith ("AbrirB"),
                       "depois da troca o autosave volta a contar e grava o projeto novo"_t);
            app.run ("project.save");   // B com o passo 13: o B de antes volta no openA do próximo caso
        }

        // ajuste 1: só a leitura na fila: a espera do fechar diz "abrindo", não "salvando"
        if (openA())
        {
            app.openProjectInBackground (b, {});
            rep.check (app.isOnlyOpening(), "só a leitura na fila: a espera não diz que está gravando"_t);
            app.cancelOpening ("cancelado"_t);
            app.waitForSaves();
        }

        // 3. gravação começada durante a leitura: não troca (a troca jogaria o take fora)
        if (auto* rec = app.recorder(); rec != nullptr && openA())
        {
            const auto voz = app.run ("mixer.addTrack", args ({ { "name", "Voz abrir" } })).value["track"].toString();
            app.run ("record.setCountIn", args ({ { "bars", 0 } }));
            app.run ("record.arm", args ({ { "track", voz } }));
            rec->simulateDevice (48000.0, 128, 352);
            app.run ("project.save");
            app.run ("transport.record", args ({ { "on", true } }));
            app.delaySavesForTest (200);
            auto r = juce::Result::ok();
            app.openProjectInBackground (b, [&] (const juce::Result& x) { r = x; });
            app.run ("transport.play");
            const bool recordingNow = rec->isRecording();
            app.waitForSaves();
            rep.check (recordingNow && r.failed() && r.getErrorMessage().contains ("Gravando"_t) && model.file == a && rec->isRecording(),
                       "gravar durante a leitura do B: não troca, avisa, e a gravação continua"_t);
            app.run ("transport.stop");
            app.run ("transport.record", args ({ { "on", false } }));
            app.run ("record.arm", args ({ { "track", voz }, { "on", false } }));
            app.run ("project.save");
        }
        else
            rep.check (app.recorder() != nullptr, "o app tem gravador para o teste de gravar durante o abrir"_t);

        // 4. knob do plugin girado na janela durante a leitura: conta como edição, não troca
        {
            juce::String synthId;
            const auto listed = app.run ("plugins.list");

            if (auto* list = listed.value["plugins"].getArray())
                for (auto& d : *list)
                    if (d["name"].toString() == "WHYNOT Teste Synth")
                        synthId = d["id"];

            const bool okA = openA();
            const auto added = app.run ("channel.addPlugin", args ({ { "plugin", synthId } }));
            const auto channel = added.value["channel"].toString();
            auto* plugin = app.getProjector().instrumentFor (channel);
            auto* instance = app.channelPlugin (channel);

            if (okA && synthId.isNotEmpty() && plugin != nullptr && instance != nullptr)
            {
                app.setPluginWindowFactory ([] (te::Plugin&) { return std::unique_ptr<juce::Component>(); });
                app.run ("project.save");
                app.getEngine().getUIBehaviour().createPluginWindow (*plugin->windowState);   // a janela abre depois do salvar
                app.delaySavesForTest (200);
                auto r = juce::Result::ok();
                app.openProjectInBackground (b, [&] (const juce::Result& x) { r = x; });

                for (auto* p : instance->getParameters())   // o knob girado na janela, sem comando nenhum
                    p->setValueNotifyingHost (p->getValue() < 0.5f ? 0.8f : 0.2f);

                app.waitForSaves();
                rep.check (r.failed() && r.getErrorMessage().contains ("mexeu"_t) && model.file == a && model.dirty,
                           "knob do plugin girado durante a leitura do B: não troca, avisa, e fica o asterisco"_t);

                // ajuste 2: knob girado antes do pedido (com o seletor de arquivo aberto) não recusa a abertura
                app.run ("project.save");
                app.getEngine().getUIBehaviour().createPluginWindow (*plugin->windowState);
                for (auto* p : instance->getParameters())
                    p->setValueNotifyingHost (p->getValue() < 0.5f ? 0.8f : 0.2f);

                auto before = juce::Result::fail ("nada");
                app.openProjectInBackground (b, [&] (const juce::Result& x) { before = x; });
                app.waitForSaves();
                rep.check (before.wasOk() && model.file == b,
                           "knob girado antes do pedido de abrir: entra na conta antes, e o abrir troca"_t);
                openA();
                app.setPluginWindowFactory (nullptr);
                app.run ("channel.remove", args ({ { "channel", channel } }));
                app.run ("project.save");
            }
            else
                rep.check (false, "plugin de teste para o knob durante o abrir"_t);
        }

        // 5. leitura que lança: erro, e o projeto aberto fica (antes abria um projeto vazio com o nome do B)
        if (openA())
        {
            const auto shownA = model.get();
            app.throwInNextOpenForTest();
            auto r = juce::Result::ok();
            app.openProjectInBackground (b, [&] (const juce::Result& x) { r = x; });
            app.waitForSaves();
            rep.check (r.failed() && model.file == a && model.get() == shownA,
                       "leitura que lança: erro, e o projeto aberto ficou igual"_t);
        }

        // ajuste 4: caixa aberta sobre o A (versão mais nova, template, limpar, importar MIDI) e respondida depois:
        // a caixa chama cancelOpening, e a resposta (salvar) grava o A no A, não o B
        if (openA())
        {
            setStep (chA, 14, true);
            app.delaySavesForTest (200);
            auto r = juce::Result::ok();
            app.openProjectInBackground (b, [&] (const juce::Result& x) { r = x; });
            app.cancelOpening ("A abertura foi cancelada: abra de novo."_t);   // o que askNewerAppSave e as outras caixas chamam
            app.waitForSaves();
            const auto answered = app.run ("project.save");   // a resposta "Salvar por cima"
            rep.check (r.failed() && model.file == a, "caixa sobre o A durante a leitura do B: o abrir desiste e o A fica ("_t
                                                          + r.getErrorMessage() + ", " + model.file.getFileName() + ")");
            rep.check (answered.ok && stepInFile (a, chA, 14), "a resposta da caixa salva o A no A ("_t + answered.error + ")");
            rep.check (b.loadFileAsString() == bBefore, "e o B fica intacto"_t);
        }

        // 6 e 7. fechar a janela ou "Salvar como" durante a leitura: a tela chama cancelOpening, e a espera não troca
        if (openA())
        {
            app.delaySavesForTest (200);
            auto r = juce::Result::ok();
            app.openProjectInBackground (b, [&] (const juce::Result& x) { r = x; });
            app.cancelOpening ("fechou"_t);
            app.waitForSaves();
            rep.check (r.failed() && r.getErrorMessage() == "fechou" && model.file == a && stepInModel (model.get(), chA, 1),
                       "fechar ou \"Salvar como\" durante a leitura: não troca e a volta diz o motivo"_t);
        }
    }

    //--------------------------------------------------------------------------
    rep.section ("Salvar fora da tela: tempo de tela parada no projeto grande"_t);
    {
        const auto big = ctx.work.getChildFile ("fluidez").getChildFile ("Grande.wnl");

        if (! big.existsAsFile() || ! app.run ("project.open", args ({ { "path", big.getFullPathName() } })).ok)
        {
            rep.check (false, "o projeto grande da seção de fluidez existe"_t);
        }
        else
        {
            const auto channel = model.get().channels.front().id;
            std::vector<double> waitAll, photo, autoWait, autoPhoto;
            int autosavesWritten = 0;

            // cada medida precisa de uma edição nova (o autosave sem edição não grava): o passo vira a cada vez
            app.stop();
            bool on = false;
            setStep (channel, 15, false);
            const auto flip = [&] { on = ! on; setStep (channel, 15, on); };

            for (int i = 0; i < 7; ++i)
            {
                flip();
                auto t0 = nowMs();
                app.run ("project.save");   // antes: a tela espera o disco
                waitAll.push_back (nowMs() - t0);

                flip();
                t0 = nowMs();
                app.saveProjectInBackground();   // depois: só a foto
                photo.push_back (nowMs() - t0);
                app.waitForSaves();

                flip();
                app.makeAutosaveDue();
                t0 = nowMs();
                autosavesWritten += app.serviceAutosave (false) != juce::File() ? 1 : 0;
                autoWait.push_back (nowMs() - t0);

                flip();
                app.makeAutosaveDue();
                t0 = nowMs();
                autosavesWritten += app.serviceAutosave (true) != juce::File() ? 1 : 0;
                autoPhoto.push_back (nowMs() - t0);
                app.waitForSaves();
                // hora de cada rodada: cruza com a carga da máquina medida por fora
                rep.lines.add ("    rodada " + juce::String (i + 1) + " " + juce::Time::getCurrentTime().toString (false, true, true, true)
                               + ": Ctrl+S " + ms (waitAll.back()) + " -> " + ms (photo.back())
                               + ", autosave " + ms (autoWait.back()) + " -> " + ms (autoPhoto.back()));
            }

            rep.check (autosavesWritten == 14, "as 14 medidas de autosave gravaram de verdade: "_t + juce::String (autosavesWritten));
            const double a = median (waitAll), b = median (photo), c = median (autoWait), d = median (autoPhoto);
            rep.check (b < a, "Ctrl+S no projeto grande: tela parada "_t + ms (a) + " esperando o disco, " + ms (b) + " fora da tela");
            rep.check (d < c, "autosave no projeto grande: tela parada "_t + ms (c) + " esperando o disco, " + ms (d) + " fora da tela");

            // abrir (N5): antes, a leitura inteira na tela; depois, a tela só para na volta da chamada e na troca
            std::vector<double> openAll, openSwap;

            for (int i = 0; i < 5; ++i)
            {
                auto t0 = nowMs();
                app.openProject (big);
                openAll.push_back (nowMs() - t0);

                t0 = nowMs();
                app.openProjectInBackground (big);
                const double call = nowMs() - t0;

                while (app.isSaving())   // a leitura na fila; a tela estaria livre aqui
                    juce::Thread::sleep (5);

                t0 = nowMs();
                app.waitForSaves();   // entrega a troca, que roda na tela
                openSwap.push_back (call + nowMs() - t0);
                rep.lines.add ("    abrir " + juce::String (i + 1) + " " + juce::Time::getCurrentTime().toString (false, true, true, true)
                               + ": " + ms (openAll.back()) + " -> " + ms (openSwap.back()));
            }

            const double e = median (openAll), f = median (openSwap);
            rep.check (f < e && model.file == big,
                       "abrir o projeto grande: tela parada "_t + ms (e) + " lendo na tela, " + ms (f) + " só na troca");
        }
    }

    app.onNotice = previousNotice;
}

} // namespace whynot::selftest
