// Registro de queda (ver CrashReport.h). Sem JUCE: o <windows.h> fica isolado aqui.

#include "CrashReport.h"

#include "../common/Log.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <system_error>
#include <vector>

#if defined (_WIN32) && defined (_MSC_VER)
 #define WHYNOT_CRASH_HANDLER 1

 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef PSAPI_VERSION
  #define PSAPI_VERSION 2   // GetMappedFileNameW direto do kernel32, sem a psapi.lib
 #endif
 #include <windows.h>
 #include <psapi.h>
 #include <dbghelp.h>       // só os tipos: a dbghelp.dll é carregada em install(), sem entrar no link

 #include <csignal>
 #include <cstdlib>
 #include <exception>
#else
 #define WHYNOT_CRASH_HANDLER 0
#endif

namespace whynot
{

//==============================================================================
// Partes puras
namespace crashtext
{

namespace
{
    // Escritor de texto num buffer fixo: nada de alocação nem de printf (roda dentro do filtro de queda).
    struct Out
    {
        char* data;
        std::size_t capacity;
        std::size_t size = 0;

        void ch (char c) noexcept
        {
            if (size + 1 < capacity)
                data[size++] = c;
        }

        void str (const char* text) noexcept
        {
            if (text != nullptr)
                while (*text != 0)
                    ch (*text++);
        }

        void dec (std::uint64_t value, int minDigits = 1) noexcept
        {
            char digits[24];
            int n = 0;

            do
            {
                digits[n++] = (char) ('0' + (int) (value % 10));
                value /= 10;
            }
            while (value != 0 && n < 24);

            for (int pad = minDigits - n; pad > 0; --pad)
                ch ('0');

            while (n > 0)
                ch (digits[--n]);
        }

        // sempre com "0x"; digits = 0 escreve só os dígitos necessários
        void hex (std::uint64_t value, int digits = 0) noexcept
        {
            static const char table[] = "0123456789ABCDEF";

            if (digits <= 0)
            {
                digits = 1;

                for (auto v = value >> 4; v != 0; v >>= 4)
                    ++digits;
            }

            str ("0x");

            for (int i = digits; --i >= 0;)
                ch (table[(value >> (4 * i)) & 0xF]);
        }

        void finish() noexcept
        {
            if (capacity > 0)
                data[size < capacity ? size : capacity - 1] = 0;
        }
    };

    char lower (char c) noexcept   { return c >= 'A' && c <= 'Z' ? (char) (c - 'A' + 'a') : c; }
    bool isSlash (char c) noexcept { return c == '\\' || c == '/'; }

