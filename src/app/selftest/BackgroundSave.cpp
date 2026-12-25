// Autoteste do salvar fora da tela (fluidez N3 e N4, 23/12): o Ctrl+S tira a foto e volta na hora, o disco fica na
// fila. Confere a foto fiel, a troca atômica, o aviso de erro de disco, o fechar que espera, dois salvamentos que não
// se cruzam e o asterisco que só sai depois de gravar. Mede a tela parada antes (salvar esperando o disco) e depois
// (só a foto), no projeto grande da seção de fluidez.

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"

#include <algorithm>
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
        }
    }

    app.onNotice = previousNotice;
}

} // namespace whynot::selftest
