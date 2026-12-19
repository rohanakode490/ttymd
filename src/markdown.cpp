#include "markdown.hpp"
#include "highlight.hpp"
#include "math_layout.hpp"
#include "unicode_math.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <functional>
#include <map>
#include <numeric>
#include <sstream>

#include <ftxui/screen/string.hpp>

extern "C" {
#include "entity.h"
}
#include <md4c.h>

namespace {

void utf8(std::string& out, unsigned c) {
    if (c < 0x80) {
        out += static_cast<char>(c);
        return;
    }
    if (c < 0x800) {
        out += static_cast<char>(0xC0 | (c >> 6));
    } else {
        if (c < 0x10000) {
            out += static_cast<char>(0xE0 | (c >> 12));
        } else {
            out += static_cast<char>(0xF0 | (c >> 18));
            out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        }
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
    }
    out += static_cast<char>(0x80 | (c & 0x3F));
}

// The only way document bytes reach the screen: control characters are dropped so a file cannot
// drive the terminal, and invalid UTF-8 becomes U+FFFD. Newlines and tabs are kept for layout.
std::string clean(const std::string& in) {
    std::string out;
    for (std::size_t i = 0; i < in.size();) {
        const unsigned char lead = in[i];
        const int len = lead < 0x80 ? 1 : (lead >> 5) == 6 ? 2 : (lead >> 4) == 14 ? 3
                        : (lead >> 3) == 30 ? 4 : 0;
        unsigned c = len == 1 ? lead : lead & (0x7F >> len);
        bool ok = len > 0 && i + len <= in.size();
        for (int k = 1; ok && k < len; ++k) {
            const unsigned char next = in[i + k];
            ok = (next & 0xC0) == 0x80;
            c = (c << 6) | (next & 0x3F);
        }
        constexpr unsigned kSmallest[] = {0, 0, 0x80, 0x800, 0x10000};  // else "overlong"
        if (!ok || c < kSmallest[len] || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) {
            utf8(out, 0xFFFD);
            ++i;
            continue;
        }
        i += len;
        if ((c < 0x20 && c != '\n' && c != '\t') || (c >= 0x7F && c <= 0x9F)) continue;
        // direction overrides can make code read as something other than what is copied
        if ((c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069)) continue;
        utf8(out, c);
    }
    return out;
}

std::string decode_entity(const std::string& e) {  // e is "&...;"
    std::string out;
    if (e.size() > 3 && e[1] == '#') {
        const bool hex = e[2] == 'x' || e[2] == 'X';
        const unsigned long c = std::strtoul(e.c_str() + (hex ? 3 : 2), nullptr, hex ? 16 : 10);
        utf8(out, c == 0 || c > 0x10FFFF ? 0xFFFD : static_cast<unsigned>(c));
    } else if (const ENTITY* entity = entity_lookup(e.data(), e.size())) {
        utf8(out, entity->codepoints[0]);
        if (entity->codepoints[1]) utf8(out, entity->codepoints[1]);
    } else {
        out = e;
    }
    return out;
}

// The value of attribute `name` in the tag text, or "".
std::string html_attribute(const std::string& tag, const std::string& name) {
    for (auto at = tag.find(name); at != std::string::npos; at = tag.find(name, at + 1)) {
        if (at == 0 || !std::isspace(static_cast<unsigned char>(tag[at - 1]))) continue;
        auto i = at + name.size();
        if (i >= tag.size() || tag[i] != '=') continue;
        ++i;
        if (i >= tag.size()) return "";
        const bool quoted = tag[i] == '"' || tag[i] == '\'';
        const auto end = quoted ? tag.find(tag[i], i + 1) : tag.find_first_of(" \t\n/", i);
        if (quoted) ++i;
        return tag.substr(i, end == std::string::npos ? end : end - i);
    }
    return "";
}

// Raw HTML as the words before an image, then that image; the last piece has no image.
enum class Tag { none, details, end_details, summary, end_summary };

struct Piece {
    std::string words;
    bool image = false;
    Tag tag = Tag::none;
    bool open = false;  // of <details>
    std::string src, alt;
    int width_px = 0;
};

// Which of the folding tags this is, given without its '>'.
std::pair<Tag, bool> fold_tag(std::string body) {
    for (char& ch : body) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    const auto is = [&](const std::string& name) {
        return body.rfind(name, 0) == 0 &&
               (body.size() == name.size() || body[name.size()] == '/' ||
                std::isspace(static_cast<unsigned char>(body[name.size()])));
    };
    if (is("</details")) return {Tag::end_details, false};
    if (is("<summary")) return {Tag::summary, false};
    if (is("</summary")) return {Tag::end_summary, false};
    if (!is("<details")) return {Tag::none, false};
    std::istringstream words(body);
    for (std::string word; words >> word;) {
        if (word == "open" || word.rfind("open=", 0) == 0) return {Tag::details, true};
    }
    return {Tag::details, false};
}

// Keeps the words, picks out the images, drops other tags and comments.
std::vector<Piece> read_html(const std::string& html) {
    std::vector<Piece> out(1);
    auto close = html.find('>');  // kept between tags: searching at every '<' is quadratic
    for (std::size_t i = 0; i < html.size();) {
        if (html.compare(i, 4, "<!--") == 0) {
            const auto end = html.find("-->", i + 4);
            i = end == std::string::npos ? html.size() : end + 3;
            continue;
        }
        const bool tag = html[i] == '<' && i + 1 < html.size() &&
                         (std::isalpha(static_cast<unsigned char>(html[i + 1])) ||
                          html[i + 1] == '/' || html[i + 1] == '!');
        if (tag && close != std::string::npos && close < i) close = html.find('>', i);
        const auto end = tag ? close : std::string::npos;
        if (end == std::string::npos) {
            out.back().words += html[i++];
            continue;
        }
        const std::string body = html.substr(i, end - i);
        if (body.rfind("<img", 0) == 0) {
            Piece& piece = out.back();
            piece.image = true;
            piece.src = html_attribute(body, "src");
            piece.alt = html_attribute(body, "alt");
            const std::string width = html_attribute(body, "width");
            if (width.find('%') == std::string::npos) {
                piece.width_px = std::clamp<long>(std::strtol(width.c_str(), nullptr, 10), 0, 10000);
            }
            out.emplace_back();
        } else if (const auto [kind, open] = fold_tag(body); kind != Tag::none) {
            out.back().tag = kind;
            out.back().open = open;
            out.emplace_back();
        } else if (body.rfind("<br", 0) == 0) {
            out.back().words += '\n';
        }
        i = end + 1;
    }
    return out;
}

void add(Line& line, const std::string& text, unsigned style, const std::string& url) {
    if (text.empty()) return;
    if (!line.empty() && line.back().style == style && line.back().url == url) {
        line.back().text += text;
    } else {
        line.push_back({text, style, url});
    }
}

int width_of(const Line& line) {
    int w = 0;
    for (const Span& s : line) w += ftxui::string_width(s.text);
    return w;
}

// A short document must not make a layout that fills memory (a table of empty rows can).
constexpr std::size_t kMaxLayoutBytes = std::size_t{256} << 20;
// Every coloured word is a span of its own: highlight this much code per document, no more.
constexpr std::size_t kMaxHighlighted = std::size_t{512} << 10;
constexpr std::size_t kMaxCodeLine = std::size_t{1} << 20;  // characters, tabs expanded

// roughly what a line holds
std::size_t cost(const Line& line) {
    std::size_t bytes = sizeof(Line);
    for (const Span& s : line) {
        bytes += sizeof(Span) + s.text.size() + s.url.size() + s.image.size() + s.copy.size();
    }
    return bytes;
}

// Word wrap. A word may span several styles; a word wider than the line is split. Stops once
// the lines hold more than `limit` bytes.
std::vector<Line> wrap(const Line& spans, int width, std::size_t limit) {
    std::vector<Line> out;
    Line line, word, spaces;
    int used = 0;
    std::size_t bytes = 0;
    const auto new_line = [&] {
        bytes += cost(line);
        out.push_back(std::move(line));
        line.clear();
        used = 0;
    };
    const auto place_word = [&] {
        if (word.empty()) return;
        const int w = width_of(word);
        const int gap = line.empty() ? 0 : width_of(spaces);
        if (!line.empty() && used + gap + w > width) new_line();
        if (!line.empty()) {
            for (const Span& s : spaces) add(line, s.text, s.style, s.url);
            used += gap;
        }
        for (const Span& s : word) {
            if (bytes > limit) break;
            for (const std::string& glyph : ftxui::Utf8ToGlyphs(s.text)) {
                if (glyph.empty()) continue;  // second half of a wide character
                const int g = ftxui::string_width(glyph);
                if (used > 0 && used + g > width) new_line();
                if (bytes > limit) break;
                add(line, glyph, s.style, s.url);
                used += g;
            }
        }
        word.clear();
        spaces.clear();
    };
    for (const Span& s : spans) {
        for (const char c : s.text) {
            if (bytes > limit) return out;
            if (c == '\n') {
                place_word();
                spaces.clear();
                new_line();
            } else if (c == ' ' || c == '\t') {
                place_word();
                // runs of spaces collapse, except inside code
                if (spaces.empty() || (s.style & kCode)) add(spaces, " ", s.style, s.url);
            } else {
                add(word, std::string(1, c), s.style, s.url);
            }
        }
    }
    place_word();
    if (!line.empty() || out.empty()) new_line();
    return out;
}

struct Prefix {
    std::string first, rest;
    unsigned style = kDim;
    bool used = false;
};

// A <details> section being laid out.
struct Fold {
    std::size_t depth;   // prefixes around it
    std::size_t header;  // its summary line
    std::size_t from;    // where the hidden part starts
    int id;
    bool open;
    bool named = false;    // it has had its <summary>
    bool pending = false;  // whose end has not come yet: hide nothing
};

// Sections deeper than this are not folded: every level costs every line some work.
constexpr std::size_t kMaxFolds = 16;

struct Cell {
    Line text;
    MD_ALIGN align = MD_ALIGN_DEFAULT;
};

constexpr std::size_t kMaxCells = 200'000;  // of one table: rows past this are not stored

struct Layout {
    int width;
    const char* source = nullptr;
    std::size_t source_size = 0;
    std::vector<Line> lines;
    std::size_t bytes = 0;  // roughly what `lines` holds
    Line text;  // inline text of the block being read
    std::size_t text_bytes = 0;  // roughly what `text` holds
    std::size_t highlight_left = kMaxHighlighted;
    std::vector<Prefix> prefixes;
    std::vector<bool> tight;   // one per open list
    std::vector<int> numbers;  // next item number per open list, 0 for bullets
    std::vector<std::string> urls;
    std::vector<std::vector<Cell>> table;
    int header_rows = 0;
    std::size_t cells = 0;  // stored for the table being read
    bool skip_row = false;
    unsigned block_style = 0;
    int bold = 0, italic = 0, strike = 0, code = 0, dim = 0;
    bool in_code = false, in_html = false, in_math = false, gap_wanted = false;
    std::string raw;   // code block, HTML block or formula being collected
    std::string lang;  // of the code block being collected
    ImageSizer images;
    DiagramDrawer diagrams;
    FoldState fold_state;
    std::vector<Fold> folds;  // open sections, innermost last
    int fold_count = 0, unfolded = 0;  // `unfolded`: nested past kMaxFolds
    bool in_summary = false;  // only ever within one HTML block
    std::string summary;
    std::string src, alt;  // of the Markdown image being read
    int in_image = 0;
    bool in_table = false;

