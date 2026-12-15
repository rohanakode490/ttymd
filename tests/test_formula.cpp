#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

#include "formula.hpp"

int main() {
    std::string error;
    const Bitmap x = render_formula("x", 20, 0xff8000, error);
    assert(error.empty() && x.width > 0 && x.height > 0);
    assert(x.rgba.size() == static_cast<std::size_t>(x.width) * x.height * 4);

    bool ink = false, clear = false;
    for (std::size_t i = 0; i < x.rgba.size(); i += 4) {
        if (x.rgba[i + 3] == 0) clear = true;
        // solid ink keeps the requested colour (not premultiplied, not swapped)
        if (x.rgba[i + 3] == 255) ink = x.rgba[i] == 255 && x.rgba[i + 1] == 128 && !x.rgba[i + 2];
    }
    assert(ink && clear);

    const Bitmap fraction = render_formula("x=\\frac{a}{b}", 20, 0xffffff, error);
    assert(error.empty() && fraction.height > x.height * 2 && fraction.width > x.width);

    // the formulas of the sample document
    for (const char* tex : {"x = \\frac{-b \\pm \\sqrt{b^2 - 4ac}}{2a}",
                            "\\sum_{i=1}^{n} i \\qquad \\int_0^\\infty e^{-x^2}\\,dx",
                            "\\begin{pmatrix} a & b \\\\ c & d \\end{pmatrix}"}) {
        assert(render_formula(tex, 20, 0xffffff, error).width > 0 && error.empty());
    }

    // broken input must report, never crash
    for (const char* tex : {"\\frac{", "\\nosuchcommand{x}", "}}}", ""}) {
        error.clear();
        const Bitmap bad = render_formula(tex, 20, 0xffffff, error);
        assert(bad.width > 0 || !error.empty());
    }
    // documents are untrusted: none of these may hang or crash
    std::vector<std::string> hostile{
        "\\newcommand{\\a}{\\a\\a}\\a", "\\renewcommand{\\frac}[2]{\\frac}",
        "\\newenvironment{e}{\\begin{e}}{}\\begin{e}\\end{e}",
        "\\newcolumntype{x}{xx}\\begin{array}{x} a \\end{array}",
        "\\DeclareMathOperator{\\a}{\\a}\\a",
        std::string(100000, '{'), std::string(100000, 'x')};
    std::string deep = "x";
    for (int i = 0; i < 5000; ++i) deep = "\\sqrt{" + deep + "}";
    hostile.push_back(deep);
    // short enough to be typeset, nested enough to overflow a stack: must simply return
    std::string nested = "x";
    for (int i = 0; i < 600; ++i) nested = "\\sqrt{" + nested + "}";
    render_formula(nested, 20, 0xffffff, error);
    for (const std::string& tex : hostile) {
        error.clear();
        assert(render_formula(tex, 20, 0xffffff, error).width == 0 && !error.empty());
    }
    // unfinished or odd input: any result, as long as we get one
    for (const char* tex : {"\\", "^", "_", "\\frac", "\\sqrt[", "\\begin{matrix}", "\\end{x}",
                            "a & b \\\\", "\\left(", "\\color{nope}{x}", "\\rule{1e9em}{1e9em}",
                            "\\hspace{1e9cm}x", "\\includegraphics{/etc/passwd}"}) {
        const Bitmap b = render_formula(tex, 20, 0xffffff, error);
        assert(b.width <= 4000 && b.height <= 4000);
    }
    std::puts("PASS");
}
