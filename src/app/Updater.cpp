#include "Updater.h"

#include "Session.h"
#include "../common/Text.h"
#include "../common/StopThread.h"

#include <map>

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <tlhelp32.h>
#endif

namespace whynot::update
{

namespace
{
const char* const repoReleases = "https://github.com/paulinrab-a11y/whynot-lab/releases/";
const char* const workFolderName = ".atualizacao";
const char* const exeName = "WHYNOT LAB.exe";
constexpr int maxFiles = 5000;
constexpr juce::int64 maxFileSize = (juce::int64) 4 << 30;
constexpr int maxManifestBytes = 4 << 20;

bool isHex64 (const juce::String& s)
{
    return s.length() == 64 && s.containsOnly ("0123456789abcdef");
}

bool isWindowsReserved (const juce::String& part)
{
    const auto base = part.upToFirstOccurrenceOf (".", false, false).toUpperCase();

    for (auto* r : { "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
                     "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9" })
        if (base == r)
            return true;

    return false;
}

juce::File workFolder (const juce::File& app)    { return app.getChildFile (workFolderName); }
juce::File stagingFolder (const juce::File& app) { return workFolder (app).getChildFile ("baixando"); }
juce::File journalFile (const juce::File& app)   { return workFolder (app).getChildFile ("troca.txt"); }
juce::File trialFile (const juce::File& app)     { return workFolder (app).getChildFile ("prova.txt"); }
juce::File refusedFile (const juce::File& app)   { return workFolder (app).getChildFile ("recusada.txt"); }
juce::File newBeside (const juce::File& place)   { return place.getSiblingFile (place.getFileName() + ".wnl-novo"); }

juce::String otherWindowMessage() { return "outra janela do WHYNOT LAB está atualizando esta pasta agora; espere ela terminar"_t; }

/** Grava e manda para o disco (FlushFileBuffers) antes de seguir: o diário tem de sobreviver a um desligamento. */
bool writeDurably (const juce::File& f, const juce::String& text)
{
    f.deleteFile();
    juce::FileOutputStream out (f);

    if (! out.openedOk() || ! out.writeText (text, false, false, "\n"))
        return false;

    out.flush();
    return out.getStatus().wasOk();
}

juce::File target (const juce::File& app, const juce::String& path)
{
    // isSafePath já recusou "..", unidade e barra invertida; a conferência de baixo é a segunda trava
    const auto f = app.getChildFile (path);
    return f.isAChildOf (app) ? f : juce::File();
}

/** Copia de um stream para outro com teto: nunca grava mais que `limit` bytes (o tamanho do manifesto + 1). */
juce::Result pump (juce::InputStream& in, juce::OutputStream& out, juce::int64 limit, const std::function<bool (juce::int64)>& progress)
{
    juce::HeapBlock<char> buffer (1 << 16);
    juce::int64 total = 0;

    for (;;)
    {
        const int n = in.read (buffer.get(), 1 << 16);

        if (n <= 0)
            break;

        total += n;

        if (total > limit)
            return juce::Result::fail ("o arquivo veio maior do que o manifesto diz"_t);

        if (! out.write (buffer.get(), (size_t) n))
            return juce::Result::fail ("não deu para gravar no disco (falta espaço?)"_t);

        if (progress && ! progress (total))
            return juce::Result::fail ("cancelado"_t);
    }

    return juce::Result::ok();
}

//==============================================================================
class GithubSource final : public Source
{
public:
    juce::Result fetchManifest (juce::String& json) override
    {
        juce::MemoryOutputStream out;
        const auto r = get (juce::String (repoReleases) + "latest/download/manifesto.json", out, maxManifestBytes, {});

        if (r.wasOk())
            json = out.toUTF8();

        return r;
    }

    juce::Result fetchFile (const Entry& e, juce::OutputStream& out, const std::function<bool (juce::int64)>& progress) override
    {
        return get (githubFileUrl (e), out, e.size + 1, progress);
    }

private:
    static juce::Result get (const juce::String& address, juce::OutputStream& out, juce::int64 limit,
                             const std::function<bool (juce::int64)>& progress)
    {
        jassert (address.startsWith ("https://github.com/paulinrab-a11y/whynot-lab/releases/"));
        int status = 0;
        // o GitHub manda para o armazenamento dele (objects.githubusercontent.com), também em HTTPS; o WinINet não
        // segue um redirecionamento de HTTPS para HTTP. O que chega é conferido pelo sha256 de qualquer jeito.
        auto in = juce::URL (address).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                             .withConnectionTimeoutMs (20000)
                                                             .withNumRedirectsToFollow (5)
                                                             .withStatusCode (&status));
        if (in == nullptr)
            return juce::Result::fail ("sem conexão com o GitHub"_t);

        if (status == 404)
            return juce::Result::fail ("a release não tem o arquivo (404)"_t);

        if (status != 200)
            return juce::Result::fail ("o GitHub respondeu "_t + juce::String (status));

        return pump (*in, out, limit, progress);
    }
};

class FolderSource final : public Source
{
public:
    explicit FolderSource (juce::File f) : folder (std::move (f)) {}

    juce::Result fetchManifest (juce::String& json) override
    {
        const auto f = folder.getChildFile ("manifesto.json");

        if (! f.existsAsFile() || f.getSize() > maxManifestBytes)
            return juce::Result::fail ("a release de teste não tem manifesto.json: "_t + f.getFullPathName());

        json = f.loadFileAsString();
        return juce::Result::ok();
    }

    juce::Result fetchFile (const Entry& e, juce::OutputStream& out, const std::function<bool (juce::int64)>& progress) override
    {
        // o mesmo desenho do GitHub: <pasta>/<tag>/<sha256>
        juce::FileInputStream in (folder.getChildFile (e.tag).getChildFile (e.sha256));

        if (! in.openedOk())
            return juce::Result::fail ("a release de teste não tem "_t + e.tag + "/" + e.sha256);

        return pump (in, out, e.size + 1, progress);
    }

private:
    juce::File folder;
};

class Worker final : public juce::Thread
{
public:
    explicit Worker (std::function<void()> j) : juce::Thread ("WHYNOT atualização"), job (std::move (j)) {}
    void run() override { job(); }

private:
    std::function<void()> job;
};
} // namespace

//==============================================================================
bool isValidTag (const juce::String& tag)
{
    if (tag.isEmpty() || tag.length() > 61 || ! juce::CharacterFunctions::isLetterOrDigit (tag[0]))
        return false;

    return tag.containsOnly ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-");
}