    unsigned style() const {
        return block_style | (bold ? kBold : 0) | (italic ? kItalic : 0) |
               (strike ? kStrike : 0) | (code ? kCode : 0) | (dim ? kDim : 0) |
               (urls.empty() ? 0 : kLink);
    }

    void say(const std::string& s) {
        if (full()) return;
        const std::size_t before = text.size();
        add(text, clean(s), style(), urls.empty() ? std::string() : urls.back());
        if (text.size() > before) text_bytes += sizeof(Span) + text.back().url.size();
        if (text_bytes > kMaxLayoutBytes) bytes = kMaxLayoutBytes;  // too much: cut off here
    }

    // Prefix columns for the next line; stops nesting from eating the whole width.
    Line prefix() {
        Line line;
        int used = 0;
        for (Prefix& p : prefixes) {
            const std::string& s = p.used ? p.rest : p.first;
            const int w = ftxui::string_width(s);
            if (used + w > width / 2) break;
            p.used = true;
            add(line, s, p.style, "");
            used += w;
        }
        return line;
    }

    int room() const {
        int used = 0;
        for (const Prefix& p : prefixes) {
            const int w = ftxui::string_width(p.rest);
            if (used + w > width / 2) break;
            used += w;
        }
        return std::max(1, width - used);
    }