    void moduleAndOffset (Out& out, const Facts& f, int module, std::uint64_t address) noexcept
    {
        if (module < 0 || module >= f.moduleCount || f.modules == nullptr)
        {
            out.str ("(fora de qualquer módulo)");
            return;
        }

        out.str (fileNameOf (f.modules[module].path));
        out.ch ('+');
        out.hex (address - f.modules[module].base);
    }
}

const char* describeCode (std::uint32_t code) noexcept
{
    switch (code)
    {
        case 0xC0000005u:           return "acesso inválido à memória";
        case 0xC0000006u:           return "erro ao ler uma página do disco";
        case 0xC000001Du:           return "instrução inválida";
        case 0xC000008Cu:           return "índice fora dos limites";
        case 0xC000008Eu:           return "divisão de ponto flutuante por zero";
        case 0xC0000094u:           return "divisão inteira por zero";
        case 0xC0000096u:           return "instrução privilegiada";
        case 0xC00000FDu:           return "estouro de pilha";
        case 0xC0000135u:           return "DLL não encontrada";
        case 0xC0000374u:           return "heap corrompido";
        case 0xC0000409u:           return "proteção de pilha";
        case 0xC06D007Eu:           return "DLL de carga adiada não encontrada";
        case 0xE06D7363u:           return "exceção de C++ sem tratamento";
        case 0x80000003u:           return "ponto de parada";
        case codeInvalidParameter:  return "parâmetro inválido numa função da biblioteca C";
        case codePureCall:          return "chamada de função virtual pura";
        case codeTerminate:         return "std::terminate";
        case codeAbort:             return "abort";
        case codeTest:              return "registro de teste (o app não caiu)";
        case codeHang:              return "travou: a thread parou de andar (a pilha é onde ela estava)";
        default:                    break;
    }

    return "exceção do Windows";
}

const char* kindOf (std::uint32_t code) noexcept
{
    switch (code)
    {
        case codeInvalidParameter:  return "parametro invalido";
        case codePureCall:          return "chamada virtual pura";
        case codeTerminate:         return "terminate";
        case codeAbort:             return "abort";
        case codeTest:              return "teste";
        case codeHang:              return "travou";
        default:                    break;
    }

    return "excecao";
}

int findModule (const ModuleRange* modules, int count, std::uint64_t address) noexcept
{
    if (modules == nullptr)
        return -1;

    for (int i = 0; i < count; ++i)
        if (modules[i].size != 0 && address >= modules[i].base && address - modules[i].base < modules[i].size)
            return i;

    return -1;
}

const char* fileNameOf (const char* path) noexcept
{
    if (path == nullptr)
        return "";

    const char* name = path;

    for (const char* p = path; *p != 0; ++p)
        if (isSlash (*p))
            name = p + 1;

    return name;
}

bool isSystemPath (const char* path) noexcept
{
    // "\Windows\" em qualquer ponto: C:\Windows\System32\..., \Device\HarddiskVolume3\Windows\WinSxS\...
    static const char needle[] = "\\windows\\";

    if (path == nullptr)
        return false;

    for (const char* p = path; *p != 0; ++p)
    {
        int i = 0;

        while (needle[i] != 0 && p[i] != 0 && lower (p[i] == '/' ? '\\' : p[i]) == needle[i])
            ++i;

        if (needle[i] == 0)
            return true;
    }

    return false;
}

bool sameFolder (const char* pathA, const char* pathB) noexcept
{
    if (pathA == nullptr || pathB == nullptr)
        return false;

    const auto folderA = (std::size_t) (fileNameOf (pathA) - pathA);
    const auto folderB = (std::size_t) (fileNameOf (pathB) - pathB);

    if (folderA != folderB || folderA == 0)
        return false;

    for (std::size_t i = 0; i < folderA; ++i)
        if (lower (pathA[i]) != lower (pathB[i]) && ! (isSlash (pathA[i]) && isSlash (pathB[i])))
            return false;

    return true;
}

int pickSuspect (const ModuleRange* modules, int moduleCount,
                 const int* frameModules, int frameCount, const char* exePath) noexcept
{
    if (modules == nullptr || frameModules == nullptr)
        return -1;

    for (int i = 0; i < frameCount; ++i)
    {
        const int m = frameModules[i];

        if (m < 0 || m >= moduleCount)
            continue;

        const char* path = modules[m].path;

        if (path[0] == 0 || isSystemPath (path))
            continue;

        if (exePath != nullptr && exePath[0] != 0 && sameFolder (path, exePath))
            continue;   // o próprio app, ou uma DLL que veio com ele

        return m;
    }

    return -1;
}

std::size_t stem (char* out, std::size_t capacity, int year, int month, int day,
                  int hour, int minute, int second, std::uint32_t pid) noexcept
{
    Out o { out, capacity };
    o.dec ((std::uint64_t) year, 4);
    o.dec ((std::uint64_t) month, 2);
    o.dec ((std::uint64_t) day, 2);
    o.ch ('-');
    o.dec ((std::uint64_t) hour, 2);
    o.dec ((std::uint64_t) minute, 2);
    o.dec ((std::uint64_t) second, 2);
    o.ch ('-');
    o.dec (pid);
    o.finish();
    return o.size;
}

std::size_t format (char* out, std::size_t capacity, const Facts& f) noexcept
{
    Out o { out, capacity };

    o.str ("WHYNOT LAB - registro de queda\n");
    o.str ("versao: ");     o.str (f.version);  o.ch ('\n');

    if (f.windows != nullptr && *f.windows != 0)  { o.str ("windows: ");  o.str (f.windows);  o.ch ('\n'); }
    if (f.audio != nullptr && *f.audio != 0)      { o.str ("audio: ");    o.str (f.audio);    o.ch ('\n'); }

    o.str ("quando: ");
    o.dec ((std::uint64_t) f.year, 4);   o.ch ('-');  o.dec ((std::uint64_t) f.month, 2);   o.ch ('-');  o.dec ((std::uint64_t) f.day, 2);
    o.ch (' ');
    o.dec ((std::uint64_t) f.hour, 2);   o.ch (':');  o.dec ((std::uint64_t) f.minute, 2);  o.ch (':');  o.dec ((std::uint64_t) f.second, 2);
    o.ch ('\n');

    o.str ("pid: ");        o.dec (f.pid);       o.ch ('\n');
    o.str ("thread: ");     o.dec (f.threadId);  o.ch ('\n');
    o.str ("tipo: ");       o.str (kindOf (f.code));  o.ch ('\n');
    o.str ("codigo: ");     o.hex (f.code, 8);   o.ch ('\n');

    o.str ("descricao: ");
    o.str (describeCode (f.code));

    if (f.hasAccess)
    {
        o.str (f.accessType == 1 ? " (escrita em " : f.accessType == 8 ? " (execução de " : " (leitura de ");
        o.hex (f.accessAddress, 16);
        o.ch (')');
    }

    o.ch ('\n');

    o.str ("endereco: ");   o.hex (f.address, 16);  o.ch ('\n');
    o.str ("modulo: ");     moduleAndOffset (o, f, f.faultModule, f.address);  o.ch ('\n');

    if (f.faultModule >= 0 && f.faultModule < f.moduleCount && f.modules != nullptr)
    {
        o.str ("caminho: ");
        o.str (f.modules[f.faultModule].path);
        o.ch ('\n');
    }

    if (f.suspectModule >= 0 && f.suspectModule < f.moduleCount && f.modules != nullptr)
    {
        o.str ("suspeito: ");
        o.str (fileNameOf (f.modules[f.suspectModule].path));
        o.ch ('\n');
        o.str ("caminho_suspeito: ");
        o.str (f.modules[f.suspectModule].path);
        o.ch ('\n');
    }

    o.str ("dump: ");       o.str (f.dumpName);  o.ch ('\n');

    // por último: o que vem depois de "pilha:" é só para gente ler
    o.str ("pilha:\n");

    for (int i = 0; i < f.frameCount && f.frames != nullptr; ++i)
    {
        o.str ("  ");
        o.dec ((std::uint64_t) i, 2);
        o.ch (' ');
        o.hex (f.frames[i], 16);
        o.ch (' ');
        moduleAndOffset (o, f, f.frameModules != nullptr ? f.frameModules[i] : -1, f.frames[i]);
        o.ch ('\n');
    }

    o.finish();
    return o.size;
}

CrashReport::LastCrash parse (std::string_view text)
{
    CrashReport::LastCrash crash;

    while (! text.empty())
    {
        const auto lineEnd = text.find ('\n');
        auto line = text.substr (0, lineEnd);
        text = lineEnd == std::string_view::npos ? std::string_view() : text.substr (lineEnd + 1);

        if (! line.empty() && line.back() == '\r')
            line.remove_suffix (1);

        if (line == "pilha:")
            break;

        const auto colon = line.find (": ");

        if (colon == std::string_view::npos)
            continue;

        const auto key = line.substr (0, colon);
        const std::string value (line.substr (colon + 2));

        if (key == "versao")            crash.version = value;
        else if (key == "quando")       crash.when = value;
        else if (key == "tipo")         crash.kind = value;
        else if (key == "codigo")       crash.code = value;
        else if (key == "descricao")    crash.description = value;
        else if (key == "modulo")       crash.module = ! value.empty() && value[0] == '(' ? std::string() : value;
        else if (key == "caminho")      crash.modulePath = value;
        else if (key == "suspeito")     crash.suspect = value;
        else if (key == "caminho_suspeito") crash.suspectPath = value;
        else if (key == "dump")         crash.dump = value;
    }

    crash.found = ! crash.code.empty();
    return crash;
}

} // namespace crashtext

//==============================================================================
std::filesystem::path CrashReport::localPath (const std::string& reportPath)
{
   #if defined (_WIN32) && defined (_MSC_VER)
    std::wstring wide (reportPath.size() + 1, L'\0');
    const int length = MultiByteToWideChar (CP_UTF8, 0, reportPath.data(), (int) reportPath.size(), wide.data(), (int) wide.size());
    wide.resize ((std::size_t) (length > 0 ? length : 0));

    // GetMappedFileName dá o volume ("\Device\HarddiskVolume3"), não a letra: QueryDosDevice diz qual letra é qual
    if (wide.rfind (L"\\Device\\", 0) == 0)
    {
        for (wchar_t letter = L'A'; letter <= L'Z'; ++letter)
        {
            const wchar_t drive[] = { letter, L':', 0 };
            wchar_t target[MAX_PATH] {};

            if (QueryDosDeviceW (drive, target, MAX_PATH) == 0)
                continue;

            const std::wstring volume (target);

            if (wide.size() > volume.size() && wide.compare (0, volume.size(), volume) == 0 && wide[volume.size()] == L'\\')
                return std::filesystem::path (std::wstring (drive) + wide.substr (volume.size()));
        }
    }

    return std::filesystem::path (wide);
   #else
    return std::filesystem::path (reportPath);
   #endif
}

std::string CrashReport::LastCrash::moduleName() const
{
    // "Plugin.vst3+0x1234": o nome pode ter '+', o deslocamento é sempre o último
    const auto plus = module.rfind ("+0x");
    return plus == std::string::npos ? module : module.substr (0, plus);
}

std::string CrashReport::LastCrash::sentence() const
{
    // o módulo do Windows onde o endereço caiu (ntdll, KERNELBASE) não diz nada a quem lê a tela: fica só no .txt
    std::string where = suspect;

    if (where.empty() && ! crashtext::isSystemPath (modulePath.c_str()))
        where = moduleName();

    // "acesso inválido à memória (leitura de 0x...)": a tela fica só com o começo
    auto what = description.substr (0, description.find (" ("));

    if (what.empty())
        what = code;

    std::string text = "caiu";

    if (! where.empty())
        text += " em " + where;

    if (! what.empty())
        text += " (" + what + ")";

    return text;
}

CrashReport::LastCrash CrashReport::lastCrash (const std::filesystem::path& folder, bool markSeen)
{
    try
    {
        std::error_code error;
        std::string newest;

        for (std::filesystem::directory_iterator it (folder, error), end; ! error && it != end; it.increment (error))
        {
            if (it->path().extension() != ".txt")
                continue;

            const auto name = it->path().stem().string();

            if (sessionlog::isSessionStem (name) && name > newest)
                newest = name;
        }

        if (newest.empty())
            return {};

        const auto seenFile = folder / "visto.txt";
        std::string seen;

        if (std::ifstream in (seenFile); in)
            in >> seen;

        if (newest <= seen)
            return {};

        const auto textFile = folder / (newest + ".txt");
        std::string text;

        if (std::ifstream in (textFile, std::ios::binary); in)
            text.assign (std::istreambuf_iterator<char> (in), std::istreambuf_iterator<char>());

        auto crash = crashtext::parse (text);

        if (! crash.found)
            return {};   // arquivo pela metade: fica para a próxima vez não, mas também não é contado como visto

        crash.stem = newest;
        crash.textFile = textFile;

        // (31/12) a queda desta mesma versão ganha os nomes das funções agora, com o processo são
        addFunctionNames (textFile);

        if (const auto dump = folder / (newest + ".dmp"); std::filesystem::exists (dump, error))
            crash.dumpFile = dump;

        if (markSeen)
            if (std::ofstream out (seenFile, std::ios::trunc); out)
                out << newest << "\n";

        return crash;
    }
    catch (...)
    {
        return {};
    }
}

//==============================================================================
#if WHYNOT_CRASH_HANDLER

namespace
{
    using MiniDumpFn = BOOL (WINAPI*) (HANDLE, DWORD, HANDLE, MINIDUMP_TYPE,
                                       PMINIDUMP_EXCEPTION_INFORMATION, PMINIDUMP_USER_STREAM_INFORMATION,
                                       PMINIDUMP_CALLBACK_INFORMATION);

    constexpr std::size_t widePathSize = 700;
    constexpr DWORD writerTimeoutMs = 20000;

    /** (31/12) O pedido de registro de travada para o vigia: memória dividida com ele, aberta em startWatcher(). */
    struct HangShared
    {
        volatile LONG threadId;   // a thread a registrar (escrita pelo app antes do pedido)
        char stem[64];            // o nome do registro gravado (escrito pelo vigia antes do "feito"); vazio = não gravou
        volatile LONG crashCode;  // (24/12) o código da queda, escrito pelo app quando ela começa; 0 = sem queda
    };

    /** (24/12) O prazo do vigia para o app morrer depois que a queda começou. O registro de dentro tem 20 s
        (writerTimeoutMs); se a thread que caiu morrer antes do TerminateProcess, ninguém encerra o processo e ele
        fica de pé para sempre. 2 min ainda deixam um .dmp grande terminar num disco lento. */
    constexpr DWORD watcherDeadlineMs = 120000;

    // Tudo pré-alocado em install(): dentro do filtro não se aloca nada.
    struct Global
    {
        bool installed;

