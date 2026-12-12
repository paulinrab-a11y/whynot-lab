// Ponteiro velho no autoteste (leva 17, 12/12): o autoteste do declip guardava um `const PlaylistItem*` e depois
// rodava playlist.addItem, que pode realocar a lista: às vezes falhava, uma vez derrubou o app. Este teste lê os
// src/app/selftest/*.cpp e acusa o padrão: um ponteiro para dentro do projeto (findX, currentPatternPtr, notesFor,
// &....at) guardado numa variável, depois um app.run de comando que pode mover a lista (desfazer/refazer, projeto
// novo ou aberto, ou um que acrescenta: add, split, duplicate, paste, import...), e a variável usada de novo.
// Quando o uso é seguro de propósito (o comando mexe dentro do item, não na lista), a linha leva `ponteiro-ok`.
// Sem JUCE: só texto.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

static int failures = 0;
#define CHECK(cond, msg) do { if (! (cond)) { ++failures; std::printf ("  FALHOU: %s\n", msg); } else std::printf ("  ok: %s\n", msg); } while (0)

namespace lint
{
    // a linha sem os textos entre aspas e sem o comentário (um // dentro de aspas não conta)
    std::string code (const std::string& s)
    {
        std::string out;
        bool str = false;

        for (size_t i = 0; i < s.size(); ++i)
        {
            const char c = s[i];

            if (str)
            {
                if (c == '\\') ++i;
                else if (c == '"') { str = false; out += '"'; }
                continue;
            }

            if (c == '"') { str = true; out += '"'; continue; }
            if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') break;
            out += c;
        }

        return out;
    }

    bool word (char c)   { return std::isalnum ((unsigned char) c) || c == '_'; }

    // a variável como nome solto: não `x.v` nem `x->v` (é um campo com o mesmo nome)
    bool uses (const std::string& s, const std::string& v, bool* assigned = nullptr)
    {
        for (size_t at = s.find (v); at != std::string::npos; at = s.find (v, at + 1))
        {
            const size_t end = at + v.size();

            if ((at > 0 && (word (s[at - 1]) || s[at - 1] == '.')) || (at > 1 && s[at - 2] == '-' && s[at - 1] == '>')
                || (end < s.size() && word (s[end])))
                continue;

            if (assigned != nullptr)
            {
                size_t k = end;
                while (k < s.size() && s[k] == ' ') ++k;
                *assigned = k < s.size() && s[k] == '=' && (k + 1 >= s.size() || s[k + 1] != '=');
            }

            return true;
        }

        return false;
    }

    struct Hit { int line, use; std::string var, command; };

    std::vector<Hit> scan (const std::vector<std::string>& lines)
    {
        static const std::regex decl (R"(\b(?:const\s+)?(?:auto|[A-Za-z_][\w:<>]*)\s*\*\s*(\w+)\s*=\s*(.*))");
        static const std::regex source (R"(\b(?:find\w*|currentPatternPtr|notesFor)\s*\(|&\s*\w.*\.at\s*\()");
        static const std::regex run (R"(\b(?:app|ctx\.app)\s*\.\s*run\s*\(\s*\"([\w.]+)\")");
        static const std::regex moves (R"(^(edit\.(undo|redo)|project\.(new|open|load\w*|revert\w*|fromTemplate\w*)|\w+\.(add\w*|split\w*|duplicate\w*|clone\w*|paste\w*|import\w*|consolidate\w*|chop\w*|insert\w*|new\w*|create\w*|slice\w*|cut\w*|separate\w*|make\w*))$)");
        std::vector<Hit> hits;

        for (size_t i = 0; i < lines.size(); ++i)
        {
            if (lines[i].find ("ponteiro-ok") != std::string::npos)
                continue;

            const auto c = code (lines[i]);
            std::smatch m;

            if (! std::regex_search (c, m, decl) || ! std::regex_search (m[2].str(), source))
                continue;

            const std::string v = m[1].str(), rest = m[2].str();
            int depth = 0;

            for (char ch : rest)   // uma lambda numa linha só fecha o escopo dela mesma
                depth += ch == '{' ? 1 : ch == '}' ? -1 : 0;

            if (depth < 0)
                continue;

            int movedAt = -1;
            std::string command;

            for (size_t j = i + 1; j < lines.size(); ++j)
            {
                const auto s = code (lines[j]);

                for (char ch : s)
                    depth += ch == '{' ? 1 : ch == '}' ? -1 : 0;

                if (depth < 0)
                    break;

                bool assigned = false;
                const bool used = uses (s, v, &assigned);

                if (used && assigned)
                    break;   // ponteiro novo, pego depois do comando

                std::smatch r;

                if (movedAt < 0 && ! used && std::regex_search (lines[j], r, run) && std::regex_match (r[1].str(), moves))
                {
                    movedAt = (int) j;
                    command = r[1].str();
                    continue;
                }

                if (movedAt >= 0 && used && lines[j].find ("ponteiro-ok") == std::string::npos)
                {
                    hits.push_back ({ (int) i + 1, (int) j + 1, v, command });
                    break;
                }
            }
        }

        return hits;
    }