    bool full() const { return bytes >= kMaxLayoutBytes; }

    void push(Line line) {
        if (full()) return;
        bytes += cost(line);
        lines.push_back(std::move(line));
    }

    // what wrap() may still produce
    std::size_t left() const { return full() ? 0 : kMaxLayoutBytes - bytes; }

    void emit(const Line& content) {
        Line line = prefix();
        for (const Span& s : content) {
            if (s.copy.empty() && s.image.empty() && !s.fold) {
                add(line, s.text, s.style, s.url);
            } else {
                line.push_back(s);
            }
        }
        push(std::move(line));
    }

    // Blank line between blocks, but not between the items of a tight list.
    void gap() {
        if (gap_wanted && !lines.empty() && (tight.empty() || !tight.back())) {
            std::vector<Prefix> saved = prefixes;
            for (Prefix& p : prefixes) p.used = true;
            push(prefix());
            prefixes = std::move(saved);
        }
        gap_wanted = false;
    }

    void flush() {
        const bool blank = std::all_of(text.begin(), text.end(), [](const Span& s) {
            return s.text.find_first_not_of(" \n\t") == std::string::npos;
        });
        if (blank) text.clear();  // nothing but space around an image
        if (text.empty()) return;
        text_bytes = 0;
        // say() marks the layout full when the text alone is too big: still show its start
        const std::size_t limit = full() ? kMaxLayoutBytes / 8 : left();
        if (full()) bytes -= limit;
        gap();
        for (const Line& line : wrap(text, room(), limit)) emit(line);
        text.clear();
        gap_wanted = true;
    }

    static std::string repeat(const std::string& s, int times) {
        std::string out;
        for (int i = 0; i < times; ++i) out += s;
        return out;
    }

    // The top edge of the box, or in a narrow window a plain line: language, copy button.
    void code_header(const std::string& body, bool boxed) {
        const std::string button = body.empty() ? "" : "[ copy ]";
        const int width = room(), button_width = static_cast<int>(button.size());
        Line line;
        if (boxed) {
            // "╭─ " name " " ─── button "─╮"
            const bool named = !lang.empty() && ftxui::string_width(lang) <= width - button_width - 7;
            const std::string name = named ? " " + lang + " " : "";
            add(line, named ? "╭─" : "╭", kDim, "");
            add(line, name, kDim, "");
            const int fill = width - (named ? 2 : 1) - ftxui::string_width(name) - button_width - 2;
            add(line, repeat("─", fill), kDim, "");
            if (!button.empty()) line.push_back({button, kBold, "", body});
            else add(line, repeat("─", button_width), kDim, "");
            add(line, "─╮", kDim, "");
        } else {
            const std::string name =
                ftxui::string_width(lang) <= width - button_width ? lang : "";
            add(line, name, kDim, "");
            if (!button.empty()) {
                const int pad = width - ftxui::string_width(name) - button_width;
                add(line, std::string(std::max(0, pad), ' '), 0, "");
                line.push_back({button, kBold, "", body});
            }
        }
        if (!line.empty()) emit(line);
    }

    // One row span per line of the picture.
    void picture_rows(const std::string& name, Size size) {
        flush();
        gap();
        for (int row = 0; row < size.rows; ++row) {
            Span span{std::string(size.cols, ' '), 0, "", ""};
            span.image = name;
            span.image_row = row;
            span.image_rows = size.rows;
            emit({span});
        }
        gap_wanted = true;
    }

