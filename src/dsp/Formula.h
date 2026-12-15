#pragma once

// Controlador de fórmula (20/12; docs/fl-x-whynot-2026-12.md, seção 3, Formula Controller): uma conta curta escrita
// pelo usuário vira um programa pós-fixo de tamanho fixo. compile() roda na thread de mensagem (pode alocar a mensagem
// de erro); eval() roda na thread de áudio, sem alocar nem travar. Sem JUCE, como o resto de src/dsp.
//
// Variáveis: t (tempos desde o começo da música), in (o nível do som da trilha, 0 a 1), a, b, c (os knobs, 0 a 1), pi.
// Operadores: + - * / ^ e parênteses. Funções: sin cos abs floor frac sqrt (1 argumento), min max (2 argumentos).

#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>

namespace whynot::dsp::formula
{

constexpr int maxLength = 200, maxCode = 64, maxStack = 32;

enum class Op : std::uint8_t { num, t, in, a, b, c, add, sub, mul, div, pow, neg, sin, cos, abs, floor, frac, sqrt, min, max };

struct Program
{
    std::array<Op, maxCode> ops {};
    std::array<float, maxCode> nums {};
    int size = 0;
};

struct Vars
{
    double t = 0.0;
    float in = 0.0f, a = 0.0f, b = 0.0f, c = 0.0f;
};

namespace detail
{
    struct Parser
    {
        const std::string& s;
        size_t at = 0;
        Program& out;
        std::string error;
        int depth = 0, maxDepth = 0;

        void skip()   { while (at < s.size() && std::isspace ((unsigned char) s[at])) ++at; }
        bool fail (const std::string& why)   { if (error.empty()) error = why + " (posição " + std::to_string (at + 1) + ")"; return false; }

        bool emit (Op op, float value = 0.0f)
        {
            if (out.size >= maxCode)
                return fail ("Fórmula longa demais");

            // pilha: número e variável empilham; binários tiram 2 e põem 1; unários não mudam
            const bool push = op <= Op::c, binary = op == Op::add || op == Op::sub || op == Op::mul || op == Op::div || op == Op::pow
                                                    || op == Op::min || op == Op::max;
            depth += push ? 1 : binary ? -1 : 0;
            maxDepth = depth > maxDepth ? depth : maxDepth;

            if (maxDepth > maxStack)
                return fail ("Fórmula funda demais");

            out.ops[(size_t) out.size] = op;
            out.nums[(size_t) out.size++] = value;
            return true;
        }

        bool expr()
        {
            if (! term())
                return false;

            for (;;)
            {
                skip();

                if (at >= s.size() || (s[at] != '+' && s[at] != '-'))
                    return true;

                const char sign = s[at++];

                if (! term() || ! emit (sign == '+' ? Op::add : Op::sub))
                    return false;
            }
        }

        bool term()
        {
            if (! unary())
                return false;

            for (;;)
            {
                skip();

                if (at >= s.size() || (s[at] != '*' && s[at] != '/'))
                    return true;

                const char sign = s[at++];

                if (! unary() || ! emit (sign == '*' ? Op::mul : Op::div))
                    return false;
            }
        }

        bool unary()
        {
            skip();

            if (at < s.size() && s[at] == '-')
            {
                ++at;
                return unary() && emit (Op::neg);
            }

            if (at < s.size() && s[at] == '+')
                ++at;

            if (! primary())
                return false;

            skip();

            if (at < s.size() && s[at] == '^')   // à direita: 2^3^2 = 2^9
            {
                ++at;
                return unary() && emit (Op::pow);
            }

            return true;
        }