        wchar_t folder[widePathSize];      // sem a barra no fim
        wchar_t logPath[widePathSize];
        volatile LONG hasLog;
        char version[64];
        char windows[96];
        char audio[256];                   // setAudioDevice: escrito na thread da mensagem, lido só na queda
        char exePath[crashtext::maxPath];

        MiniDumpFn miniDump;
        HANDLE requestEvent, doneEvent, writerThread;
        DWORD writerThreadId;

        HANDLE hangRequest, hangDone, hangShared;   // (31/12) o registro de travada feito pelo vigia, de fora
        HangShared* hangView;

        volatile LONG busy;                // 1 = uma queda já está sendo registrada
        DWORD busyThread;
        EXCEPTION_POINTERS* pointers;

        // rascunho, só de quem registra a queda
        crashtext::ModuleRange modules[crashtext::maxModules];
        int moduleCount;
        std::uint64_t frames[crashtext::maxFrames];
        int frameModules[crashtext::maxFrames];
        CONTEXT walkContext;
        char stem[64];
        char dumpName[80];
        wchar_t textPath[widePathSize];
        wchar_t dumpPath[widePathSize];
        char text[16384];
        char logLine[1024];
        char queuedLine[sessionlog::queuedLineBytes];
        char tail[16384];                  // o fim do log, para o .txt
    };

    Global g;   // estático: começa zerado

    //==========================================================================
    void copyWide (wchar_t* dst, std::size_t capacity, const wchar_t* a, const wchar_t* b, const char* c, const wchar_t* d) noexcept
    {
        std::size_t n = 0;

        for (; a != nullptr && *a != 0 && n + 1 < capacity; ++a)  dst[n++] = *a;
        for (; b != nullptr && *b != 0 && n + 1 < capacity; ++b)  dst[n++] = *b;
        for (; c != nullptr && *c != 0 && n + 1 < capacity; ++c)  dst[n++] = (wchar_t) (unsigned char) *c;
        for (; d != nullptr && *d != 0 && n + 1 < capacity; ++d)  dst[n++] = *d;

        dst[n] = 0;
    }

    void copyText (char* dst, std::size_t capacity, const char* a, const char* b = nullptr) noexcept
    {
        std::size_t n = 0;

        for (; a != nullptr && *a != 0 && n + 1 < capacity; ++a)  dst[n++] = *a;
        for (; b != nullptr && *b != 0 && n + 1 < capacity; ++b)  dst[n++] = *b;

        dst[n] = 0;
    }

    // O tamanho da imagem, lido do cabeçalho PE que está mapeado em `base`.
    std::uint64_t imageSizeAt (const void* base) noexcept
    {
        __try
        {
            const auto* dos = static_cast<const IMAGE_DOS_HEADER*> (base);

            if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 0x10000)
                return 0;

            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*> (static_cast<const char*> (base) + dos->e_lfanew);
            return nt->Signature == IMAGE_NT_SIGNATURE ? (std::uint64_t) nt->OptionalHeader.SizeOfImage : 0;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return 0;
        }
    }

    /** O módulo (DLL, exe, .vst3) onde o endereço cai: índice em g.modules, ou -1.
        VirtualQuery + GetMappedFileName: nenhum dos dois pega a trava do carregador de DLLs, que pode
        estar presa pela thread que caiu (queda dentro do DllMain de um plugin). */
    int moduleFor (std::uint64_t address) noexcept
    {
        if (const int known = crashtext::findModule (g.modules, g.moduleCount, address); known >= 0)
            return known;

        MEMORY_BASIC_INFORMATION info;

        if (g.moduleCount >= crashtext::maxModules
            || VirtualQuery (reinterpret_cast<const void*> ((std::uintptr_t) address), &info, sizeof (info)) == 0
            || info.Type != MEM_IMAGE || info.AllocationBase == nullptr)
            return -1;

        auto& m = g.modules[g.moduleCount];
        m.base = (std::uint64_t) reinterpret_cast<std::uintptr_t> (info.AllocationBase);
        m.size = imageSizeAt (info.AllocationBase);

        if (m.size == 0 || address - m.base >= m.size)   // cabeçalho ilegível: pelo menos a região do endereço
            m.size = (std::uint64_t) (reinterpret_cast<std::uintptr_t> (info.BaseAddress) - reinterpret_cast<std::uintptr_t> (info.AllocationBase))
                       + (std::uint64_t) info.RegionSize;

        wchar_t wide[crashtext::maxPath];
        const DWORD length = GetMappedFileNameW (GetCurrentProcess(), info.AllocationBase, wide, crashtext::maxPath - 1);
        wide[length < (DWORD) crashtext::maxPath ? length : 0] = 0;

        const int bytes = length > 0 ? WideCharToMultiByte (CP_UTF8, 0, wide, (int) length, m.path, crashtext::maxPath - 1, nullptr, nullptr) : 0;
        m.path[bytes > 0 ? bytes : 0] = 0;

        if (bytes <= 0)
            copyText (m.path, crashtext::maxPath, "(sem nome)");

        return g.moduleCount++;
    }