    // A Mermaid block drawn as a picture or as text, or false to show it as code.
    bool diagram(const std::string& source_text) {
        if (in_table) return false;
        const std::string cleaned = clean(source_text);
        const std::string name = kDiagram + cleaned;
        const Size size = images ? images(name, room(), 0) : Size{0, 0};
        if (size.cols > 0 && size.rows > 0) {
            picture_rows(name, size);
            return true;
        }
        const int width = room() - 2;
        if (!diagrams || width <= 0) return false;
        std::vector<std::string> drawing = diagrams(cleaned, width);
        if (drawing.empty()) return false;
        for (std::string& row : drawing) {
            row = clean(row);
            if (ftxui::string_width(row) > width) return false;
        }
        flush();
        gap();
        for (const std::string& row : drawing) {
            emit({{row.empty() ? "" : "  " + row, 0, "", ""}});
        }
        gap_wanted = true;
        return true;
    }

    // Display math gets lines of its own: typeset if possible, else as symbols.
    void display_math(const std::string& tex) {
        if (!in_table && images) {
            const std::string name = kFormula + clean(tex);
            const Size size = images(name, room(), 0);
            if (size.cols > 0 && size.rows > 0) {
                picture_rows(name, size);
                return;
            }
        }
        const std::string cleaned = clean(tex);
        if (in_table) {  // a cell is one line
            say(unicode_math(cleaned));
            return;
        }
        flush();
        gap();
        const std::vector<std::string> drawing = layout_math(cleaned, room() - 2);
        if (!drawing.empty()) {
            for (std::string row : drawing) {
                while (!row.empty() && row.back() == ' ') row.pop_back();
                emit({{row.empty() ? "" : "  " + row, 0, "", ""}});  // a blank row stays blank
            }
        } else {  // not drawable, or too wide: the one-line form, wrapped
            for (Line part : wrap({{unicode_math(cleaned), 0, "", ""}}, std::max(1, room() - 2), left())) {
                part.insert(part.begin(), {"  ", 0, "", ""});
                emit(part);
            }
        }
        gap_wanted = true;
    }

    // A drawable image takes rows of its own; anything else is named in the text.
    void image(const std::string& source_name, const std::string& words, int width_px) {
        const std::string name = clean(source_name);
        const Size size = images && !in_table && !name.empty() ? images(name, room(), width_px)
                                                               : Size{0, 0};
        if (size.cols <= 0 || size.rows <= 0) {
            ++dim;
            say("[image: " + words + "]");
            --dim;
            return;
        }
        picture_rows(name, size);
    }

    void html(const std::string& source_html, bool block) {
        const std::vector<Piece> pieces = read_html(source_html);
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            const Piece& piece = pieces[i];
            std::string words = piece.words;
            if (block) {  // line breaks in the source are only spacing
                const auto first = words.find_first_not_of(" \n\t");
                words = first == std::string::npos
                            ? ""
                            : words.substr(first, words.find_last_not_of(" \n\t") - first + 1);
                std::replace(words.begin(), words.end(), '\n', ' ');
            }
            if (in_summary) {
                summary += words + ' ' + (piece.image ? piece.alt : "");
            } else {
                say(words);
                if (piece.image) image(piece.src, piece.alt, piece.width_px);
            }
            // a tag inside a paragraph is dropped, as before
            if (block) fold(piece, piece.tag == Tag::summary && closes(pieces, i));
        }
        if (block) flush();
    }

    // The section at the top of the stack is one whose prefix is the innermost.
    bool fold_on_top() const {
        return !folds.empty() && folds.back().depth + 1 == prefixes.size();
    }

    // Whether the next folding tag after `at` ends the summary that starts there.
    static bool closes(const std::vector<Piece>& pieces, std::size_t at) {
        for (std::size_t i = at + 1; i < pieces.size(); ++i) {
            if (pieces[i].tag != Tag::none) return pieces[i].tag == Tag::end_summary;
        }
        return false;
    }

    // Only a summary closed in its own HTML block names a section. Any other stays ordinary
    // text, in sight: nothing a document says may vanish because a tag is wrong.
    void fold(const Piece& piece, bool closed) {
        if (piece.tag == Tag::details) {
            flush();
            if (folds.size() >= kMaxFolds) {
                ++unfolded;
                return;
            }
            gap();
            const int id = ++fold_count;
            const bool open = !fold_state || fold_state(id, piece.open);
            const std::size_t header = lines.size();
            Span title{"", kBold, "", ""};
            title.fold = id;
            title.open = open;
            emit({title});
            folds.push_back({prefixes.size(), header, header + 1, id, open});
            prefixes.push_back({"  ", "  "});
            name_fold("");
            gap_wanted = false;
        } else if (piece.tag == Tag::summary) {
            flush();
            if (unfolded || !fold_on_top() || folds.back().named) return;
            folds.back().named = true;
            folds.back().pending = !closed;
            in_summary = closed;
            summary.clear();
        } else if (piece.tag == Tag::end_summary) {
            if (in_summary) {
                in_summary = false;
                if (!name_fold(summary)) {  // cut short: write it out in full as well
                    say(summary);
                    flush();
                    folds.back().from = lines.size();
                }
            } else if (!unfolded && fold_on_top() && folds.back().pending) {
                flush();  // Markdown between the tags: it stays in sight
                folds.back().pending = false;
                folds.back().from = lines.size();
                gap_wanted = true;
            } else {
                flush();  // a summary that names nothing still ends its line
            }
        } else if (piece.tag == Tag::end_details) {
            flush();
            if (unfolded > 0) {
                --unfolded;
            } else if (fold_on_top()) {
                const Fold done = folds.back();
                if (done.pending) show_fold();
                folds.pop_back();
                prefixes.pop_back();
                if (!done.open && !done.pending && done.from < lines.size()) lines.resize(done.from);
                count_rows(done);
                gap_wanted = true;
            }
        }
    }

