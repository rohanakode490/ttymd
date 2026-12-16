#undef NDEBUG
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>

#include <ftxui/screen/string.hpp>

#include "markdown.hpp"
#include "unicode_math.hpp"

static std::string plain(const std::string& md, int width = 40) {
    std::string out;
    for (const Line& line : layout_markdown(md, width)) {
        for (const Span& s : line) out += s.text;
        out += '\n';
    }
    return out;
}

static void expect(const std::string& md, const std::string& want, int width = 40) {
    const std::string got = plain(md, width);
    if (got != want) {
        std::cerr << "input:\n" << md << "\nwant:\n" << want << "\ngot:\n" << got << "\n";
        assert(false);
    }
}

static unsigned style_of(const std::string& md, const std::string& text) {
    for (const Line& line : layout_markdown(md, 80))
        for (const Span& s : line)
            if (s.text.find(text) != std::string::npos) return s.style;
    assert(false && "text not found");
    return 0;
}

// what each copy button in the document would put on the clipboard
static std::vector<std::string> buttons(const std::string& md, int width = 40) {
    std::vector<std::string> out;
    for (const Line& line : layout_markdown(md, width))
        for (const Span& s : line)
            if (!s.copy.empty()) out.push_back(s.copy);
    return out;
}

// "ok.png" can be shown as 4 x 2 cells (or `px` / 10 columns wide); anything else cannot
static Size fake_sizer(const std::string& src, int max_cols, int px) {
    if (!src.empty() && src[0] == kFormula) {  // typesets anything except "bad"
        if (src.find("bad") != std::string::npos) return {0, 0};
        return {std::min(max_cols, 6), 2};
    }
    if (!src.empty() && src[0] == kDiagram) {  // draws anything except "bad"
        if (src.find("bad") != std::string::npos) return {0, 0};
        return {std::min(max_cols, 8), 2};
    }
    if (src != "ok.png") return {0, 0};
    return {std::min(max_cols, px ? px / 10 : 4), 2};
}

static std::string with_images(const std::string& md, int width = 40) {
    std::string out;
    for (const Line& line : layout_markdown(md, width, fake_sizer)) {
        for (const Span& s : line) {
            out += s.image.empty()
                       ? s.text
                       : "<" + std::to_string(s.image_row) + "/" + std::to_string(s.image_rows) +
                             ":" + std::to_string(s.text.size()) + ">";
        }
        out += '\n';
    }
    return out;
}

static void expect_images(const std::string& md, const std::string& want, int width = 40) {
    const std::string got = with_images(md, width);
    if (got != want) {
        std::cerr << "input:\n" << md << "\nwant:\n" << want << "\ngot:\n" << got << "\n";
        assert(false);
    }
}

