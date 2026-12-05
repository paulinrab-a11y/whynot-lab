// Autoteste da atualização automática (05/12, src/app/Updater.h). Tudo com uma release falsa numa pasta (o mesmo
// desenho do GitHub: <pasta>/manifesto.json e <pasta>/<tag>/<sha256>), sem rede:
// - caminhos e manifestos fora do combinado são recusados (.., unidade, barra invertida, pasta .atualizacao, sha);
// - só baixa o que mudou (o arquivo igual nem existe na release falsa: se o app pedisse, falharia);
// - um arquivo adulterado (SHA-256 errado) para tudo antes de mexer na pasta do app;
// - a troca leva o exe novo e não apaga nada: nem o que saiu da release (o piano, numa release sem ele), nem o que
//   não é dela (projeto, atalhos);
// - uma falha no meio da troca volta tudo como estava.

#include "SelfTestKit.h"

#include "../Updater.h"

namespace whynot::selftest
{

void runUpdateSelfTest (SelfTestContext& ctx)
{
    using namespace update;
    auto& rep = ctx.rep;
    rep.section ("Atualização automática: manifesto, só o que mudou, SHA-256, troca e volta atrás (05/12)"_t);

    // caminhos
    for (auto* ok : { "WHYNOT LAB.exe", "Bibliotecas/WHYNOT Piano/C4.flac", "LEIA-ME.txt" })
        rep.check (isSafePath (ok), "caminho aceito: "_t + ok);

    for (auto* bad : { "", "../fora.txt", "a/../../b", "C:/Windows/x.dll", "C:x", "\\\\servidor\\x", "/raiz", "a\\b", "a//b",
                       ".atualizacao/baixando/x", "manifesto.json", "CON", "pasta/nul.txt", "fim.", "a/b ", "x\ny" })
        rep.check (! isSafePath (bad), "caminho recusado: \""_t + juce::String (bad).replace ("\n", "\\n") + "\"");

    rep.check (isValidTag ("beta-2026-12-10") && isValidTag ("v0.3.0") && ! isValidTag ("../x") && ! isValidTag ("a/b") && ! isValidTag (""),
               "tags: só letras, números, ponto, hífen e sublinhado"_t);

    // pastas: o app instalado, a release falsa e o que é da pessoa (fora e dentro da pasta do app)
    const auto root = ctx.work.getChildFile ("atualizacao");
    root.deleteRecursively();
    const auto appDir = root.getChildFile ("app");
    const auto release = root.getChildFile ("release");
    const auto project = root.getChildFile ("Musicas/beat.wnl/projeto.json");
    const auto shortcuts = appDir.getChildFile ("config/atalhos.json");

    auto put = [] (const juce::File& f, const juce::String& text)
    {
        f.getParentDirectory().createDirectory();
        f.replaceWithText (text);
        return f;
    };
    auto entry = [] (const juce::File& f, const juce::String& path, const juce::String& tag)
    {
        return Entry { path, f.getSize(), sha256Of (f), tag };
    };
    // guarda o arquivo na release falsa como o GitHub guarda: <tag>/<sha256>
    auto publish = [&] (const Entry& e, const juce::String& text) { put (release.getChildFile (e.tag).getChildFile (e.sha256), text); };
    auto text = [&] (const juce::String& path) { return appDir.getChildFile (path).loadFileAsString(); };
    auto localVersion = [&] { Manifest m; return readLocal (appDir, m).wasOk() ? m.version : juce::String(); };

    Manifest v1 { "v1", { entry (put (appDir.getChildFile ("WHYNOT LAB.exe"), "exe v1"), "WHYNOT LAB.exe", "v1"),
                          entry (put (appDir.getChildFile ("Bibliotecas/p/a.txt"), "piano"), "Bibliotecas/p/a.txt", "v1"),
                          entry (put (appDir.getChildFile ("velho.txt"), "sai na v2"), "velho.txt", "v1") } };
    localManifestFile (appDir).replaceWithText (toJson (v1));
    put (project, "{ meu beat }");
    put (shortcuts, "{ meus atalhos }");

    // manifesto: o que o app grava ele lê de volta; o que foge do combinado é recusado inteiro
    {
        Manifest back;
        rep.check (parseManifest (toJson (v1), back).wasOk() && back.version == "v1" && back.files.size() == 3
                       && back.files[1].path == "Bibliotecas/p/a.txt" && back.files[1].size == 5,
                   "o manifesto gravado volta igual"_t);

        auto broken = [&] (const juce::String& from, const juce::String& to)
        {
            Manifest m;
            const auto json = toJson (v1);
            jassert (json.contains (from));
            return parseManifest (json.replace (from, to), m).failed();
        };
        rep.check (broken ("velho.txt", "../velho.txt"), "manifesto com caminho para fora da pasta é recusado"_t);
        rep.check (broken (v1.files[0].sha256, "abc"), "manifesto com sha256 inválido é recusado"_t);
        rep.check (broken (v1.files[0].sha256, v1.files[0].sha256.toUpperCase()), "manifesto com sha256 em maiúsculas é recusado"_t);
        rep.check (broken ("\"formato\": 1", "\"formato\": 2"), "manifesto de formato desconhecido é recusado"_t);
        rep.check (broken ("velho.txt", "WHYNOT LAB.exe"), "manifesto com caminho repetido é recusado"_t);
        rep.check (broken ("WHYNOT LAB.exe", "outro.exe"), "manifesto sem o WHYNOT LAB.exe é recusado"_t);
        rep.check (broken ("\"v1\"", "\"../v1\""), "manifesto com versão ou tag inválida é recusado"_t);
    }

    // a v2: exe novo, piano igual (fica na release v1, que a release falsa nem tem), um arquivo novo e um que sai dela
    const auto made = root.getChildFile ("feitos");
    Manifest v2 { "v2", { entry (put (made.getChildFile ("exe"), "exe v2"), "WHYNOT LAB.exe", "v2"),
                          v1.files[1],
                          entry (put (made.getChildFile ("novo"), "chegou na v2"), "Bibliotecas/novo.txt", "v2") } };
    put (release.getChildFile ("manifesto.json"), toJson (v2));
    publish (v2.files[2], "chegou na v2");

    const auto plan = makePlan (v1, v2, appDir);
    rep.check (plan.toDownload.size() == 2 && plan.toDownload[0].path == "WHYNOT LAB.exe" && plan.toDownload[1].path == "Bibliotecas/novo.txt"
                   && plan.bytes == 6 + 12,
               "o plano baixa só o que mudou (exe e o arquivo novo, 18 bytes): "_t
                   + juce::String ((int) plan.toDownload.size()) + " arquivo(s), " + juce::String (plan.bytes) + " bytes");

    // exe adulterado na release (mesmo tamanho): a conferência para tudo, e a pasta do app fica como estava
    publish (v2.files[0], "exe vX");
    {
        auto source = folderSource (release);
        const auto r = download (plan, *source, appDir);
        rep.check (r.failed() && r.getErrorMessage().contains ("SHA-256"), "o exe adulterado é recusado pelo SHA-256: "_t + r.getErrorMessage());
        rep.check (runFromFolder (release, appDir) == 2, "--atualizar-de com o exe adulterado sai com erro (2)"_t);
        rep.check (text ("WHYNOT LAB.exe") == "exe v1" && text ("velho.txt") == "sai na v2" && localVersion() == "v1"
                       && ! appDir.getChildFile ("Bibliotecas/novo.txt").exists(),
                   "com o exe recusado, nada da pasta do app mudou"_t);
        const auto staged = appDir.getChildFile (".atualizacao/baixando");
        rep.check (! staged.getChildFile (v2.files[0].sha256).exists() && staged.findChildFiles (juce::File::findFiles, false, "*.parcial").isEmpty(),
                   "o arquivo recusado não fica guardado"_t);
        rep.check (installStaged (appDir).failed() && text ("WHYNOT LAB.exe") == "exe v1",
                   "sem tudo baixado e conferido, instalar não troca nada"_t);

        // maior do que o manifesto diz: para no meio, sem baixar o resto
        publish (v2.files[0], "exe v2, mas bem maior do que devia");
        const auto big = download (plan, *source, appDir);
        rep.check (big.failed() && text ("WHYNOT LAB.exe") == "exe v1", "o arquivo maior que o manifesto é recusado: "_t + big.getErrorMessage());
    }

    // a release certa
    publish (v2.files[0], "exe v2");
    rep.check (runFromFolder (release, appDir) == 0, "--atualizar-de instala a v2 (0)"_t);
    rep.check (text ("WHYNOT LAB.exe") == "exe v2" && text ("Bibliotecas/novo.txt") == "chegou na v2" && text ("Bibliotecas/p/a.txt") == "piano"
                   && text ("velho.txt") == "sai na v2" && localVersion() == "v2",
               "depois da troca: exe novo, arquivo novo, piano igual, o que saiu da release continua lá e o manifesto diz v2"_t);
    rep.check (project.loadFileAsString() == "{ meu beat }" && shortcuts.loadFileAsString() == "{ meus atalhos }",
               "o projeto e os atalhos (fora da release) não foram tocados"_t);
    rep.check (! appDir.getChildFile (".atualizacao/baixando").exists(), "o que foi baixado sai depois de instalar"_t);
    const auto backups = appDir.getChildFile (".atualizacao").findChildFiles (juce::File::findDirectories, false, "antigo-*");
    rep.check (backups.size() == 1 && backups[0].getChildFile ("WHYNOT LAB.exe").loadFileAsString() == "exe v1",
               "o exe antigo fica guardado até a próxima partida"_t);
    cleanup (appDir);
    rep.check (appDir.getChildFile (".atualizacao").findChildFiles (juce::File::findDirectories, false, "antigo-*").isEmpty(),
               "a limpeza da partida apaga a cópia antiga"_t);
    rep.check (runFromFolder (release, appDir) == 1, "rodar de novo não tem nada a fazer (1)"_t);

    // a v3 falha no meio da troca (onde ela quer uma pasta há um arquivo): volta tudo
    Manifest v3 { "v3", { entry (put (made.getChildFile ("exe3"), "exe v3"), "WHYNOT LAB.exe", "v3"),
                          v2.files[1], v2.files[2],
                          entry (put (made.getChildFile ("trava"), "não entra"), "ocupado/x.txt", "v3") } };
    put (release.getChildFile ("manifesto.json"), toJson (v3));
    publish (v3.files[0], "exe v3");
    publish (v3.files[3], "não entra");
    put (appDir.getChildFile ("ocupado"), "um arquivo onde a v3 quer uma pasta");

    rep.check (runFromFolder (release, appDir) == 2, "a v3 que não cabe na pasta sai com erro (2)"_t);
    rep.check (text ("WHYNOT LAB.exe") == "exe v2" && localVersion() == "v2" && text ("Bibliotecas/novo.txt") == "chegou na v2"
                   && text ("ocupado") == "um arquivo onde a v3 quer uma pasta",
               "com a falha no meio, o exe e o manifesto da v2 voltaram"_t);

    // um manifesto remoto que tenta escrever fora da pasta nem começa
    put (release.getChildFile ("manifesto.json"), toJson (v3).replace ("ocupado/x.txt", "../fora.txt"));
    rep.check (runFromFolder (release, appDir) == 2 && ! root.getChildFile ("fora.txt").exists() && text ("WHYNOT LAB.exe") == "exe v2",
               "o manifesto com ../ é recusado antes de baixar"_t);

    // cópia de desenvolvimento (sem manifesto ao lado do exe): sem atualização automática
    Manifest none;
    rep.check (readLocal (root.getChildFile ("sem-manifesto"), none).failed(), "sem manifesto.json, a cópia é de desenvolvimento"_t);
    rep.check (githubFileUrl (v2.files[0]) == "https://github.com/paulinrab-a11y/whynot-lab/releases/download/v2/" + v2.files[0].sha256,
               "o endereço do arquivo é sempre o das Releases do projeto, em HTTPS"_t);

    root.deleteRecursively();
}

} // namespace whynot::selftest