    void count_rows(const Fold& done) {
        if (done.header >= lines.size()) return;
        lines[done.header].back().rows = static_cast<int>(lines.size() - done.header - 1);
    }

    // The section turns out to hide nothing: its marker must say so.
    void show_fold() {
        const Fold& last = folds.back();
        if (last.open || last.header >= lines.size()) return;
        Span& span = lines[last.header].back();
        span.text.replace(0, std::string("▸").size(), "▾");
        span.open = true;
    }

    // Writes the title into the section's summary line. False if it had to be cut to one row.
    bool name_fold(const std::string& words) {
        if (folds.empty() || folds.back().header >= lines.size()) return true;
        Span& span = lines[folds.back().header].back();
        std::string title;
        std::istringstream in(clean(words));
        for (std::string word; in >> word;) title += (title.empty() ? "" : " ") + word;
        if (title.empty()) title = "Details";
        const int room_left = std::max(1, width - width_of(lines[folds.back().header]) +
                                              ftxui::string_width(span.text) - 2);
        const bool fits = ftxui::string_width(title) <= room_left;
        std::string shown = title;
        if (!fits) {
            shown.clear();
            int used = 1;  // for the ellipsis
            for (const std::string& glyph : ftxui::Utf8ToGlyphs(title)) {
                used += ftxui::string_width(glyph);
                if (used > room_left) break;
                shown += glyph;
            }
            shown += "…";
        }
        span.text = (folds.back().open ? "▾ " : "▸ ") + shown;
        return fits;
    }

    // A container that ends takes the sections opened inside it, shown as they are.
    void end_folds() {
        while (fold_on_top()) {
            flush();
            show_fold();
            count_rows(folds.back());
            folds.pop_back();
            prefixes.pop_back();
        }
    }

    // MD4C reports a code line's leading tabs as spaces, which would break a pasted Makefile.
    // `data` points at the line's first real character; put back the tabs that precede it.
    void restore_tabs(const char* data) {
        const std::less<const char*> before;
        if (before(data, source) || !before(data, source + source_size) || *data == ' ') return;
        std::size_t tabs = 0;
        while (data - tabs > source && data[-1 - static_cast<std::ptrdiff_t>(tabs)] == '\t') ++tabs;
        const std::size_t end = raw.find_last_not_of(' ') + 1;  // 0 when all spaces
        tabs = std::min(tabs, (raw.size() - end) / 4);
        raw.replace(raw.size() - tabs * 4, tabs * 4, tabs, '\t');
    }

    void code_block() {
        const bool boxed = room() >= 16;
        const int inner = std::max(1, room() - (boxed ? 4 : 2));
        std::string body = clean(raw);
        if (!body.empty() && body.back() == '\n') body.pop_back();
        const std::size_t header = lines.size();
        code_header(body, boxed);
        bool cut = false;
        // highlighted by language; an unknown one stays one colour
        std::vector<Token> tokens;
        if (body.size() <= highlight_left) {
            tokens = highlight(body, lang);
            if (!tokens.empty()) highlight_left -= body.size();
        }
        const auto style_of = [](Token t) -> unsigned {
            constexpr unsigned kStyles[] = {0, kKeyword, kString, kComment, kNumber};
            return kStyles[static_cast<int>(t)];
        };
        Line row;
        int used = 0;
        const auto put = [&] {
            Line content{boxed ? Span{"│ ", kDim, ""} : Span{"  ", 0, ""}};
            for (const Span& s : row) add(content, s.text, s.style, s.url);
            if (boxed) {
                add(content, std::string(std::max(0, inner - used), ' '), 0, "");
                add(content, " │", kDim, "");
            }
            emit(content);
            row.clear();
            used = 0;
        };
        // line by line, so that no newline can end up inside a glyph with a combining mark
        for (std::size_t from = 0, to = 0; to != std::string::npos && !full(); from = to + 1) {
            to = body.find('\n', from);
            // FTXUI drops tabs, which would hide text that is still copied: show them as spaces
            std::string source_line;
            std::vector<unsigned> styles;  // one per byte of source_line
            const std::size_t end = std::min(to, body.size());
            for (std::size_t i = from; i < end && source_line.size() < kMaxCodeLine; ++i) {
                if (body[i] == '\t') source_line += "    ";
                else source_line += body[i];
                styles.resize(source_line.size(), tokens.empty() ? kCode : style_of(tokens[i]));
            }
            if (source_line.size() >= kMaxCodeLine) cut = true;
            std::size_t at = 0;
            for (const std::string& glyph : ftxui::Utf8ToGlyphs(source_line)) {
                if (glyph.empty()) continue;
                at = source_line.find(glyph, at);
                const int w = ftxui::string_width(glyph);
                if (used > 0 && used + w > inner) put();
                add(row, glyph, styles[at], "");
                at += glyph.size();
                used += w;
            }
            put();
        }
        if (boxed) emit({{"╰" + repeat("─", room() - 2) + "╯", kDim, ""}});
        if ((cut || full()) && header < lines.size()) {  // blank the button out
            for (Span& s : lines[header]) {
                if (s.copy.empty()) continue;
                s.text.assign(s.text.size(), ' ');
                s.copy.clear();
            }
        }
        if (cut) emit({{"[cut off: line too long to show]", kDim, ""}});
    }