bool isSafePath (const juce::String& path)
{
    if (path.isEmpty() || path.length() > 200 || path.containsAnyOf ("\\:<>\"|?*") || path.startsWith ("/"))
        return false;

    for (auto c : path)
        if (c < 32)
            return false;

    const auto parts = juce::StringArray::fromTokens (path, "/", {});

    for (auto& p : parts)
        if (p.isEmpty() || p == "." || p == ".." || p.endsWith (".") || p.endsWith (" ") || isWindowsReserved (p))
            return false;

    // a pasta de trabalho e o manifesto local são do atualizador, não da release
    return ! parts[0].equalsIgnoreCase (workFolderName) && ! path.equalsIgnoreCase ("manifesto.json");
}

juce::Result parseManifest (const juce::String& json, Manifest& out)
{
    juce::var root;

    if (json.length() > maxManifestBytes || juce::JSON::parse (json, root).failed() || ! root.isObject())
        return juce::Result::fail ("o manifesto não é um JSON válido"_t);

    if (! root["formato"].isInt() || (int) root["formato"] != 1)
        return juce::Result::fail ("formato de manifesto desconhecido (esta versão do app lê o 1)"_t);

    Manifest m;
    m.version = root["versao"].toString();

    if (! root["versao"].isString() || ! isValidTag (m.version))
        return juce::Result::fail ("versão inválida no manifesto"_t);

    auto* list = root["arquivos"].getArray();

    if (list == nullptr || list->isEmpty() || list->size() > maxFiles)
        return juce::Result::fail ("o manifesto não tem a lista de arquivos"_t);

    std::map<juce::String, int> seen;
    bool hasExe = false;

    for (auto& v : *list)
    {
        Entry e;
        e.path = v["caminho"].toString();
        e.sha256 = v["sha256"].toString();
        e.tag = v["tag"].toString();
        const auto& size = v["tamanho"];

        if (! v.isObject() || ! isSafePath (e.path))
            return juce::Result::fail ("caminho recusado no manifesto: "_t + e.path);

        if (! isHex64 (e.sha256))
            return juce::Result::fail ("sha256 inválido no manifesto: "_t + e.path);

        if (! isValidTag (e.tag))
            return juce::Result::fail ("tag inválida no manifesto: "_t + e.path);

        if (! (size.isInt() || size.isInt64()) || (juce::int64) size < 0 || (juce::int64) size > maxFileSize)
            return juce::Result::fail ("tamanho inválido no manifesto: "_t + e.path);

        e.size = (juce::int64) size;

        if (seen[e.path.toLowerCase()]++ > 0)
            return juce::Result::fail ("caminho repetido no manifesto: "_t + e.path);

        hasExe = hasExe || e.path == exeName;
        m.files.push_back (std::move (e));
    }

    if (! hasExe)
        return juce::Result::fail ("o manifesto não tem o WHYNOT LAB.exe"_t);

    const auto& order = root["ordem"];

    if (! order.isVoid() && (! (order.isInt() || order.isInt64()) || (juce::int64) order <= 0))
        return juce::Result::fail ("ordem inválida no manifesto"_t);

    m.order = order.isVoid() ? 0 : (juce::int64) order;
    out = std::move (m);
    return juce::Result::ok();
}

bool isNewer (const Manifest& remote, const Manifest& local)
{
    if (remote.version == local.version)
        return false;

    if (local.version.isEmpty())
        return true;

    if (remote.order > 0 && local.order > 0)
        return remote.order > local.order;

    if (remote.order > 0 || local.order > 0)
        return remote.order > 0;

    return remote.version.compareNatural (local.version) > 0;
}

juce::String toJson (const Manifest& m)
{
    juce::Array<juce::var> files;

    for (auto& e : m.files)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("caminho", e.path);
        o->setProperty ("tamanho", e.size);
        o->setProperty ("sha256", e.sha256);
        o->setProperty ("tag", e.tag);
        files.add (juce::var (o));
    }

    auto* root = new juce::DynamicObject();
    root->setProperty ("formato", 1);
    root->setProperty ("versao", m.version);

    if (m.order > 0)
        root->setProperty ("ordem", m.order);

    root->setProperty ("arquivos", files);
    return juce::JSON::toString (juce::var (root));
}

juce::File localManifestFile (const juce::File& appFolder) { return appFolder.getChildFile ("manifesto.json"); }

juce::Result readLocal (const juce::File& appFolder, Manifest& out)
{
    const auto f = localManifestFile (appFolder);

    if (! f.existsAsFile())
        return juce::Result::fail ("esta cópia do app não veio de uma release (não tem o manifesto.json ao lado do exe)"_t);

    if (parseManifest (f.loadFileAsString(), out).failed())
        out = {};   // estragado: a próxima atualização baixa e confere tudo

    return juce::Result::ok();
}

UpdateLock::UpdateLock (const juce::File& appFolder, int waitMs)
    : lock ("WHYNOT-LAB-atualizacao-" + juce::String::toHexString (appFolder.getFullPathName().toLowerCase().hashCode64()))
{
    ok = lock.enter (waitMs);
}

UpdateLock::~UpdateLock()
{
    if (ok)
        lock.exit();
}

bool folderAcceptsWrites (const juce::File& appFolder)
{
    // criar ao lado do exe e renomear de lá para a pasta de trabalho: as duas coisas que a troca faz
    const auto probe = appFolder.getChildFile (".wnl-teste-de-gravacao");
    const auto moved = workFolder (appFolder).getChildFile ("teste-de-gravacao");
    const bool ok = workFolder (appFolder).createDirectory() && probe.replaceWithText ("ok") && probe.moveFileTo (moved);
    probe.deleteFile();
    moved.deleteFile();
    return ok;
}

std::unique_ptr<Source> githubSource()                          { return std::make_unique<GithubSource>(); }
std::unique_ptr<Source> folderSource (const juce::File& folder) { return std::make_unique<FolderSource> (folder); }

juce::String githubFileUrl (const Entry& e)
{
    return juce::String (repoReleases) + "download/" + e.tag + "/" + e.sha256;
}

juce::String sha256Of (const juce::File& f)
{
    return juce::SHA256 (f).toHexString();
}

