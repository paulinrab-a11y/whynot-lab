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

        {
            // outro programa com o arquivo aberto (sem dividir): a troca no fim falha
            juce::FileInputStream holder (file);
            rep.check (app.saveProjectInBackground().wasOk(), "Ctrl+S com o arquivo preso volta na hora"_t);

            while (app.isSaving())
                juce::Thread::sleep (20);
        }

        app.waitForSaves();
        const bool warned = std::any_of (notices.begin(), notices.end(), [] (auto& n) { return n.second; });
        rep.check (warned, "o erro de disco aparece como aviso de erro"_t);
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

            for (int i = 0; i < 7; ++i)
            {
                setStep (channel, 13, i % 2 == 0);
                auto t0 = nowMs();
                app.run ("project.save");   // antes: a tela espera o disco
                waitAll.push_back (nowMs() - t0);

                setStep (channel, 13, i % 2 != 0);
                t0 = nowMs();
                app.saveProjectInBackground();   // depois: só a foto
                photo.push_back (nowMs() - t0);
                app.waitForSaves();

                setStep (channel, 15, i % 2 == 0);
                app.makeAutosaveDue();
                t0 = nowMs();
                app.serviceAutosave (false);
                autoWait.push_back (nowMs() - t0);

                setStep (channel, 15, i % 2 != 0);
                app.makeAutosaveDue();
                t0 = nowMs();
                app.serviceAutosave (true);
                autoPhoto.push_back (nowMs() - t0);
                app.waitForSaves();
                // hora de cada rodada: cruza com a carga da máquina medida por fora
                rep.lines.add ("    rodada " + juce::String (i + 1) + " " + juce::Time::getCurrentTime().toString (false, true, true, true)
                               + ": Ctrl+S " + ms (waitAll.back()) + " -> " + ms (photo.back())
                               + ", autosave " + ms (autoWait.back()) + " -> " + ms (autoPhoto.back()));
            }

            const double a = median (waitAll), b = median (photo), c = median (autoWait), d = median (autoPhoto);
            rep.check (b < a, "Ctrl+S no projeto grande: tela parada "_t + ms (a) + " esperando o disco, " + ms (b) + " fora da tela");
            rep.check (d < c, "autosave no projeto grande: tela parada "_t + ms (c) + " esperando o disco, " + ms (d) + " fora da tela");
        }
    }

    app.onNotice = previousNotice;
}

} // namespace whynot::selftest