    void table_block() {
        if (table.empty()) return;
        std::size_t columns = 0;
        for (const auto& row : table) columns = std::max(columns, row.size());
        std::vector<int> widths(columns, 1);
        for (const auto& row : table)
            for (std::size_t c = 0; c < row.size(); ++c)
                widths[c] = std::max(widths[c], width_of(row[c].text));
        const int space = room() - 3 * static_cast<int>(columns - 1);
        // squeeze the widest column until the table fits
        while (std::accumulate(widths.begin(), widths.end(), 0) > space) {
            auto widest = std::max_element(widths.begin(), widths.end());
            if (*widest <= 1) break;
            --*widest;
        }
        for (std::size_t r = 0; r < table.size() && !full(); ++r) {
            std::vector<std::vector<Line>> wrapped(columns);
            std::size_t height = 1;
            for (std::size_t c = 0; c < columns; ++c) {
                if (c < table[r].size()) wrapped[c] = wrap(table[r][c].text, widths[c], left());
                height = std::max(height, wrapped[c].size());
            }
            for (std::size_t h = 0; h < height && !full(); ++h) {
                Line line;
                for (std::size_t c = 0; c < columns; ++c) {
                    if (c) add(line, " │ ", kDim, "");
                    const Line part = h < wrapped[c].size() ? wrapped[c][h] : Line{};
                    const int pad = std::max(0, widths[c] - width_of(part));
                    const MD_ALIGN align =
                        c < table[r].size() ? table[r][c].align : MD_ALIGN_DEFAULT;
                    const int left = align == MD_ALIGN_RIGHT ? pad
                                     : align == MD_ALIGN_CENTER ? pad / 2 : 0;
                    add(line, std::string(left, ' '), 0, "");
                    for (const Span& s : part) add(line, s.text, s.style, s.url);
                    if (c + 1 < columns) add(line, std::string(pad - left, ' '), 0, "");
                }
                emit(line);
            }
            if (static_cast<int>(r) + 1 == header_rows) {
                std::string rule;
                for (std::size_t c = 0; c < columns; ++c) {
                    if (c) rule += "─┼─";
                    for (int i = 0; i < widths[c]; ++i) rule += "─";
                }
                emit({{rule, kDim, ""}});
            }
        }
    }
};

std::string attribute(const MD_ATTRIBUTE& a) {
    return a.text ? std::string(a.text, a.size) : std::string();
}

int enter_block(MD_BLOCKTYPE type, void* detail, void* user) {
    Layout& l = *static_cast<Layout*>(user);
    switch (type) {
        case MD_BLOCK_QUOTE:
        case MD_BLOCK_ADMONITION:
            l.flush();
            l.gap();
            l.prefixes.push_back({"│ ", "│ ", kQuote});
            if (type == MD_BLOCK_ADMONITION) {
                std::string name =
                    clean(attribute(static_cast<MD_BLOCK_ADMONITION_DETAIL*>(detail)->type));
                for (char& c : name) c = std::toupper(static_cast<unsigned char>(c));
                l.emit({{name, kBold | kAdmonition, ""}});
            }
            break;
        case MD_BLOCK_UL:
        case MD_BLOCK_OL: {
            l.flush();
            if (l.tight.empty()) l.gap();
            l.gap_wanted = false;
            const bool ordered = type == MD_BLOCK_OL;
            l.tight.push_back(ordered ? static_cast<MD_BLOCK_OL_DETAIL*>(detail)->is_tight
                                      : static_cast<MD_BLOCK_UL_DETAIL*>(detail)->is_tight);
            l.numbers.push_back(
                ordered ? static_cast<MD_BLOCK_OL_DETAIL*>(detail)->start : 0);
            break;
        }
        case MD_BLOCK_LI: {
            const auto* item = static_cast<MD_BLOCK_LI_DETAIL*>(detail);
            std::string marker = "• ";
            if (!l.numbers.empty() && l.numbers.back()) {
                marker = std::to_string(l.numbers.back()++) + ". ";
            }
            if (item->is_task) marker = item->task_mark == ' ' ? "□ " : "✓ ";
            l.prefixes.push_back({marker, std::string(ftxui::string_width(marker), ' '),
                                  item->is_task ? kTask : kBullet});
            break;
        }
        case MD_BLOCK_H: {
            l.flush();
            const unsigned level = static_cast<MD_BLOCK_H_DETAIL*>(detail)->level;
            l.block_style = level == 1 ? kHeading1 : level == 2 ? kHeading2 : kBold;
            break;
        }
        case MD_BLOCK_CODE: {
            l.flush();
            l.gap();
            l.lang = clean(attribute(static_cast<MD_BLOCK_CODE_DETAIL*>(detail)->lang));
            l.in_code = true;
            l.raw.clear();
            break;
        }
        case MD_BLOCK_HTML:
            l.flush();
            l.in_html = true;
            l.raw.clear();
            break;
        case MD_BLOCK_HR:
            l.flush();
            l.gap();
            {
                std::string rule;
                for (int i = 0; i < l.room(); ++i) rule += "─";
                l.emit({{rule, kDim, ""}});
            }
            l.gap_wanted = true;
            break;
        case MD_BLOCK_TABLE:
            l.flush();
            l.in_table = true;
            l.table.clear();
            l.header_rows = 0;
            l.cells = 0;
            l.skip_row = false;
            break;
        case MD_BLOCK_TR:
            l.skip_row = l.cells >= kMaxCells;
            if (!l.skip_row) l.table.emplace_back();
            break;
        case MD_BLOCK_TH:
        case MD_BLOCK_TD:
            if (type == MD_BLOCK_TH) l.block_style = kBold | kTableHead;
            if (l.skip_row) break;
            ++l.cells;
            l.table.back().push_back({{}, static_cast<MD_BLOCK_TD_DETAIL*>(detail)->align});
            break;
        case MD_BLOCK_FOOTNOTE_DEF: {
            l.flush();
            const auto id = static_cast<MD_BLOCK_FOOTNOTE_DEF_DETAIL*>(detail)->id;
            const std::string marker = "[" + std::to_string(id) + "] ";
            l.prefixes.push_back({marker, std::string(marker.size(), ' ')});
            break;
        }
        default:
            l.flush();
            break;
    }
    return 0;
}