    std::vector<std::string> split (const std::string& text)
    {
        std::vector<std::string> out;
        std::istringstream in (text);

        for (std::string l; std::getline (in, l);)
            out.push_back (l);

        return out;
    }
}

static void testRule()
{
    std::printf ("A regra acha o caso do declip e deixa passar os seguros\n");

    // o autoteste do declip como era (12/12)
    const auto bad = lint::scan (lint::split (R"(
    app.run ("edit.undo");
    const auto* back = model.get().findItem (item);
    const auto cleanItem = app.run ("playlist.addItem", args ({ { "kind", "audio" } })).value["item"].toString();
    rep.check (back != nullptr && back->file.isEmpty(), "Ctrl+Z volta");
)"));
    CHECK (bad.size() == 1 && bad[0].var == "back" && bad[0].command == "playlist.addItem", "acusa o ponteiro do bloco lido depois do playlist.addItem");

    const auto fine = lint::scan (lint::split (R"(
    const auto* back = model.get().findItem (item);
    const bool backToOriginal = back != nullptr && back->file.isEmpty();
    app.run ("playlist.addItem", args ({}));
    rep.check (backToOriginal, "lido antes");
    const auto* steps = &model.get().currentPatternPtr()->steps.at (ch);
    app.run ("pianoroll.importMidi", args ({}));
    const auto stepsBefore = model.get().currentPatternPtr()->steps.at (ch);
    steps = &model.get().currentPatternPtr()->steps.at (ch);
    rep.check (steps->empty(), "pego de novo depois do comando");
    auto bass = [&] { auto* n = model.get().currentPatternPtr()->notesFor (b); return n == nullptr; };
    app.run ("edit.undo");
    auto first = [] (int n) { return n; };
    const auto* mt = model.get().findMixer (track);
    app.run ("mixer.addInsert", args ({}));
    rep.check (mt->inserts.size() == 10, "dentro da trilha");   // ponteiro-ok
    const auto* c = model.get().findChannel (ch);
    app.run ("channel.setVolume", args ({}));
    rep.check (c != nullptr, "comando que não acrescenta");
)"));
    CHECK (fine.empty(), "não acusa: lido antes, pego de novo, campo com o mesmo nome, lambda, ponteiro-ok, comando que não acrescenta");
}

static void testSelfTests()
{
    std::printf ("Nenhum autoteste usa um ponteiro velho\n");

    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path folder;

    // o ctest roda de build/tests, e o __FILE__ do Ninja é relativo: o caminho certo vem do CMake
    for (const auto& candidate : { fs::path (WHYNOT_SELFTEST_DIR), fs::path (__FILE__).parent_path() / ".." / ".." / "src" / "app" / "selftest",
                                   fs::path ("src") / "app" / "selftest", fs::path ("..") / "src" / "app" / "selftest" })
        if (fs::is_directory (candidate, ec))
        {
            folder = candidate;
            break;
        }

    CHECK (! folder.empty(), "achou src/app/selftest");

    if (folder.empty())
        return;

    int files = 0, hits = 0;

    for (const auto& entry : fs::directory_iterator (folder, ec))
    {
        if (entry.path().extension() != ".cpp")
            continue;

        std::ifstream in (entry.path(), std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        ++files;

        for (const auto& h : lint::scan (lint::split (text.str())))
        {
            ++hits;
            std::printf ("  %s:%d: '%s' é usado na linha %d depois de %s, que pode mover a lista (pegue o valor antes, ou o "
                         "ponteiro de novo depois)\n", entry.path().filename().string().c_str(), h.line, h.var.c_str(), h.use, h.command.c_str());
        }
    }

    char msg[160];
    std::snprintf (msg, sizeof msg, "%d arquivos lidos, %d ponteiros velhos", files, hits);
    CHECK (files > 50 && hits == 0, msg);
}

int main()
{
    testRule();
    testSelfTests();
    std::printf (failures == 0 ? "\nTODOS OS TESTES PASSARAM\n" : "\n%d TESTE(S) FALHARAM\n", failures);
    return failures == 0 ? 0 : 1;
}
