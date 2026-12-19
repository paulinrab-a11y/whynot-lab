#include "Session.h"

#include "../common/FileWrite.h"
#include "../common/Log.h"
#include "../common/Text.h"

#if JUCE_WINDOWS
// Só o necessário do kernel32, sem puxar o <windows.h> inteiro para perto do JUCE.
extern "C"
{
    __declspec (dllimport) void* __stdcall OpenProcess (unsigned long access, int inherit, unsigned long pid);
    __declspec (dllimport) int __stdcall GetExitCodeProcess (void* process, unsigned long* code);
    __declspec (dllimport) int __stdcall CloseHandle (void* handle);
    __declspec (dllimport) unsigned long __stdcall GetCurrentProcessId();
    __declspec (dllimport) int __stdcall QueryFullProcessImageNameW (void* process, unsigned long flags, wchar_t* name, unsigned long* size);
}
#elif JUCE_MAC
 #include <cerrno>
 #include <libproc.h>
 #include <signal.h>
 #include <unistd.h>
#endif

namespace whynot
{

int Session::currentPid()
{
   #if JUCE_WINDOWS
    return (int) GetCurrentProcessId();
   #elif JUCE_MAC
    return (int) getpid();
   #else
    return 0;
   #endif
}

bool Session::processAlive (int pid)
{
   #if JUCE_WINDOWS
    constexpr unsigned long queryLimitedInformation = 0x1000;
    constexpr unsigned long stillActive = 259;

    if (pid <= 0)
        return false;

    void* process = OpenProcess (queryLimitedInformation, 0, (unsigned long) pid);

    if (process == nullptr)
        return false;   // não existe (ou não é nosso: nesse caso também não é uma WHYNOT nossa)

    unsigned long code = 0;
    const bool alive = GetExitCodeProcess (process, &code) != 0 && code == stillActive;
    CloseHandle (process);
    return alive;
   #elif JUCE_MAC
    // sinal 0 só pergunta se o processo existe; EPERM = existe, mas é de outro usuário
    return pid > 0 && (kill ((pid_t) pid, 0) == 0 || errno == EPERM);
   #else
    juce::ignoreUnused (pid);
    return false;
   #endif
}

bool Session::isWhynotProcess (int pid)
{
   #if JUCE_WINDOWS
    constexpr unsigned long queryLimitedInformation = 0x1000;
    constexpr unsigned long stillActive = 259;

    if (pid <= 0)
        return false;

    void* process = OpenProcess (queryLimitedInformation, 0, (unsigned long) pid);

    if (process == nullptr)
        return false;

    unsigned long code = 0;
    wchar_t path[1024] = {};
    unsigned long size = 1024;
    const bool alive = GetExitCodeProcess (process, &code) != 0 && code == stillActive;
    const bool named = QueryFullProcessImageNameW (process, 0, path, &size) != 0;
    CloseHandle (process);

    if (! alive || ! named)
        return false;

    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFileName();
    return juce::File (juce::String (path, (size_t) size)).getFileName().equalsIgnoreCase (exe);
   #elif JUCE_MAC
    if (! processAlive (pid))
        return false;

    char path[PROC_PIDPATHINFO_MAXSIZE] = {};

    if (proc_pidpath (pid, path, sizeof (path)) <= 0)
        return false;

    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFileName();
    return juce::File (juce::String::fromUTF8 (path)).getFileName() == exe;
   #else
    juce::ignoreUnused (pid);
    return false;
   #endif
}

Session::Session (const juce::File& dataFolder)
{
    const auto folder = dataFolder.getChildFile ("sessoes");
    folder.createDirectory();

    // marcas de sessões que não fecharam direito: guarda o autosave mais novo entre elas
    for (auto& f : folder.findChildFiles (juce::File::findFiles, false, "sessao-*.txt"))
    {
        const int pid = f.getFileNameWithoutExtension().fromFirstOccurrenceOf ("sessao-", false, false).getIntValue();

        if (isWhynotProcess (pid))
            continue;   // outra WHYNOT aberta agora: não é queda (PID reusado por outro programa conta como queda)

        const auto lines = juce::StringArray::fromLines (f.loadFileAsString());
        const juce::File autosave (lines[0].trim());

        if (juce::File::isAbsolutePath (lines[0].trim()) && autosave.existsAsFile()
            && autosave.getLastModificationTime() > recovery.when)
        {
            recovery.autosave = autosave;
            recovery.original = juce::File::isAbsolutePath (lines[1].trim()) ? juce::File (lines[1].trim()) : juce::File();
            recovery.when = autosave.getLastModificationTime();
        }

        f.deleteFile();
    }

    // o porquê da queda, se o registro de queda (CrashReport) deixou um .txt que ninguém viu ainda
    // As capturas (--screenshot*) não contam a queda a ninguém: ela fica para a próxima abertura de verdade.
    if (! juce::JUCEApplicationBase::getCommandLineParameters().trimStart().startsWith ("--screenshot"))
        crashRecord = CrashReport::lastCrash (std::filesystem::path (dataFolder.getChildFile ("quedas").getFullPathName().toWideCharPointer()));

    if (crashRecord.found)
    {
        recovery.crash = juce::String::fromUTF8 (crashRecord.sentence().c_str());
        recovery.crashReport = juce::File (juce::String (crashRecord.textFile.wstring().c_str()));
        whynot::log ("A sessão anterior "_t + recovery.crash + ". Registro: "_t
                       + juce::String (crashRecord.textFile.wstring().c_str()));
    }

    if (recovery.autosave != juce::File())
        whynot::log ("Sessão anterior não fechou direito; autosave a oferecer: "_t + recovery.autosave.getFullPathName());

    marker = folder.getChildFile ("sessao-" + juce::String (currentPid()) + ".txt");
    marker.replaceWithText ({});
}

Session::~Session()
{
    marker.deleteFile();   // fechou direito: nada a recuperar
}

void Session::noteAutosave (const juce::File& autosave, const juce::File& original)
{
    // (31/12) por cima da marca: com ela aberta em outro programa a troca falhava calada, e uma queda depois oferecia
    // o autosave velho (ou nenhum)
    if (! writeTextFile (marker, autosave.getFullPathName() + "\n" + original.getFullPathName() + "\n"))
        whynot::log ("Não consegui anotar o autosave na marca da sessão: "_t + marker.getFullPathName());

    whynot::log ("Autosave: "_t + autosave.getFullPathName());
}

} // namespace whynot
