#include "unicode_math.hpp"

#include <cctype>
#include <map>

#include <ftxui/screen/string.hpp>

namespace {

constexpr int kMaxDepth = 32;  // documents are untrusted: bound the recursion

const std::map<std::string, std::string>& symbols() {
    static const std::map<std::string, std::string> table{
        {"alpha", "α"}, {"beta", "β"}, {"gamma", "γ"}, {"delta", "δ"}, {"epsilon", "ε"},
        {"varepsilon", "ε"}, {"zeta", "ζ"}, {"eta", "η"}, {"theta", "θ"}, {"iota", "ι"},
        {"kappa", "κ"}, {"lambda", "λ"}, {"mu", "μ"}, {"nu", "ν"}, {"xi", "ξ"}, {"pi", "π"},
        {"rho", "ρ"}, {"sigma", "σ"}, {"tau", "τ"}, {"upsilon", "υ"}, {"phi", "φ"},
        {"varphi", "φ"}, {"chi", "χ"}, {"psi", "ψ"}, {"omega", "ω"}, {"Gamma", "Γ"},
        {"Delta", "Δ"}, {"Theta", "Θ"}, {"Lambda", "Λ"}, {"Xi", "Ξ"}, {"Pi", "Π"},
        {"Sigma", "Σ"}, {"Phi", "Φ"}, {"Psi", "Ψ"}, {"Omega", "Ω"},
        {"pm", "±"}, {"mp", "∓"}, {"times", "×"}, {"div", "÷"}, {"cdot", "·"}, {"ast", "∗"},
        {"circ", "∘"}, {"le", "≤"}, {"leq", "≤"}, {"ge", "≥"}, {"geq", "≥"}, {"ne", "≠"},
        {"neq", "≠"}, {"approx", "≈"}, {"equiv", "≡"}, {"sim", "∼"}, {"propto", "∝"},
        {"ll", "≪"}, {"gg", "≫"}, {"in", "∈"}, {"notin", "∉"}, {"subset", "⊂"},
        {"subseteq", "⊆"}, {"supset", "⊃"}, {"supseteq", "⊇"}, {"cup", "∪"}, {"cap", "∩"},
        {"emptyset", "∅"}, {"forall", "∀"}, {"exists", "∃"}, {"neg", "¬"}, {"land", "∧"},
        {"wedge", "∧"}, {"lor", "∨"}, {"vee", "∨"}, {"oplus", "⊕"}, {"otimes", "⊗"},
        {"to", "→"}, {"rightarrow", "→"}, {"leftarrow", "←"}, {"leftrightarrow", "↔"},
        {"Rightarrow", "⇒"}, {"Leftarrow", "⇐"}, {"Leftrightarrow", "⇔"}, {"iff", "⇔"},
        {"implies", "⇒"}, {"mapsto", "↦"}, {"sum", "∑"}, {"prod", "∏"}, {"int", "∫"},
        {"oint", "∮"}, {"partial", "∂"}, {"nabla", "∇"}, {"infty", "∞"}, {"prime", "′"},
        {"cdots", "⋯"}, {"ldots", "…"}, {"dots", "…"}, {"vdots", "⋮"}, {"ddots", "⋱"},
        {"langle", "⟨"}, {"rangle", "⟩"}, {"lfloor", "⌊"}, {"rfloor", "⌋"}, {"lceil", "⌈"},
        {"rceil", "⌉"}, {"mid", "|"}, {"perp", "⊥"}, {"parallel", "∥"}, {"angle", "∠"},
        {"hbar", "ℏ"}, {"ell", "ℓ"}, {"quad", "  "}, {"qquad", "  "},
        // named functions are written as words
        {"sin", "sin"}, {"cos", "cos"}, {"tan", "tan"}, {"log", "log"}, {"ln", "ln"},
        {"exp", "exp"}, {"lim", "lim"}, {"max", "max"}, {"min", "min"}, {"det", "det"},
        {"sup", "sup"}, {"inf", "inf"}, {"bigcup", "⋃"}, {"bigcap", "⋂"}};
    return table;
}

const std::map<std::string, std::string>& script_table(bool super) {
    static const std::map<std::string, std::string> up{
        {"0", "⁰"}, {"1", "¹"}, {"2", "²"}, {"3", "³"}, {"4", "⁴"}, {"5", "⁵"}, {"6", "⁶"},
        {"7", "⁷"}, {"8", "⁸"}, {"9", "⁹"}, {"+", "⁺"}, {"-", "⁻"}, {"=", "⁼"}, {"(", "⁽"},
        {")", "⁾"}, {"n", "ⁿ"}, {"i", "ⁱ"}, {"T", "ᵀ"}};
    static const std::map<std::string, std::string> down{
        {"0", "₀"}, {"1", "₁"}, {"2", "₂"}, {"3", "₃"}, {"4", "₄"}, {"5", "₅"}, {"6", "₆"},
        {"7", "₇"}, {"8", "₈"}, {"9", "₉"}, {"+", "₊"}, {"-", "₋"}, {"=", "₌"}, {"(", "₍"},
        {")", "₎"}, {"a", "ₐ"}, {"e", "ₑ"}, {"i", "ᵢ"}, {"j", "ⱼ"}, {"k", "ₖ"}, {"m", "ₘ"},
        {"n", "ₙ"}, {"o", "ₒ"}, {"x", "ₓ"}};
    return super ? up : down;
}

// Not every character has a small form: mark the script instead.
std::string script(const std::string& s, bool super) {
    if (const auto small = math_script(s, super)) return *small;
    const std::string mark = super ? "^" : "_";
    return ftxui::string_width(s) > 1 ? mark + "(" + s + ")" : mark + s;
}

// A side of a fraction or root needs brackets when it is more than one thing: "2a" is a
// product, so 1/2a would read wrongly.
std::string bracketed(const std::string& s) {
    const bool number = s.find_first_not_of("0123456789.") == std::string::npos;
    return number || ftxui::string_width(s) <= 1 ? s : "(" + s + ")";
}

struct Reader {
    const std::string& tex;
    std::size_t at = 0;

