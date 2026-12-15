#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <iostream>
#include <string>

#include <ftxui/screen/string.hpp>

#include "markdown.hpp"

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

int main() {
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
    expect("```py\nif x:\n    y  = 1\n```", "py      [ copy ]\n  if x:\n      y  = 1\n", 16);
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
    expect("so $E=mc^2$ costs $5 and $10", "so $E=mc^2$ costs $5 and $10\n");
    expect("$$\na+b\n$$", "$$ a+b $$\n");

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

    std::puts("PASS");
}
