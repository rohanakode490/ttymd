#undef NDEBUG
#include <cassert>
#include <iostream>
#include <string>
#include <vector>

#include <ftxui/screen/string.hpp>

#include "math_layout.hpp"

static std::string trim_right(std::string s) {
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}

// Compares the drawing row by row (ignoring trailing spaces) and checks that every row has
// the same display width, so bars and brackets line up.
static void expect(const std::string& tex, const std::vector<std::string>& want, int width = 80) {
    const std::vector<std::string> got = layout_math(tex, width);
    bool same = got.size() == want.size();
    for (std::size_t i = 0; same && i < got.size(); ++i) same = trim_right(got[i]) == want[i];
    for (std::size_t i = 1; i < got.size(); ++i) {
        assert(ftxui::string_width(got[i]) == ftxui::string_width(got[0]));
    }
    if (!same) {
        std::cerr << "input: " << tex << "\nwant:\n";
        for (const auto& row : want) std::cerr << "  |" << row << "\n";
        std::cerr << "got:\n";
        for (const auto& row : got) std::cerr << "  |" << trim_right(row) << "\n";
        assert(false);
    }
}

static void expect_empty(const std::string& tex, int width = 80) {
    if (!layout_math(tex, width).empty()) {
        std::cerr << "expected no drawing for: " << tex << "\n";
        assert(false);
    }
}

// Hostile input must come back in bounded time, either empty or as a drawing whose rows line up.
static void survives(const std::string& tex) {
    const std::vector<std::string> got = layout_math(tex, 100000);
    for (std::size_t i = 1; i < got.size(); ++i) {
        assert(ftxui::string_width(got[i]) == ftxui::string_width(got[0]));
    }
}