int leave_block(MD_BLOCKTYPE type, void*, void* user) {
    Layout& l = *static_cast<Layout*>(user);
    switch (type) {
        case MD_BLOCK_QUOTE:
        case MD_BLOCK_ADMONITION:
        case MD_BLOCK_FOOTNOTE_DEF:
            l.flush();
            l.end_folds();
            l.prefixes.pop_back();
            l.gap_wanted = true;
            break;
        case MD_BLOCK_UL:
        case MD_BLOCK_OL:
            l.flush();
            l.tight.pop_back();
            l.numbers.pop_back();
            l.gap_wanted = true;
            break;
        case MD_BLOCK_LI:
            l.flush();
            l.end_folds();
            if (!l.prefixes.back().used) l.emit({});  // empty item still shows its mark
            l.prefixes.pop_back();
            break;
        case MD_BLOCK_CODE:
            l.in_code = false;
            if (l.lang == "math") {
                l.display_math(l.raw);
            } else if (l.lang != "mermaid" || !l.diagram(l.raw)) {
                l.code_block();
                l.gap_wanted = true;
            }
            break;
        case MD_BLOCK_HTML:
            l.in_html = false;
            l.html(l.raw, true);
            break;
        case MD_BLOCK_TABLE:
            l.gap();
            l.table_block();
            if (l.skip_row) l.emit({{"[cut off: table too long to show]", kDim, ""}});
            l.in_table = false;
            l.gap_wanted = true;
            break;
        case MD_BLOCK_THEAD:
            l.header_rows = static_cast<int>(l.table.size());
            break;
        case MD_BLOCK_TH:
        case MD_BLOCK_TD:
            if (!l.skip_row) l.table.back().back().text = std::move(l.text);
            l.text.clear();
            l.block_style = 0;
            break;
        default:
            l.flush();
            l.block_style = 0;
            break;
    }
    return 0;
}

int enter_span(MD_SPANTYPE type, void* detail, void* user) {
    Layout& l = *static_cast<Layout*>(user);
    switch (type) {
        case MD_SPAN_EM: ++l.italic; break;
        case MD_SPAN_STRONG: ++l.bold; break;
        case MD_SPAN_DEL: ++l.strike; break;
        case MD_SPAN_CODE: ++l.code; break;
        case MD_SPAN_A: {
            std::string url = clean(attribute(static_cast<MD_SPAN_A_DETAIL*>(detail)->href));
            url.erase(std::remove_if(url.begin(), url.end(),
                                     [](char c) { return c == '\n' || c == '\t'; }),
                      url.end());
            if (url.size() > 2048) url.clear();  // it is copied into every line of the link
            l.urls.push_back(url);
            break;
        }
        case MD_SPAN_IMG:
            if (!l.in_image++) {
                l.src = attribute(static_cast<MD_SPAN_IMG_DETAIL*>(detail)->src);
                l.alt.clear();
            }
            break;
        case MD_SPAN_LATEXMATH:
        case MD_SPAN_LATEXMATH_DISPLAY:
            l.in_math = true;
            l.raw.clear();
            break;
        case MD_SPAN_FOOTNOTE_REF:
            l.say("[" + std::to_string(static_cast<MD_SPAN_FOOTNOTE_REF_DETAIL*>(detail)->id) +
                  "]");
            break;
        default: break;
    }
    return 0;
}

int leave_span(MD_SPANTYPE type, void*, void* user) {
    Layout& l = *static_cast<Layout*>(user);
    switch (type) {
        case MD_SPAN_EM: --l.italic; break;
        case MD_SPAN_STRONG: --l.bold; break;
        case MD_SPAN_DEL: --l.strike; break;
        case MD_SPAN_CODE: --l.code; break;
        case MD_SPAN_A: l.urls.pop_back(); break;
        case MD_SPAN_IMG:
            if (!--l.in_image) l.image(l.src, l.alt, 0);
            break;
        case MD_SPAN_LATEXMATH:
        case MD_SPAN_LATEXMATH_DISPLAY: {
            if (l.in_image) {
                l.alt += "$" + l.raw + "$";
                l.in_math = false;
                break;
            }
            l.in_math = false;
            if (type == MD_SPAN_LATEXMATH) {  // a line is one cell high: symbols only
                l.say(unicode_math(l.raw));
            } else {
                l.display_math(l.raw);
            }
            break;
        }
        default: break;
    }
    return 0;
}