int main() {
    // a picture takes its own rows, one span per row
    expect_images("![x](ok.png)", "<0/2:4>\n<1/2:4>\n");
    expect_images("a ![x](ok.png) b", "a\n\n<0/2:4>\n<1/2:4>\n\nb\n");
    expect_images("## T\n\n![x](ok.png)\n![x](ok.png)",
                  "T\n\n<0/2:4>\n<1/2:4>\n\n<0/2:4>\n<1/2:4>\n");
    expect_images("- ![x](ok.png)", "• <0/2:4>\n  <1/2:4>\n");
    expect_images("> ![x](ok.png)", "│ <0/2:2>\n│ <1/2:2>\n", 4);  // room inside the quote
    expect_images("[![x](ok.png)](https://e.com)", "<0/2:4>\n<1/2:4>\n");
    expect_images("<img src=\"ok.png\" width=\"100\">", "<0/2:10>\n<1/2:10>\n");
    expect_images("<p align=\"center\">\n<img src='ok.png'>\ncaption\n</p>",
                  "<0/2:4>\n<1/2:4>\n\ncaption\n");

    // display math takes rows like a picture; inline math stays in the line
    expect_images("$$\nx^2\n$$", "<0/2:6>\n<1/2:6>\n");
    expect_images("```math\nx\n```", "<0/2:6>\n<1/2:6>\n");
    expect_images("a $x^2$ b", "a x² b\n");
    expect_images("so:\n$$x$$\nthen", "so:\n\n<0/2:6>\n<1/2:6>\n\nthen\n");
    expect_images("$$bad$$", "  bad\n");  // cannot be typeset
    expect_images("| a |\n|---|\n| $$x$$ |", "a\n─\nx\n");
    for (const Line& line : layout_markdown("$$x$$", 40, fake_sizer))
        for (const Span& s : line) assert(s.image == std::string(1, kFormula) + "x");
    // a document cannot pass an image off as a formula
    expect_images("![f](<\x01x>)", "[image: f]\n");

    // a Mermaid block is a picture when it can be drawn, and code when it cannot
    expect_images("```mermaid\ngraph LR\n```", "<0/2:8>\n<1/2:8>\n");
    expect_images("```mermaid\nbad\n```", "mermaid[ copy ]\n  bad\n", 15);
    expect("```mermaid\nA\n```", "mermaid[ copy ]\n  A\n", 15);  // no pictures at all

    // what cannot be drawn keeps its alt text
    expect_images("![gone](no.png)", "[image: gone]\n");
    expect_images("| a |\n|---|\n| ![in table](ok.png) |",
                  "a\n─────────────────\n[image: in table]\n");
    expect_images("![**bold** $x$](no.png)", "[image: bold $x$]\n");

    // headings lose their marks and keep a level
    expect("# Title\n\n## Sub\n\ntext", "Title\n\nSub\n\ntext\n");
    assert(style_of("# Title", "Title") & kHeading1);
    assert(style_of("## Sub", "Sub") & kHeading2);

    assert(style_of("a **bold** b", "bold") == kBold);
    assert(style_of("a *it* b", "it") == kItalic);
    assert(style_of("~~gone~~", "gone") == kStrike);
    assert(style_of("`x = 1`", "x = 1") == kCode);
    assert(layout_markdown("[site](https://e.com)", 80)[0][0].url == "https://e.com");

    // wrapping follows the width; a word keeps its parts together
    expect("one two three four", "one two\nthree\nfour\n", 8);
    expect("one two three four", "one two three four\n", 40);
    expect("aa **bo**ld", "aa\nbold\n", 5);
    expect("abcdefghij", "abcd\nefgh\nij\n", 4);
    expect("日本語テキスト", "日本\n語テ\nキス\nト\n", 4);  // two cells per character
    expect("a  \nb", "a\nb\n");                              // hard break

    expect("- one\n- two\n  - nested", "• one\n• two\n  • nested\n");
    expect("1. a\n2. b", "1. a\n2. b\n");
    expect("- [x] done\n- [ ] open", "✓ done\n□ open\n");
    expect("- alpha beta gamma", "• alpha\n  beta\n  gamma\n", 8);
    expect("> quoted text here", "│ quoted\n│ text\n│ here\n", 9);
    expect("a\n\n---\n\nb", "a\n\n──────\n\nb\n", 6);

    // code keeps its spacing; long lines continue instead of being cut
    // a box with a space of padding inside; the language and button sit on its top edge
    expect("```py\nif x:\n    y  = 1\n```",
           "╭─ py ────[ copy ]─╮\n"
           "│ if x:            │\n"
           "│     y  = 1       │\n"
           "╰──────────────────╯\n",
           20);
    expect("```\nabcdefghijklmnop\n```",
           "╭──────[ copy ]─╮\n"
           "│ abcdefghijklm │\n"
           "│ nop           │\n"
           "╰───────────────╯\n",
           17);
    expect("```\n日本語日本語日\n```",  // wide characters keep the right edge straight
           "╭──────[ copy ]─╮\n"
           "│ 日本語日本語  │\n"
           "│ 日            │\n"
           "╰───────────────╯\n",
           17);
    for (const Line& line : layout_markdown("> ```a-very-long-language-name\n> x\n> ```", 24)) {
        std::string text;
        for (const Span& s : line) text += s.text;
        assert(ftxui::string_width(text) == 24);
    }
    // too narrow for a box: the plain form
    expect("```\nabcdefgh\n```", "[ copy ]\n  abcdef\n  gh\n", 8);

    // a button copies the source exactly, without wrapping, indent or final newline
    assert((buttons("```py\nif x:\n\ty = 1\n\n```", 8) ==
            std::vector<std::string>{"if x:\n\ty = 1\n"}));
    assert((buttons("    indented\n\ntext\n\n```\nb\n```") ==
            std::vector<std::string>{"indented", "b"}));
    assert((buttons("> - item\n>\n>   ```\n>   in quote\n>   ```") ==
            std::vector<std::string>{"in quote"}));
    assert((buttons("all:\n\n```make\nall:\n\tcc a.c\n\t\techo\n```") ==
            std::vector<std::string>{"all:\n\tcc a.c\n\t\techo"}));
    assert((buttons("```\n    four spaces\n```") == std::vector<std::string>{"    four spaces"}));
    assert(buttons("```\n```").empty());  // nothing to copy, no button
    // pasting into a shell must not carry escape codes
    assert((buttons("```\nls\x1b[201~\rrm\n```") == std::vector<std::string>{"ls[201~\nrm"}));

    expect("| a | num |\n|---|---:|\n| xx | 1 |", "a  │ num\n───┼────\nxx │   1\n");
    for (const Line& line : layout_markdown(
             "| one two three | four five six |\n|---|---|\n| seven eight | nine |", 20)) {
        std::string text;
        for (const Span& s : line) text += s.text;
        assert(ftxui::string_width(text) <= 20);  // wide tables are squeezed, not cut
    }

    // images and math are not drawn yet
    expect("![a cat](cat.png)", "[image: a cat]\n");
    expect("<img src=\"a.png\" alt=\"logo\" width=\"9\">", "[image: logo]\n");
    expect("so $E=mc^2$ costs $5 and $10", "so E=mc² costs $5 and $10\n");
    // without pictures, display math is symbols on a line of its own
    expect("a\n\n$$\n\\alpha^2\n$$", "a\n\n  α²\n");
    expect("```math\nx \\le y\n```", "  x ≤ y\n");

    // the text mdshow prints: control characters (C0, DEL, C1) gone, invalid UTF-8 replaced
    assert(clean_for_display("a\x1b[2Jb\xc2\x9b" "c\x7f") == "a[2Jbc");
    assert(clean_for_display("a\xffz") == "a\xef\xbf\xbd" "z");

    // without pictures, display math is drawn in 2D where it can be, in one line where it cannot
    expect("$$\n\\frac{a}{b}\n$$", "   a\n  ───\n   b\n");
    expect("a\n\n```math\nx = \\frac{a+b}{2}\n```",
           "a\n\n       a + b\n  x = ───────\n         2\n");
    expect("$$\n\\alpha^2\n$$", "  α²\n");  // one row stays one line
    expect("| a |\n|---|\n| $$\\frac{a}{b}$$ |", plain("| a |\n|---|\n| a/b |"));  // table cells too
    {
        // too wide to draw: the one-line form, wrapped, and nothing wider than the window
        const std::string got = plain("$$\n\\frac{abcdef}{g}\n$$", 8);
        assert(got.find("─") == std::string::npos);
        for (std::size_t start = 0; start < got.size();) {
            const std::size_t end = got.find('\n', start);
            assert(ftxui::string_width(got.substr(start, end - start)) <= 8);
            start = end + 1;
        }
    }

    const auto math = [](const char* tex, const char* want) {
        const std::string got = unicode_math(tex);
        if (got != want) {
            std::cerr << tex << ": want " << want << " got " << got << "\n";
            assert(false);
        }
    };
    math("E = mc^2", "E = mc²");
    math("\\alpha + \\beta \\le \\gamma", "α + β ≤ γ");
    math("\\frac{a}{b}", "a/b");
    math("\\frac{-b \\pm \\sqrt{b^2 - 4ac}}{2a}", "(-b ± √(b² - 4ac))/(2a)");
    math("\\sum_{i=1}^{n} i", "∑ᵢ₌₁ⁿ i");
    math("\\int_0^\\infty e^{-x^2}\\,dx", "∫₀^∞ e^(-x²) dx");
    math("x_{max} \\qquad y^{Q}", "xₘₐₓ  y^Q");
    math("\\mathbb{R}^n \\to \\text{real numbers}", "ℝⁿ → real numbers");
    math("\\left( x \\right) \\{ y \\} \\$5", "( x ) { y } $5");
    math("\\begin{pmatrix} a & b \\\\ c & d \\end{pmatrix}", "(a b; c d)");
    math("\\nosuch{x}", "\\nosuch x");
    for (const char* bad : {"\\frac{", "}}}", "^", "_", "\\", "\\sqrt", "\\begin{"}) unicode_math(bad);
    unicode_math(std::string(100000, '{'));

    // the tables are shared with the 2D layout
    assert(math_symbol("alpha") == "α" && math_symbol("le") == "≤" && !math_symbol("nosuch"));
    assert(math_script("2", true) == "²" && math_script("i=1", false) == "ᵢ₌₁");
    assert(!math_script("x", true) && !math_script("∞", true) && !math_script("xy", false));
    assert(math_symbol("bigcup") == "⋃" && math_symbol("bigcap") == "⋂");
    assert(math_symbol("sup") == "sup" && math_symbol("inf") == "inf");

    expect("x &amp; y &lt;z&gt; &#65;", "x & y <z> A\n");
    expect("<!-- hidden -->\n\n<p>kept</p>", "kept\n");

    // a document must not be able to send escape codes to the terminal
    for (const char* evil : {"a\x1b]52;c;aGk=\x07z", "a&#27;[2Jz", "`a\x1b[31mz`",
                             "[a](http://x\x1b[5m)", "a\xc2\x9b" "31mz", "```\x1b[2J\n\x1b\n```"}) {
        for (const Line& line : layout_markdown(evil, 40))
            for (const Span& s : line)
                for (const std::string* t : {&s.text, &s.url})
                    assert(t->find('\x1b') == std::string::npos &&
                           t->find('\x07') == std::string::npos &&
                           t->find("\xc2\x9b") == std::string::npos);
    }

    // odd input must not crash
    plain("");
    plain(std::string(2000, '>') + " deep", 20);
    plain("| a |\n|---|", 1);
    plain("# 日本", 1);
    plain("\xff\xfe bad bytes");

    // documents are read with a size limit; a directory or an endless file is an error
    {
        std::string out = "untouched", error;
        assert(!read_document(".", out, error) && error == "cannot read" && out == "untouched");
        assert(!read_document("/dev/zero", out, error) && error == "file too large");
        assert(!read_document("/no/such/file", out, error) && out == "untouched");
        std::ofstream("read_document.tmp") << "# hi\n";
        assert(read_document("read_document.tmp", out, error) && out == "# hi\n" && error.empty());
        std::remove("read_document.tmp");
    }

    // unclosed tags must not take quadratic time: the ctest timeout is the assertion
    std::string tags = "<div>\n";
    for (int i = 0; i < 1500000; ++i) tags += "<a";
    layout_markdown(tags, 40);
    std::puts("PASS");
}