    /** A pilha da thread que caiu, a partir do contexto da exceção. Devolve o número de quadros. */
    int walkStack (const CONTEXT* context, std::uint64_t fallbackAddress) noexcept
    {
        int count = 0;

       #if defined (_M_X64)
        if (context != nullptr)
        {
            __try
            {
                g.walkContext = *context;
                auto& c = g.walkContext;

                while (count < crashtext::maxFrames)
                {
                    g.frames[count++] = c.Rip;

                    DWORD64 imageBase = 0;

                    if (auto* function = RtlLookupFunctionEntry (c.Rip, &imageBase, nullptr))
                    {
                        void* handlerData = nullptr;
                        DWORD64 establisher = 0;
                        RtlVirtualUnwind (UNW_FLAG_NHANDLER, imageBase, c.Rip, function, &c, &handlerData, &establisher, nullptr);
                    }
                    else
                    {
                        // função folha, ou salto para um endereço que não é código (ponteiro nulo): o retorno está no topo
                        c.Rip = *reinterpret_cast<const DWORD64*> (c.Rsp);
                        c.Rsp += 8;
                    }

                    if (c.Rip < 0x10000)
                        break;
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {}
        }
       #else
        (void) context;
       #endif

        if (count == 0)
            g.frames[count++] = fallbackAddress;

        return count;
    }

    bool writeWholeFile (const wchar_t* path, const char* data, std::size_t size, DWORD disposition, DWORD access) noexcept
    {
        const HANDLE file = CreateFileW (path, access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                         disposition, FILE_ATTRIBUTE_NORMAL, nullptr);

        if (file == INVALID_HANDLE_VALUE)
            return false;

        DWORD written = 0;
        const bool ok = WriteFile (file, data, (DWORD) size, &written, nullptr) != 0 && written == (DWORD) size;
        FlushFileBuffers (file);
        CloseHandle (file);
        return ok;
    }

    /** Grava o .dmp. Falhou: devolve false e deixa o código do erro em `error`. */
    bool writeDump (EXCEPTION_POINTERS* pointers, DWORD threadId, DWORD& error) noexcept
    {
        error = 0;

        if (g.miniDump == nullptr)
            return false;

        MINIDUMP_EXCEPTION_INFORMATION info;
        info.ThreadId = threadId;
        info.ExceptionPointers = pointers;
        info.ClientPointers = FALSE;

        // O MiniDumpWriteDump falha às vezes (ERROR_PARTIAL_COPY, visto no runner do CI no abort e no terminate):
        // tenta de novo sem a memória indireta, que é a parte que costuma não dar para copiar. Na última, sem a
        // exceção: nas mortes montadas à mão (terminate, virtual pura) ele recusou o contexto com
        // ERROR_INVALID_USER_BUFFER; sem ela o dump ainda tem as pilhas de todas as threads.
        for (int attempt = 0; attempt < 4; ++attempt)
        {
            const HANDLE file = CreateFileW (g.dumpPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

            if (file == INVALID_HANDLE_VALUE)
            {
                error = GetLastError();
                return false;
            }

            // pequeno: pilhas, threads, módulos (inclusive os já descarregados) e a memória para onde as pilhas apontam
            auto type = (MINIDUMP_TYPE) (MiniDumpNormal | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);

            if (attempt < 2)
                type = (MINIDUMP_TYPE) (type | MiniDumpWithIndirectlyReferencedMemory);

            const bool ok = g.miniDump (GetCurrentProcess(), GetCurrentProcessId(), file, type, attempt < 3 ? &info : nullptr,
                                        nullptr, nullptr) != 0;
            error = ok ? 0 : GetLastError();
            FlushFileBuffers (file);
            CloseHandle (file);

            if (ok)
                return true;
        }

        DeleteFileW (g.dumpPath);
        return false;
    }

    void appendLogLine (const crashtext::Facts& f, const SYSTEMTIME& t) noexcept
    {
        if (InterlockedCompareExchange (&g.hasLog, 1, 1) == 0)
            return;

        // mesmo formato das linhas do common/Log.cpp
        char head[64];
        char* p = head;
        auto two = [&p] (unsigned v) { *p++ = (char) ('0' + (v / 10) % 10); *p++ = (char) ('0' + v % 10); };
        two (t.wHour); *p++ = ':'; two (t.wMinute); *p++ = ':'; two (t.wSecond); *p++ = '.';
        *p++ = (char) ('0' + (t.wMilliseconds / 100) % 10); two (t.wMilliseconds % 100);
        *p = 0;

        copyText (g.logLine, sizeof (g.logLine), head, " [queda] QUEDA: ");
        auto add = [] (const char* text) { copyText (g.logLine + strlen (g.logLine), sizeof (g.logLine) - strlen (g.logLine), text); };

        add (crashtext::describeCode (f.code));

        if (f.faultModule >= 0)
        {
            add (" em ");
            add (crashtext::fileNameOf (f.modules[f.faultModule].path));
        }

        if (f.suspectModule >= 0)
        {
            add ("; suspeito: ");
            add (crashtext::fileNameOf (f.modules[f.suspectModule].path));
        }

        add ("; registro: ");
        add (g.stem);
        add (".txt\n");

        const HANDLE file = CreateFileW (g.logPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

        if (file == INVALID_HANDLE_VALUE)
            return;

        DWORD written = 0;

        // Primeiro o que a ponte do juce::Logger deixou na fila (as últimas falas do motor antes da queda).
        // Tirar da fila não trava nem aloca; o teto evita ficar preso se outra thread não parar de enfileirar.
        for (std::size_t i = 0; i < 2 * sessionlog::queueCapacity; ++i)
        {
            const auto size = sessionlog::popQueuedLine (g.queuedLine, sizeof (g.queuedLine));

            if (size == 0)
                break;

            WriteFile (file, g.queuedLine, (DWORD) size, &written, nullptr);
        }

        WriteFile (file, g.logLine, (DWORD) strlen (g.logLine), &written, nullptr);
        FlushFileBuffers (file);
        CloseHandle (file);
    }

    /** As últimas logTailLines linhas do log da sessão no fim do .txt (depois da pilha, só para gente ler). */
    void appendLogTail() noexcept
    {
        if (InterlockedCompareExchange (&g.hasLog, 1, 1) == 0)
            return;

        const HANDLE file = CreateFileW (g.logPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

        if (file == INVALID_HANDLE_VALUE)
            return;

        LARGE_INTEGER size {}, start {};
        DWORD got = 0;

        if (GetFileSizeEx (file, &size))
        {
            start.QuadPart = size.QuadPart > (LONGLONG) sizeof (g.tail) ? size.QuadPart - (LONGLONG) sizeof (g.tail) : 0;

            if (! SetFilePointerEx (file, start, nullptr, FILE_BEGIN) || ! ReadFile (file, g.tail, (DWORD) sizeof (g.tail), &got, nullptr))
                got = 0;
        }

        CloseHandle (file);

        // de trás para a frente até a quinquagésima quebra de linha (a do fim não conta)
        std::size_t begin = got > 0 && g.tail[got - 1] == '\n' ? got - 1 : got;

        for (int lines = 0; begin > 0; --begin)
            if (g.tail[begin - 1] == '\n' && ++lines == crashtext::logTailLines)
                break;

        static const char head[] = "log (ultimas linhas):\n";
        writeWholeFile (g.textPath, head, sizeof (head) - 1, OPEN_EXISTING, FILE_APPEND_DATA);
        writeWholeFile (g.textPath, g.tail + begin, got - begin, OPEN_EXISTING, FILE_APPEND_DATA);
    }

    /** Grava o .txt e o .dmp. Roda na thread do registro (ou, se ela não existir, na que caiu). */
    void writeCrash (EXCEPTION_POINTERS* pointers, DWORD threadId) noexcept
    {
        if (pointers == nullptr || pointers->ExceptionRecord == nullptr)
            return;

        const auto& record = *pointers->ExceptionRecord;

        SYSTEMTIME now;
        GetLocalTime (&now);

        crashtext::stem (g.stem, sizeof (g.stem), now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond,
                         (std::uint32_t) GetCurrentProcessId());
        copyText (g.dumpName, sizeof (g.dumpName), g.stem, ".dmp");
        copyWide (g.textPath, widePathSize, g.folder, L"\\", g.stem, L".txt");
        copyWide (g.dumpPath, widePathSize, g.folder, L"\\", g.stem, L".dmp");

        CreateDirectoryW (g.folder, nullptr);   // a pasta de cima já existe desde install()

        crashtext::Facts f;
        f.version = g.version;
        f.windows = g.windows;
        f.audio = g.audio;
        f.year = now.wYear;  f.month = now.wMonth;    f.day = now.wDay;
        f.hour = now.wHour;  f.minute = now.wMinute;  f.second = now.wSecond;
        f.pid = (std::uint32_t) GetCurrentProcessId();
        f.threadId = (std::uint32_t) threadId;
        f.code = (std::uint32_t) record.ExceptionCode;
        f.address = (std::uint64_t) reinterpret_cast<std::uintptr_t> (record.ExceptionAddress);

        if ((f.code == 0xC0000005u || f.code == 0xC0000006u) && record.NumberParameters >= 2)
        {
            f.hasAccess = true;
            f.accessType = (int) record.ExceptionInformation[0];
            f.accessAddress = (std::uint64_t) record.ExceptionInformation[1];
        }

        f.faultModule = moduleFor (f.address);
        f.frameCount = walkStack (pointers->ContextRecord, f.address);

        for (int i = 0; i < f.frameCount; ++i)
            g.frameModules[i] = moduleFor (g.frames[i]);

        f.modules = g.modules;
        f.moduleCount = g.moduleCount;
        f.frames = g.frames;
        f.frameModules = g.frameModules;
        f.suspectModule = crashtext::pickSuspect (g.modules, g.moduleCount, g.frameModules, f.frameCount, g.exePath);
        f.dumpName = g.dumpName;

        // o texto primeiro: é barato e é o que diz o módulo; o dump pode demorar ou falhar
        const auto size = crashtext::format (g.text, sizeof (g.text), f);
        writeWholeFile (g.textPath, g.text, size, CREATE_ALWAYS, GENERIC_WRITE);
        appendLogLine (f, now);

        if (DWORD error = 0; ! writeDump (pointers, threadId, error))
        {
            char note[96];
            crashtext::Out o { note, sizeof (note) };
            o.str ("dump_falhou: o minidump nao foi gravado (erro ");
            o.hex (error, 8);
            o.str (")\n");
            writeWholeFile (g.textPath, note, o.size, OPEN_EXISTING, FILE_APPEND_DATA);
        }

        appendLogTail();
    }

    void writeCrashGuarded (EXCEPTION_POINTERS* pointers, DWORD threadId) noexcept
    {
        __try
        {
            writeCrash (pointers, threadId);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {}
    }

    DWORD WINAPI writerMain (void*)
    {
        // Thread à parte, criada em install(): tem pilha própria (a da thread que caiu pode ter estourado)
        // e é a forma recomendada de chamar o MiniDumpWriteDump de dentro do processo.
        WaitForSingleObject (g.requestEvent, INFINITE);
        writeCrashGuarded (g.pointers, g.busyThread);
        SetEvent (g.doneEvent);
        return 0;
    }

    /** O caminho comum de toda queda. Volta depois de registrar; quem chamou encerra o processo. */
    void handleCrash (EXCEPTION_POINTERS* pointers) noexcept
    {
        const DWORD thread = GetCurrentThreadId();

        if (thread == g.writerThreadId)
            return;   // o próprio registro caiu: nada mais a fazer

        if (InterlockedExchange (&g.busy, 1) != 0)
        {
            if (thread == g.busyThread)
                return;   // caiu de novo dentro do filtro

            Sleep (INFINITE);   // outra thread já está registrando a queda dela; o processo acaba em seguida
        }

        g.busyThread = thread;
        g.pointers = pointers;

        // o vigia passa a contar o prazo: se este processo não morrer nele, o vigia encerra (runWatcher)
        if (g.hangView != nullptr)
            InterlockedExchange (&g.hangView->crashCode, pointers != nullptr && pointers->ExceptionRecord != nullptr
                                                           ? (LONG) pointers->ExceptionRecord->ExceptionCode : 1);

        if (g.writerThread != nullptr && g.requestEvent != nullptr && g.doneEvent != nullptr)
        {
            SetEvent (g.requestEvent);
            const HANDLE waitFor[2] = { g.doneEvent, g.writerThread };
            WaitForMultipleObjects (2, waitFor, FALSE, writerTimeoutMs);   // com prazo: o processo tem de morrer de qualquer jeito
        }
        else
        {
            writeCrashGuarded (pointers, thread);
        }
    }

    LONG WINAPI unhandledFilter (EXCEPTION_POINTERS* pointers)
    {
        handleCrash (pointers);

        // Encerra aqui mesmo, com o código da exceção (é o que o processo pai lê). Sem a janela do Windows
        // de "parou de funcionar" e sem rodar destrutores com o programa num estado inválido.
        TerminateProcess (GetCurrentProcess(), pointers != nullptr && pointers->ExceptionRecord != nullptr
                                                 ? (UINT) pointers->ExceptionRecord->ExceptionCode : 1u);
        return EXCEPTION_EXECUTE_HANDLER;
    }

    /** As mortes que não passam pelo filtro de exceção (abort, terminate, virtual pura, parâmetro inválido):
        monta uma "exceção" com o contexto daqui e segue pelo mesmo caminho. */
    __declspec (noinline) void dieWith (DWORD code) noexcept
    {
        CONTEXT context;
        RtlCaptureContext (&context);

        EXCEPTION_RECORD record = {};
        record.ExceptionCode = code;
        record.ExceptionFlags = EXCEPTION_NONCONTINUABLE;
       #if defined (_M_X64)
        record.ExceptionAddress = reinterpret_cast<void*> (context.Rip);
       #else
        record.ExceptionAddress = nullptr;
       #endif

        EXCEPTION_POINTERS pointers = { &record, &context };
        handleCrash (&pointers);
        TerminateProcess (GetCurrentProcess(), (UINT) code);
    }

    void __cdecl onInvalidParameter (const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
    {
        dieWith (crashtext::codeInvalidParameter);
    }

    void __cdecl onPureCall()       { dieWith (crashtext::codePureCall); }
    void __cdecl onTerminate()      { dieWith (crashtext::codeTerminate); }
    void __cdecl onAbort (int)      { dieWith (crashtext::codeAbort); }

    void pruneOld (const std::filesystem::path& folder, std::size_t keep)
    {
        std::error_code error;
        std::vector<std::string> names;

        for (std::filesystem::directory_iterator it (folder, error), end; ! error && it != end; it.increment (error))
            if (it->path().extension() == ".dmp" || it->path().extension() == ".txt")
                names.push_back (it->path().filename().string());

        for (const auto& name : sessionlog::filesToPrune (names, keep))
            std::filesystem::remove (folder / name, error);
    }
}

namespace
{
    /** (29/12) Abre o vigia: o mesmo executável, que herda só um handle deste processo (para esperar por ele). */
    void startWatcher (const std::string& flag) noexcept
    {
        try
        {
            HANDLE self = nullptr;

            // (31/12) o vigia também grava o registro de uma travada, de fora: lê a pilha e o minidump deste processo
            // sem precisar de nada daqui (a thread parada pode estar com o loader lock ou o heap)
            if (! DuplicateHandle (GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &self,
                                   SYNCHRONIZE | PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_DUP_HANDLE | PROCESS_TERMINATE, TRUE, 0)
                && ! DuplicateHandle (GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &self,
                                      SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE, TRUE, 0))
                return;

            SECURITY_ATTRIBUTES inherit { sizeof (SECURITY_ATTRIBUTES), nullptr, TRUE };
            g.hangRequest = CreateEventW (&inherit, TRUE, FALSE, nullptr);
            g.hangDone = CreateEventW (&inherit, TRUE, FALSE, nullptr);
            g.hangShared = CreateFileMappingW (INVALID_HANDLE_VALUE, &inherit, PAGE_READWRITE, 0, sizeof (HangShared), nullptr);
            const bool hang = g.hangRequest != nullptr && g.hangDone != nullptr && g.hangShared != nullptr;
            HANDLE handles[4] = { self, g.hangRequest, g.hangDone, g.hangShared };

            wchar_t exe[widePathSize];
            const auto widen = [] (const std::string& s)
            {
                std::wstring w ((size_t) MultiByteToWideChar (CP_UTF8, 0, s.c_str(), (int) s.size(), nullptr, 0), L'\0');
                MultiByteToWideChar (CP_UTF8, 0, s.c_str(), (int) s.size(), w.data(), (int) w.size());
                return w;
            };

            SIZE_T size = 0;
            InitializeProcThreadAttributeList (nullptr, 1, 0, &size);
            std::vector<char> buffer (size);
            auto list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST> (buffer.data());

            if (GetModuleFileNameW (nullptr, exe, (DWORD) widePathSize) != 0
                && InitializeProcThreadAttributeList (list, 1, 0, &size))
            {
                // só os handles do vigia passam para ele: nada de pipes ou arquivos deste processo presos lá
                if (UpdateProcThreadAttribute (list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, (hang ? 4 : 1) * sizeof (HANDLE), nullptr, nullptr))
                {
                    const auto number = [] (HANDLE h) { return std::to_wstring ((unsigned long long) reinterpret_cast<std::uintptr_t> (h)); };
                    // "processo:pedido:feito:memória" (o vigia de antes lia só o primeiro número)
                    std::wstring command = L"\"" + std::wstring (exe) + L"\" " + widen (flag) + L" " + number (self)
                                           + (hang ? L":" + number (g.hangRequest) + L":" + number (g.hangDone) + L":" + number (g.hangShared)
                                                   : std::wstring())
                                           + L" "
                                           + std::to_wstring (GetCurrentProcessId()) + L" \"" + std::wstring (g.folder) + L"\" \""
                                           + widen (g.version) + L"\"";
                    STARTUPINFOEXW startup {};
                    startup.StartupInfo.cb = sizeof (startup);
                    startup.lpAttributeList = list;
                    PROCESS_INFORMATION process {};

                    if (CreateProcessW (nullptr, command.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT | DETACHED_PROCESS,
                                        nullptr, nullptr, &startup.StartupInfo, &process))
                    {
                        CloseHandle (process.hThread);
                        CloseHandle (process.hProcess);

                        // com o vigia de pé, o registro de travada passa por ele (writeHangReport)
                        if (hang)
                            g.hangView = static_cast<HangShared*> (MapViewOfFile (g.hangShared, FILE_MAP_ALL_ACCESS, 0, 0, sizeof (HangShared)));
                    }
                }

                DeleteProcThreadAttributeList (list);
            }

            CloseHandle (self);   // o vigia tem a cópia dele
        }
        catch (...)
        {}
    }
}

bool CrashReport::install (const Options& options)
{
    if (g.installed)
        return true;

    try
    {
        if (options.folder.empty())
            return false;

        std::error_code error;
        const auto folder = std::filesystem::absolute (options.folder, error);

        if (error)
            return false;

        // só a pasta de cima: a de quedas nasce na primeira queda (o autoteste não deixa pasta vazia para trás)
        std::filesystem::create_directories (folder.parent_path(), error);
        pruneOld (folder, options.keep);

        const auto wide = folder.wstring();

        if (wide.size() + 80 >= widePathSize)
            return false;

        copyWide (g.folder, widePathSize, wide.c_str(), nullptr, nullptr, nullptr);
        copyText (g.version, sizeof (g.version), options.version.c_str());
    }
    catch (...)
    {
        return false;
    }

    // a versão do Windows, lida agora (na queda não dá): RtlGetVersion não mente a versão como o GetVersionEx
    using RtlGetVersionFn = LONG (WINAPI*) (OSVERSIONINFOW*);

    if (const auto rtlGetVersion = reinterpret_cast<RtlGetVersionFn> (reinterpret_cast<void*> (GetProcAddress (GetModuleHandleW (L"ntdll.dll"), "RtlGetVersion"))))
    {
        OSVERSIONINFOW info {};
        info.dwOSVersionInfoSize = sizeof (info);

        if (rtlGetVersion (&info) == 0)
            std::snprintf (g.windows, sizeof (g.windows), "Windows %lu.%lu.%lu", info.dwMajorVersion, info.dwMinorVersion, info.dwBuildNumber);
    }

    // o executável entra primeiro na lista de módulos: é a referência do "suspeito"
    g.moduleCount = 0;

    if (const int exe = moduleFor ((std::uint64_t) reinterpret_cast<std::uintptr_t> (GetModuleHandleW (nullptr))); exe >= 0)
        copyText (g.exePath, sizeof (g.exePath), g.modules[exe].path);

    // A dbghelp do Windows, carregada agora (na queda não se carrega DLL) e só da pasta do sistema.
    // Sem ela, o .txt sai do mesmo jeito; só o .dmp fica faltando.
    if (const HMODULE dbghelp = LoadLibraryExW (L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32))
        g.miniDump = reinterpret_cast<MiniDumpFn> (reinterpret_cast<void*> (GetProcAddress (dbghelp, "MiniDumpWriteDump")));

    LoadLibraryExW (L"dbgcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);   // a dbghelp repassa o dump para ela

    g.requestEvent = CreateEventW (nullptr, TRUE, FALSE, nullptr);
    g.doneEvent = CreateEventW (nullptr, TRUE, FALSE, nullptr);

    if (g.requestEvent != nullptr && g.doneEvent != nullptr)
        g.writerThread = CreateThread (nullptr, 256 * 1024, writerMain, nullptr, 0, &g.writerThreadId);

    guardThisThreadStack();

    SetUnhandledExceptionFilter (unhandledFilter);
    _set_invalid_parameter_handler (onInvalidParameter);
    _set_purecall_handler (onPureCall);
    std::set_terminate (onTerminate);   // vale para esta thread; nas outras, o terminate padrão chama abort()
    signal (SIGABRT, onAbort);
    _set_abort_behavior (0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);   // sem janela de erro: o registro é o nosso

    if (! options.watcherFlag.empty())
        startWatcher (options.watcherFlag);

    g.installed = true;
    return true;
}

namespace
{
    /** (31/12) O registro de uma thread travada do app, feito pelo vigia, de fora: pausa a thread, lê a pilha dela e
        grava o minidump do processo, e solta. De dentro do app isso travava junto quando a thread parada segurava o
        loader lock (carregando ou descarregando uma DLL, um plugin) ou o heap: a dbghelp e a própria thread nova do
        registro precisam dos dois. O `.txt` sai no mesmo formato do registro de dentro. */
    bool recordHangFromOutside (HANDLE process, DWORD threadId, const std::filesystem::path& folder, const std::string& version,
                                char* stemOut, std::size_t stemCapacity)
    {
        const HMODULE dbghelp = LoadLibraryExW (L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);

        if (dbghelp == nullptr)
            return false;

        LoadLibraryExW (L"dbgcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);

        using SetOptionsFn = DWORD (WINAPI*) (DWORD);
        using InitFn = BOOL (WINAPI*) (HANDLE, PCWSTR, BOOL);
        using WalkFn = BOOL (WINAPI*) (DWORD, HANDLE, HANDLE, LPSTACKFRAME64, PVOID, PREAD_PROCESS_MEMORY_ROUTINE64,
                                       PFUNCTION_TABLE_ACCESS_ROUTINE64, PGET_MODULE_BASE_ROUTINE64, PTRANSLATE_ADDRESS_ROUTINE64);
        using CleanupFn = BOOL (WINAPI*) (HANDLE);
        const auto proc = [dbghelp] (const char* name) { return reinterpret_cast<void*> (GetProcAddress (dbghelp, name)); };
        const auto setOptions = reinterpret_cast<SetOptionsFn> (proc ("SymSetOptions"));
        const auto init = reinterpret_cast<InitFn> (proc ("SymInitializeW"));
        const auto walk = reinterpret_cast<WalkFn> (proc ("StackWalk64"));
        const auto tableAccess = reinterpret_cast<PFUNCTION_TABLE_ACCESS_ROUTINE64> (proc ("SymFunctionTableAccess64"));
        const auto moduleBase = reinterpret_cast<PGET_MODULE_BASE_ROUTINE64> (proc ("SymGetModuleBase64"));
        const auto cleanup = reinterpret_cast<CleanupFn> (proc ("SymCleanup"));
        const auto miniDump = reinterpret_cast<MiniDumpFn> (proc ("MiniDumpWriteDump"));

        if (setOptions == nullptr || init == nullptr || walk == nullptr || tableAccess == nullptr || moduleBase == nullptr
            || cleanup == nullptr || miniDump == nullptr)
            return false;

        const DWORD pid = GetProcessId (process);
        const HANDLE thread = OpenThread (THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, threadId);

        if (thread == nullptr)
            return false;

        // os módulos do app, o exe primeiro (a referência do "suspeito", como no registro de dentro)
        std::vector<crashtext::ModuleRange> all;
        {
            std::vector<HMODULE> handles (1024);
            DWORD needed = 0;

            if (EnumProcessModulesEx (process, handles.data(), (DWORD) (handles.size() * sizeof (HMODULE)), &needed, LIST_MODULES_ALL))
            {
                handles.resize (std::min<std::size_t> (handles.size(), needed / sizeof (HMODULE)));

                for (auto h : handles)
                {
                    MODULEINFO info {};
                    wchar_t path[MAX_PATH] = {};

                    if (! GetModuleInformation (process, h, &info, sizeof (info)) || GetModuleFileNameExW (process, h, path, MAX_PATH) == 0)
                        continue;

                    crashtext::ModuleRange m;
                    m.base = (std::uint64_t) reinterpret_cast<std::uintptr_t> (info.lpBaseOfDll);
                    m.size = info.SizeOfImage;
                    WideCharToMultiByte (CP_UTF8, 0, path, -1, m.path, (int) sizeof (m.path), nullptr, nullptr);
                    all.push_back (m);
                }
            }
        }

        SYSTEMTIME t {};
        GetLocalTime (&t);
        char stem[64] = {};
        crashtext::stem (stem, sizeof (stem), t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, pid);
        std::error_code error;
        std::filesystem::create_directories (folder, error);
        const auto dumpPath = folder / (std::string (stem) + ".dmp");

        std::vector<std::uint64_t> frames;
        bool dumped = false;

        if (SuspendThread (thread) != (DWORD) -1)
        {
            setOptions (SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_FAIL_CRITICAL_ERRORS);
            const bool symbols = init (process, nullptr, TRUE) != FALSE;   // as tabelas de unwind dos módulos de lá
            CONTEXT context {};
            context.ContextFlags = CONTEXT_FULL;

            if (symbols && GetThreadContext (thread, &context))
            {
               #if defined (_M_X64)
                STACKFRAME64 frame {};
                frame.AddrPC.Offset = context.Rip;      frame.AddrPC.Mode = AddrModeFlat;
                frame.AddrFrame.Offset = context.Rbp;   frame.AddrFrame.Mode = AddrModeFlat;
                frame.AddrStack.Offset = context.Rsp;   frame.AddrStack.Mode = AddrModeFlat;

                while ((int) frames.size() < crashtext::maxFrames
                       && walk (IMAGE_FILE_MACHINE_AMD64, process, thread, &frame, &context, nullptr, tableAccess, moduleBase, nullptr)
                       && frame.AddrPC.Offset != 0)
                    frames.push_back (frame.AddrPC.Offset);
               #endif
            }

            if (symbols)
                cleanup (process);

            // o minidump com todas as threads, com a travada ainda parada (o que segura a trava aparece nele)
            const HANDLE file = CreateFileW (dumpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

            if (file != INVALID_HANDLE_VALUE)
            {
                dumped = miniDump (process, pid, file, (MINIDUMP_TYPE) (MiniDumpNormal | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules),
                                   nullptr, nullptr, nullptr) != FALSE;
                CloseHandle (file);

                if (! dumped)
                    DeleteFileW (dumpPath.c_str());
            }

            ResumeThread (thread);
        }

        CloseHandle (thread);

        if (frames.empty() && ! dumped)
            return false;

        // cabem maxModules no .txt: o exe, os da pilha e depois os outros
        std::vector<crashtext::ModuleRange> modules;
        const auto keep = [&] (int i)
        {
            for (auto& m : modules)
                if (m.base == all[(std::size_t) i].base)
                    return;

            if ((int) modules.size() < crashtext::maxModules)
                modules.push_back (all[(std::size_t) i]);
        };

        if (! all.empty())
            keep (0);

        for (auto address : frames)
            if (const int i = crashtext::findModule (all.data(), (int) all.size(), address); i >= 0)
                keep (i);

        for (int i = 0; i < (int) all.size(); ++i)
            keep (i);

        std::vector<int> frameModules;

        for (auto address : frames)
            frameModules.push_back (crashtext::findModule (modules.data(), (int) modules.size(), address));

        const std::string dumpName = dumped ? std::string (stem) + ".dmp" : std::string();
        crashtext::Facts f;
        f.version = version.c_str();
        f.year = t.wYear; f.month = t.wMonth; f.day = t.wDay; f.hour = t.wHour; f.minute = t.wMinute; f.second = t.wSecond;
        f.pid = pid;
        f.threadId = threadId;
        f.code = crashtext::codeHang;
        f.address = frames.empty() ? 0 : frames[0];
        f.modules = modules.data();
        f.moduleCount = (int) modules.size();
        f.faultModule = frames.empty() ? -1 : frameModules[0];
        f.frames = frames.data();
        f.frameModules = frameModules.data();
        f.frameCount = (int) frames.size();
        f.dumpName = dumpName.c_str();

        std::vector<char> text (64 * 1024);
        const auto length = crashtext::format (text.data(), text.size(), f);
        std::ofstream out (folder / (std::string (stem) + ".txt"), std::ios::binary);
        out.write (text.data(), (std::streamsize) length);
        out.close();

        copyText (stemOut, stemCapacity, stem);
        return true;
    }
}

int CrashReport::runWatcher (const std::string& handleText, const std::string& pidText, const std::filesystem::path& folder,
                             const std::string& version)
{
    try
    {
        // "processo" ou "processo:pedido:feito:memória" (31/12: com o registro de travada)
        std::vector<HANDLE> handles;

        for (std::size_t from = 0; from <= handleText.size();)
        {
            const auto colon = std::min (handleText.find (':', from), handleText.size());
            handles.push_back (reinterpret_cast<HANDLE> ((std::uintptr_t) std::stoull (handleText.substr (from, colon - from))));
            from = colon + 1;
        }

        const auto process = handles[0];
        const auto pid = (std::uint32_t) std::stoul (pidText);
        DWORD code = 0;
        DWORD ended = 0;   // (24/12) o prazo, em ms, se foi o vigia que encerrou o app no meio da queda

        if (handles.size() == 4)
        {
            auto* shared = static_cast<HangShared*> (MapViewOfFile (handles[3], FILE_MAP_ALL_ACCESS, 0, 0, sizeof (HangShared)));
            copyText (g.version, sizeof (g.version), version.c_str());   // o addFunctionNames confere a versão do .txt

            // shortcut: só para teste o prazo vem da variável WHYNOT_VIGIA_PRAZO_MS (o app não a define)
            DWORD deadline = watcherDeadlineMs;
            char deadlineText[16] {};

            if (const auto n = GetEnvironmentVariableA ("WHYNOT_VIGIA_PRAZO_MS", deadlineText, sizeof (deadlineText)); n > 0 && n < sizeof (deadlineText))
                deadline = (DWORD) std::strtoul (deadlineText, nullptr, 10);

            for (const HANDLE waits[2] = { process, handles[1] }; shared != nullptr;)
            {
                const auto woke = WaitForMultipleObjects (2, waits, FALSE, 1000);

                if (woke == WAIT_TIMEOUT)
                {
                    // a queda começou: o app tem o prazo para morrer sozinho, depois o vigia encerra
                    if (shared->crashCode != 0 && WaitForSingleObject (process, deadline) == WAIT_TIMEOUT
                        && TerminateProcess (process, (UINT) shared->crashCode))
                        ended = deadline;

                    if (shared->crashCode != 0)
                        break;

                    continue;
                }

                if (woke != WAIT_OBJECT_0 + 1)
                    break;   // o app saiu (ou a espera falhou): segue para o código de saída

                ResetEvent (handles[1]);
                shared->stem[0] = 0;

                if (recordHangFromOutside (process, (DWORD) shared->threadId, folder, version, shared->stem, sizeof (shared->stem)))
                    CrashReport::addFunctionNames (folder / (std::string (shared->stem) + ".txt"));

                SetEvent (handles[2]);
            }
        }

        if (WaitForSingleObject (process, INFINITE) != WAIT_OBJECT_0 || ! GetExitCodeProcess (process, &code))
            return 0;

        CloseHandle (process);

        // queda é código NTSTATUS de erro; o Ctrl+C (0xC000013A) não é
        if (code < 0x80000000u || code == 0xC000013Au)
            return 0;

        // o filtro já escreveu o dele (o nome termina com o pid)?
        const auto suffix = "-" + std::to_string (pid) + ".txt";
        const auto endedNote = "  (o app travou registrando a queda; o vigia o encerrou depois de " + std::to_string (ended / 1000) + " s)\n";
        std::error_code error;

        for (std::filesystem::directory_iterator it (folder, error), end; ! error && it != end; it.increment (error))
        {
            const auto name = it->path().filename().string();

            if (name.size() > suffix.size() && name.compare (name.size() - suffix.size(), suffix.size(), suffix) == 0)
            {
                if (ended != 0)
                    std::ofstream (it->path(), std::ios::binary | std::ios::app) << endedNote;

                return 0;
            }
        }

        SYSTEMTIME t {};
        GetLocalTime (&t);
        crashtext::Facts f;
        f.version = version.c_str();
        f.year = t.wYear; f.month = t.wMonth; f.day = t.wDay; f.hour = t.wHour; f.minute = t.wMinute; f.second = t.wSecond;
        f.pid = pid;
        f.code = code;

        std::vector<char> text (16 * 1024);
        const auto length = crashtext::format (text.data(), text.size(), f);
        char stemText[64];
        crashtext::stem (stemText, sizeof (stemText), f.year, f.month, f.day, f.hour, f.minute, f.second, pid);

        std::filesystem::create_directories (folder, error);
        std::ofstream out (folder / (std::string (stemText) + ".txt"), std::ios::binary);
        out.write (text.data(), (std::streamsize) length);
        out << (ended != 0 ? endedNote
                           : std::string ("  (o Windows encerrou o processo sem passar pelo registro; o vigia anotou o código: sem pilha e sem dump)\n"));
    }
    catch (...)
    {}

    return 0;
}

bool CrashReport::isInstalled() noexcept
{
    return g.installed;
}

void CrashReport::setLogFile (const std::filesystem::path& file)
{
    try
    {
        const auto wide = file.wstring();

        InterlockedExchange (&g.hasLog, 0);

        if (wide.empty() || wide.size() + 1 >= widePathSize)
            return;

        copyWide (g.logPath, widePathSize, wide.c_str(), nullptr, nullptr, nullptr);
        InterlockedExchange (&g.hasLog, 1);
    }
    catch (...)
    {}
}

void CrashReport::setAudioDevice (const std::string& description)
{
    copyText (g.audio, sizeof (g.audio), description.c_str());
}

std::filesystem::path CrashReport::writeTestReport (const std::filesystem::path& folder)
{
    if (! g.installed)
        return {};

    try
    {
        const auto wide = folder.wstring();

        if (wide.empty() || wide.size() + 80 >= widePathSize)
            return {};

        std::filesystem::create_directories (folder);

        // a pasta do install() sai por um instante; uma queda de verdade agora iria para a do teste
        wchar_t installed[widePathSize];
        copyWide (installed, widePathSize, g.folder, nullptr, nullptr, nullptr);
        copyWide (g.folder, widePathSize, wide.c_str(), nullptr, nullptr, nullptr);

        CONTEXT context;
        RtlCaptureContext (&context);

        EXCEPTION_RECORD record = {};
        record.ExceptionCode = crashtext::codeTest;
       #if defined (_M_X64)
        record.ExceptionAddress = reinterpret_cast<void*> (context.Rip);
       #endif

        EXCEPTION_POINTERS pointers = { &record, &context };
        writeCrashGuarded (&pointers, GetCurrentThreadId());

        copyWide (g.folder, widePathSize, installed, nullptr, nullptr, nullptr);
        return folder / (std::string (g.stem) + ".txt");
    }
    catch (...)
    {
        return {};
    }
}

std::filesystem::path CrashReport::writeHangReport (unsigned long threadId)
{
    if (! g.installed || threadId == GetCurrentThreadId())
        return {};

    // (31/12) com o vigia de pé, quem grava é ele, de fora: aqui só se pede e se espera. Nada que precise do loader
    // lock ou do heap enquanto a thread está parada (o registro de dentro travava junto, no autoteste da leva 36).
    if (g.hangView != nullptr)
    {
        InterlockedExchange (&g.hangView->threadId, (LONG) threadId);
        ResetEvent (g.hangDone);
        SetEvent (g.hangRequest);

        if (WaitForSingleObject (g.hangDone, 90000) != WAIT_OBJECT_0 || g.hangView->stem[0] == 0)
            return {};

        return std::filesystem::path (g.folder) / (std::string (g.hangView->stem) + ".txt");
    }

    const HANDLE thread = OpenThread (THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, threadId);

    if (thread == nullptr)
        return {};

    std::filesystem::path written;

    if (SuspendThread (thread) != (DWORD) -1)
    {
        CONTEXT context = {};
        context.ContextFlags = CONTEXT_FULL;

        if (GetThreadContext (thread, &context))
        {
            EXCEPTION_RECORD record = {};
            record.ExceptionCode = crashtext::codeHang;
           #if defined (_M_X64)
            record.ExceptionAddress = reinterpret_cast<void*> (context.Rip);
           #endif

            EXCEPTION_POINTERS pointers = { &record, &context };
            writeCrashGuarded (&pointers, threadId);
            written = std::filesystem::path (g.folder) / (std::string (g.stem) + ".txt");
        }

        ResumeThread (thread);
    }

    CloseHandle (thread);
    return written;
}

void CrashReport::endNow (unsigned code) noexcept
{
    TerminateProcess (GetCurrentProcess(), code);
    std::_Exit ((int) code);   // não chega aqui
}

bool CrashReport::addFunctionNames (const std::filesystem::path& textFile)
{
    try
    {
        std::string text;

        if (std::ifstream in (textFile, std::ios::binary); in)
            text.assign (std::istreambuf_iterator<char> (in), std::istreambuf_iterator<char>());

        // de outra versão, os endereços não batem com este exe
        if (const auto crash = crashtext::parse (text); ! crash.found || crash.version != g.version)
            return false;

        const HMODULE dbghelp = LoadLibraryExW (L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);

        if (dbghelp == nullptr)
            return false;

        using SetOptionsFn = DWORD (WINAPI*) (DWORD);
        using InitFn = BOOL (WINAPI*) (HANDLE, PCWSTR, BOOL);
        using LoadFn = DWORD64 (WINAPI*) (HANDLE, HANDLE, PCWSTR, PCWSTR, DWORD64, DWORD, PMODLOAD_DATA, DWORD);
        using FromAddrFn = BOOL (WINAPI*) (HANDLE, DWORD64, PDWORD64, PSYMBOL_INFOW);
        using CleanupFn = BOOL (WINAPI*) (HANDLE);
        const auto setOptions = reinterpret_cast<SetOptionsFn> (reinterpret_cast<void*> (GetProcAddress (dbghelp, "SymSetOptions")));
        const auto init = reinterpret_cast<InitFn> (reinterpret_cast<void*> (GetProcAddress (dbghelp, "SymInitializeW")));
        const auto load = reinterpret_cast<LoadFn> (reinterpret_cast<void*> (GetProcAddress (dbghelp, "SymLoadModuleExW")));
        const auto fromAddr = reinterpret_cast<FromAddrFn> (reinterpret_cast<void*> (GetProcAddress (dbghelp, "SymFromAddrW")));
        const auto cleanup = reinterpret_cast<CleanupFn> (reinterpret_cast<void*> (GetProcAddress (dbghelp, "SymCleanup")));

        if (setOptions == nullptr || init == nullptr || load == nullptr || fromAddr == nullptr || cleanup == nullptr)
            return false;

        wchar_t exe[MAX_PATH] = {};
        GetModuleFileNameW (nullptr, exe, MAX_PATH);
        const std::filesystem::path exePath (exe);
        const auto exeU8 = exePath.filename().u8string();
        const std::string exeName (exeU8.begin(), exeU8.end());   // o .txt é UTF-8
        const auto base = reinterpret_cast<DWORD64> (GetModuleHandleW (nullptr));
        MODULEINFO info = {};
        GetModuleInformation (GetCurrentProcess(), GetModuleHandleW (nullptr), &info, sizeof (info));

        // uma sessão só nossa (um "processo" de mentira, sem invadir o atual): não mexe na de quem mais usa a dbghelp
        static int sessionTag = 0;
        const auto session = reinterpret_cast<HANDLE> (&sessionTag);
        setOptions (SYMOPT_UNDNAME | SYMOPT_FAIL_CRITICAL_ERRORS);

        if (! init (session, exePath.parent_path().c_str(), FALSE))
            return false;

        std::string out;
        bool named = false, inStack = false, alreadyNamed = false;
        std::size_t pos = 0;

        if (load (session, nullptr, exe, nullptr, base, info.SizeOfImage, nullptr, 0) != 0)
        {
            while (pos < text.size())
            {
                auto end = text.find ('\n', pos);
                end = end == std::string::npos ? text.size() : end + 1;
                std::string line = text.substr (pos, end - pos);
                pos = end;

                const bool hasNewline = ! line.empty() && line.back() == '\n';
                std::string body = hasNewline ? line.substr (0, line.size() - 1) : line;

                if (body == "pilha:")
                    inStack = true;
                else if (inStack && body.empty())
                    inStack = false;
                else if (const auto at = body.find (exeName + "+0x"); inStack && at != std::string::npos
                                                                     && body.find (' ', at + exeName.size()) != std::string::npos)
                    alreadyNamed = true;   // (31/12) o vigia já pôs o nome (registro de travada feito de fora)
                else if (inStack && at != std::string::npos)
                {
                    const auto offset = std::stoull (body.substr (at + exeName.size() + 3), nullptr, 16);
                    alignas (SYMBOL_INFOW) unsigned char buffer[sizeof (SYMBOL_INFOW) + 512 * sizeof (wchar_t)] = {};
                    auto* symbol = reinterpret_cast<SYMBOL_INFOW*> (buffer);
                    symbol->SizeOfStruct = sizeof (SYMBOL_INFOW);
                    symbol->MaxNameLen = 512;
                    DWORD64 displacement = 0;

                    if (fromAddr (session, base + offset, &displacement, symbol))
                    {
                        char name[1024] = {};
                        WideCharToMultiByte (CP_UTF8, 0, symbol->Name, -1, name, sizeof (name) - 1, nullptr, nullptr);
                        char tail[32];
                        std::snprintf (tail, sizeof (tail), "+0x%llx", (unsigned long long) displacement);
                        body += std::string (" ") + name + tail;
                        named = true;
                    }
                }

                out += body + (hasNewline ? "\n" : "");
            }
        }

        cleanup (session);

        if (named)
            if (std::ofstream o (textFile, std::ios::binary | std::ios::trunc); o)
                o << out;

        return named || alreadyNamed;
    }
    catch (...)
    {
        return false;
    }
}

void CrashReport::prune (const std::filesystem::path& folder, std::size_t keep)
{
    pruneOld (folder, keep);
}

void CrashReport::guardThisThreadStack() noexcept
{
    // 64 KB, ou 1/8 da pilha numa thread de pilha pequena (de plugin, por exemplo): a reserva sai do que ela pode usar
    ULONG_PTR low = 0, high = 0;
    GetCurrentThreadStackLimits (&low, &high);
    ULONG bytes = (ULONG) std::min<ULONG_PTR> (64 * 1024, (high - low) / 8);
    SetThreadStackGuarantee (&bytes);
}

namespace
{
    /** (24/12) Toda thread que nasce depois do install() ganha a reserva de pilha. Sem ela, um estouro de pilha
        fora da thread principal deixava o filtro sem pilha: às vezes o processo morria com 0xC0000005 sem
        registro nenhum, às vezes travava com o .dmp em 0 KB (visto no CI e aqui, no "stack-thread"). */
    void NTAPI guardNewThread (PVOID, DWORD reason, PVOID) noexcept
    {
        if (reason == DLL_THREAD_ATTACH && g.installed)
            CrashReport::guardThisThreadStack();
    }
}

// a chamada de TLS do executável: o Windows chama a cada thread que nasce, antes do código dela
#pragma comment (linker, "/INCLUDE:_tls_used")
#pragma comment (linker, "/INCLUDE:whynotGuardNewThread")
#pragma const_seg (".CRT$XLW")
extern "C" extern const PIMAGE_TLS_CALLBACK whynotGuardNewThread;
extern "C" const PIMAGE_TLS_CALLBACK whynotGuardNewThread = guardNewThread;
#pragma const_seg ()

std::filesystem::path CrashReport::defaultFolder()
{
    wchar_t appData[widePathSize];
    const DWORD length = GetEnvironmentVariableW (L"APPDATA", appData, (DWORD) widePathSize);

    if (length == 0 || length >= widePathSize)
        return {};

    return std::filesystem::path (appData) / "WHYNOT LAB" / "quedas";
}

#else // sem o filtro: fora do Windows/MSVC nada é instalado

bool CrashReport::install (const Options&)                       { return false; }
bool CrashReport::isInstalled() noexcept                         { return false; }
int CrashReport::runWatcher (const std::string&, const std::string&, const std::filesystem::path&, const std::string&)   { return 0; }
void CrashReport::setLogFile (const std::filesystem::path&)      {}
void CrashReport::setAudioDevice (const std::string&)            {}
std::filesystem::path CrashReport::writeTestReport (const std::filesystem::path&)   { return {}; }
std::filesystem::path CrashReport::writeHangReport (unsigned long)                  { return {}; }
void CrashReport::endNow (unsigned code) noexcept                                    { std::_Exit ((int) code); }
bool CrashReport::addFunctionNames (const std::filesystem::path&)                    { return false; }
void CrashReport::prune (const std::filesystem::path&, std::size_t)                 {}
void CrashReport::guardThisThreadStack() noexcept                {}
std::filesystem::path CrashReport::defaultFolder()               { return {}; }

#endif

} // namespace whynot