namespace
{
/** O sha de um arquivo que abre; false se ele não abre agora (aberto sem dividir por outro programa): o
    juce::SHA256 (File) daria o sha de um arquivo vazio, e um diário com ele nunca bateria (25/12). */
bool readableSha (const juce::File& f, juce::String& out)
{
    juce::FileInputStream in (f);

    if (! in.openedOk())
        return false;

    out = juce::SHA256 (in).toHexString();
    return true;
}

/** Põe no disco o que já foi escrito no arquivo (abre sem truncar, só para o flush). */
bool flushToDisk (const juce::File& f)
{
    juce::FileOutputStream out (f);

    if (! out.openedOk())
        return false;

    out.flush();
    return ! out.getStatus().failed();
}

/** Outro processo rodando o exe desta pasta (outra janela do app): com ele aberto, a troca do exe pode não ser
    de uma vez só. */
bool otherWindowRunning (const juce::File& appFolder)
{
   #if JUCE_WINDOWS
    // o nome longo dos dois lados: a pasta pode vir com nome curto (C:\Users\RUNNER~1), o processo vem sempre longo
    auto longName = [] (const juce::String& path)
    {
        wchar_t buffer[4096];
        const auto n = GetLongPathNameW (path.toWideCharPointer(), buffer, (DWORD) (sizeof (buffer) / sizeof (buffer[0])));
        return n > 0 && n < sizeof (buffer) / sizeof (buffer[0]) ? juce::String (buffer, (size_t) n) : path;
    };

    const auto exe = longName (appFolder.getChildFile (exeName).getFullPathName());
    const auto snap = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);

    if (snap == INVALID_HANDLE_VALUE)
        return false;

    PROCESSENTRY32W pe {};
    pe.dwSize = sizeof (pe);
    bool found = false;

    for (BOOL more = Process32FirstW (snap, &pe); more && ! found; more = Process32NextW (snap, &pe))
    {
        if (pe.th32ProcessID == GetCurrentProcessId() || juce::String (pe.szExeFile).compareIgnoreCase (exeName) != 0)
            continue;

        if (const auto h = OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID))
        {
            wchar_t path[4096];
            DWORD n = (DWORD) (sizeof (path) / sizeof (path[0]));

            if (QueryFullProcessImageNameW (h, 0, path, &n))
                found = longName (juce::String (path, (size_t) n)).equalsIgnoreCase (exe);

            CloseHandle (h);
        }
    }

    CloseHandle (snap);
    return found;
   #else
    juce::ignoreUnused (appFolder);
    return false;
   #endif
}

/** otherWindowRunning, com até `waitMs` para sair: o vigia de queda (--vigiar-queda, o mesmo exe da pasta) de uma
    janela que acabou de fechar sai logo depois dela, e a troca não pode contar com ele (25/12). */
bool otherWindowStays (const juce::File& appFolder, int waitMs = 5000)
{
    for (int waited = 0; otherWindowRunning (appFolder); waited += 100)
    {
        if (waited >= waitMs)
            return true;

        juce::Thread::sleep (100);
    }

    return false;
}

juce::String otherWindowOpenMessage (const char* what)
{
    return "outro WHYNOT LAB está aberto nesta pasta (uma janela, ou o app rodando sem janela). Feche-o e abra o app de novo para "_t
           + juce::String (what);
}
} // namespace

Plan makePlan (const Manifest& local, const Manifest& remote, const juce::File& appFolder)
{
    Plan plan;
    plan.remote = remote;
    std::map<juce::String, const Entry*> before;

    for (auto& e : local.files)
        before[e.path.toLowerCase()] = &e;

    for (auto& e : remote.files)
    {
        const auto it = before.find (e.path.toLowerCase());
        const auto f = target (appFolder, e.path);
        const bool same = it != before.end() && it->second->sha256 == e.sha256 && f.existsAsFile() && f.getSize() == e.size;

        if (! same)
        {
            plan.toDownload.push_back (e);
            plan.bytes += e.size;
        }
    }

    return plan;
}

juce::Result download (const Plan& plan, Source& source, const juce::File& appFolder,
                       const std::function<bool (juce::int64, juce::int64)>& progress)
{
    const auto staging = stagingFolder (appFolder);
    UpdateLock lock (appFolder, 0);

    if (! lock.locked())
        return juce::Result::fail (otherWindowMessage());

    if (! staging.createDirectory())
        return juce::Result::fail ("não deu para criar "_t + staging.getFullPathName() + " (a pasta do app aceita gravação?)");

    // disco cheio: avisa antes de baixar, com folga para o manifesto e o diário da troca
    juce::int64 missing = 0;

    for (auto& e : plan.toDownload)
        if (const auto f = staging.getChildFile (e.sha256); ! (f.existsAsFile() && f.getSize() == e.size))
            missing += e.size;

    const auto needed = missing + ((juce::int64) 64 << 20);

    if (const auto freeBytes = staging.getBytesFreeOnVolume(); missing > 0 && freeBytes > 0 && freeBytes < needed)
        return juce::Result::fail ("falta espaço no disco: a atualização precisa de "_t + juce::String (needed >> 20) + " MB livres onde o app está ("
                                   + juce::String (freeBytes >> 20) + " MB livres)");

    juce::int64 done = 0;

    for (auto& e : plan.toDownload)
    {
        const auto file = staging.getChildFile (e.sha256);

        // já baixado e conferido numa tentativa anterior (ou o mesmo conteúdo em outro caminho)
        if (file.existsAsFile() && file.getSize() == e.size && sha256Of (file) == e.sha256)
        {
            done += e.size;
            continue;
        }

        file.deleteFile();
        const auto partial = staging.getChildFile (e.sha256 + ".parcial");
        partial.deleteFile();
        juce::Result r = juce::Result::ok();

        {
            juce::FileOutputStream out (partial);

            if (! out.openedOk())
                return juce::Result::fail ("não deu para gravar em "_t + partial.getFullPathName());

            r = source.fetchFile (e, out, [&] (juce::int64 n) { return ! progress || progress (done + n, plan.bytes); });
            out.flush();

            if (r.wasOk() && out.getStatus().failed())
                r = out.getStatus();
        }

        if (r.wasOk() && partial.getSize() < e.size)
            r = juce::Result::fail ("o download parou no meio (a conexão caiu?). O que já veio inteiro fica guardado: tente de novo"_t);

        if (r.wasOk() && partial.getSize() != e.size)
            r = juce::Result::fail ("o tamanho de "_t + e.path + " não bate com o manifesto");

        if (r.wasOk() && sha256Of (partial) != e.sha256)
            r = juce::Result::fail ("o SHA-256 de "_t + e.path + " não bate com o manifesto: o arquivo foi recusado");

        if (r.wasOk() && ! partial.moveFileTo (file))
            r = juce::Result::fail ("não deu para guardar "_t + e.path);

        if (r.failed())
        {
            partial.deleteFile();
            return juce::Result::fail (e.path + ": " + r.getErrorMessage());
        }

        done += e.size;
    }

    if (progress)
        progress (plan.bytes, plan.bytes);

    // o --instalar-atualizacao refaz o plano a partir daqui (o manifesto baixado já passou pelo parseManifest)
    if (! staging.getChildFile ("manifesto.json").replaceWithText (toJson (plan.remote)))
        return juce::Result::fail ("não deu para guardar o manifesto baixado"_t);

    return juce::Result::ok();
}

