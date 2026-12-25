// Autoteste da atualização automática (05/12, src/app/Updater.h). Tudo com uma release falsa numa pasta (o mesmo
// desenho do GitHub: <pasta>/manifesto.json e <pasta>/<tag>/<sha256>), sem rede:
// - caminhos e manifestos fora do combinado são recusados (.., unidade, barra invertida, pasta .atualizacao, sha);
// - só baixa o que mudou (o arquivo igual nem existe na release falsa: se o app pedisse, falharia);
// - um arquivo adulterado (SHA-256 errado) para tudo antes de mexer na pasta do app;
// - a troca leva o exe novo e não apaga nada: nem o que saiu da release (o piano, numa release sem ele), nem o que
//   não é dela (projeto, atalhos);
// - uma falha no meio da troca volta tudo como estava.
// 24/12 (runRobustnessSelfTest): nunca volta para versão mais velha, duas janelas não atualizam juntas, o PC que
// desliga no meio da troca tem volta na partida, disco cheio, rede caindo, arquivo baixado estragado, manifesto local
// estragado e pasta sem permissão.

#include "SelfTestKit.h"

#include "../Session.h"
#include "../Updater.h"

#include <atomic>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace whynot::selftest
{
#if JUCE_WINDOWS
namespace
{
/** Um arquivo aberto sem dividir nada (nem a leitura), como um antivírus que segura o arquivo por um instante. */
struct ExclusiveOpen
{
    explicit ExclusiveOpen (const juce::File& f)
        : h (CreateFileW (f.getFullPathName().toWideCharPointer(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr)) {}
    ~ExclusiveOpen()          { if (ok()) CloseHandle (h); }
    bool ok() const noexcept  { return h != INVALID_HANDLE_VALUE; }
    ExclusiveOpen (const ExclusiveOpen&) = delete;
    ExclusiveOpen& operator= (const ExclusiveOpen&) = delete;

    HANDLE h;
};

/** Um processo aberto pelo teste, com o PID à mão (o juce::ChildProcess não dá o PID). */
struct Spawned
{
    /** `inherit`: o único handle que passa para o processo, como CrashReport::startWatcher faz com o vigia. */
    explicit Spawned (const juce::StringArray& args, HANDLE inherit = nullptr)
    {
        juce::StringArray quoted;

        for (auto& a : args)
            quoted.add (a.containsChar (' ') ? a.quoted() : a);   // o app compara "--vigiar-queda" sem aspas (fromTokens as guarda)

        std::wstring line (quoted.joinIntoString (" ").toWideCharPointer());   // o CreateProcessW pode mexer no texto
        STARTUPINFOEXW si {};
        si.StartupInfo.cb = sizeof (si);
        SIZE_T size = 0;
        InitializeProcThreadAttributeList (nullptr, 1, 0, &size);
        std::vector<char> buffer (size);
        si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST> (buffer.data());
        const bool list = inherit != nullptr && InitializeProcThreadAttributeList (si.lpAttributeList, 1, 0, &size)
                          && UpdateProcThreadAttribute (si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &inherit, sizeof (HANDLE), nullptr, nullptr);
        ok = (inherit == nullptr || list)
             && CreateProcessW (nullptr, line.data(), nullptr, nullptr, list ? TRUE : FALSE, list ? EXTENDED_STARTUPINFO_PRESENT : 0, nullptr, nullptr,
                                &si.StartupInfo, &pi) != 0;

        if (list)
            DeleteProcThreadAttributeList (si.lpAttributeList);
    }

    ~Spawned()
    {
        if (! ok)
            return;

        kill();
        CloseHandle (pi.hThread);
        CloseHandle (pi.hProcess);
    }

    Spawned (const Spawned&) = delete;
    Spawned& operator= (const Spawned&) = delete;

    bool running() const   { return ok && WaitForSingleObject (pi.hProcess, 0) == WAIT_TIMEOUT; }
    void kill()            { if (running()) { TerminateProcess (pi.hProcess, 1); WaitForSingleObject (pi.hProcess, 5000); } }
    int pid() const        { return ok ? (int) pi.dwProcessId : 0; }

    PROCESS_INFORMATION pi {};
    bool ok = false;
};
} // namespace
#endif


namespace
{
using namespace update;

/** Uma fonte que corta a conexão no meio de um arquivo (metade dos bytes e "fim"), menos no exe. */
struct CuttingSource final : Source
{
    explicit CuttingSource (juce::File folder) : real (folderSource (folder)) {}

    juce::Result fetchManifest (juce::String& json) override { return real->fetchManifest (json); }

    juce::Result fetchFile (const Entry& e, juce::OutputStream& out, const std::function<bool (juce::int64)>& progress) override
    {
        ++fetches;

        if (! cut || e.path == "WHYNOT LAB.exe")
            return real->fetchFile (e, out, progress);

        juce::MemoryOutputStream all;
        const auto r = real->fetchFile (e, all, {});
        out.write (all.getData(), all.getDataSize() / 2);
        return r;
    }

    std::unique_ptr<Source> real;
    int fetches = 0;
    bool cut = true;
};

/** Outra janela do app numa pasta: outro processo de verdade (este exe com --teste-trava) segurando a trava da
    atualização até sair do escopo. No Mac a trava (fcntl) é por processo: outra thread deste não a seguraria. */
struct OtherWindow
{
    explicit OtherWindow (const juce::File& app)
        : signals (app.getSiblingFile ("outra-janela-" + juce::String (juce::Time::getHighResolutionTicks())))
    {
        signals.createDirectory();
        const auto taken = signals.getChildFile ("pegou.txt");
        juce::StringArray command;
        command.add (juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName());
        command.add ("--teste-trava");
        command.add (app.getFullPathName());
        command.add (signals.getFullPathName());

        if (process.start (command, 0))
            for (int i = 0; i < 400 && ! taken.existsAsFile(); ++i)   // até 20 s para o app abrir
                juce::Thread::sleep (50);

        locked = taken.loadFileAsString() == "1";
    }

    ~OtherWindow()
    {
        signals.getChildFile ("solta.txt").create();

        if (! process.waitForProcessToFinish (10000))
            process.kill();

        signals.deleteRecursively();
    }

    OtherWindow (const OtherWindow&) = delete;
    OtherWindow& operator= (const OtherWindow&) = delete;

    juce::File signals;
    juce::ChildProcess process;
    bool locked = false;
};
};

/** A noite de 24/12: a atualização não pode deixar ninguém sem app. Cada bloco é um conserto, e falha sem ele. */
void runRobustnessSelfTest (Report& rep, const juce::File& root, const juce::File& appDir, const juce::File& release)
{
    rep.section ("Atualização firme: versão mais velha, duas janelas, PC desligando, disco cheio, rede caindo, manifesto estragado, pasta sem permissão (24/12)"_t);

    const auto made = root.getChildFile ("feitos-24-12");
    auto put = [] (const juce::File& f, const juce::String& text)
    {
        f.getParentDirectory().createDirectory();
        f.replaceWithText (text);
        return f;
    };
    auto text = [&] (const juce::String& path) { return appDir.getChildFile (path).loadFileAsString(); };
    auto localVersion = [&] { Manifest m; return readLocal (appDir, m).wasOk() ? m.version : juce::String(); };
    auto staging = appDir.getChildFile (".atualizacao/baixando");

    // cada release falsa daqui em diante: todos os arquivos publicados com o conteúdo, para o manifesto local estragado
    // (que baixa tudo) também achar
    std::map<juce::String, juce::String> contents;
    contents["WHYNOT LAB.exe"] = text ("WHYNOT LAB.exe");
    contents["Bibliotecas/p/a.txt"] = text ("Bibliotecas/p/a.txt");
    contents["Bibliotecas/novo.txt"] = text ("Bibliotecas/novo.txt");

    int serial = 0;
    auto makeRelease = [&] (const juce::String& version, juce::int64 order, std::map<juce::String, juce::String> changes)
    {
        for (auto& [path, body] : changes)
            contents[path] = body;

        Manifest m { version, {}, order };

        for (auto& [path, body] : contents)
        {
            const auto f = put (made.getChildFile (juce::String (++serial)), body);
            Entry e { path, f.getSize(), sha256Of (f), version };
            put (release.getChildFile (version).getChildFile (e.sha256), body);
            m.files.push_back (e);
        }

        put (release.getChildFile ("manifesto.json"), toJson (m));
        return m;
    };

    // 1) nunca volta para uma versão mais velha
    {
        auto v = [] (const char* version, juce::int64 order = 0) { return Manifest { version, {}, order }; };
        rep.check (isNewer (v ("beta-2026-12-24b"), v ("beta-2026-12-24")) && ! isNewer (v ("beta-2026-12-24"), v ("beta-2026-12-24b")),
                   "a beta-2026-12-24b é mais nova que a beta-2026-12-24, e não o contrário"_t);
        rep.check (isNewer (v ("beta-2026-12-24"), v ("beta-2026-12-07")) && ! isNewer (v ("beta-2026-12-07"), v ("beta-2026-12-24")),
                   "a beta-2026-12-24 é mais nova que a beta-2026-12-07, e não o contrário"_t);
        rep.check (isNewer (v ("a", 200), v ("z", 100)) && ! isNewer (v ("z", 100), v ("a", 200)), "com ordem nas duas, vale a ordem, não o nome"_t);
        rep.check (! isNewer (v ("zzz"), v ("a", 100)) && isNewer (v ("a", 100), v ("zzz")),
                   "uma release sem ordem (antiga) nunca passa por cima de uma com ordem"_t);
        rep.check (! isNewer (v ("x", 5), v ("x")) && ! isNewer (v ("x"), v ("x")), "a mesma versão não é nova"_t);

        Manifest back;
        const Manifest withOrder { "x", { { "WHYNOT LAB.exe", 1, juce::String::repeatedString ("a", 64), "x" } }, 1766600000 };
        rep.check (parseManifest (toJson (withOrder), back).wasOk() && back.order == 1766600000, "a ordem vai e volta pelo manifesto"_t);
        rep.check (parseManifest (toJson (withOrder).replace ("1766600000", "-3"), back).failed(), "manifesto com ordem inválida é recusado"_t);

        Manifest older;
        readLocal (appDir, older);
        const auto before = text ("WHYNOT LAB.exe");
        put (release.getChildFile ("manifesto.json"), toJson (Manifest { "v1", older.files, 0 }));
        rep.check (runFromFolder (release, appDir) == 1 && text ("WHYNOT LAB.exe") == before && localVersion() == "v2",
                   "a release mais velha (v1) marcada como a última não passa por cima da v2 (1)"_t);

        put (staging.getChildFile ("manifesto.json"), toJson (Manifest { "v1", older.files, 0 }));
        rep.check (installStaged (appDir).wasOk() && localVersion() == "v2" && ! staging.exists(),
                   "um download mais velho que sobrou não é instalado, e sai"_t);
    }

    // 2) duas janelas: uma atualiza, a outra espera
    {
        const auto v4 = makeRelease ("v4", 400, { { "WHYNOT LAB.exe", "exe v4" } });
        {
            OtherWindow other (appDir);
            rep.check (other.locked, "a outra janela pegou a trava da pasta"_t);
            rep.check (runFromFolder (release, appDir) == 2 && text ("WHYNOT LAB.exe") == "exe v2" && localVersion() == "v2",
                       "com outra janela atualizando, esta não baixa nem troca nada (2)"_t);
        }

        auto source = folderSource (release);
        Manifest local;
        readLocal (appDir, local);
        rep.check (download (makePlan (local, v4, appDir), *source, appDir).wasOk(), "sozinha, a janela baixa a v4"_t);
        {
            OtherWindow other (appDir);
            const auto r = installStaged (appDir);
            rep.check (r.failed() && r.getErrorMessage().contains ("outra janela") && text ("WHYNOT LAB.exe") == "exe v2",
                       "com outra janela no meio, a troca espera e desiste sem mexer em nada: "_t + r.getErrorMessage());
        }
        rep.check (installStaged (appDir).wasOk() && text ("WHYNOT LAB.exe") == "exe v4" && localVersion() == "v4",
                   "com a outra janela fechada, a v4 entra"_t);
        cleanup (appDir);
    }

    // 3) o PC desliga no meio da troca: a próxima partida põe a versão de antes de volta, inteira
    {
        const auto v5 = makeRelease ("v5", 500, { { "WHYNOT LAB.exe", "exe v5" }, { "Bibliotecas/novo.txt", "mudou na v5" }, { "so-na-v5.txt", "nova" } });
        auto& hook = swapStepHookForTest();

        // com hard link e com cópia (o caminho de um pendrive exFAT, sem link)
        for (const bool copyMode : { false, true })
        for (auto* at : { "preparou Bibliotecas/novo.txt", "guardou WHYNOT LAB.exe", "trocou WHYNOT LAB.exe", "trocou so-na-v5.txt", "manifesto" })
        {
            noHardLinkForTest() = copyMode;
            const juce::String stopAt (juce::String (at) + (copyMode ? "\" (com cópia, sem hard link)" : "\""));
            Manifest local;
            readLocal (appDir, local);
            auto source = folderSource (release);
            rep.check (download (makePlan (local, v5, appDir), *source, appDir).wasOk(), "baixou a v5"_t);
            hook = [at] (const juce::String& step) { return step == at; };
            const auto r = installStaged (appDir);
            hook = nullptr;

            const auto journal = appDir.getChildFile (".atualizacao/troca.txt");
            rep.check (r.failed() && journal.existsAsFile(), "desligou depois de \""_t + stopAt + ": o diário da troca ficou");
            rep.check (appDir.getChildFile ("WHYNOT LAB.exe").existsAsFile(), "desligou depois de \""_t + stopAt + ": a pasta tem exe (o app abre e desfaz)");

            // outra troca com o diário pendente: recusa, sem gravar por cima do caminho de volta
            const auto pending = journal.loadFileAsString();
            const auto again = installStaged (appDir);
            rep.check (again.failed() && again.getErrorMessage().contains ("parou no meio") && journal.loadFileAsString() == pending,
                       "desligou depois de \""_t + stopAt + ": uma troca nova antes de desfazer é recusada");

            cleanup (appDir);   // a limpeza da partida não pode apagar a cópia antiga antes de ela voltar
            const auto back = recoverInterrupted (appDir);
            const bool exeWasSwapped = juce::String (at) != "preparou Bibliotecas/novo.txt" && juce::String (at) != "guardou WHYNOT LAB.exe";
            rep.check (back.message.isNotEmpty() && back.exeChanged == exeWasSwapped && ! journal.exists(),
                       "desligou depois de \""_t + stopAt + ": a partida desfez a troca" + (exeWasSwapped ? " e reabre o exe antigo" : ""));
            rep.check (text ("WHYNOT LAB.exe") == "exe v4" && text ("Bibliotecas/novo.txt") == "chegou na v2" && ! appDir.getChildFile ("so-na-v5.txt").exists()
                           && localVersion() == "v4" && appDir.findChildFiles (juce::File::findFiles, true, "*.wnl-novo").isEmpty(),
                       "desligou depois de \""_t + stopAt + ": a pasta é a v4 inteira de novo");
        }

        noHardLinkForTest() = false;
        rep.check (recoverInterrupted (appDir).message.isEmpty(), "sem diário, a partida não desfaz nada"_t);

        const auto journal = appDir.getChildFile (".atualizacao/troca.txt");
        auto downloadV5 = [&]
        {
            Manifest local;
            readLocal (appDir, local);
            auto source = folderSource (release);
            rep.check (download (makePlan (local, v5, appDir), *source, appDir).wasOk(), "baixou a v5"_t);
        };
        auto savedExe = [&]
        {
            juce::StringArray lines;
            journal.readLines (lines);
            return appDir.getChildFile (".atualizacao").getChildFile (lines[0]).getChildFile ("WHYNOT LAB.exe");
        };

        // sem hard link, a cópia do antigo que estraga no meio (o PC desligou copiando) nunca ganha o nome de cópia
        {
            downloadV5();
            noHardLinkForTest() = true;
            hook = [&] (const juce::String& step)
            {
                if (step == "copiou WHYNOT LAB.exe.parcial")
                    for (auto& f : appDir.getChildFile (".atualizacao").findChildFiles (juce::File::findFiles, true, "WHYNOT LAB.exe.parcial"))
                        f.replaceWithText ("ex");   // pela metade

                return false;
            };
            const auto r = installStaged (appDir);
            hook = nullptr;
            noHardLinkForTest() = false;
            rep.check (r.failed() && r.getErrorMessage().contains ("Nada mudou") && text ("WHYNOT LAB.exe") == "exe v4" && localVersion() == "v4" && ! journal.exists(),
                       "sem hard link, a cópia do exe que estragou no meio não é usada, e a v4 fica: "_t + r.getErrorMessage());
        }

        // a cópia guardada estragada (uma cópia velha pela metade) nunca vai por cima do exe: só a de sha certo volta
        for (auto* at : { "guardou WHYNOT LAB.exe", "trocou WHYNOT LAB.exe" })
        {
            downloadV5();
            noHardLinkForTest() = true;
            hook = [at] (const juce::String& step) { return step == juce::String (at); };
            installStaged (appDir);
            hook = nullptr;
            noHardLinkForTest() = false;
            const auto saved = savedExe();
            saved.replaceWithText ("ex");
            const auto exeBefore = text ("WHYNOT LAB.exe");
            const auto back = recoverInterrupted (appDir);
            const bool swapped = juce::String (at) == "trocou WHYNOT LAB.exe";
            rep.check (text ("WHYNOT LAB.exe") == exeBefore && (swapped ? (back.message.contains ("nem tudo voltou") && journal.exists())
                                                                         : (back.message.contains ("inteira") && ! journal.exists())),
                       "cópia do exe estragada, desligou depois de \""_t + at + "\": o exe que estava ("_t + exeBefore + ") fica, sem a cópia por cima: " + back.message);

            if (swapped)
            {
                saved.replaceWithText ("exe v4");   // a cópia certa aparece: a partida seguinte termina
                rep.check (recoverInterrupted (appDir).message.contains ("inteira") && text ("WHYNOT LAB.exe") == "exe v4" && localVersion() == "v4",
                           "com a cópia certa, a partida seguinte termina de desfazer"_t);
            }
        }

        // um arquivo que já estava igual ao novo não entra na troca: a volta não fica presa nele para sempre
        {
            put (appDir.getChildFile ("Bibliotecas/novo.txt"), "mudou na v5");
            downloadV5();
            hook = [] (const juce::String& step) { return step == "preparou WHYNOT LAB.exe"; };
            installStaged (appDir);
            hook = nullptr;
            const auto back = recoverInterrupted (appDir);
            rep.check (back.message.contains ("inteira") && ! journal.exists() && text ("WHYNOT LAB.exe") == "exe v4" && text ("Bibliotecas/novo.txt") == "mudou na v5",
                       "um arquivo que já era o novo fica fora do diário, e a volta termina: "_t + back.message);
            put (appDir.getChildFile ("Bibliotecas/novo.txt"), "chegou na v2");
        }

       #if JUCE_WINDOWS
        // um arquivo que não mudou, preso por outro programa (antivírus), não impede a volta
        {
            downloadV5();
            hook = [] (const juce::String& step) { return step == "guardou Bibliotecas/novo.txt"; };
            installStaged (appDir);
            hook = nullptr;
            juce::FileOutputStream held (appDir.getChildFile ("Bibliotecas/novo.txt"));   // aberto sem dividir a escrita
            const auto back = recoverInterrupted (appDir);
            rep.check (held.openedOk() && back.message.contains ("inteira") && ! journal.exists() && text ("WHYNOT LAB.exe") == "exe v4",
                       "um arquivo que não mudou, aberto em outro programa, não impede a volta: "_t + back.message);
        }

        // o exe novo preso (antivírus) entre os dois renames: o de antes volta na hora, a pasta nunca fica sem exe
        {
            downloadV5();
            const auto freshExe = appDir.getChildFile ("WHYNOT LAB.exe.wnl-novo");
            std::unique_ptr<juce::FileOutputStream> heldFresh;
            hook = [&] (const juce::String& step)
            {
                if (step == "guardou WHYNOT LAB.exe")
                    heldFresh = std::make_unique<juce::FileOutputStream> (freshExe);   // sem dividir a troca de nome

                return false;
            };
            const auto r = installStaged (appDir);
            hook = nullptr;
            const bool held = heldFresh != nullptr && heldFresh->openedOk();
            heldFresh.reset();
            freshExe.deleteFile();
            rep.check (held && r.failed() && text ("WHYNOT LAB.exe") == "exe v4" && localVersion() == "v4" && ! journal.exists(),
                       "o exe novo preso por outro programa na troca: o de antes volta na hora e a pasta não fica sem exe: "_t + r.getErrorMessage());
        }

        // na volta, a cópia do exe presa: o exe que estava volta na hora; a próxima partida termina
        {
            downloadV5();
            hook = [] (const juce::String& step) { return step == "trocou WHYNOT LAB.exe"; };
            installStaged (appDir);
            hook = nullptr;

            {
                juce::FileOutputStream heldSaved (savedExe());
                const auto back = recoverInterrupted (appDir);
                rep.check (heldSaved.openedOk() && text ("WHYNOT LAB.exe") == "exe v5" && journal.exists() && back.message.contains ("nem tudo voltou"),
                           "na volta, com a cópia do exe presa, a pasta não fica sem exe e o diário fica: "_t + back.message);
            }

            rep.check (recoverInterrupted (appDir).message.contains ("inteira") && text ("WHYNOT LAB.exe") == "exe v4" && localVersion() == "v4",
                       "com a cópia solta, a partida seguinte termina de desfazer"_t);
        }

        // um arquivo que existe mas não abre agora: a troca nem começa (o diário não grava um sha que nunca bateria)
        {
            downloadV5();
            ExclusiveOpen lock (appDir.getChildFile ("Bibliotecas/novo.txt"));
            const auto r = installStaged (appDir);
            rep.check (lock.ok() && r.failed() && r.getErrorMessage().contains ("não deu para ler") && ! journal.exists() && text ("WHYNOT LAB.exe") == "exe v4",
                       "um arquivo que não abre agora para a troca antes do diário: "_t + r.getErrorMessage());
        }

        // o diário que não abre agora (antivírus lendo) não é apagado: fica para a próxima partida
        {
            downloadV5();
            hook = [] (const juce::String& step) { return step == "trocou WHYNOT LAB.exe"; };
            installStaged (appDir);
            hook = nullptr;

            {
                ExclusiveOpen lock (journal);
                const auto back = recoverInterrupted (appDir);
                rep.check (lock.ok() && back.message.isEmpty() && journal.exists(), "o diário que não abre agora fica para a próxima partida"_t);
            }

            rep.check (recoverInterrupted (appDir).message.contains ("inteira") && text ("WHYNOT LAB.exe") == "exe v4" && localVersion() == "v4",
                       "aberto de novo, o diário desfaz a troca"_t);
        }
       #endif


        // a cópia antiga do exe some no meio, e a troca falha depois: não pode dizer "nada mudou" nem "voltou inteira"
        {
            downloadV5();
            const auto blocker = localManifestFile (appDir).getSiblingFile ("manifesto.json.novo");
            juce::File lostCopy;
            hook = [&] (const juce::String& step)
            {
                if (step == "trocou WHYNOT LAB.exe")
                {
                    lostCopy = savedExe();
                    lostCopy.deleteFile();
                    blocker.getChildFile ("trava").create();   // e o manifesto novo não grava (uma pasta no lugar dele)
                }

                return false;
            };
            const auto r = installStaged (appDir);
            hook = nullptr;
            rep.check (r.failed() && ! r.getErrorMessage().contains ("Nada mudou") && r.getErrorMessage().contains ("nem tudo voltou") && journal.existsAsFile(),
                       "a volta que não volta tudo diz isso, e o diário fica: "_t + r.getErrorMessage());

            const auto back = recoverInterrupted (appDir);
            rep.check (! back.message.contains ("inteira") && back.message.contains ("nem tudo voltou") && journal.existsAsFile(),
                       "na partida, com a cópia do exe sumida, não diz que voltou inteira: "_t + back.message);

            blocker.deleteRecursively();
            lostCopy.replaceWithText ("exe v4");   // a cópia aparece de novo (um pendrive que voltou, por exemplo)
            rep.check (recoverInterrupted (appDir).message.contains ("inteira") && text ("WHYNOT LAB.exe") == "exe v4" && localVersion() == "v4" && ! journal.exists(),
                       "com a cópia de volta, a partida seguinte termina de desfazer"_t);
        }

        rep.check (runFromFolder (release, appDir) == 0 && text ("WHYNOT LAB.exe") == "exe v5" && text ("so-na-v5.txt") == "nova" && localVersion() == "v5",
                   "depois de voltar, a v5 entra inteira"_t);
        cleanup (appDir);
    }

    // 4) disco cheio: o download nem começa, e diz quanto precisa
    {
        Plan huge;
        huge.remote = Manifest { "v99", {}, 9900 };

        for (int i = 0; i < 3000; ++i)
            huge.toDownload.push_back ({ "grande/" + juce::String (i), (juce::int64) 4 << 30, juce::String::repeatedString ("b", 64), "v99" });

        auto source = folderSource (release);
        const auto r = download (huge, *source, appDir);
        rep.check (r.failed() && r.getErrorMessage().contains ("espaço") && staging.findChildFiles (juce::File::findFiles, false, "*.parcial").isEmpty()
                       && text ("WHYNOT LAB.exe") == "exe v5",
                   "sem espaço para 12 TB, o download para antes de começar: "_t + r.getErrorMessage());
    }

    // 5) a rede cai no meio: diz o que houve, guarda o que veio inteiro e, na volta, baixa só o resto
    {
        const auto v6 = makeRelease ("v6", 600, { { "WHYNOT LAB.exe", "exe v6" }, { "rede.txt", "um arquivo que a rede corta no meio" } });
        Manifest local;
        readLocal (appDir, local);
        const auto plan = makePlan (local, v6, appDir);
        CuttingSource source (release);
        const auto r = download (plan, source, appDir);
        rep.check (r.failed() && r.getErrorMessage().contains ("parou no meio") && text ("WHYNOT LAB.exe") == "exe v5"
                       && staging.findChildFiles (juce::File::findFiles, false, "*.parcial").isEmpty(),
                   "a conexão que cai no meio é dita como tal, e nada da pasta do app muda: "_t + r.getErrorMessage());

        source.cut = false;
        source.fetches = 0;
        rep.check (download (plan, source, appDir).wasOk() && source.fetches == 1, "na volta da rede, só o arquivo cortado é baixado de novo"_t);

        // 6) um arquivo baixado que estragou no disco antes da troca: a troca recusa, e o download o pede de novo
        Entry exe;
        for (auto& e : v6.files)
            if (e.path == "WHYNOT LAB.exe")
                exe = e;

        staging.getChildFile (exe.sha256).replaceWithText ("exe vX");
        rep.check (installStaged (appDir).failed() && text ("WHYNOT LAB.exe") == "exe v5", "o exe baixado que estragou no disco não é instalado"_t);
        source.fetches = 0;
        rep.check (download (plan, source, appDir).wasOk() && source.fetches == 1 && installStaged (appDir).wasOk() && text ("WHYNOT LAB.exe") == "exe v6",
                   "baixado de novo só ele, a v6 entra"_t);
        cleanup (appDir);
    }

    // 7) o manifesto ao lado do exe estragou: em vez de nunca mais atualizar, baixa e confere tudo
    {
        makeRelease ("v7", 700, { { "WHYNOT LAB.exe", "exe v7" } });
        localManifestFile (appDir).replaceWithText ("{ estragado");
        rep.check (runFromFolder (release, appDir) == 0 && text ("WHYNOT LAB.exe") == "exe v7" && localVersion() == "v7"
                       && text ("Bibliotecas/p/a.txt") == contents["Bibliotecas/p/a.txt"],
                   "com o manifesto local estragado, a v7 vem inteira e o manifesto volta a valer"_t);
        cleanup (appDir);
    }

   #if JUCE_WINDOWS
    // 8) pasta sem permissão de gravação: a conferência sabe antes, e a troca não deixa nada pela metade
    {
        makeRelease ("v8", 800, { { "WHYNOT LAB.exe", "exe v8" } });
        rep.check (folderAcceptsWrites (appDir), "a pasta de teste aceita gravação"_t);

        auto icacls = [&] (const juce::String& how, const juce::String& rule)
        {
            juce::StringArray command;
            command.add ("icacls");
            command.add (appDir.getFullPathName());
            command.add (how);
            command.add (rule);
            juce::ChildProcess p;
            return p.start (command) && p.waitForProcessToFinish (20000) && p.getExitCode() == 0;
        };

        // Todos (S-1-1-0) sem criar arquivo na pasta do app (só nela: .atualizacao, dentro, continua aceitando)
        if (icacls ("/deny", "*S-1-1-0:(W)"))
        {
            const bool writable = folderAcceptsWrites (appDir);
            const int code = runFromFolder (release, appDir);
            icacls ("/remove:d", "*S-1-1-0");
            rep.check (! writable, "sem permissão, a conferência já sabe que não dá para atualizar sozinho"_t);
            rep.check (code == 2 && text ("WHYNOT LAB.exe") == "exe v7" && localVersion() == "v7"
                           && appDir.findChildFiles (juce::File::findFiles, true, "*.wnl-novo").isEmpty()
                           && ! appDir.getChildFile (".atualizacao/troca.txt").exists(),
                       "sem permissão, a troca para antes de mexer e a v7 continua inteira (2)"_t);
        }
        else
        {
            rep.check (false, "não deu para tirar a permissão da pasta de teste (icacls)"_t);
        }

        rep.check (folderAcceptsWrites (appDir) && runFromFolder (release, appDir) == 0 && text ("WHYNOT LAB.exe") == "exe v8",
                   "com a permissão de volta, a v8 entra"_t);
    }

    // 9) o exe em uso: um exe de verdade (o deste autoteste) rodando, de uma cópia ao lado (como a troca roda) e do
    //    próprio lugar (como o --atualizar-de e as versões antigas rodam)
    {
        const auto self = juce::File::getSpecialLocation (juce::File::currentExecutableFile);

        for (const bool runningFromPlace : { false, true })
        {
            const auto dir = root.getChildFile (runningFromPlace ? "em-uso-no-lugar" : "em-uso-na-copia");
            const auto app = dir.getChildFile ("app");
            const auto rel = dir.getChildFile ("release");
            const auto exe = app.getChildFile ("WHYNOT LAB.exe");
            app.createDirectory();
            self.copyFileTo (exe);
            const Manifest v1 { "v1", { Entry { "WHYNOT LAB.exe", exe.getSize(), sha256Of (exe), "v1" } }, 100 };
            localManifestFile (app).replaceWithText (toJson (v1));
            const auto fresh = put (dir.getChildFile ("exe-v2"), "exe v2");
            const Manifest v2 { "v2", { Entry { "WHYNOT LAB.exe", fresh.getSize(), sha256Of (fresh), "v2" } }, 200 };
            put (rel.getChildFile ("v2").getChildFile (v2.files[0].sha256), "exe v2");
            put (rel.getChildFile ("manifesto.json"), toJson (v2));

            // o exe fica de pé esperando este processo (--esperar-pid, até 20 s) e sai
            const auto running = runningFromPlace ? exe : app.getChildFile (".atualizacao/instalador/WHYNOT LAB.exe");
            running.getParentDirectory().createDirectory();
            self.copyFileTo (running);
            juce::ChildProcess p;
            juce::StringArray command;
            command.add (running.getFullPathName());
            command.add ("--esperar-pid=" + juce::String (Session::currentPid()));
            command.add ("--atualizar-de");
            command.add (dir.getChildFile ("nada").getFullPathName());
            const bool started = p.start (command, 0);
            juce::Thread::sleep (1500);

            bool exeAlways = true;
            swapStepHookForTest() = [&] (const juce::String&) { exeAlways = exeAlways && exe.existsAsFile(); return false; };
            const int code = runFromFolder (rel, app);
            swapStepHookForTest() = nullptr;
            const bool stillRunning = p.isRunning();
            const auto why = runningFromPlace ? installStaged (app).getErrorMessage() : juce::String();   // a outra janela ainda aberta
            const auto saved = app.getChildFile (".atualizacao").findChildFiles (juce::File::findFiles, true, "WHYNOT LAB.exe");
            bool oldKept = false;

            for (auto& f : saved)
                oldKept = oldKept || (f.getParentDirectory().getFileName().startsWith ("antigo-") && sha256Of (f) == sha256Of (self));

            const bool usedTwoRenames = ! app.getChildFile (".atualizacao").findChildFiles (juce::File::findDirectories, true, "em-uso").isEmpty();
            p.kill();
            p.waitForProcessToFinish (5000);

            if (runningFromPlace)
            {
                // outra janela aberta com o exe da pasta: a troca é recusada, com o motivo, e nada muda
                rep.check (started && stillRunning && code == 2 && sha256Of (exe) == sha256Of (self) && why.contains ("outro WHYNOT LAB está aberto"),
                           "com outra janela aberta nesta pasta (esperada 5 s), a troca é recusada e o exe fica: "_t + why);
                rep.check (runFromFolder (rel, app) == 0 && exe.loadFileAsString() == "exe v2", "fechada a outra janela, a v2 entra"_t);
                continue;
            }

            rep.check (started && stillRunning && code == 0 && exe.loadFileAsString() == "exe v2" && oldKept,
                       "o exe rodando de uma cópia ao lado (como a troca roda): a v2 entra e o de antes fica guardado"_t);
            rep.check (exeAlways && ! usedTwoRenames, "o exe rodando de uma cópia ao lado: o novo entra por cima de uma vez, sem um instante sem exe"_t);
        }

        // o vigia de queda (--vigiar-queda, o mesmo exe da pasta) de uma janela que acabou de fechar sai logo depois
        // dela: a troca espera ele sair em vez de recusar (25/12)
        {
            const auto dir = root.getChildFile ("vigia-saindo");
            const auto app = dir.getChildFile ("app");
            const auto rel = dir.getChildFile ("release");
            const auto exe = app.getChildFile ("WHYNOT LAB.exe");
            app.createDirectory();
            self.copyFileTo (exe);
            const Manifest v1 { "v1", { Entry { "WHYNOT LAB.exe", exe.getSize(), sha256Of (exe), "v1" } }, 100 };
            localManifestFile (app).replaceWithText (toJson (v1));
            const auto fresh = put (dir.getChildFile ("exe-v2"), "exe v2");
            const Manifest v2 { "v2", { Entry { "WHYNOT LAB.exe", fresh.getSize(), sha256Of (fresh), "v2" } }, 200 };
            put (rel.getChildFile ("v2").getChildFile (v2.files[0].sha256), "exe v2");
            put (rel.getChildFile ("manifesto.json"), toJson (v2));

            // a "janela": um processo qualquer de pé (o ping do Windows, 30 s); o vigia de queda de verdade dela (o exe da
            // pasta com --vigiar-queda e o handle herdado da janela, como CrashReport::startWatcher abre)
            Spawned windowProcess ({ juce::File::getSpecialLocation (juce::File::windowsSystemDirectory).getChildFile ("PING.EXE").getFullPathName(),
                                     "-n", "30", "127.0.0.1" });
            HANDLE inherited = nullptr;
            DuplicateHandle (GetCurrentProcess(), windowProcess.pi.hProcess, GetCurrentProcess(), &inherited, SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, TRUE, 0);
            Spawned watcher ({ exe.getFullPathName(), "--vigiar-queda", juce::String ((juce::uint64) reinterpret_cast<std::uintptr_t> (inherited)),
                               juce::String (windowProcess.pid()), dir.getChildFile ("quedas").getFullPathName(), "v1" }, inherited);
            const auto handleText = juce::String ((juce::uint64) reinterpret_cast<std::uintptr_t> (inherited));
            CloseHandle (inherited);
            juce::Thread::sleep (1500);
            const bool bothAlive = windowProcess.running() && watcher.running();

            // a janela fecha agora e a troca começa na hora, como o instalador faz depois do --esperar-pid
            FILETIME closedAt {};
            GetSystemTimeAsFileTime (&closedAt);
            const auto closed = juce::Time::getMillisecondCounterHiRes();
            windowProcess.kill();
            const auto killMs = juce::Time::getMillisecondCounterHiRes() - closed;
            const bool watcherStillThere = watcher.running();   // sem a espera, a troca começaria com ele aqui
            const int code = runFromFolder (rel, app);
            const auto took = juce::Time::getMillisecondCounterHiRes() - closed;
            WaitForSingleObject (watcher.pi.hProcess, 20000);   // só para dizer quanto ele demorou, se passou da troca
            FILETIME created {}, exited {}, kernel {}, user {};
            const bool watcherGone = ! watcher.running() && GetProcessTimes (watcher.pi.hProcess, &created, &exited, &kernel, &user);
            const auto ticks = [] (FILETIME t) { return (juce::int64) (((juce::uint64) t.dwHighDateTime << 32) | t.dwLowDateTime); };
            const auto watcherMs = watcherGone ? (double) (ticks (exited) - ticks (closedAt)) / 10000.0 : -1.0;
            rep.check (bothAlive && watcherStillThere && watcherGone && code == 0 && exe.loadFileAsString() == "exe v2",
                       "o vigia de queda de verdade (o exe da pasta) de uma janela que acabou de fechar não faz a troca ser recusada: "_t
                           + "o vigia saiu "_t + juce::String (watcherMs / 1000.0, 2) + " s depois da janela, a v2 entrou em "_t
                           + juce::String (took / 1000.0, 2) + " s [janela " + juce::String (windowProcess.pid()) + (windowProcess.ok ? "" : " não abriu")
                           + ", handle " + handleText + ", vigia " + juce::String (watcher.pid()) + (watcher.ok ? "" : " não abriu")
                           + (watcher.running() ? " ainda de pé 20 s depois" : "") + (bothAlive ? "" : ", não estavam os dois de pé") + "]"
                           + " (fechar a janela: "_t + juce::String (killMs / 1000.0, 2) + " s)" + (watcherStillThere ? " (ainda de pé quando a troca começou)"_t : juce::String()));
        }
    }
   #endif
}

/** A versão nova que cai ao abrir (25/12): a de antes fica até a nova se provar; duas quedas, a partida oferece
    voltar; fechar direito não conta; a volta não mexe no que é da pessoa e não insiste na versão que caiu. */
void runTrialSelfTest (Report& rep, const juce::File& root)
{
    rep.section ("Atualização: a versão nova que cai ao abrir oferece voltar à de antes (25/12)"_t);
    root.deleteRecursively();

    auto put = [] (const juce::File& f, const juce::String& text)
    {
        f.getParentDirectory().createDirectory();
        f.replaceWithText (text);
        return f;
    };
    int serial = 0;
    // uma pasta de app com a v1 (e um projeto da pessoa) e uma release falsa com a v2 (o exe com o conteúdo dado)
    auto setUp = [&] (const juce::File& dir, const juce::File& newExe)
    {
        const auto app = dir.getChildFile ("app");
        const auto rel = dir.getChildFile ("release");
        auto entry = [] (const juce::File& f, const juce::String& path, const juce::String& tag)
        {
            return Entry { path, f.getSize(), sha256Of (f), tag };
        };
        const Manifest v1 { "v1", { entry (put (app.getChildFile ("WHYNOT LAB.exe"), "exe v1"), "WHYNOT LAB.exe", "v1") }, 100 };
        localManifestFile (app).replaceWithText (toJson (v1));
        put (app.getChildFile ("meu-projeto.wnl"), "{ meu beat }");

        const auto extra = put (dir.getChildFile ("feitos").getChildFile (juce::String (++serial)), "chegou na v2");
        const Manifest v2 { "v2", { entry (newExe, "WHYNOT LAB.exe", "v2"), entry (extra, "novo-v2.txt", "v2") }, 200 };
        rel.getChildFile ("v2").createDirectory();
        newExe.copyFileTo (rel.getChildFile ("v2").getChildFile (v2.files[0].sha256));
        extra.copyFileTo (rel.getChildFile ("v2").getChildFile (v2.files[1].sha256));
        put (rel.getChildFile ("manifesto.json"), toJson (v2));
        return std::make_pair (app, rel);
    };
    auto version = [] (const juce::File& app) { Manifest m; return readLocal (app, m).wasOk() ? m.version : juce::String(); };
    auto backups = [] (const juce::File& app) { return app.getChildFile (".atualizacao").findChildFiles (juce::File::findDirectories, false, "antigo-*").size(); };

    const auto made = setUp (root.getChildFile ("logica"), put (root.getChildFile ("exe-v2"), "exe v2"));
    const auto app = made.first;
    const auto rel = made.second;
    rep.check (runFromFolder (rel, app) == 0 && app.getChildFile ("WHYNOT LAB.exe").loadFileAsString() == "exe v2", "a v2 entra"_t);
    cleanup (app);
    rep.check (backups (app) == 1, "a v1 fica guardada até a v2 se provar, mesmo com a limpeza da partida"_t);

    rep.check (beginTrialStart (app) == TrialStart::counted, "a primeira partida da v2 conta"_t);
    endTrialStartCleanly (app);
    rep.check (beginTrialStart (app) == TrialStart::counted && beginTrialStart (app) == TrialStart::counted,
               "fechar pelo Sair não conta como queda: depois dele, mais duas partidas contam sem perguntar"_t);
    rep.check (beginTrialStart (app) == TrialStart::offerRollback, "depois de duas quedas seguidas, a partida pergunta se volta"_t);
    rep.check (app.getChildFile ("WHYNOT LAB.exe").loadFileAsString() == "exe v2" && version (app) == "v2", "perguntar não volta nada sozinho"_t);

    keepTrial (app);
    rep.check (beginTrialStart (app) == TrialStart::counted && beginTrialStart (app) == TrialStart::counted
                   && beginTrialStart (app) == TrialStart::offerRollback,
               "com \"Não\", a pergunta só volta depois de mais duas quedas"_t);

    bool exeChanged = false;
    rep.check (rollbackTrial (app, exeChanged).wasOk() && exeChanged, "com \"Sim\", volta (o exe mudou: a partida reabre o de antes)"_t);
    rep.check (app.getChildFile ("WHYNOT LAB.exe").loadFileAsString() == "exe v1" && version (app) == "v1" && ! app.getChildFile ("novo-v2.txt").exists(),
               "a v1 voltou inteira: exe, manifesto, e o arquivo que só a v2 trouxe saiu"_t);
    rep.check (app.getChildFile ("meu-projeto.wnl").loadFileAsString() == "{ meu beat }", "o arquivo da pessoa na pasta do app ficou"_t);
    rep.check (refusedVersion (app) == "v2" && beginTrialStart (app) == TrialStart::none, "a v2 fica anotada como recusada, e as partidas não contam mais"_t);
    rep.check (runFromFolder (rel, app) == 1 && version (app) == "v1", "a conferência não insiste na v2 (1)"_t);

    // uma v3 que abre bem: entra, se prova e solta a cópia de antes
    {
        const auto exe3 = put (root.getChildFile ("exe-v3"), "exe v3");
        const Manifest v3 { "v3", { Entry { "WHYNOT LAB.exe", exe3.getSize(), sha256Of (exe3), "v3" } }, 300 };
        rel.getChildFile ("v3").createDirectory();
        exe3.copyFileTo (rel.getChildFile ("v3").getChildFile (v3.files[0].sha256));
        put (rel.getChildFile ("manifesto.json"), toJson (v3));
        cleanup (app);
        rep.check (runFromFolder (rel, app) == 0 && version (app) == "v3" && backups (app) == 1, "uma v3 mais nova entra, com a v1 guardada"_t);
        rep.check (beginTrialStart (app) == TrialStart::counted, "a v3 conta a partida"_t);
        confirmTrial (app);
        rep.check (backups (app) == 0 && beginTrialStart (app) == TrialStart::none, "a v3 de pé se provou: a cópia de antes foi solta"_t);
    }

    // uma pasta com a v2 instalada pela troca e caída duas vezes (a prova pede a volta)
    auto crashedTwice = [&] (const juce::String& name)
    {
        const auto m = setUp (root.getChildFile (name), put (root.getChildFile (name + "-exe"), "exe v2"));
        const bool ok = runFromFolder (m.second, m.first) == 0 && beginTrialStart (m.first) == TrialStart::counted
                        && beginTrialStart (m.first) == TrialStart::counted && beginTrialStart (m.first) == TrialStart::offerRollback;
        return std::make_pair (m.first, ok);
    };
    auto text = [] (const juce::File& f) { return f.loadFileAsString(); };
    auto journalLeft = [] (const juce::File& a) { return a.getChildFile (".atualizacao/troca.txt").exists(); };

    // a pessoa extrai o zip da v3 por cima da v2 que caiu: a prova velha não vale mais, sai, e nada é oferecido
    {
        const auto [zipApp, ok] = crashedTwice ("zip-por-cima");
        const auto exe3 = put (zipApp.getChildFile ("WHYNOT LAB.exe"), "exe v3");
        const Manifest v3 { "v3", { Entry { "WHYNOT LAB.exe", exe3.getSize(), sha256Of (exe3), "v3" } }, 300 };
        localManifestFile (zipApp).replaceWithText (toJson (v3));
        bool changed = false;
        rep.check (ok && beginTrialStart (zipApp) == TrialStart::none && ! zipApp.getChildFile (".atualizacao/prova.txt").exists()
                       && rollbackTrial (zipApp, changed).failed() && text (exe3) == "exe v3" && version (zipApp) == "v3",
                   "zip da v3 extraído por cima da v2 que caiu: a prova velha sai e a v3 não oferece voltar"_t);
    }

    // uma cópia da versão de antes estragada: a volta nem começa
    {
        const auto [bad, ok] = crashedTwice ("copia-estragada");
        const auto saved = bad.getChildFile (".atualizacao").findChildFiles (juce::File::findFiles, true, "WHYNOT LAB.exe");
        const bool spoiled = saved.size() == 1 && saved[0].replaceWithText ("estragado");
        bool changed = false;
        const auto r = rollbackTrial (bad, changed);
        rep.check (ok && spoiled && r.failed() && text (bad.getChildFile ("WHYNOT LAB.exe")) == "exe v2" && version (bad) == "v2"
                       && bad.getChildFile ("novo-v2.txt").exists() && ! journalLeft (bad) && refusedVersion (bad).isEmpty(),
                   "com a cópia de antes estragada, a volta nem começa e a v2 fica inteira: "_t + r.getErrorMessage());
    }

    // a volta interrompida no meio (o PC desligou): o diário fica, e a próxima partida termina a volta
    {
        const auto [cut, ok] = crashedTwice ("volta-interrompida");
        swapStepHookForTest() = [] (const juce::String& step) { return step == "volta"; };
        bool changed = false;
        const auto r = rollbackTrial (cut, changed);
        swapStepHookForTest() = nullptr;
        rep.check (ok && r.failed() && journalLeft (cut) && refusedVersion (cut) == "v2", "a volta grava o diário e a recusada antes de mexer"_t);
        const auto rec = recoverInterrupted (cut);
        rep.check (text (cut.getChildFile ("WHYNOT LAB.exe")) == "exe v1" && version (cut) == "v1" && ! cut.getChildFile ("novo-v2.txt").exists()
                       && ! journalLeft (cut) && rec.message.isNotEmpty() && beginTrialStart (cut) == TrialStart::none
                       && text (cut.getChildFile ("meu-projeto.wnl")) == "{ meu beat }",
                   "a volta interrompida termina na partida seguinte: a v1 inteira, sem prova e sem diário"_t);
        rep.check (rec.message.contains ("volta") && ! rec.message.contains ("atualizar de novo"),
                   "o recado diz que a volta foi terminada, sem mandar atualizar de novo: "_t + rec.message);
    }

    // um zip novo extraído por cima de uma volta que parou no meio: o diário não é mais da pasta e sai sem mexer
    {
        const auto [zipped, ok] = crashedTwice ("zip-sobre-volta");
        swapStepHookForTest() = [] (const juce::String& step) { return step == "volta"; };
        bool changed = false;
        const bool cutOff = rollbackTrial (zipped, changed).failed() && journalLeft (zipped);
        swapStepHookForTest() = nullptr;
        const auto exe3 = put (zipped.getChildFile ("WHYNOT LAB.exe"), "exe v3");
        const Manifest v3 { "v3", { Entry { "WHYNOT LAB.exe", exe3.getSize(), sha256Of (exe3), "v3" } }, 300 };
        localManifestFile (zipped).replaceWithText (toJson (v3));
        recoverInterrupted (zipped);
        rep.check (ok && cutOff && ! journalLeft (zipped) && text (exe3) == "exe v3" && version (zipped) == "v3",
                   "zip da v3 extraído por cima de uma volta pela metade: o diário sai e a v3 fica inteira"_t);
    }

   #if JUCE_WINDOWS
    // um arquivo preso no meio da volta (antivírus): ela para, e a partida seguinte termina
    {
        const auto [held, ok] = crashedTwice ("volta-arquivo-preso");
        bool changed = false, failed = false, left = false;
        {
            ExclusiveOpen lockFile (held.getChildFile ("novo-v2.txt"));
            failed = lockFile.ok() && rollbackTrial (held, changed).failed();
            left = journalLeft (held);
        }
        recoverInterrupted (held);
        rep.check (ok && failed && left && text (held.getChildFile ("WHYNOT LAB.exe")) == "exe v1" && version (held) == "v1"
                       && ! held.getChildFile ("novo-v2.txt").exists() && ! journalLeft (held),
                   "um arquivo preso no meio da volta: o diário fica, e solto o arquivo a próxima partida termina a volta"_t);
    }

    // dois cliques no ícone: a partida de antes ainda de pé não é uma queda; um PID dela reaproveitado por outro
    // programa não segura a contagem
    {
        const auto self = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
        const auto m = setUp (root.getChildFile ("duas-janelas"), put (root.getChildFile ("duas-janelas-exe"), "exe v2"));
        const bool ok = runFromFolder (m.second, m.first) == 0 && beginTrialStart (m.first) == TrialStart::counted;
        const auto proof = m.first.getChildFile (".atualizacao/prova.txt");
        auto countedBy = [&proof] (int pid)
        {
            auto lines = juce::StringArray::fromLines (proof.loadFileAsString());
            lines.set (2, "1 " + juce::String (pid));
            proof.replaceWithText (lines.joinIntoString ("\n"));
        };

        // a outra partida: um WHYNOT LAB de pé (uma cópia deste exe, longe da pasta, esperando este processo)
        const auto otherExe = root.getChildFile ("duas-janelas-outra").getChildFile (self.getFileName());
        otherExe.getParentDirectory().createDirectory();
        self.copyFileTo (otherExe);
        Spawned other ({ otherExe.getFullPathName(), "--esperar-pid=" + juce::String (Session::currentPid()), "--atualizar-de",
                         root.getChildFile ("nada").getFullPathName() });
        juce::Thread::sleep (1000);
        countedBy (other.pid());
        const bool notCounted = other.running() && beginTrialStart (m.first) == TrialStart::none && beginTrialStart (m.first) == TrialStart::none;
        other.kill();
        rep.check (ok && notCounted && beginTrialStart (m.first) == TrialStart::counted,
                   "com a partida de antes ainda de pé (dois cliques), a nova não conta como queda; fechada a outra, conta"_t);

        // o PID da partida que caiu, agora de outro programa: é queda, conta
        Spawned stranger ({ juce::File::getSpecialLocation (juce::File::windowsSystemDirectory).getChildFile ("PING.EXE").getFullPathName(),
                            "-n", "30", "127.0.0.1" });
        countedBy (stranger.pid());
        rep.check (stranger.running() && beginTrialStart (m.first) == TrialStart::counted,
                   "o PID da partida que caiu reaproveitado por outro programa não segura a contagem"_t);
    }

    // um exe de verdade que cai: o deste autoteste, posto como a v2 numa pasta, abre com --teste-queda, conta a
    // partida e sai sem fechar direito, como uma queda
    {
        const auto self = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
        const auto realMade = setUp (root.getChildFile ("exe-que-cai"), self);
        const auto real = realMade.first;
        rep.check (runFromFolder (realMade.second, real) == 0 && sha256Of (real.getChildFile ("WHYNOT LAB.exe")) == sha256Of (self),
                   "a v2 (um exe de verdade) entra"_t);

        auto crash = [&real]
        {
            juce::ChildProcess p;
            juce::StringArray command;
            command.add (real.getChildFile ("WHYNOT LAB.exe").getFullPathName());
            command.add ("--teste-queda");
            return p.start (command) && p.waitForProcessToFinish (60000) ? (int) p.getExitCode() : -1;
        };
        const int first = crash();
        const int second = crash();
        rep.check (first == 3 && second == 3, "o exe novo caiu duas vezes ao abrir (saída "_t + juce::String (first) + " e " + juce::String (second) + ")");
        rep.check (beginTrialStart (real) == TrialStart::offerRollback, "na terceira partida, a volta é oferecida"_t);

        // outra janela aberta na pasta (o exe novo de pé): a volta é recusada sem mexer em nada
        {
            juce::ChildProcess blocker;
            juce::StringArray command;
            command.add (real.getChildFile ("WHYNOT LAB.exe").getFullPathName());
            command.add ("--esperar-pid=" + juce::String (Session::currentPid()));
            command.add ("--atualizar-de");
            command.add (root.getChildFile ("nada").getFullPathName());
            const bool started = blocker.start (command, 0);
            juce::Thread::sleep (1500);
            bool changed = false;
            const auto r = rollbackTrial (real, changed, 5000);   // o app espera 25 s; o exe que segura aqui dura 20
            blocker.kill();
            blocker.waitForProcessToFinish (5000);
            rep.check (started && r.failed() && r.getErrorMessage().contains ("outro WHYNOT LAB") && sha256Of (real.getChildFile ("WHYNOT LAB.exe")) == sha256Of (self)
                           && refusedVersion (real).isEmpty() && ! journalLeft (real),
                       "com outra janela aberta na pasta, a volta é recusada e nada muda: "_t + r.getErrorMessage());
        }

        // o "Sim" dado pelo próprio exe novo, que está rodando do lugar que volta
        juce::ChildProcess yes;
        juce::StringArray command;
        command.add (real.getChildFile ("WHYNOT LAB.exe").getFullPathName());
        command.add ("--teste-volta");
        const int code = yes.start (command) && yes.waitForProcessToFinish (60000) ? (int) yes.getExitCode() : -1;
        rep.check (code == 0 && real.getChildFile ("WHYNOT LAB.exe").loadFileAsString() == "exe v1" && version (real) == "v1"
                       && real.getChildFile ("meu-projeto.wnl").loadFileAsString() == "{ meu beat }" && ! journalLeft (real),
                   "com um clique, o próprio exe novo pôs a v1 de volta e o projeto da pessoa ficou (saída "_t + juce::String (code) + ")");

        // a volta que não dá (a cópia de antes estragada): o "Sim" mostra o motivo e onde baixar uma versão que abre
        {
            const auto spoiledMade = setUp (root.getChildFile ("exe-que-cai-sem-copia"), self);
            const auto spoiled = spoiledMade.first;
            const bool in = runFromFolder (spoiledMade.second, spoiled) == 0;
            auto run = [&spoiled] (const char* flag, juce::String* output)
            {
                juce::ChildProcess p;
                juce::StringArray command;
                command.add (spoiled.getChildFile ("WHYNOT LAB.exe").getFullPathName());
                command.add (flag);

                if (! p.start (command))
                    return -1;

                if (output != nullptr)
                    *output = p.readAllProcessOutput();

                return p.waitForProcessToFinish (60000) ? (int) p.getExitCode() : -1;
            };
            const bool crashed = run ("--teste-queda", nullptr) == 3 && run ("--teste-queda", nullptr) == 3;
            const auto saved = spoiled.getChildFile (".atualizacao").findChildFiles (juce::File::findFiles, true, "WHYNOT LAB.exe");
            const bool broke = saved.size() == 1 && saved[0].replaceWithText ("estragado");
            juce::String shown;
            const int failedCode = run ("--teste-volta", &shown);
            rep.check (in && crashed && broke && failedCode == 2 && shown.contains ("não está inteira") && shown.contains ("github.com/paulinrab-a11y/whynot-lab/releases")
                           && sha256Of (spoiled.getChildFile ("WHYNOT LAB.exe")) == sha256Of (self),
                       "a volta que não deu mostra o motivo e onde baixar o zip, e a pasta fica como estava: "_t + shown.replace ("\n", " "));
        }
    }
   #endif

    root.deleteRecursively();
}
} // namespace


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
    rep.check (appDir.getChildFile (".atualizacao").findChildFiles (juce::File::findDirectories, false, "antigo-*").size() == 1,
               "a limpeza da partida guarda a cópia antiga enquanto a versão nova não se provou"_t);
    confirmTrial (appDir);
    rep.check (appDir.getChildFile (".atualizacao").findChildFiles (juce::File::findDirectories, false, "antigo-*").isEmpty(),
               "a versão nova provada solta a cópia antiga"_t);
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

    runRobustnessSelfTest (rep, root, appDir, release);
    runTrialSelfTest (rep, root.getChildFile ("prova"));
    root.deleteRecursively();
}

} // namespace whynot::selftest