int on_text(MD_TEXTTYPE type, const MD_CHAR* data, MD_SIZE size, void* user) {
    Layout& l = *static_cast<Layout*>(user);
    const std::string s(data, size);
    if (l.in_code || l.in_html) {
        if (l.in_code) l.restore_tabs(data);
        l.raw += s;
    } else if (l.in_math) {
        // newlines matter in LaTeX: they end a % comment
        l.raw += type == MD_TEXT_SOFTBR || type == MD_TEXT_BR ? "\n" : s;
    } else if (l.in_image) {
        l.alt += type == MD_TEXT_SOFTBR || type == MD_TEXT_BR ? " "
                 : type == MD_TEXT_ENTITY ? decode_entity(s) : s;
    } else if (type == MD_TEXT_SOFTBR) {
        l.say(" ");
    } else if (type == MD_TEXT_BR) {
        l.say("\n");
    } else if (type == MD_TEXT_ENTITY) {
        l.say(decode_entity(s));
    } else if (type == MD_TEXT_HTML) {
        l.html(s, false);
    } else if (type == MD_TEXT_NULLCHAR) {
        l.say("\xEF\xBF\xBD");
    } else {
        l.say(s);
    }
    return 0;
}

}  // namespace

bool read_document(const std::string& path, std::string& out, std::string& error) {
    constexpr std::size_t kMaxDocument = 10 << 20;
    // non-blocking, so that a named pipe nobody writes to cannot hang the open; then no
    // devices: /dev/tty would wait for typing, and a repository can hold a link to it
    const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_NOCTTY);
    std::FILE* file = nullptr;
    struct stat info {};
    std::string content;
    bool ready = fd >= 0 && fstat(fd, &info) == 0 &&
                 (S_ISREG(info.st_mode) || S_ISFIFO(info.st_mode));
    if (ready && S_ISFIFO(info.st_mode)) {
        char first;
        const ssize_t n = read(fd, &first, 1);  // 0: nobody is writing, or not yet
        if (n == 1) content += first;
        pollfd wait{fd, POLLIN, 0};
        if (n == 0) ready = poll(&wait, 1, 5000) > 0;
    }
    if (ready && fcntl(fd, F_SETFL, O_RDONLY) == 0) file = fdopen(fd, "rb");
    if (!file && fd >= 0) close(fd);
    if (file) {  // counted while reading: a pipe has no size to ask for
        char chunk[65536];
        for (std::size_t n; content.size() <= kMaxDocument &&
                            (n = std::fread(chunk, 1, sizeof chunk, file)) > 0;) {
            content.append(chunk, n);
        }
    }
    const bool failed = !file || std::ferror(file);
    if (file) std::fclose(file);
    if (failed || content.size() > kMaxDocument) {
        error = failed ? "cannot read" : "file too large";
        return false;
    }
    error.clear();
    out = std::move(content);
    return true;
}

std::string clean_for_display(const std::string& text) { return clean(text); }

int keep_place(const std::vector<Line>& before, int top, const std::vector<Line>& after) {
    // where each section starts and ends, by line: {section, 0 or 1}
    using Marks = std::map<std::pair<int, int>, int>;
    const auto marks = [](const std::vector<Line>& lines) {
        Marks out;
        for (int i = 0; i < static_cast<int>(lines.size()); ++i) {
            for (const Span& s : lines[i]) {
                if (!s.fold) continue;
                out[{s.fold, 0}] = i;
                out[{s.fold, 1}] = i + s.rows + 1;
            }
        }
        return out;
    };
    const Marks was = marks(before), now = marks(after);
    // hold on to the last start or end at or above the top line that is still there
    int held = -1, place = top, latest = -1;
    for (const auto& [mark, at] : was) {
        if (at > top) continue;
        latest = std::max(latest, at);
        const auto found = now.find(mark);
        if (found != now.end() && at >= held) held = at, place = found->second;
    }
    if (held < 0) return top;
    if (held < latest) return place;  // what the top line was in is gone
    int to = place + (top - held);
    for (const auto& [mark, at] : now) {
        if (at > place && to >= at) to = at - 1;  // do not run past the next one
    }
    return to;
}

std::vector<Line> layout_markdown(const std::string& source, int width,
                                  const ImageSizer& images, const DiagramDrawer& diagrams,
                                  const FoldState& folds) {
    Layout layout;
    layout.images = images;
    layout.diagrams = diagrams;
    layout.fold_state = folds;
    layout.width = std::max(1, width);
    layout.source = source.data();
    layout.source_size = source.size();
    MD_PARSER parser{};
    parser.flags = MD_DIALECT_GITHUB | MD_FLAG_LATEXMATHSPANS;
    parser.enter_block = enter_block;
    parser.leave_block = leave_block;
    parser.enter_span = enter_span;
    parser.leave_span = leave_span;
    parser.text = on_text;
    md_parse(source.data(), static_cast<MD_SIZE>(source.size()), &parser, &layout);
    layout.flush();
    layout.end_folds();
    if (layout.full()) layout.lines.push_back({{"[cut off: too long to show]", kDim, ""}});
    return std::move(layout.lines);
}