namespace
{
/** Põe `from` no lugar de `to` de uma vez (no NTFS, um rename só: `to` nunca fica vazio). Falha se `to` é um exe
    rodando (o Windows deixa renomear um exe aberto, não substituir). */
bool renameOver (const juce::File& from, const juce::File& to)
{
   #if JUCE_WINDOWS
    return MoveFileExW (from.getFullPathName().toWideCharPointer(), to.getFullPathName().toWideCharPointer(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
   #else
    return from.moveFileTo (to);
   #endif
}

/** Guarda `place` em `saved` sem tirá-lo do lugar: hard link (sem copiar nada), ou, num disco sem link (pendrive
    exFAT), cópia para `.parcial`, conferida e no disco antes de ganhar o nome: um `saved` nunca é uma cópia pela
    metade (25/12). */
bool keepCopy (const juce::File& place, const juce::File& saved)
{
    saved.deleteFile();

   #if JUCE_WINDOWS
    if (! noHardLinkForTest()
        && CreateHardLinkW (saved.getFullPathName().toWideCharPointer(), place.getFullPathName().toWideCharPointer(), nullptr) != 0)
        return true;
   #endif

    const auto partial = saved.getSiblingFile (saved.getFileName() + ".parcial");

    if (! place.copyFileTo (partial))
        return false;

    if (auto& hook = swapStepHookForTest())
        hook ("copiou " + saved.getFileName() + ".parcial");   // (autoteste) pode estragar a cópia aqui

    return partial.getSize() == place.getSize() && flushToDisk (partial) && renameOver (partial, saved);
}

/** Uma linha do diário: "1|<sha novo>|<sha antigo>|caminho" (havia arquivo antes) ou "0|<sha novo>|-|caminho" (é
    novo); "-" no lugar do sha = não conferido (o manifesto). */
struct JournalLine
{
    bool existed = false;
    juce::String newSha, oldSha, path;

    bool parse (const juce::String& line)
    {
        auto rest = line;
        juce::StringArray f;

        for (int i = 0; i < 3; ++i)
        {
            if (! rest.contains ("|"))
                return false;

            f.add (rest.upToFirstOccurrenceOf ("|", false, false));
            rest = rest.fromFirstOccurrenceOf ("|", false, false);
        }

        existed = f[0] == "1";
        newSha = f[1];
        oldSha = f[2];
        path = rest;
        return (f[0] == "1" || f[0] == "0") && path.isNotEmpty();
    }
};

/** Desfaz uma troca pelas linhas do diário. O que já é o de antes não é tocado (um arquivo preso por um antivírus não
    impede a volta); o de antes volta de uma vez por cima do novo, só se a cópia guardada é mesmo ele (sha); o que é
    novo sai (renomeado para a cópia antiga). true só se tudo voltou mesmo: com a cópia antiga sumida ou estragada e o
    novo no lugar, false. */
bool undoSwap (const juce::File& app, const juce::File& backup, const juce::StringArray& lines, bool& exeChanged)
{
    bool allBack = true;

    for (auto& text : lines)
    {
        JournalLine line;

        if (! line.parse (text))
            continue;

        const auto& path = line.path;
        const auto place = target (app, path);

        if (place == juce::File() || path.contains (".."))
            continue;

        const auto saved = backup.getChildFile (path);
        newBeside (place).deleteFile();

        if (line.existed)
        {
            juce::String placeSha;

            if (place.existsAsFile() && ! readableSha (place, placeSha))
            {
                allBack = false;   // não abre agora: não dá para saber o que está no lugar
                continue;
            }

            if (line.oldSha != "-" && placeSha == line.oldSha)
                continue;   // nunca saiu do lugar, ou já voltou

            if (saved.existsAsFile() && (line.oldSha == "-" || sha256Of (saved) == line.oldSha))
            {
                const bool wasNew = path == exeName && placeSha == line.newSha;

                if (! renameOver (saved, place))
                {
                    // o lugar é o exe que está rodando (a versão nova abriu e está desfazendo): renomeia e põe
                    const auto away = backup.getChildFile ("descartado").getChildFile (path);

                    if (! away.getParentDirectory().createDirectory() || ! place.moveFileTo (away))
                    {
                        allBack = false;
                        continue;
                    }

                    if (! renameOver (saved, place))
                    {
                        renameOver (away, place);   // o que estava volta na hora: a pasta nunca fica sem ele
                        allBack = false;
                        continue;
                    }
                }

                exeChanged = exeChanged || wasNew;
            }
            else if (placeSha.isEmpty() || (line.newSha != "-" && placeSha == line.newSha))
            {
                allBack = false;   // o de antes não está inteiro em lugar nenhum: não dá para dizer que voltou
            }
            // senão: ainda não tinha sido tocado
        }
        else if (place.existsAsFile())
        {
            const auto away = backup.getChildFile ("descartado").getChildFile (path);

            if (! away.getParentDirectory().createDirectory() || ! place.moveFileTo (away))
                place.deleteFile();

            allBack = allBack && ! place.exists();
        }
    }

    localManifestFile (app).getSiblingFile ("manifesto.json.novo").deleteFile();
    return allBack;
}
/** A prova vai inteira ou não vai: grava ao lado e entra por cima de uma vez (um desligamento no meio não deixa uma
    prova pela metade, que seria lida como "sem prova"). */
bool writeTrialText (const juce::File& app, const juce::String& text)
{
    const auto f = trialFile (app);
    const auto fresh = f.getSiblingFile (f.getFileName() + ".novo");
    return writeDurably (fresh, text) && renameOver (fresh, f);
}
} // namespace

std::function<bool (const juce::String&)>& swapStepHookForTest()
{
    static std::function<bool (const juce::String&)> hook;
    return hook;
}

bool& noHardLinkForTest()
{
    static bool noLink = false;
    return noLink;
}

juce::Result install (const Plan& plan, const juce::File& appFolder)
{
    const auto staging = stagingFolder (appFolder);

    // uma troca interrompida que ainda não foi desfeita: o diário dela é o caminho de volta, não grava por cima
    if (journalFile (appFolder).exists())
        return juce::Result::fail ("uma atualização anterior parou no meio e ainda não foi desfeita. Feche e abra o app (a partida desfaz) e tente de novo"_t);

    // tudo baixado e conferido de novo antes de mexer em qualquer arquivo: o que vai rodar é o que o manifesto diz
    for (auto& e : plan.toDownload)
    {
        const auto file = staging.getChildFile (e.sha256);

        if (target (appFolder, e.path) == juce::File())
            return juce::Result::fail ("caminho fora da pasta do app: "_t + e.path);

        if (! file.existsAsFile() || file.getSize() != e.size || sha256Of (file) != e.sha256)
            return juce::Result::fail (e.path + " não está baixado e conferido; baixe de novo"_t);
    }

    const auto manifest = localManifestFile (appFolder);
    const auto backupName = "antigo-" + juce::String (juce::Time::currentTimeMillis());
    const auto backup = workFolder (appFolder).getChildFile (backupName);
    const auto journal = journalFile (appFolder);
    auto& stop = swapStepHookForTest();

    // o que já está no lugar com o conteúdo novo (uma troca que parou e foi refeita, uma cópia à mão) não é tocado
    // nem entra no diário: senão a volta acharia "o novo no lugar e o de antes sumido" para sempre (25/12)
    std::vector<Entry> todo;
    juce::StringArray lines;

    for (auto& e : plan.toDownload)
    {
        const auto place = target (appFolder, e.path);
        juce::String oldSha;

        if (place.existsAsFile() && ! readableSha (place, oldSha))
            return juce::Result::fail ("não deu para ler "_t + e.path + " (aberto em outro programa?). Nada mudou: a versão de antes continua aí.");

        if (oldSha == e.sha256)
            continue;

        todo.push_back (e);
        lines.add ((oldSha.isNotEmpty() ? "1|" : "0|") + e.sha256 + "|" + (oldSha.isNotEmpty() ? oldSha : juce::String ("-")) + "|" + e.path);
    }

    // o diário vai para o disco antes de qualquer arquivo mudar: com ele, um desligamento no meio tem volta
    lines.add ((manifest.existsAsFile() ? "1|" : "0|") + juce::String ("-|-|manifesto.json"));

    Manifest before;
    readLocal (appFolder, before);
    const auto versions = "versoes|" + before.version + "|" + plan.remote.version;   // a partida só desfaz com uma destas na pasta

    if (! backup.createDirectory() || ! writeDurably (journal, backupName + "\n" + versions + "\n" + lines.joinIntoString ("\n") + "\nfim\n"))
    {
        journal.deleteFile();
        return juce::Result::fail ("não deu para gravar em "_t + workFolder (appFolder).getFullPathName() + ". Nada mudou: a versão de antes continua aí.");
    }

    auto fail = [&] (const juce::String& why)
    {
        bool exeChanged = false;

        if (undoSwap (appFolder, backup, lines, exeChanged))
        {
            journal.deleteFile();
            return juce::Result::fail (why + ". Nada mudou: a versão de antes continua aí."_t);
        }

        // o diário fica, e a próxima partida tenta desfazer de novo
        return juce::Result::fail (why + ". A troca parou no meio e nem tudo voltou ainda: feche e abra o app, que a partida termina de pôr a versão de antes."_t);
    };

    // 1) cada arquivo novo para o lado do seu lugar (o lento: disco cheio ou pasta sem permissão param aqui, com a
    //    pasta do app intacta). Movido do que foi baixado (mesmo disco, sem cópia), copiado se o mesmo conteúdo
    //    vai para mais de um caminho.
    std::map<juce::String, int> uses;

    for (auto& e : todo)
        ++uses[e.sha256];

    for (auto& e : todo)
    {
        const auto place = target (appFolder, e.path);
        const auto fresh = newBeside (place);
        const auto staged = staging.getChildFile (e.sha256);
        const bool lastUse = --uses[e.sha256] == 0;

        if (place.isDirectory() || ! place.getParentDirectory().createDirectory()
            || ! (lastUse ? staged.moveFileTo (fresh) : (staged.copyFileTo (fresh) && flushToDisk (fresh))) || fresh.getSize() != e.size)
            return fail ("não deu para preparar "_t + e.path + " (falta espaço ou a pasta não aceita gravação?)");

        if (stop && stop ("preparou " + e.path))
            return juce::Result::fail ("interrompido"_t);
    }

    // 2) o antigo fica guardado (link, sem sair do lugar) e o novo entra por cima de uma vez: o lugar nunca fica
    //    vazio. Só quando o lugar é o exe que está rodando (o --atualizar-de, ou a troca de uma versão antiga) o
    //    Windows não deixa substituir: aí ele sai e o novo entra, dois renames seguidos, com o antigo já guardado.
    for (auto& e : todo)
    {
        const auto place = target (appFolder, e.path);
        const auto fresh = newBeside (place);
        const auto saved = backup.getChildFile (e.path);

        if (place.existsAsFile())
        {
            if (! saved.getParentDirectory().createDirectory() || ! keepCopy (place, saved))
                return fail ("não deu para guardar "_t + e.path + " (falta espaço?)");

            if (stop && stop ("guardou " + e.path))
                return juce::Result::fail ("interrompido"_t);

            if (! renameOver (fresh, place))
            {
                const auto away = backup.getChildFile ("em-uso").getChildFile (e.path);

                if (! away.getParentDirectory().createDirectory() || ! place.moveFileTo (away))
                    return fail ("não deu para pôr "_t + e.path + " no lugar (o arquivo está aberto em outro programa?)");

                if (! renameOver (fresh, place))
                {
                    renameOver (away, place);   // o de antes volta na hora: a pasta nunca fica sem ele
                    return fail ("não deu para pôr "_t + e.path + " no lugar (o arquivo novo está preso por outro programa, um antivírus?)");
                }
            }
        }
        else if (! renameOver (fresh, place))
        {
            return fail ("não deu para pôr "_t + e.path + " no lugar");
        }

        if (stop && stop ("trocou " + e.path))
            return juce::Result::fail ("interrompido"_t);
    }

    // 3) o manifesto: até aqui ele dizia a versão antiga
    const auto freshManifest = manifest.getSiblingFile ("manifesto.json.novo");

    if (! writeDurably (freshManifest, toJson (plan.remote)))
        return fail ("não deu para gravar o manifesto novo"_t);

    if ((manifest.existsAsFile() && ! keepCopy (manifest, backup.getChildFile ("manifesto.json"))) || ! renameOver (freshManifest, manifest))
        return fail ("não deu para trocar o manifesto"_t);

    if (stop && stop ("manifesto"))
        return juce::Result::fail ("interrompido"_t);

    // 4) sem o diário, a troca vale
    if (! journal.deleteFile())
        return fail ("não deu para fechar o diário da troca"_t);

    // a versão de antes fica guardada até a nova se provar (sem a prova gravada, sai na próxima limpeza, como antes)
    writeTrialText (appFolder, backupName + "\n" + plan.remote.version + "\n0\n" + lines.joinIntoString ("\n") + "\nfim\n");

    staging.deleteRecursively();
    return juce::Result::ok();
}

juce::Result installStaged (const juce::File& appFolder)
{
    Manifest local, remote;
    const auto staged = stagingFolder (appFolder).getChildFile ("manifesto.json");

    if (! staged.existsAsFile())
        return juce::Result::fail ("não há atualização baixada"_t);

    // a janela antiga já fechou; outra janela pode estar baixando ou trocando: espera um pouco
    UpdateLock lock (appFolder, 3000);

    if (! lock.locked())
        return juce::Result::fail (otherWindowMessage());

    // outra janela aberta com o exe desta pasta: o Windows pode não deixar o exe novo entrar de uma vez (25/12)
    if (otherWindowStays (appFolder))
        return juce::Result::fail (otherWindowOpenMessage ("atualizar"));

    // com uma troca pela metade, o manifesto local pode já dizer a versão nova: o diário vem antes de comparar
    if (journalFile (appFolder).exists())
        return juce::Result::fail ("uma atualização anterior parou no meio e ainda não foi desfeita. Feche e abra o app (a partida desfaz) e tente de novo"_t);

    auto r = readLocal (appFolder, local);

    if (r.wasOk())
        r = parseManifest (staged.loadFileAsString(), remote);

    if (r.failed())
        return r;

    // já instalada (o app foi reaberto duas vezes) ou mais velha que a instalada (sobrou de antes): nada a trocar
    if (! isNewer (remote, local))
    {
        if (remote.version != local.version)
            stagingFolder (appFolder).deleteRecursively();

        return juce::Result::ok();
    }

    return install (makePlan (local, remote, appFolder), appFolder);
}

Recovery recoverInterrupted (const juce::File& appFolder)
{
    Recovery result;
    const auto journal = journalFile (appFolder);

    if (! journal.existsAsFile())
        return result;

    UpdateLock lock (appFolder, 0);

    if (! lock.locked())
        return result;   // outra janela está no meio da troca: o diário é dela

    // um diário que não abre agora (antivírus lendo) fica: lido como vazio, seria apagado com a troca pela metade
    juce::FileInputStream in (journal);

    if (! in.openedOk())
    {
        startupLog().add ("Atualização: o diário da troca existe mas não abriu agora (" + journal.getFullPathName() + "); fica para a próxima partida");
        return result;
    }

    auto lines = juce::StringArray::fromLines (in.readEntireStreamAsString());
    lines.removeEmptyStrings();

    // sem o "fim", o diário não terminou de ser gravado: nenhum arquivo tinha mudado ainda
    if (lines.size() < 3 || lines[lines.size() - 1] != "fim" || ! lines[0].startsWith ("antigo-") || lines[0].containsAnyOf ("/\\."))
    {
        journal.deleteFile();
        return result;
    }

    const auto backup = workFolder (appFolder).getChildFile (lines[0]);
    lines.removeRange (lines.size() - 1, 1);
    lines.remove (0);

    // o diário diz entre quais versões a troca (ou a volta) estava; um zip de outra versão extraído por cima depois
    // disso: o diário não é mais desta pasta, e sai sem mexer em nada (o diário de antes não tinha a linha)
    juce::String fromVersion, toVersion;

    for (auto& line : lines)
        if (line.startsWith ("versoes|"))
        {
            fromVersion = line.fromFirstOccurrenceOf ("|", false, false).upToFirstOccurrenceOf ("|", false, false);
            toVersion = line.fromLastOccurrenceOf ("|", false, false);
        }

    if (Manifest local; (fromVersion.isNotEmpty() || toVersion.isNotEmpty()) && readLocal (appFolder, local).wasOk() && local.version.isNotEmpty()
                        && local.version != fromVersion && local.version != toVersion)
    {
        journal.deleteFile();
        startupLog().add ("Atualização: o diário da troca era de " + fromVersion + " para " + toVersion + ", mas a pasta tem a "
                          + local.version + " (um zip extraído por cima?); o diário saiu sem mexer em nada");
        return result;
    }

    const bool rollingBack = fromVersion.isNotEmpty() && refusedVersion (appFolder) == fromVersion;   // a volta grava a recusada antes do diário

    if (! undoSwap (appFolder, backup, lines, result.exeChanged))
    {
        result.message = rollingBack ? "A volta para a versão de antes parou no meio e nem tudo voltou ainda; feche e abra o app de novo."_t
                                     : "Uma atualização foi interrompida no meio e nem tudo voltou ainda; feche e abra o app de novo."_t;
        return result;
    }

    journal.deleteFile();
    result.message = rollingBack ? "A volta para a versão de antes tinha parado no meio (o PC desligou?) e foi terminada agora."_t
                                 : "Uma atualização foi interrompida no meio (o PC desligou?). A versão de antes voltou inteira; dá para atualizar de novo."_t;
    return result;
}

juce::StringArray& startupLog()
{
    static juce::StringArray lines;
    return lines;
}

juce::String& startupNotice()
{
    static juce::String notice;
    return notice;
}

namespace
{
struct Trial
{
    juce::String backupName, version;
    int starts = 0;              // partidas da versão nova que ainda não se provaram nem fecharam direito
    juce::Array<int> pids;       // a partida que contou por último (viva = um segundo clique no ícone, não uma queda)
    juce::StringArray lines;     // as do diário da troca ("1|novo|antigo|caminho", "0|novo|-|caminho")
};

bool readTrial (const juce::File& app, Trial& t)
{
    juce::StringArray lines;
    trialFile (app).readLines (lines);
    lines.removeEmptyStrings();

    if (lines.size() < 5 || lines[lines.size() - 1] != "fim" || ! lines[0].startsWith ("antigo-") || lines[0].containsAnyOf ("/\\."))
        return false;

    t.backupName = lines[0];
    t.version = lines[1];
    t.starts = lines[2].getIntValue();   // "partidas pid,pid" (a prova de antes tinha só o número)

    for (auto& pid : juce::StringArray::fromTokens (lines[2].fromFirstOccurrenceOf (" ", false, false), ",", {}))
        if (pid.getIntValue() > 0)
            t.pids.add (pid.getIntValue());

    t.lines = lines;
    t.lines.removeRange (t.lines.size() - 1, 1);
    t.lines.removeRange (0, 3);
    return true;
}

void writeTrial (const juce::File& app, const Trial& t)
{
    juce::StringArray pids;

    for (auto pid : t.pids)
        pids.add (juce::String (pid));

    writeTrialText (app, t.backupName + "\n" + t.version + "\n" + juce::String (t.starts) + (pids.isEmpty() ? "" : " " + pids.joinIntoString (","))
                             + "\n" + t.lines.joinIntoString ("\n") + "\nfim\n");
}

/** A prova é da versão que está na pasta? Um zip de outra versão extraído por cima deixa a prova velha: ela não vale
    mais (voltar por ela misturaria as duas), e sai. */
bool readCurrentTrial (const juce::File& app, Trial& t)
{
    if (! readTrial (app, t))
        return false;

    if (Manifest local; readLocal (app, local).wasOk() && local.version == t.version)
        return true;

    trialFile (app).deleteFile();
    return false;
}
} // namespace

TrialStart beginTrialStart (const juce::File& appFolder)
{
    Trial t;

    if (! readCurrentTrial (appFolder, t))
        return TrialStart::none;

    // a partida de antes ainda de pé (dois cliques no ícone, a outra janela): esta não conta nem pergunta
    for (auto pid : t.pids)
        if (pid != Session::currentPid() && Session::isWhynotProcess (pid))   // um PID reaproveitado por outro programa não conta
            return TrialStart::none;

    if (t.starts >= 2)
        return TrialStart::offerRollback;

    ++t.starts;
    t.pids = { Session::currentPid() };
    writeTrial (appFolder, t);
    return TrialStart::counted;
}

void endTrialStartCleanly (const juce::File& appFolder)
{
    if (Trial t; readTrial (appFolder, t) && t.starts > 0)
    {
        --t.starts;
        t.pids.removeAllInstancesOf (Session::currentPid());
        writeTrial (appFolder, t);
    }
}

void keepTrial (const juce::File& appFolder)
{
    if (Trial t; readTrial (appFolder, t))
    {
        t.starts = 0;
        t.pids.clear();
        writeTrial (appFolder, t);
    }
}

void confirmTrial (const juce::File& appFolder)
{
    Trial t;
    const bool had = readTrial (appFolder, t);
    trialFile (appFolder).deleteFile();

    if (had)
        workFolder (appFolder).getChildFile (t.backupName).deleteRecursively();
}

juce::Result rollbackTrial (const juce::File& appFolder, bool& exeChanged, int waitForOthersMs)
{
    Trial t;

    if (! readCurrentTrial (appFolder, t))
        return juce::Result::fail ("não há versão anterior guardada desta versão"_t);

    UpdateLock lock (appFolder, 3000);

    if (! lock.locked())
        return juce::Result::fail (otherWindowMessage());

    // como na troca: com outra janela aberta na pasta, o exe de antes pode não voltar de uma vez
    // depois de uma queda, um plugin isolado (o mesmo exe, processo filho) leva até uns 20 s para perceber e sair
    if (otherWindowStays (appFolder, waitForOthersMs))
        return juce::Result::fail (otherWindowOpenMessage ("voltar"));

    // todas as cópias da versão de antes inteiras (sha) antes de mexer em qualquer arquivo: senão nada começa
    const auto backup = workFolder (appFolder).getChildFile (t.backupName);

    for (auto& text : t.lines)
    {
        JournalLine line;

        if (! line.parse (text) || ! line.existed)
            continue;

        const auto place = target (appFolder, line.path);
        const auto saved = backup.getChildFile (line.path);
        juce::String placeSha;

        if (line.oldSha != "-" && place.existsAsFile() && readableSha (place, placeSha) && placeSha == line.oldSha)
            continue;   // já é o de antes

        if (! saved.existsAsFile() || (line.oldSha != "-" && sha256Of (saved) != line.oldSha))
            return juce::Result::fail ("a cópia guardada da versão de antes não está inteira ("_t + line.path + "). Nada mudou.");
    }

    // a volta é uma troca como a outra: recusada anotada e diário no disco antes de mexer; um desligamento ou um
    // arquivo preso no meio, e a próxima partida termina a volta (recoverInterrupted)
    const auto journal = journalFile (appFolder);
    Manifest previous;   // a versão que volta (a cópia do manifesto de antes)

    if (parseManifest (backup.getChildFile ("manifesto.json").loadFileAsString(), previous).failed())
        previous = {};

    if (! writeDurably (refusedFile (appFolder), t.version)
        || ! writeDurably (journal, t.backupName + "\n" + "versoes|" + t.version + "|" + previous.version + "\n" + t.lines.joinIntoString ("\n") + "\nfim\n"))
    {
        journal.deleteFile();
        return juce::Result::fail ("não deu para gravar o diário da volta. Nada mudou."_t);
    }

    trialFile (appFolder).deleteFile();   // daqui em diante quem manda é o diário

    if (auto& stop = swapStepHookForTest(); stop && stop ("volta"))
        return juce::Result::fail ("interrompido"_t);

    if (! undoSwap (appFolder, backup, t.lines, exeChanged))
        return juce::Result::fail ("nem todos os arquivos da versão anterior voltaram agora (algum está aberto?). A volta termina na próxima vez que o app abrir."_t);

    journal.deleteFile();
    return juce::Result::ok();
}

juce::String rollbackFailedText (const juce::Result& r)
{
    return "Não deu para voltar à versão de antes: "_t + r.getErrorMessage()
           + "\n\nPara ter uma versão que abre, baixe o zip em " + juce::String (repoReleases)
           + " e extraia por cima desta pasta (os seus projetos não mudam).";
}

juce::String refusedVersion (const juce::File& appFolder)
{
    return refusedFile (appFolder).existsAsFile() ? refusedFile (appFolder).loadFileAsString().trim() : juce::String();
}

void cleanup (const juce::File& appFolder)
{
    if (journalFile (appFolder).exists())
        return;   // a cópia antiga é o que a recoverInterrupted põe de volta

    // a versão de antes de uma troca que ainda não se provou fica
    Trial t;
    const auto keep = readTrial (appFolder, t) ? t.backupName : juce::String();

    for (auto& d : workFolder (appFolder).findChildFiles (juce::File::findDirectories, false, "antigo-*"))
        if (d.getFileName() != keep)
            d.deleteRecursively();   // falha (o exe antigo ainda fechando) fica para a próxima partida

    workFolder (appFolder).getChildFile ("instalador").deleteRecursively();
}

void saveNotice (const juce::File& appFolder, const juce::String& text)
{
    workFolder (appFolder).getChildFile ("aviso.txt").replaceWithText (text);
}

juce::String takeSavedNotice (const juce::File& appFolder)
{
    const auto f = workFolder (appFolder).getChildFile ("aviso.txt");
    const auto text = f.existsAsFile() ? f.loadFileAsString().trim() : juce::String();
    f.deleteFile();
    return text;
}

//==============================================================================
Checker::Checker (juce::File folder, std::function<std::unique_ptr<Source>()> make)
    : appFolder (std::move (folder)), makeSource (std::move (make))
{
}

Checker::~Checker()
{
    *alive = false;

    if (worker != nullptr)
        whynot::stopThreadWithoutKilling (*worker, 15000);
}

void Checker::run (std::function<void()> job)
{
    if (busy.exchange (true))
        return;

    if (worker != nullptr)
        whynot::stopThreadWithoutKilling (*worker, 1000);

    worker = std::make_unique<Worker> (std::move (job));
    worker->startThread (juce::Thread::Priority::low);
}

void Checker::check (std::function<void (const Found&)> done)
{
    run ([this, done = std::move (done), alive = alive]
    {
        Found f;
        Manifest local, remote;
        cleanup (appFolder);

        if (const auto r = readLocal (appFolder, local); r.failed())
        {
            f.ok = true;
            f.message = "Atualização automática desligada: "_t + r.getErrorMessage() + ".";
        }
        else
        {
            f.localVersion = local.version;
            juce::String json;
            auto source = makeSource();
            auto r2 = source->fetchManifest (json);

            if (r2.wasOk())
                r2 = parseManifest (json, remote);

            if (r2.failed())
                f.message = "Não deu para procurar atualização: "_t + r2.getErrorMessage() + ".";
            else
            {
                f.ok = true;
                const bool refused = remote.version == refusedVersion (appFolder);
                f.available = isNewer (remote, local) && ! refused;
                f.message = f.available ? "Versão nova: "_t + remote.version
                          : refused && isNewer (remote, local)
                              ? "A versão "_t + remote.version + " foi recusada depois de fechar sozinha duas vezes; você está na "
                                    + local.version + ". Para tentar de novo, baixe o zip na página do projeto."
                              : "A WHYNOT LAB está atualizada ("_t + local.version + ").";

                if (f.available)
                    f.plan = makePlan (local, remote, appFolder);

                if (f.available && ! folderAcceptsWrites (appFolder))
                    f.plan.blocked = "a pasta do app não aceita gravação ("_t + appFolder.getFullPathName()
                                   + "). Baixe o zip novo na página do projeto, ou ponha o app numa pasta sua (Documentos, por exemplo).";
            }
        }

        busy = false;
        juce::MessageManager::callAsync ([alive, done, f] { if (*alive) done (f); });
    });
}

void Checker::download (Plan plan, std::function<void (float)> progress, std::function<void (juce::Result)> done)
{
    run ([this, plan = std::move (plan), progress = std::move (progress), done = std::move (done), alive = alive]
    {
        auto source = makeSource();
        int lastPercent = -1;
        const auto r = update::download (plan, *source, appFolder, [&] (juce::int64 n, juce::int64 total)
        {
            const int percent = total > 0 ? (int) (100 * n / total) : 100;

            if (percent != lastPercent)
            {
                lastPercent = percent;
                juce::MessageManager::callAsync ([alive, progress, percent] { if (*alive) progress ((float) percent / 100.0f); });
            }

            return ! worker->threadShouldExit();
        });

        busy = false;
        juce::MessageManager::callAsync ([alive, done, r] { if (*alive) done (r); });
    });
}

bool Checker::restartToInstall() const
{
    const auto pid = juce::String (Session::currentPid());

    // a troca roda de uma cópia do exe (24/12): o exe da pasta fica livre, e o novo entra por cima dele de uma vez,
    // sem um instante em que a pasta não tem exe
    const auto installer = workFolder (appFolder).getChildFile ("instalador").getChildFile (exeName);

    if (installer.getParentDirectory().createDirectory() && appFolder.getChildFile (exeName).copyFileTo (installer)
        && installer.startAsProcess ("--instalar-atualizacao --pasta-app=" + appFolder.getFullPathName().quoted() + " --esperar-pid=" + pid))
        return true;

    return appFolder.getChildFile (exeName).startAsProcess ("--instalar-atualizacao --esperar-pid=" + pid);
}

int runFromFolder (const juce::File& releaseFolder, const juce::File& appFolder)
{
    Manifest local, remote;
    juce::String json;
    auto source = folderSource (releaseFolder);
    cleanup (appFolder);

    auto r = readLocal (appFolder, local);

    if (r.wasOk())
        r = source->fetchManifest (json);

    if (r.wasOk())
        r = parseManifest (json, remote);

    if (r.failed())
    {
        DBG (r.getErrorMessage());
        return 2;
    }

    if (! isNewer (remote, local) || remote.version == refusedVersion (appFolder))
        return 1;

    const auto plan = makePlan (local, remote, appFolder);
    r = download (plan, *source, appFolder);

    if (r.wasOk())
        r = installStaged (appFolder);

    return r.wasOk() ? 0 : 2;
}

} // namespace whynot::update
