#include "markdown.hpp"
#include "math_layout.hpp"
#include "unicode_math.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <functional>
#include <numeric>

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
        if (!ok || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) {
            utf8(out, 0xFFFD);
            ++i;
            continue;
        }
        i += len;
        if ((c < 0x20 && c != '\n' && c != '\t') || (c >= 0x7F && c <= 0x9F)) continue;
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
struct Piece {
    std::string words;
    bool image = false;
    std::string src, alt;
    int width_px = 0;
};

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

// Word wrap. A word may span several styles; a word wider than the line is split.
std::vector<Line> wrap(const Line& spans, int width) {
    std::vector<Line> out;
    Line line, word, spaces;
    int used = 0;
    const auto new_line = [&] {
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
            for (const std::string& glyph : ftxui::Utf8ToGlyphs(s.text)) {
                if (glyph.empty()) continue;  // second half of a wide character
                const int g = ftxui::string_width(glyph);
                if (used > 0 && used + g > width) new_line();
                add(line, glyph, s.style, s.url);
                used += g;
            }
        }
        word.clear();
        spaces.clear();
    };
    for (const Span& s : spans) {
        for (const char c : s.text) {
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
    bool used = false;
};

struct Cell {
    Line text;
    MD_ALIGN align = MD_ALIGN_DEFAULT;
};

struct Layout {
    int width;
    const char* source = nullptr;
    std::size_t source_size = 0;
    std::vector<Line> lines;
    Line text;  // inline text of the block being read
    std::vector<Prefix> prefixes;
    std::vector<bool> tight;   // one per open list
    std::vector<int> numbers;  // next item number per open list, 0 for bullets
    std::vector<std::string> urls;
    std::vector<std::vector<Cell>> table;
    int header_rows = 0;
    unsigned block_style = 0;
    int bold = 0, italic = 0, strike = 0, code = 0, dim = 0;
    bool in_code = false, in_html = false, in_math = false, gap_wanted = false;
    std::string raw;   // code block, HTML block or formula being collected
    std::string lang;  // of the code block being collected
    ImageSizer images;
    std::string src, alt;  // of the Markdown image being read
    int in_image = 0;
    bool in_table = false;

    unsigned style() const {
        return block_style | (bold ? kBold : 0) | (italic ? kItalic : 0) |
               (strike ? kStrike : 0) | (code ? kCode : 0) | (dim ? kDim : 0) |
               (urls.empty() ? 0 : kLink);
    }

    void say(const std::string& s) {
        add(text, clean(s), style(), urls.empty() ? std::string() : urls.back());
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
            add(line, s, kDim, "");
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

    void emit(const Line& content) {
        Line line = prefix();
        for (const Span& s : content) {
            if (s.copy.empty() && s.image.empty()) {
                add(line, s.text, s.style, s.url);
            } else {
                line.push_back(s);
            }
        }
        lines.push_back(std::move(line));
    }

    // Blank line between blocks, but not between the items of a tight list.
    void gap() {
        if (gap_wanted && !lines.empty() && (tight.empty() || !tight.back())) {
            std::vector<Prefix> saved = prefixes;
            for (Prefix& p : prefixes) p.used = true;
            lines.push_back(prefix());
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
        gap();
        for (const Line& line : wrap(text, room())) emit(line);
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

    // A Mermaid block drawn as a picture, or false to show it as code.
    bool diagram(const std::string& source_text) {
        if (in_table || !images) return false;
        const std::string name = kDiagram + clean(source_text);
        const Size size = images(name, room(), 0);
        if (size.cols <= 0 || size.rows <= 0) return false;
        picture_rows(name, size);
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
            for (Line part : wrap({{unicode_math(cleaned), 0, "", ""}}, std::max(1, room() - 2))) {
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
        for (Piece& piece : read_html(source_html)) {
            std::string words = piece.words;
            if (block) {  // line breaks in the source are only spacing
                const auto first = words.find_first_not_of(" \n\t");
                words = first == std::string::npos
                            ? ""
                            : words.substr(first, words.find_last_not_of(" \n\t") - first + 1);
                std::replace(words.begin(), words.end(), '\n', ' ');
            }
            say(words);
            if (piece.image) image(piece.src, piece.alt, piece.width_px);
        }
        if (block) flush();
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
        code_header(body, boxed);
        std::string row;
        int used = 0;
        const auto put = [&] {
            if (boxed) {
                emit({{"│ ", kDim, ""},
                      {row, kCode, ""},
                      {std::string(inner - used, ' '), 0, ""},
                      {" │", kDim, ""}});
            } else {
                emit({{"  " + row, kCode, ""}});
            }
            row.clear();
            used = 0;
        };
        for (const std::string& glyph : ftxui::Utf8ToGlyphs(body)) {
            if (glyph.empty()) continue;
            if (glyph == "\n") {
                put();
                continue;
            }
            const std::string shown = glyph == "\t" ? "    " : glyph;
            const int w = ftxui::string_width(shown);
            if (used > 0 && used + w > inner) put();
            row += shown;
            used += w;
        }
        put();
        if (boxed) emit({{"╰" + repeat("─", room() - 2) + "╯", kDim, ""}});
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
        for (std::size_t r = 0; r < table.size(); ++r) {
            std::vector<std::vector<Line>> wrapped(columns);
            std::size_t height = 1;
            for (std::size_t c = 0; c < columns; ++c) {
                if (c < table[r].size()) wrapped[c] = wrap(table[r][c].text, widths[c]);
                height = std::max(height, wrapped[c].size());
            }
            for (std::size_t h = 0; h < height; ++h) {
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
            l.prefixes.push_back({"│ ", "│ "});
            if (type == MD_BLOCK_ADMONITION) {
                std::string name =
                    clean(attribute(static_cast<MD_BLOCK_ADMONITION_DETAIL*>(detail)->type));
                for (char& c : name) c = std::toupper(static_cast<unsigned char>(c));
                l.emit({{name, kBold, ""}});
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
            l.prefixes.push_back({marker, std::string(ftxui::string_width(marker), ' ')});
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
            break;
        case MD_BLOCK_TR:
            l.table.emplace_back();
            break;
        case MD_BLOCK_TH:
        case MD_BLOCK_TD:
            if (type == MD_BLOCK_TH) l.block_style = kBold;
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
            l.in_table = false;
            l.gap_wanted = true;
            break;
        case MD_BLOCK_THEAD:
            l.header_rows = static_cast<int>(l.table.size());
            break;
        case MD_BLOCK_TH:
        case MD_BLOCK_TD:
            l.table.back().back().text = std::move(l.text);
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
    std::FILE* file = std::fopen(path.c_str(), "rb");
    std::string content;
    if (file) {  // counted while reading: a pipe or a device has no size to ask for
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

std::vector<Line> layout_markdown(const std::string& source, int width,
                                  const ImageSizer& images) {
    Layout layout;
    layout.images = images;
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
    return std::move(layout.lines);
}
