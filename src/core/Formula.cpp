#include "core/Formula.h"
#include "core/Math.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

namespace luma
{
namespace
{
enum Code : int
{
    Number, Load, Neg, Not, Add, Sub, Mul, Div, Mod, Pow, Lt, Gt, Le, Ge, Eq, Ne, And, Or, Select,
    Sin, Cos, Tan, Asin, Acos, Atan, Sinh, Cosh, Tanh, Asinh, Acosh, Atanh, Log2, Log10, Ln, Exp, Sqrt, Sign, Rint, Abs, Floor, Min, Max, Sum, Avg
};
struct Name { const char* text; int code; bool many; };
constexpr Name functions[] = {
    { "sin", Sin, false }, { "cos", Cos, false }, { "tan", Tan, false }, { "asin", Asin, false }, { "acos", Acos, false }, { "atan", Atan, false },
    { "sinh", Sinh, false }, { "cosh", Cosh, false }, { "tanh", Tanh, false }, { "asinh", Asinh, false }, { "acosh", Acosh, false }, { "atanh", Atanh, false },
    { "log2", Log2, false }, { "log10", Log10, false }, { "log", Log10, false }, { "ln", Ln, false }, { "exp", Exp, false }, { "sqrt", Sqrt, false },
    { "sign", Sign, false }, { "rint", Rint, false }, { "abs", Abs, false }, { "floor", Floor, false }, { "min", Min, true }, { "max", Max, true }, { "sum", Sum, true }, { "avg", Avg, true } };
constexpr const char* variables[] = { "x", "w", "y", "z", "q", "in", "sel", "rand" };
constexpr int deepest = 60, mostValues = 128;
double finite (double v) noexcept { return std::isfinite (v) ? std::clamp (v, -1e30, 1e30) : 0; }
}

struct Formula::Parser
{
    Formula& f;
    const std::string& s;
    size_t p = 0;
    int depth = 0, stack = 0;