    // Everything up to the closing brace of this group, or the end.
    std::string group(int depth) {
        std::string out;
        while (at < tex.size() && tex[at] != '}') out += item(depth);
        if (at < tex.size()) ++at;
        return out;
    }

    // The argument of a command: a braced group or a single item.
    std::string argument(int depth) {
        while (at < tex.size() && tex[at] == ' ') ++at;
        if (at >= tex.size() || tex[at] == '}') return "";
        return item(depth);
    }

    std::string word() {
        std::size_t start = at;
        while (at < tex.size() && std::isalpha(static_cast<unsigned char>(tex[at]))) ++at;
        return tex.substr(start, at - start);
    }

    std::string item(int depth) {
        if (depth > kMaxDepth) {
            const std::string rest = tex.substr(at);
            at = tex.size();
            return rest;
        }
        const char c = tex[at++];
        if (c == '{') return group(depth + 1);
        if (c == '^' || c == '_') return script(argument(depth + 1), c == '^');
        if (c == '&') {  // a column break: the space before it is enough
            while (at < tex.size() && tex[at] == ' ') ++at;
            return "";
        }
        if (c == '~') return " ";
        if (c == '%') {  // comment
            while (at < tex.size() && tex[at] != '\n') ++at;
            return "";
        }
        if (c == '\n' || c == '\t') return " ";
        if (c == ' ') {  // runs of spaces are one
            while (at < tex.size() && (tex[at] == ' ' || tex[at] == '\n')) ++at;
            return " ";
        }
        if (c != '\\') return std::string(1, c);
        if (at >= tex.size()) return "";
        const std::string name = word();
        if (name.empty()) {  // \{ \$ \, \\ and friends
            const char next = tex[at++];
            if (next == '\\') return ";";
            if (next == ',' || next == ';' || next == ':' || next == ' ') return " ";
            if (next == '!') return "";
            return std::string(1, next);
        }
        if (name == "frac" || name == "dfrac" || name == "tfrac") {
            const std::string top = argument(depth + 1);
            return bracketed(top) + "/" + bracketed(argument(depth + 1));
        }
        if (name == "sqrt") return "√" + bracketed(argument(depth + 1));
        if (name == "left" || name == "right" || name == "limits" || name == "displaystyle") {
            return "";
        }
        if (name == "mathbb") {
            const std::string set = argument(depth + 1);
            static const std::map<std::string, std::string> sets{
                {"N", "ℕ"}, {"Z", "ℤ"}, {"Q", "ℚ"}, {"R", "ℝ"}, {"C", "ℂ"}};
            const auto found = sets.find(set);
            return found == sets.end() ? set : found->second;
        }
        if (name == "text" || name == "mathrm" || name == "mathbf" || name == "mathit" ||
            name == "mathcal" || name == "operatorname" || name == "boldsymbol") {
            return argument(depth + 1);
        }
        if (name == "begin" || name == "end") {
            const std::string kind = argument(depth + 1);
            const std::string bracket = kind == "pmatrix"   ? "()"
                                        : kind == "bmatrix" ? "[]"
                                        : kind == "cases"   ? "{ "
                                                            : "  ";
            const char mark = bracket[name == "begin" ? 0 : 1];
            return mark == ' ' ? "" : std::string(1, mark);
        }
        const auto found = symbols().find(name);
        if (found == symbols().end()) return "\\" + name + (at < tex.size() && tex[at] == '{' ? " " : "");
        // the space that ends a command name belongs to it, except before a following word
        return found->second;
    }
};

}  // namespace

std::optional<std::string> math_symbol(const std::string& command) {
    const auto at = symbols().find(command);
    if (at == symbols().end()) return std::nullopt;
    return at->second;
}

std::optional<std::string> math_script(const std::string& text, bool super) {
    const auto& table = script_table(super);
    std::string out;
    for (const std::string& glyph : ftxui::Utf8ToGlyphs(text)) {
        if (glyph.empty()) continue;
        const auto at = table.find(glyph);
        if (at == table.end()) return std::nullopt;
        out += at->second;
    }
    return out;
}

std::string unicode_math(const std::string& tex) {
    Reader reader{tex};
    std::string out;
    while (reader.at < tex.size()) {
        if (tex[reader.at] == '}') {
            ++reader.at;  // stray brace
            continue;
        }
        out += reader.item(0);
    }
    // tidy: one space at most (two for \quad), none at the ends or inside brackets of a matrix
    std::string tidy;
    // looked up once: searching again at every character is quadratic
    const bool matrix = tex.find("matrix") != std::string::npos;
    bool semicolon = false;
    for (const char c : out) {
        const std::size_t n = tidy.size();
        if (c == ' ' && n >= 2 && tidy[n - 1] == ' ' && tidy[n - 2] == ' ') continue;
        if (c == ';' && n && tidy[n - 1] == ' ') tidy.pop_back();
        if (c == ')' && n && tidy[n - 1] == ' ' && semicolon) tidy.pop_back();
        if (c == ' ' && n && tidy[n - 1] == '(' && matrix) continue;
        semicolon = semicolon || c == ';';
        tidy += c;
    }
    const auto first = tidy.find_first_not_of(' ');
    if (first == std::string::npos) return "";
    return tidy.substr(first, tidy.find_last_not_of(' ') - first + 1);
}
