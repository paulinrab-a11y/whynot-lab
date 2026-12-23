#include "Updater.h"

#include "Session.h"
#include "../common/Text.h"
#include "../common/StopThread.h"

#include <map>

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

    out = std::move (m);
    return juce::Result::ok();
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
    root->setProperty ("arquivos", files);
    return juce::JSON::toString (juce::var (root));
}

juce::File localManifestFile (const juce::File& appFolder) { return appFolder.getChildFile ("manifesto.json"); }

juce::Result readLocal (const juce::File& appFolder, Manifest& out)
{
    const auto f = localManifestFile (appFolder);

    if (! f.existsAsFile())
        return juce::Result::fail ("esta cópia do app não veio de uma release (não tem o manifesto.json ao lado do exe)"_t);

    return parseManifest (f.loadFileAsString(), out);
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

    if (! staging.createDirectory())
        return juce::Result::fail ("não deu para criar "_t + staging.getFullPathName() + " (a pasta do app aceita gravação?)");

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

juce::Result install (const Plan& plan, const juce::File& appFolder)
{
    const auto staging = stagingFolder (appFolder);

    // tudo baixado e conferido de novo antes de mexer em qualquer arquivo: o que vai rodar é o que o manifesto diz
    for (auto& e : plan.toDownload)
    {
        const auto file = staging.getChildFile (e.sha256);

        if (target (appFolder, e.path) == juce::File())
            return juce::Result::fail ("caminho fora da pasta do app: "_t + e.path);

        if (! file.existsAsFile() || file.getSize() != e.size || sha256Of (file) != e.sha256)
            return juce::Result::fail (e.path + " não está baixado e conferido; baixe de novo"_t);
    }

    const auto backup = workFolder (appFolder).getChildFile ("antigo-" + juce::String (juce::Time::currentTimeMillis()));

    struct Step { juce::File place, saved; };
    std::vector<Step> steps;

    auto rollback = [&steps]
    {
        for (auto it = steps.rbegin(); it != steps.rend(); ++it)
        {
            it->place.deleteFile();

            if (it->saved != juce::File())
                it->saved.moveFileTo (it->place);
        }
    };

    // tira o arquivo do lugar (o exe que está rodando pode ser renomeado no Windows, só não apagado)
    auto moveAside = [&] (const juce::File& place, const juce::String& path) -> bool
    {
        Step s { place, {} };

        if (place.exists())
        {
            s.saved = backup.getChildFile (path);

            if (! s.saved.getParentDirectory().createDirectory() || ! place.moveFileTo (s.saved))
                return false;
        }

        steps.push_back (s);
        return true;
    };

    auto fail = [&] (const juce::String& why)
    {
        rollback();
        return juce::Result::fail (why + ". Nada mudou: a versão de antes continua aí."_t);
    };

    for (auto& e : plan.toDownload)
    {
        const auto place = target (appFolder, e.path);

        if (! moveAside (place, e.path))
            return fail ("não deu para tirar "_t + e.path + " do lugar (o arquivo está aberto em outro programa?)");

        if (! place.getParentDirectory().createDirectory() || ! staging.getChildFile (e.sha256).copyFileTo (place)
            || place.getSize() != e.size)
            return fail ("não deu para pôr "_t + e.path + " no lugar");
    }

    // o manifesto por último: se algo acima falhou, ele continua dizendo a versão antiga
    const auto manifest = localManifestFile (appFolder);
    const auto fresh = manifest.getSiblingFile ("manifesto.json.novo");

    if (! fresh.replaceWithText (toJson (plan.remote)))
        return fail ("não deu para gravar o manifesto novo"_t);

    if (! moveAside (manifest, "manifesto.json") || ! fresh.moveFileTo (manifest))
    {
        fresh.deleteFile();
        return fail ("não deu para trocar o manifesto"_t);
    }

    staging.deleteRecursively();
    return juce::Result::ok();
}

juce::Result installStaged (const juce::File& appFolder)
{
    Manifest local, remote;
    const auto staged = stagingFolder (appFolder).getChildFile ("manifesto.json");

    if (! staged.existsAsFile())
        return juce::Result::fail ("não há atualização baixada"_t);

    auto r = readLocal (appFolder, local);

    if (r.wasOk())
        r = parseManifest (staged.loadFileAsString(), remote);

    if (r.failed())
        return r;

    if (remote.version == local.version)
        return juce::Result::ok();   // já instalada (o app foi reaberto duas vezes)

    return install (makePlan (local, remote, appFolder), appFolder);
}

juce::String& startupNotice()
{
    static juce::String notice;
    return notice;
}

void cleanup (const juce::File& appFolder)
{
    for (auto& d : workFolder (appFolder).findChildFiles (juce::File::findDirectories, false, "antigo-*"))
        d.deleteRecursively();   // falha (o exe antigo ainda fechando) fica para a próxima partida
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
                f.available = remote.version != local.version;
                f.message = f.available ? "Versão nova: "_t + remote.version
                                        : "A WHYNOT LAB está atualizada ("_t + local.version + ").";

                if (f.available)
                    f.plan = makePlan (local, remote, appFolder);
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

    if (remote.version == local.version)
        return 1;

    const auto plan = makePlan (local, remote, appFolder);
    r = download (plan, *source, appFolder);

    if (r.wasOk())
        r = installStaged (appFolder);

    return r.wasOk() ? 0 : 2;
}

} // namespace whynot::update