    struct Wrong { std::string what; size_t at; };
    [[noreturn]] void fail (std::string what, size_t at) const { throw Wrong { std::move (what), at }; }
    [[noreturn]] void fail (std::string what) const { fail (std::move (what), p); }
    void blank() { while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\n' || s[p] == '\r')) ++p; }
    bool take (const char* t) { blank(); const size_t n = std::strlen (t); if (s.compare (p, n, t) != 0) return false; p += n; return true; }
    bool next (char c) { blank(); return p < s.size() && s[p] == c; }
    void put (int code, int eats, double value = 0)
    {
        f.ops.push_back ({ code, value, eats });
        stack += 1 - eats;
        if (stack > mostValues) fail ("Too many values at once");
    }
    static bool letter (char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
    static bool digit (char c) { return c >= '0' && c <= '9'; }

    struct Deeper { Parser& q; explicit Deeper (Parser& x) : q (x) { if (++q.depth > deepest) q.fail ("Too many levels of brackets"); } ~Deeper() { --q.depth; } };

    void choice()
    {
        const Deeper d (*this);
        either();
        if (! take ("?")) return;
        choice();
        if (! take (":")) fail ("':' expected");
        choice();
        put (Select, 3);
    }
    void either() { both(); while (take ("||")) { both(); put (Or, 2); } }
    void both() { compare(); while (take ("&&")) { compare(); put (And, 2); } }
    void compare()
    {
        sum();
        for (;;)
        {
            static constexpr std::pair<const char*, int> all[] = { { "<=", Le }, { ">=", Ge }, { "==", Eq }, { "!=", Ne }, { "<", Lt }, { ">", Gt } };
            const auto* found = std::find_if (std::begin (all), std::end (all), [this] (auto& o) { return take (o.first); });
            if (found == std::end (all)) return;
            sum(); put (found->second, 2);
        }
    }
    void sum() { product(); for (;;) { const int c = take ("+") ? int (Add) : take ("-") ? int (Sub) : -1; if (c < 0) return; product(); put (c, 2); } }
    void product() { sign(); for (;;) { const int c = take ("*") ? int (Mul) : take ("/") ? int (Div) : take ("%") ? int (Mod) : -1; if (c < 0) return; sign(); put (c, 2); } }
    void sign()
    {
        const Deeper d (*this);
        if (take ("-")) { sign(); put (Neg, 1); }
        else if (take ("+")) sign();
        else if (! (p + 1 < s.size() && s.compare (p, 2, "!=") == 0) && take ("!")) { sign(); put (Not, 1); }
        else { value(); if (take ("^")) { sign(); put (Pow, 2); } } // -x^2 is -(x^2), and 2^3^2 is 2^(3^2)
    }
    void value()
    {
        blank();
        if (p >= s.size()) fail ("Something is missing at the end");
        const size_t start = p;
        if (take ("(")) { choice(); if (! take (")")) fail ("')' expected"); return; }
        if (digit (s[p]) || s[p] == '.')
        {
            // By hand: the usual functions follow the language of the system.
            double v = 0, unit = 1; int digits = 0;
            while (p < s.size() && digit (s[p])) { v = v * 10 + (s[p++] - '0'); ++digits; }
            if (p < s.size() && s[p] == '.') { ++p; while (p < s.size() && digit (s[p])) { unit *= 0.1; v += unit * (s[p++] - '0'); ++digits; } }
            if (digits == 0) fail ("A number is expected", start);
            if (p + 1 < s.size() && (s[p] == 'e' || s[p] == 'E') && (digit (s[p + 1]) || ((s[p + 1] == '-' || s[p + 1] == '+') && p + 2 < s.size() && digit (s[p + 2]))))
            {
                const bool minus = s[++p] == '-'; if (! digit (s[p])) ++p;
                int e = 0; while (p < s.size() && digit (s[p])) e = std::min (400, e * 10 + (s[p++] - '0'));
                v *= same::pow (10.0, minus ? -e : e);
            }
            put (Number, 0, finite (v));
            return;
        }
        if (! letter (s[p])) fail (std::string ("Unexpected '") + s[p] + "'");
        while (p < s.size() && (letter (s[p]) || digit (s[p]))) ++p;
        std::string name = s.substr (start, p - start);
        for (char& c : name) if (c >= 'A' && c <= 'Z') c = char (c - 'A' + 'a');
        for (const auto& fn : functions)
            if (name == fn.text)
            {
                if (! take ("(")) fail ("'(' expected after " + name);
                int count = 0;
                do { choice(); ++count; } while (take (","));
                if (! take (")")) fail ("')' expected");
                if (! fn.many && count != 1) fail (name + " takes one value", start);
                put (fn.code, count);
                return;
            }
        if (name == "pi") { put (Number, 0, 3.14159265358979323846); return; }
        if (name == "e") { put (Number, 0, 2.71828182845904523536); return; }
        for (int v = 0; v < numVariables; ++v) if (name == variables[v]) { f.used |= 1u << v; put (Load, 0, v); return; }
        fail ("Unknown name: " + name, start);
    }
    void all()
    {
        // "z = ..." is accepted: the result goes to every image.
        blank();
        size_t k = p;
        if (k < s.size() && (s[k] == 'y' || s[k] == 'z'))
        {
            ++k; while (k < s.size() && s[k] == ' ') ++k;
            if (k < s.size() && s[k] == '=' && (k + 1 >= s.size() || s[k + 1] != '=')) { f.assigned = true; p = k + 1; }
        }
        choice();
        blank();
        if (p < s.size()) fail (std::string ("Unexpected '") + s[p] + "'");
    }
};

Formula::Formula (const std::string& text)
{
    if (int (text.size()) > longest) { error = "This formula is too long"; at = longest; return; }
    Parser parser { *this, text };
    try { parser.all(); }
    catch (const Parser::Wrong& w) { error = w.what; at = int (std::min (w.at, text.size())); ops.clear(); }
}

double Formula::eval (const Values& v) const noexcept
{
    double s[mostValues + 1] {};
    int n = 0;
    for (const auto& o : ops)
    {
        double* a = s + n - o.count;             // its values
        double r = 0;
        switch (o.code)
        {
            case Number: r = o.value; break;
            case Load: r = v[size_t (o.value)]; break;
            case Neg: r = -a[0]; break;
            case Not: r = a[0] == 0; break;
            case Add: r = a[0] + a[1]; break;
            case Sub: r = a[0] - a[1]; break;
            case Mul: r = a[0] * a[1]; break;
            case Div: r = a[0] / a[1]; break;
            case Mod: r = std::fmod (a[0], a[1]); break;
            case Pow: r = same::pow (a[0], a[1]); break;
            case Lt: r = a[0] < a[1]; break;
            case Gt: r = a[0] > a[1]; break;
            case Le: r = a[0] <= a[1]; break;
            case Ge: r = a[0] >= a[1]; break;
            case Eq: r = std::fabs (a[0] - a[1]) < 1e-9; break;
            case Ne: r = std::fabs (a[0] - a[1]) >= 1e-9; break;
            case And: r = a[0] != 0 && a[1] != 0; break;
            case Or: r = a[0] != 0 || a[1] != 0; break;
            case Select: r = a[0] != 0 ? a[1] : a[2]; break;
            case Sin: r = std::sin (a[0]); break;
            case Cos: r = std::cos (a[0]); break;
            case Tan: r = std::tan (a[0]); break;
            case Asin: r = std::asin (a[0]); break;
            case Acos: r = std::acos (a[0]); break;
            case Atan: r = std::atan (a[0]); break;
            case Sinh: r = std::sinh (a[0]); break;
            case Cosh: r = std::cosh (a[0]); break;
            case Tanh: r = std::tanh (a[0]); break;
            case Asinh: r = std::asinh (a[0]); break;
            case Acosh: r = std::acosh (a[0]); break;
            case Atanh: r = std::atanh (a[0]); break;
            case Log2: r = same::log2 (a[0]); break;
            case Log10: r = same::log10 (a[0]); break;
            case Ln: r = same::log (a[0]); break;
            case Exp: r = same::exp (a[0]); break;
            case Sqrt: r = std::sqrt (a[0]); break;
            case Sign: r = a[0] > 0 ? 1 : a[0] < 0 ? -1 : 0; break;
            case Rint: r = std::nearbyint (a[0]); break;
            case Abs: r = std::fabs (a[0]); break;
            case Floor: r = std::floor (a[0]); break;
            case Min: r = *std::min_element (a, a + o.count); break;
            case Max: r = *std::max_element (a, a + o.count); break;
            case Sum: case Avg: for (int i = 0; i < o.count; ++i) r += a[i]; if (o.code == Avg) r /= o.count; break;
            default: break;
        }
        *a = finite (r);
        n += 1 - o.count;
    }
    return n > 0 ? s[0] : 0;
}
}
