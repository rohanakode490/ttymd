#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <iostream>
#include <string>

#include "highlight.hpp"

// one letter per byte: . plain, k keyword, s string, c comment, n number
static std::string marks(const std::string& code, const std::string& lang) {
    std::string out;
    for (const Token t : highlight(code, lang)) out += ".kscn"[static_cast<int>(t)];
    return out;
}

static void expect(const std::string& lang, const std::string& code, const std::string& want) {
    const std::string got = marks(code, lang);
    if (got != want) {
        std::cerr << lang << ": " << code << "\nwant " << want << "\ngot  " << got << "\n";
        assert(false);
    }
}

int main() {
    expect("python", "def f(): # hi", "kkk......cccc");
    expect("py", "x = \"a#b\" + 10", "....sssss...nn");
    expect("c", "a /* x\ny */ b", "..ccccccccc..");
    expect("js", "`t\n${a}`", "ssssssss");
    expect("python", "\"\"\"doc\n# x\n\"\"\"", "ssssssssssssss");
    expect("rust", "fn f<'a>(x: &'a str) {}", "kk.....................");
    expect("rust", "'x' '\\n'", "sss.ssss");
    expect("sh", "echo don\\'t # c", "............ccc");
    expect("sh", "a${#x} 'q\nr' y", ".......sssss..");
    expect("python", "x1 = y2", ".......");
    expect("c++", "1'000 + 'a'", "nnnnn...sss");
    expect("lua", "-- c\n[[s]]", "cccc.sssss");
    expect("lua", "--[[a\nb]] x", "ccccccccc..");
    expect("go", "`a\nb` var", "sssss.kkk");
    expect("json", "{\"a\": true, \"b\": 1}", ".sss..kkkk..sss..n.");
    expect("yaml", "k: v # c", ".....ccc");
    expect("yaml", "k: a#b don't", "............");
    expect("sh", "my-if $if fi", "..........kk");

    expect("typescript", "let a: string = 'x' + 1", "kkk....kkkkkk...sss...n");
    expect("go", "func f() { return 2 }", "kkkk.......kkkkkk.n..");
    // an apostrophe inside a word, as in a here-document, does not open a string
    expect("sh", "It's\nif x", ".....kk..");
    expect("sh", "a='q\nr'", "..sssss");
    // a block that ends in the middle of a character literal
    assert(highlight("'\\", "rust").size() == 2);
    assert(highlight("let c = '\\", "rust").size() == 10);

    assert(highlight("x", "brainfuck").empty());
    assert(highlight("x", "").empty());
    for (const std::string name : {"Python", "C++", "python title=x", "ts", "typescript", "bash",
                                   "rs", "golang", "yml", "h", "jsx"}) {
        assert(highlight("x", name).size() == 1);
    }

    // unfinished things run to the end without trouble
    expect("c", "\"ab", "sss");
    expect("c", "/* ab", "ccccc");
    expect("python", "\"\"\"ab", "sssss");
    assert(highlight("'\\", "c").size() == 2);

    // hostile input must not take quadratic time: the ctest timeout is the assertion
    for (const std::string unit : {"\"", "/*", "'", "\\", "[[", "--[[", "\"\"\"x", "a ", "`"}) {
        std::string big;
        while (big.size() < (3u << 20)) big += unit;
        for (const char* lang : {"c", "python", "lua", "js", "sh", "rust", "yaml"}) {
            assert(highlight(big, lang).size() == big.size());
        }
    }
    std::puts("PASS");
}
