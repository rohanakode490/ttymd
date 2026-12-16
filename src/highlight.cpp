#include "highlight.hpp"

#include <algorithm>
#include <cctype>

namespace {

struct Language {
    const char* names;     // as written on a fence, space-separated
    const char* keywords;  // space-separated
    const char* comment;   // to the end of the line
    const char* open;      // block comment
    const char* close;
    const char* quotes;       // strings that end with their line
    const char* long_quotes;  // strings that may span lines
};

constexpr const char* kJs =
    "async await break case catch class const continue debugger default delete do else export "
    "extends false finally for from function if import in instanceof let new null of return "
    "static super switch this throw true try typeof undefined var void while yield";

const Language kLanguages[] = {
    {"python py",
     "False None True and as assert async await break class continue def del elif else except "
     "finally for from global if import in is lambda nonlocal not or pass raise return try while "
     "with yield",
     "#", "", "", "\"'", ""},
    {"javascript js jsx mjs cjs", kJs, "//", "/*", "*/", "\"'", "`"},
    {"typescript ts tsx",
     "abstract any as async await boolean break case catch class const continue declare default "
     "delete do else enum export extends false finally for from function if implements import in "
     "instanceof interface keyof let namespace never new null number of private protected public "
     "readonly return static string super switch this throw true try type typeof undefined "
     "unknown var void while yield",
     "//", "/*", "*/", "\"'", "`"},
    {"c h cpp c++ cc cxx hpp",
     "alignas auto bool break case catch char class const constexpr continue decltype default "
     "delete do double else enum explicit extern false float for friend goto if inline int long "
     "mutable namespace new noexcept nullptr operator private protected public register return "
     "short signed sizeof static static_assert struct switch template this throw true try typedef "
     "typename union unsigned using virtual void volatile while",
     "//", "/*", "*/", "\"'", ""},
    {"sh bash zsh shell",
     "case declare do done elif else esac exit export fi for function if in local readonly return "
     "select set shift then trap unset until while",
     "#", "", "", "", "\"'"},
    {"go golang",
     "break case chan const continue default defer else fallthrough false for func go goto if "
     "import interface map nil package range return select struct switch true type var",
     "//", "/*", "*/", "\"'", "`"},
    {"rust rs",
     "as async await break const continue crate dyn else enum extern false fn for if impl in let "
     "loop match mod move mut pub ref return self Self static struct super trait true type unsafe "
     "use where while",
     "//", "/*", "*/", "", "\""},
    {"lua",
     "and break do else elseif end false for function goto if in local nil not or repeat return "
     "then true until while",
     "--", "--[[", "]]", "\"'", ""},
    {"json", "false null true", "", "", "", "\"", ""},
    {"yaml yml", "false null true", "#", "", "", "\"'", ""},
};

const Language* find_language(const std::string& lang) {
    std::string name;
    for (const char c : lang) {
        if (c == ' ' || c == '{' || name.size() > 16) break;
        name += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    if (name.empty()) return nullptr;
    for (const Language& l : kLanguages) {
        if ((" " + std::string(l.names) + " ").find(" " + name + " ") != std::string::npos) {
            return &l;
        }
    }
    return nullptr;
}

bool word_start(unsigned char c) { return std::isalpha(c) || c == '_' || c == '$' || c >= 0x80; }
bool space_like(char c) { return c == ' ' || c == '\t' || c == '\n'; }

}  // namespace

std::vector<Token> highlight(const std::string& code, const std::string& lang) {
    const Language* found = find_language(lang);
    if (!found) return {};
    const Language& l = *found;
    const std::string names = l.names;
    const bool shell = names.compare(0, 3, "sh ") == 0, yaml = names.compare(0, 4, "yaml") == 0,
               python = names.compare(0, 6, "python") == 0, lua = names == "lua",
               rust = names.compare(0, 4, "rust") == 0, c_like = names.compare(0, 2, "c ") == 0;
    const std::string keywords = " " + std::string(l.keywords) + " ";
    const std::string comment = l.comment, open = l.open, close = l.close, quotes = l.quotes,
                      long_quotes = l.long_quotes;

    std::vector<Token> out(code.size(), Token::plain);
    const std::size_t size = code.size();
    const auto at = [&](std::size_t i, const std::string& s) {
        return !s.empty() && code.compare(i, s.size(), s) == 0;
    };
    const auto paint = [&](std::size_t from, std::size_t to, Token t) {
        std::fill(out.begin() + from, out.begin() + std::min(to, size), t);
    };
    // the end of a string that starts at `from` and closes with `end`
    const auto closing = [&](std::size_t from, const std::string& end, bool escapes,
                             bool one_line) {
        for (std::size_t i = from; i < size; ++i) {
            if (escapes && code[i] == '\\') ++i;
            else if (at(i, end)) return i + end.size();
            else if (one_line && code[i] == '\n') return i;
        }
        return size;
    };

    for (std::size_t i = 0; i < size;) {
        const char c = code[i];
        const bool after_space = i == 0 || space_like(code[i - 1]);
        std::size_t end = i + 1;
        if (at(i, open)) {  // before line comments: Lua's "--[[" starts like "--"
            const auto found_close = code.find(close, i + open.size());
            end = found_close == std::string::npos ? size : found_close + close.size();
            paint(i, end, Token::comment);
        } else if (at(i, comment) &&
                   // in shell and YAML, "a#b" and "${#x}" are not comments
                   ((!shell && !yaml) || after_space || std::string(";(&|").find(code[i - 1]) !=
                                                            std::string::npos)) {
            end = std::min(code.find('\n', i), size);
            paint(i, end, Token::comment);
        } else if (lua && at(i, "[[")) {
            const auto found_close = code.find("]]", i + 2);
            end = found_close == std::string::npos ? size : found_close + 2;
            paint(i, end, Token::string);
        } else if (python && (at(i, "\"\"\"") || at(i, "'''"))) {
            end = closing(i + 3, std::string(3, c), true, false);
            paint(i, end, Token::string);
        } else if (long_quotes.find(c) != std::string::npos &&
                   // "It's" in a here-document is not the start of a string
                   !(shell && c == '\'' && i > 0 &&
                     std::isalnum(static_cast<unsigned char>(code[i - 1])))) {
            // nothing is escaped inside shell's single quotes or Go's back quotes
            const bool escapes = !(shell && c == '\'') && !(c == '`' && names[0] == 'g');
            end = closing(i + 1, std::string(1, c), escapes, false);
            paint(i, end, Token::string);
        } else if (quotes.find(c) != std::string::npos &&
                   // "don't" in a plain YAML value is not a string
                   !(yaml && i > 0 && std::isalnum(static_cast<unsigned char>(code[i - 1])))) {
            end = closing(i + 1, std::string(1, c), true, true);
            paint(i, end, Token::string);
        } else if (rust && c == '\'') {  // a character, or else a lifetime
            if (i + 2 < size && code[i + 1] != '\\' && code[i + 2] == '\'') {
                end = i + 3;
                paint(i, end, Token::string);
            } else if (i + 3 <= size && code[i + 1] == '\\') {
                const auto quote = code.substr(i + 3, 10).find('\'');
                if (quote != std::string::npos) {
                    end = i + 3 + quote + 1;
                    paint(i, end, Token::string);
                }
            }
        } else if (c == '\\') {
            end = i + 2;
        } else if (std::isdigit(static_cast<unsigned char>(c))) {
            while (end < size && (std::isalnum(static_cast<unsigned char>(code[end])) ||
                                  code[end] == '_' || code[end] == '.' ||
                                  (c_like && code[end] == '\''))) {
                ++end;
            }
            paint(i, end, Token::number);
        } else if (word_start(c)) {
            while (end < size && (word_start(code[end]) ||
                                  std::isdigit(static_cast<unsigned char>(code[end])) ||
                                  ((shell || yaml) && code[end] == '-'))) {
                ++end;
            }
            if (end - i <= 16 &&
                keywords.find(" " + code.substr(i, end - i) + " ") != std::string::npos) {
                paint(i, end, Token::keyword);
            }
        }
        i = end;
    }
    return out;
}