int main() {
    // atoms and TeX-style spacing
    expect("x = 1", {"x = 1"});
    expect("a+b", {"a + b"});
    expect("-b", {"-b"});
    expect("a = -b", {"a = -b"});
    expect("\\alpha \\le \\beta", {"α ≤ β"});
    expect("a,b", {"a, b"});
    expect("a    b", {"ab"});
    expect("x \\to y", {"x → y"});
    expect("\\text{if } x", {"if x"});
    expect("\\mathbb{R}", {"ℝ"});
    expect("\\nosuch{x}", {"\\nosuch x"});
    expect("a\\,b", {"a b"});
    expect("a\\quad b", {"a  b"});
    expect("a\\qquad b", {"a    b"});
    expect("a\\!b", {"ab"});
    expect("a~b", {"a b"});
    expect("\\sin x", {"sin x"});
    expect("\\sin(x)", {"sin(x)"});
    expect("\\text{日本} = a", {"日本 = a"});  // wide characters: the equal-width check applies
    expect("a % note\n b", {"ab"});

    // the available width
    assert(layout_math("x = 1", 3).empty());
    assert(layout_math("x = 1", 5).size() == 1);

    // nothing to draw, or not drawable here
    expect_empty("");
    expect_empty("   ");
    expect_empty("a \\\\ b");
    expect_empty("a & b");
    expect_empty("\\frac{");  // unterminated group

    // hostile input
    survives(std::string(100000, '{'));
    survives(std::string(5000, '{'));
    survives("}}}");
    survives("\\");
    survives("^");
    survives("_");
    survives("{}^{}_{}");
    expect_empty(std::string(4001, 'x'), 100000);
    assert(layout_math(std::string(4000, 'x'), 100000).size() == 1);
    std::string nested;
    for (int i = 0; i < 30; ++i) nested += "{";
    nested += "x";
    for (int i = 0; i < 30; ++i) nested += "}";
    expect_empty(nested);  // deeper than the nesting limit

    // fractions
    expect("\\frac{a}{b}", {" a", "───", " b"});
    expect("x = \\frac{a+b}{2}", {"     a + b", "x = ───────", "       2"});
    expect("\\frac{1}{1+\\frac{1}{x}}", {"    1", "─────────", "      1", " 1 + ───", "      x"});
    expect("\\frac{日本}{a}", {" 日本", "──────", "  a"});  // wide characters

    // roots
    expect("\\sqrt{x}", {" ▁", "√x"});
    expect("\\sqrt{x+1}", {" ▁▁▁▁▁", "√x + 1"});
    expect("\\sqrt[3]{x}", {"³▁", "√x"});
    expect("\\sqrt[n]{x}", {"ⁿ▁", "√x"});
    expect("\\sqrt{\\frac{a}{b}}", {" ▁▁▁", "│ a", "│───", "√ b"});
    expect_empty("\\sqrt[k]{x}");  // the index has no small form

    // bars and accents
    expect("\\overline{ab}", {"▁▁", "ab"});
    expect("\\underline{ab}", {"ab", "▔▔"});
    expect("\\hat{x}", {"x\u0302"});
    expect("\\bar{x}", {"x\u0304"});
    expect("\\vec{v}", {"v\u20D7"});
    expect("\\dot{x}", {"x\u0307"});
    expect("\\tilde{x}", {"x\u0303"});
    expect("\\hat{xy}", {"^", "xy"});
    expect("\\vec{AB}", {"→", "AB"});
    expect("\\dot{xy}", {"·", "xy"});
    expect("\\tilde{xy}", {"~", "xy"});
    expect("\\bar{xy}", {"▁▁", "xy"});

    // hostile: deep nesting, unterminated arguments
    std::string frac, close;
    for (int i = 0; i < 2000; ++i) { frac += "\\frac{"; close += "}"; }
    survives(frac + "x" + close);
    std::string root;
    for (int i = 0; i < 30; ++i) root += "\\sqrt{";
    root += "x";
    for (int i = 0; i < 30; ++i) root += "}";
    expect_empty(root);
    expect_empty("\\frac{a}");
    expect_empty("\\sqrt");
    survives("\\sqrt[");
    survives("\\hat");

    // scripts: inline when every character has a small form, else on rows beside the base
    expect("x^2", {"x²"});
    expect("x_i", {"xᵢ"});
    expect("x_{max}", {"xₘₐₓ"});
    expect("x_i^2", {"xᵢ²"});
    expect("e^{x+1}", {" x+1", "e"});
    expect("a_{xy}", {"a", " xy"});
    expect("x_a^q", {" q", "x", " a"});
    expect("e^{-x^2}", {" -x²", "e"});
    expect("e^{b^{c}}", {" b^c", "e"});
    expect("x^{y^{z^{w}}}", {" y^(z^w)", "x"});  // scripts inside scripts never add rows

    // big operators: limits above and below, centred
    expect("\\sum_{i=1}^{n} i", {" n", " ∑  i", "i=1"});
    expect("\\sum_i x", {"∑ x", "i"});
    expect("\\prod_{k=1}^{n} k", {" n", " ∏  k", "k=1"});
    expect("\\lim_{x\\to 0} f(x)", {"lim f(x)", "x→0"});
    expect("\\max_{i} a_i", {"max aᵢ", " i"});
    expect("\\sum\\limits_{i}^{n} i", {"n", "∑ i", "i"});  // \limits changes nothing: sums already take limits

    // integrals keep their scripts at the side
    expect("\\int_0^1 f(x)\\,dx", {"∫₀¹ f(x) dx"});
    expect("\\int_a^b f", {" b", "∫  f", " a"});
    expect("\\sin^2 x", {"sin² x"});

    // hostile: a script with nothing to attach to, double scripts, towers
    expect_empty("x^a^b");
    expect_empty("x_a_b");
    expect_empty("x^^2");
    survives("x^");
    survives("x^{");
    survives("^2");
    std::string tower;
    for (int i = 0; i < 30; ++i) tower += "x^{";
    tower += "x";
    for (int i = 0; i < 30; ++i) tower += "}";
    expect_empty(tower);

    // delimiters: plain at one row, stacked pieces when taller
    expect("\\left( x \\right)", {"(x)"});
    expect("\\left( \\frac{a}{b} \\right)", {"⎛ a ⎞", "⎜───⎟", "⎝ b ⎠"});
    expect("\\left[ \\frac{a}{b} \\right]", {"⎡ a ⎤", "⎢───⎥", "⎣ b ⎦"});
    expect("\\left\\{ \\frac{a}{b} \\right\\}", {"⎧ a ⎫", "⎨───⎬", "⎩ b ⎭"});
    expect("\\left| \\frac{a}{b} \\right|", {"│ a │", "│───│", "│ b │"});
    expect("\\left( \\frac{a}{b} \\right.", {"⎛ a", "⎜───", "⎝ b"});
    expect("\\left\\langle x \\right\\rangle", {"⟨x⟩"});
    expect("\\left( x \\right)^2", {"(x)²"});

    // matrices
    expect("\\begin{pmatrix} a & b \\\\ c & d \\end{pmatrix}", {"⎛ a  b ⎞", "⎝ c  d ⎠"});
    expect("\\begin{bmatrix} a & b \\\\ c & d \\end{bmatrix}", {"⎡ a  b ⎤", "⎣ c  d ⎦"});
    expect("\\begin{vmatrix} a & b \\\\ c & d \\end{vmatrix}", {"│ a  b │", "│ c  d │"});
    expect("\\begin{pmatrix} a & b \\end{pmatrix}", {"( a  b )"});
    expect("\\begin{matrix} a & b \\\\ c \\end{matrix}", {"a  b", "c"});
    expect("\\begin{matrix} a & b \\\\ c & d \\\\ \\end{matrix}", {"a  b", "c  d"});  // trailing \\

    // cases and aligned blocks
    expect("f(x)=\\begin{cases} x & x \\ge 0 \\\\ -x & x < 0 \\end{cases}",
           {"f(x) = ⎧ x   x ≥ 0", "       ⎩ -x  x < 0"});
    expect("\\begin{aligned} x &= 1 \\\\ yy &= 22 \\end{aligned}", {" x = 1", "yy = 22"});

    // not drawable: no drawing, so the caller shows the one-line form
    expect_empty("\\left( x");
    expect_empty("\\right)");
    expect_empty("\\begin{pmatrix} a");
    expect_empty("\\end{pmatrix}");
    expect_empty("\\begin{nosuch} a \\end{nosuch}");
    expect_empty("\\begin{pmatrix} a \\end{bmatrix}");
    expect_empty("\\begin{matrix} \\end{matrix}");
    expect_empty("\\left\\langle \\frac{a}{b} \\right\\rangle");
    expect_empty("\\left\\{ \\begin{matrix} a \\\\ b \\\\ c \\\\ d \\end{matrix} \\right\\}");
    std::string tall = "\\begin{matrix}";
    for (int i = 0; i < 41; ++i) tall += i ? " \\\\ a" : "a";
    expect_empty(tall + "\\end{matrix}");  // 41 rows
    std::string wide = "\\begin{matrix}a";
    for (int i = 0; i < 1900; ++i) wide += "&a";
    wide += "\\end{matrix}";
    expect_empty(wide, 80);  // wider than the window
    survives(wide);

    // hostile: unclosed delimiters, thousands of cells and rows
    std::string lefts;
    for (int i = 0; i < 2000; ++i) lefts += "\\left(";
    expect_empty(lefts);
    std::string deep;
    for (int i = 0; i < 100; ++i) deep += "\\left(";
    expect_empty(deep + "x");
    survives("\\begin{matrix}" + std::string(1500, '&') + "\\end{matrix}");
    std::string rows;
    for (int i = 0; i < 1000; ++i) rows += "a\\\\";
    survives("\\begin{matrix}" + rows + "\\end{matrix}");
    survives("\\left");
    survives("\\left(");
    survives("\\begin");
    survives("\\begin{");

    // control characters never reach the screen: no drawing, whatever the terminal would do with them
    expect_empty("a\x1b[2Jb");
    expect_empty("\\text{\x1b]52;c;aGk=\x07}");
    expect_empty("a\x7f" "b");
    expect_empty("a\xc2\x9b" "31mb");  // C1 control: CSI in a UTF-8 terminal
    expect_empty("a\xc2\x85" "b");     // C1 control: next line
    expect("a\xc2\xa0" "b", {"a\xc2\xa0" "b"});  // a no-break space is not a control character

    std::puts("PASS");
}