        bool primary()
        {
            skip();

            if (at >= s.size())
                return fail ("Faltou um valor no fim");

            if (s[at] == '(')
            {
                ++at;

                if (! expr())
                    return false;

                skip();

                if (at >= s.size() || s[at] != ')')
                    return fail ("Faltou fechar o parêntese");

                ++at;
                return true;
            }

            if (std::isdigit ((unsigned char) s[at]) || s[at] == '.')
            {
                size_t used = 0;
                float value = 0.0f;

                try { value = std::stof (s.substr (at), &used); }
                catch (...) { return fail ("Número inválido"); }

                at += used;
                return std::isfinite (value) ? emit (Op::num, value) : fail ("Número inválido");
            }

            if (! std::isalpha ((unsigned char) s[at]))
                return fail (std::string ("Não esperava \"") + s[at] + "\"");

            const size_t start = at;

            while (at < s.size() && std::isalnum ((unsigned char) s[at]))
                ++at;

            const auto name = s.substr (start, at - start);

            if (name == "t")   return emit (Op::t);
            if (name == "in")  return emit (Op::in);
            if (name == "a")   return emit (Op::a);
            if (name == "b")   return emit (Op::b);
            if (name == "c")   return emit (Op::c);
            if (name == "pi")  return emit (Op::num, 3.14159265f);

            struct Fn { const char* name; Op op; int args; };
            static const Fn fns[] = { { "sin", Op::sin, 1 }, { "cos", Op::cos, 1 }, { "abs", Op::abs, 1 }, { "floor", Op::floor, 1 },
                                      { "frac", Op::frac, 1 }, { "sqrt", Op::sqrt, 1 }, { "min", Op::min, 2 }, { "max", Op::max, 2 } };

            for (auto& fn : fns)
            {
                if (name != fn.name)
                    continue;

                skip();

                if (at >= s.size() || s[at] != '(')
                    return fail (name + " precisa de parênteses");

                ++at;

                for (int i = 0; i < fn.args; ++i)
                {
                    if (! expr())
                        return false;

                    skip();
                    const char want = i + 1 < fn.args ? ',' : ')';

                    if (at >= s.size() || s[at] != want)
                        return fail (want == ',' ? name + " precisa de 2 valores, separados por vírgula" : std::string ("Faltou fechar o parêntese"));

                    ++at;
                }

                return emit (fn.op);
            }

            return fail ("Nome desconhecido: " + name + " (use t, in, a, b, c, pi, sin, cos, abs, floor, frac, sqrt, min, max)");
        }
    };
}

/** Compila `text` em `out`. Devolve "" se deu certo, ou a mensagem de erro (em português, com a posição). */
inline std::string compile (const std::string& text, Program& out)
{
    out = Program {};

    if (text.size() > (size_t) maxLength)
        return "Fórmula longa demais (até " + std::to_string (maxLength) + " letras)";

    detail::Parser p { text, 0, out };

    if (! p.expr())
        return p.error;

    p.skip();

    if (p.at < text.size())
        return std::string ("Não esperava \"") + text[p.at] + "\" (posição " + std::to_string (p.at + 1) + ")";

    return {};
}

/** Thread de áudio: o valor da fórmula, preso entre 0 e 1 (conta que não dá número vira 0). */
inline float eval (const Program& p, const Vars& v) noexcept
{
    std::array<double, maxStack + 1> st {};
    int n = 0;

    for (int i = 0; i < p.size; ++i)
    {
        const auto op = p.ops[(size_t) i];

        switch (op)
        {
            case Op::num:   st[(size_t) n++] = p.nums[(size_t) i]; break;
            case Op::t:     st[(size_t) n++] = v.t; break;
            case Op::in:    st[(size_t) n++] = v.in; break;
            case Op::a:     st[(size_t) n++] = v.a; break;
            case Op::b:     st[(size_t) n++] = v.b; break;
            case Op::c:     st[(size_t) n++] = v.c; break;
            case Op::neg:   st[(size_t) n - 1] = -st[(size_t) n - 1]; break;
            case Op::sin:   st[(size_t) n - 1] = std::sin (st[(size_t) n - 1]); break;
            case Op::cos:   st[(size_t) n - 1] = std::cos (st[(size_t) n - 1]); break;
            case Op::abs:   st[(size_t) n - 1] = std::abs (st[(size_t) n - 1]); break;
            case Op::floor: st[(size_t) n - 1] = std::floor (st[(size_t) n - 1]); break;
            case Op::frac:  st[(size_t) n - 1] -= std::floor (st[(size_t) n - 1]); break;
            case Op::sqrt:  st[(size_t) n - 1] = std::sqrt (st[(size_t) n - 1]); break;
            default:
            {
                const double y = st[(size_t) --n], x = st[(size_t) n - 1];
                double r = 0.0;

                switch (op)
                {
                    case Op::add: r = x + y; break;
                    case Op::sub: r = x - y; break;
                    case Op::mul: r = x * y; break;
                    case Op::div: r = x / y; break;
                    case Op::pow: r = std::pow (x, y); break;
                    case Op::min: r = x < y ? x : y; break;
                    case Op::max: r = x > y ? x : y; break;
                    default: break;
                }

                st[(size_t) n - 1] = r;
            }
        }
    }

    const double out = n == 1 ? st[0] : 0.0;
    return std::isfinite (out) ? (float) (out < 0.0 ? 0.0 : out > 1.0 ? 1.0 : out) : 0.0f;
}

} // namespace whynot::dsp::formula
