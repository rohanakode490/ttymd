#include "math_layout.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <string>
#include <vector>

#include <ftxui/screen/string.hpp>

#include "unicode_math.hpp"

namespace {

// Every character used for drawing lives here, so a font that lacks one is a one-line change.
namespace glyph {
constexpr const char* kFracBar = "─";
constexpr const char* kRadical = "√";
constexpr const char* kRootEdge = "│";
constexpr const char* kOverBar = "▁";
constexpr const char* kUnderBar = "▔";
// Tall delimiters, top to bottom: the top piece, the piece repeated between, and the bottom.
struct Tall {
    const char *top, *mid, *bottom;
};
constexpr Tall kParenOpen{"⎛", "⎜", "⎝"}, kParenClose{"⎞", "⎟", "⎠"};
constexpr Tall kSquareOpen{"⎡", "⎢", "⎣"}, kSquareClose{"⎤", "⎥", "⎦"};
constexpr Tall kBraceOpen{"⎧", "⎪", "⎩"}, kBraceClose{"⎫", "⎪", "⎭"};
constexpr Tall kBar{"│", "│", "│"}, kDoubleBar{"║", "║", "║"};
constexpr const char* kBraceMidOpen = "⎨";   // the point of a brace, on the centre row
constexpr const char* kBraceMidClose = "⎬";
}  // namespace glyph

constexpr std::size_t kMaxChars = 4000;  // a document must not make us work without bound
constexpr int kMaxDepth = 24;
constexpr int kMaxNodes = 3000;  // commands and groups; plain characters are bounded by kMaxChars
constexpr int kMaxRows = 40;

struct Failure {};  // the formula cannot be drawn exactly: the caller falls back to one line

// A block of text rows that all have the same display width, and the row on which the main
// line (the `=` sign) sits.
struct Box {
    std::vector<std::string> rows;
    int width = 0;
    int baseline = 0;
    bool empty() const { return rows.empty(); }
};

Box text_box(const std::string& s) {
    if (s.empty()) return {};
    return {{s}, ftxui::string_width(s), 0};
}

Box spaces(int n) { return n > 0 ? text_box(std::string(n, ' ')) : Box{}; }

std::string repeat(const char* glyph, int times) {
    std::string out;
    for (int i = 0; i < times; ++i) out += glyph;
    return out;
}

// A row centred in `width` columns; the odd column goes on the right.
std::string centred(const std::string& row, int row_width, int width) {
    const int left = (width - row_width) / 2;
    return std::string(left, ' ') + row + std::string(width - row_width - left, ' ');
}

// Boxes side by side, baselines aligned, shorter ones padded with spaces.
Box hjoin(const std::vector<Box>& parts) {
    int above = 0, below = 0, width = 0;
    bool any = false;
    for (const Box& b : parts) {
        if (b.empty()) continue;
        any = true;
        above = std::max(above, b.baseline);
        below = std::max(below, static_cast<int>(b.rows.size()) - 1 - b.baseline);
        width += b.width;
    }
    if (!any) return {};
    const int height = above + below + 1;
    if (height > kMaxRows) throw Failure{};
    Box out;
    out.width = width;
    out.baseline = above;
    out.rows.assign(height, "");
    for (const Box& b : parts) {
        if (b.empty()) continue;
        const int top = above - b.baseline;
        for (int r = 0; r < height; ++r) {
            const int i = r - top;
            out.rows[r] += i >= 0 && i < static_cast<int>(b.rows.size())
                               ? b.rows[i]
                               : std::string(b.width, ' ');
        }
    }
    return out;
}

// Scripts that sit beside the base, on rows above and below it, in the columns after the base.
Box beside(const Box& base, const Box& up, const Box& down) {
    const int extra = std::max(up.width, down.width);
    Box out;
    out.width = base.width + extra;
    out.baseline = static_cast<int>(up.rows.size()) + base.baseline;
    for (const std::string& row : up.rows) {
        out.rows.push_back(std::string(base.width, ' ') + row + std::string(extra - up.width, ' '));
    }
    for (const std::string& row : base.rows) out.rows.push_back(row + std::string(extra, ' '));
    for (const std::string& row : down.rows) {
        out.rows.push_back(std::string(base.width, ' ') + row + std::string(extra - down.width, ' '));
    }
    if (out.rows.size() > static_cast<std::size_t>(kMaxRows)) throw Failure{};
    return out;
}

// Limits centred above and below an operator.
Box stacked(const Box& op, const Box& up, const Box& down) {
    const int width = std::max({op.width, up.width, down.width});
    Box out;
    out.width = width;
    out.baseline = static_cast<int>(up.rows.size()) + op.baseline;
    for (const std::string& row : up.rows) out.rows.push_back(centred(row, up.width, width));
    for (const std::string& row : op.rows) out.rows.push_back(centred(row, op.width, width));
    for (const std::string& row : down.rows) out.rows.push_back(centred(row, down.width, width));
    if (out.rows.size() > static_cast<std::size_t>(kMaxRows)) throw Failure{};
    return out;
}

// The small-letter form of a one-row script box, if every character has one.
std::optional<std::string> small_form(const Box& b, bool super) {
    if (b.empty()) return std::string();
    if (b.rows.size() != 1) return std::nullopt;
    return math_script(b.rows[0], super);
}

// A script inside a script: small form if there is one, else `^c` or `^(...)`.
std::string marked_script(const Box& b, bool super) {
    if (b.empty()) return "";
    if (b.rows.size() != 1) throw Failure{};  // a script of several rows has no one-line form
    if (const auto small = math_script(b.rows[0], super)) return *small;
    const std::string mark = super ? "^" : "_";
    return ftxui::string_width(b.rows[0]) > 1 ? mark + "(" + b.rows[0] + ")" : mark + b.rows[0];
}

enum class Fence { None, Paren, Square, Brace, Bar, DoubleBar, Angle };
struct Delim {
    Fence fence = Fence::None;
    bool closing = false;
};

std::string plain_fence(const Delim& d) {
    switch (d.fence) {
        case Fence::Paren: return d.closing ? ")" : "(";
        case Fence::Square: return d.closing ? "]" : "[";
        case Fence::Brace: return d.closing ? "}" : "{";
        case Fence::Bar: return "|";
        case Fence::DoubleBar: return "‖";
        case Fence::Angle: return d.closing ? "⟩" : "⟨";
        case Fence::None: break;
    }
    return "";
}

// The pieces of a delimiter that spans `h` rows. One row is the plain character. What cannot
// be drawn exactly (a tall angle bracket, a brace of even height from 4 up) is a failure.
std::vector<std::string> fence_rows(const Delim& d, int h) {
    if (h == 1) return {plain_fence(d)};
    glyph::Tall pieces{};
    switch (d.fence) {
        case Fence::Paren: pieces = d.closing ? glyph::kParenClose : glyph::kParenOpen; break;
        case Fence::Square: pieces = d.closing ? glyph::kSquareClose : glyph::kSquareOpen; break;
        case Fence::Brace: pieces = d.closing ? glyph::kBraceClose : glyph::kBraceOpen; break;
        case Fence::Bar: pieces = glyph::kBar; break;
        case Fence::DoubleBar: pieces = glyph::kDoubleBar; break;
        default: throw Failure{};
    }
    std::vector<std::string> rows(h, pieces.mid);
    rows.front() = pieces.top;
    rows.back() = pieces.bottom;
    if (d.fence == Fence::Brace && h > 2) {
        if (h % 2 == 0) throw Failure{};
        rows[h / 2] = d.closing ? glyph::kBraceMidClose : glyph::kBraceMidOpen;
    }
    return rows;
}

Box fence_box(const Delim& d, int h, int baseline) {
    Box b;
    b.rows = fence_rows(d, h);
    b.width = ftxui::string_width(b.rows[0]);
    b.baseline = baseline;
    return b;
}

enum class Align { Left, Centre, Right };

// A cell widened to its column; the odd column of a centred cell goes on the right.
Box padded(Box b, int width, Align align) {
    if (b.empty()) b = Box{{""}, 0, 0};
    const int extra = width - b.width;
    const int left = align == Align::Left ? 0 : align == Align::Right ? extra : extra / 2;
    for (std::string& row : b.rows) row = std::string(left, ' ') + row + std::string(extra - left, ' ');
    b.width = width;
    return b;
}

// How an item spaces itself from its neighbours, as in TeX.
enum class Kind { Ord, Bin, Rel, Punct, Open, Close, Func, Big };
enum class Style { Display, Script };

struct Item {
    Box box;
    Kind kind = Kind::Ord;
    bool skip = false;    // a command that draws nothing
    bool limits = false;  // big operators and lim/max/min: scripts go above and below
    Box sup, sub;         // scripts waiting to be placed
    bool has_sup = false, has_sub = false;
};

Kind kind_of(const std::string& g) {
    static const std::set<std::string> relations{"=", "<", ">", "≤", "≥", "≠", "≈", "≡", "∼",
                                                 "∝", "∈", "∉", "⊂", "⊆", "⊃", "⊇", "→", "←",
                                                 "↔", "⇒", "⇐", "⇔", "↦", "≪", "≫"};
    static const std::set<std::string> binary{"+", "-", "±", "∓", "×", "÷", "·", "∗",
                                              "∘", "∧", "∨", "∩", "∪", "⊕", "⊗"};
    if (relations.count(g)) return Kind::Rel;
    if (binary.count(g)) return Kind::Bin;
    if (g == "," || g == ";") return Kind::Punct;
    if (g == "(" || g == "[" || g == "{" || g == "⟨") return Kind::Open;
    if (g == ")" || g == "]" || g == "}" || g == "⟩") return Kind::Close;
    return Kind::Ord;
}

// Spacing between items: a space on each side of relations and binary operators, a space after
// a comma, after a big operator and after a function name (except before a bracket). A binary
// operator that starts a group or follows another operator is unary and takes no space. Scripts
// are drawn tight.
Box join_items(const std::vector<Item>& items, Style style, bool lead_rel_space) {
    std::vector<Box> parts;
    Kind prev = Kind::Ord;
    for (std::size_t i = 0; i < items.size(); ++i) {
        Kind kind = items[i].kind;
        if (kind == Kind::Bin && (i == 0 || prev == Kind::Bin || prev == Kind::Rel ||
                                  prev == Kind::Punct || prev == Kind::Open ||
                                  prev == Kind::Big || prev == Kind::Func)) {
            kind = Kind::Ord;
        }
        bool space = false;
        if (style == Style::Display) {
            if (i > 0) {
                space = kind == Kind::Rel || kind == Kind::Bin || prev == Kind::Rel ||
                        prev == Kind::Bin || prev == Kind::Punct || prev == Kind::Big ||
                        (prev == Kind::Func && kind != Kind::Open);
            } else {
                space = lead_rel_space && kind == Kind::Rel;
            }
        }
        if (space) parts.push_back(spaces(1));
        parts.push_back(items[i].box);
        prev = kind;
    }
    return hjoin(parts);
}

int utf8_length(unsigned char lead) {
    if (lead < 0x80) return 1;
    if (lead >= 0xF0) return 4;
    if (lead >= 0xE0) return 3;
    return 2;
}

// No control characters, C0 or C1 (a document must not smuggle terminal codes through us), and
// valid UTF-8.
bool clean_text(const std::string& s) {
    for (std::size_t i = 0; i < s.size();) {
        const unsigned char c = s[i];
        if ((c < 0x20 && c != '\n' && c != '\t' && c != '\r') || c == 0x7f) return false;
        if (c >= 0x80 && (c < 0xC2 || c > 0xF4)) return false;
        const int n = utf8_length(c);
        if (i + n > s.size()) return false;
        if (c == 0xC2 && static_cast<unsigned char>(s[i + 1]) < 0xA0) return false;  // C1 controls
        for (int k = 1; k < n; ++k) {
            if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
        }
        i += n;
    }
    return true;
}

struct Parser {
    const std::string& s;
    std::size_t at = 0;
    int nodes = 0;

    void count() {
        if (++nodes > kMaxNodes) throw Failure{};
    }

    // Source spaces mean nothing in math; `%` starts a comment.
    void skip_space() {
        while (at < s.size()) {
            const char c = s[at];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++at;
            } else if (c == '%') {
                while (at < s.size() && s[at] != '\n') ++at;
            } else {
                break;
            }
        }
    }

    // The name of the command whose backslash is at `pos - 1`: letters, or one character.
    std::string name_at(std::size_t pos) const {
        if (pos >= s.size()) return "";
        if (std::isalpha(static_cast<unsigned char>(s[pos]))) {
            std::size_t end = pos;
            while (end < s.size() && std::isalpha(static_cast<unsigned char>(s[end]))) ++end;
            return s.substr(pos, end - pos);
        }
        return s.substr(pos, utf8_length(static_cast<unsigned char>(s[pos])));
    }

    // Items up to a closing brace, `&`, `\\`, `\right`, `\end` or the end. The stop is left unread.
    std::vector<Item> items(int depth, Style style) {
        if (depth > kMaxDepth) throw Failure{};
        std::vector<Item> out;
        for (;;) {
            skip_space();
            if (at >= s.size() || s[at] == '}' || s[at] == '&') break;
            if (s[at] == '\\') {
                const std::string name = name_at(at + 1);
                if (name == "\\" || name == "right" || name == "end") break;
            }
            if (s[at] == '^' || s[at] == '_') {
                if (out.empty()) out.emplace_back();  // a script with no base: an empty one
                attach_script(out.back(), depth);
                continue;
            }
            Item it = atom(depth, style);
            if (!it.skip) out.push_back(std::move(it));
        }
        for (Item& it : out) place_scripts(it, style);
        return out;
    }

    // Reads `^x` or `_x` after the base. A second script of the same kind is an error, as in TeX.
    void attach_script(Item& base, int depth) {
        count();
        const bool super = s[at] == '^';
        ++at;
        Box content = arg(depth + 1, Style::Script);
        bool& seen = super ? base.has_sup : base.has_sub;
        if (seen) throw Failure{};
        seen = true;
        (super ? base.sup : base.sub) = std::move(content);
    }

    // Puts an item's waiting scripts into its box: inline where they have a small form,
    // otherwise on rows. Inside a script nothing ever adds rows.
    void place_scripts(Item& it, Style style) {
        if (it.sup.empty() && it.sub.empty()) return;
        const Box base = it.box.empty() ? Box{{""}, 0, 0} : it.box;
        if (style == Style::Script) {
            if (base.rows.size() != 1) throw Failure{};
            it.box = text_box(base.rows[0] + marked_script(it.sub, false) +
                              marked_script(it.sup, true));
        } else if (it.limits) {
            it.box = stacked(base, it.sup, it.sub);
        } else {
            const auto down = small_form(it.sub, false);
            const auto up = small_form(it.sup, true);
            if (base.rows.size() == 1 && down && up) {
                it.box = text_box(base.rows[0] + *down + *up);
            } else {
                it.box = beside(base, it.sup, it.sub);
            }
        }
        it.sup = it.sub = Box{};
    }

    // After the opening brace: the group's content, through its closing brace.
    Box group(int depth, Style style) {
        count();
        std::vector<Item> v = items(depth + 1, style);
        if (at >= s.size() || s[at] != '}') throw Failure{};  // unterminated
        ++at;
        return join_items(v, style, false);
    }

    // The raw text of a braced argument, as `\text` shows it.
    std::string raw_group() {
        skip_space();
        if (at >= s.size()) throw Failure{};
        if (s[at] != '{') {
            const std::string one = s.substr(at, utf8_length(static_cast<unsigned char>(s[at])));
            at += one.size();
            return one;
        }
        ++at;
        std::string out;
        int open = 1;
        while (at < s.size()) {
            const char c = s[at++];
            if (c == '{') ++open;
            if (c == '}' && --open == 0) return out;
            out += (c == '\n' || c == '\t' || c == '\r') ? ' ' : c;
        }
        throw Failure{};
    }

    Item atom(int depth, Style style) {
        const char c = s[at];
        if (c == '{') {
            ++at;
            Item it;
            it.box = group(depth, style);
            return it;
        }
        if (c == '\\') return command(depth, style);
        Item it;
        if (c == '~') {
            ++at;
            it.box = spaces(1);
            return it;
        }
        const std::string g = s.substr(at, utf8_length(static_cast<unsigned char>(c)));
        at += g.size();
        it.box = text_box(g);
        it.kind = kind_of(g);
        return it;
    }

    // A command argument: a braced group or a single item.
    Box arg(int depth, Style style) {
        skip_space();
        if (at >= s.size() || s[at] == '}' || s[at] == '&' || s[at] == '^' || s[at] == '_') {
            throw Failure{};
        }
        if (s[at] == '{') {
            ++at;
            return group(depth, style);
        }
        return atom(depth, style).box;
    }

    // Numerator over denominator with a bar one column wider than the wider side on each end.
    Box fraction(int depth, Style style) {
        const Box num = arg(depth + 1, style);
        const Box den = arg(depth + 1, style);
        const int width = std::max(num.width, den.width) + 2;
        Box out;
        out.width = width;
        out.baseline = static_cast<int>(num.rows.size());
        for (const std::string& row : num.rows) out.rows.push_back(centred(row, num.width, width));
        out.rows.push_back(repeat(glyph::kFracBar, width));
        for (const std::string& row : den.rows) out.rows.push_back(centred(row, den.width, width));
        if (out.rows.size() > static_cast<std::size_t>(kMaxRows)) throw Failure{};
        return out;
    }

    // A radical on the radicand's last row (a tall edge above it), an overbar over the top, and
    // the index, if any, small in the corner.
    Box root(int depth, Style style) {
        skip_space();
        std::string index;
        if (at < s.size() && s[at] == '[') {
            const std::size_t close = s.find(']', at);
            if (close == std::string::npos) throw Failure{};
            const auto small = math_script(s.substr(at + 1, close - at - 1), true);
            if (!small) throw Failure{};  // an index we cannot draw small
            index = *small;
            at = close + 1;
        }
        Box body = arg(depth + 1, style);
        if (body.empty()) body = Box{{""}, 0, 0};
        const int lead = std::max(1, ftxui::string_width(index));
        Box out;
        out.width = lead + body.width;
        out.baseline = body.baseline + 1;
        out.rows.push_back(index + std::string(lead - ftxui::string_width(index), ' ') +
                           repeat(glyph::kOverBar, body.width));
        for (std::size_t i = 0; i < body.rows.size(); ++i) {
            const bool last = i + 1 == body.rows.size();
            out.rows.push_back(std::string(lead - 1, ' ') +
                               (last ? glyph::kRadical : glyph::kRootEdge) + body.rows[i]);
        }
        if (out.rows.size() > static_cast<std::size_t>(kMaxRows)) throw Failure{};
        return out;
    }

    // \overline \underline and the accents. On a single letter an accent is a combining
    // character; on anything longer it is a small glyph centred on the row above.
    Box decorated(const std::string& name, int depth, Style style) {
        Box body = arg(depth + 1, style);
        if (body.empty()) return body;
        const auto above = [&](const std::string& mark) {
            Box out = body;
            out.rows.insert(out.rows.begin(), centred(mark, ftxui::string_width(mark), body.width));
            ++out.baseline;
            return out;
        };
        if (name == "underline") {
            body.rows.push_back(repeat(glyph::kUnderBar, body.width));
            return body;
        }
        if (name == "overline") return above(repeat(glyph::kOverBar, body.width));

        static const std::map<std::string, std::pair<std::string, std::string>> accents{
            {"hat", {"^", "\u0302"}}, {"vec", {"→", "\u20D7"}}, {"dot", {"·", "\u0307"}},
            {"tilde", {"~", "\u0303"}}, {"bar", {"", "\u0304"}}};
        const auto& [small, combining] = accents.at(name);
        std::size_t letters = 0;
        if (body.rows.size() == 1) {
            for (const std::string& g : ftxui::Utf8ToGlyphs(body.rows[0])) letters += !g.empty();
        }
        if (letters == 1) return text_box(body.rows[0] + combining);
        return above(name == "bar" ? repeat(glyph::kOverBar, body.width) : small);
    }

    static Item space_item(int n) {
        Item it;
        it.box = spaces(n);
        return it;
    }

    static Item skipped() {
        Item it;
        it.skip = true;
        return it;
    }

    // The delimiter after \left or \right: ( ) [ ] \{ \} | \| \langle \rangle, or `.` for none.
    Delim read_delim() {
        skip_space();
        if (at >= s.size()) throw Failure{};
        const char c = s[at];
        if (c == '.') {
            ++at;
            return {};
        }
        if (c == '(' || c == ')') return ++at, Delim{Fence::Paren, c == ')'};
        if (c == '[' || c == ']') return ++at, Delim{Fence::Square, c == ']'};
        if (c == '|') return ++at, Delim{Fence::Bar, false};
        if (c != '\\') throw Failure{};
        const std::string name = name_at(at + 1);
        at += 1 + name.size();
        if (name == "{" || name == "}") return Delim{Fence::Brace, name == "}"};
        if (name == "|") return Delim{Fence::DoubleBar, false};
        if (name == "langle" || name == "rangle") return Delim{Fence::Angle, name == "rangle"};
        throw Failure{};
    }

    // \left X ... \right Y, after the backslash and the name `left`.
    Box delimited(int depth, Style style) {
        count();
        const Delim left = read_delim();
        const std::vector<Item> inside = items(depth + 1, style);
        if (at >= s.size() || s[at] != '\\' || name_at(at + 1) != "right") throw Failure{};
        at += 1 + 5;
        const Delim right = read_delim();
        Box body = join_items(inside, style, false);
        if (body.empty()) body = Box{{""}, 0, 0};
        const int h = static_cast<int>(body.rows.size());
        std::vector<Box> parts;
        if (left.fence != Fence::None) parts.push_back(fence_box(left, h, body.baseline));
        parts.push_back(body);
        if (right.fence != Fence::None) parts.push_back(fence_box(right, h, body.baseline));
        return hjoin(parts);
    }

    // \begin{env} ... \end{env}, after the name `begin`: a grid of cells, laid out by kind.
    Box environment(int depth, Style style) {
        count();
        const std::string env = raw_group();
        static const std::set<std::string> known{"matrix", "pmatrix", "bmatrix", "vmatrix",
                                                 "Vmatrix", "cases", "aligned", "align*", "split"};
        if (!known.count(env)) throw Failure{};

        std::vector<std::vector<std::vector<Item>>> grid(1);
        for (;;) {
            count();  // every cell counts, so thousands of `&` stop early
            grid.back().push_back(items(depth + 1, style));
            skip_space();
            if (at >= s.size()) throw Failure{};  // no \end
            if (s[at] == '&') {
                ++at;
                continue;
            }
            if (s[at] != '\\') throw Failure{};  // a stray closing brace
            const std::string name = name_at(at + 1);
            if (name == "\\") {
                at += 2;
                grid.emplace_back();
                continue;
            }
            if (name != "end") throw Failure{};  // \right with no \left
            at += 1 + 3;
            if (raw_group() != env) throw Failure{};
            break;
        }
        if (grid.size() > 1 && grid.back().size() == 1 && grid.back()[0].empty()) grid.pop_back();

        const bool aligned = env == "aligned" || env == "align*" || env == "split";
        const bool cases = env == "cases";
        std::vector<std::vector<Box>> cells(grid.size());
        std::size_t columns = 0;
        bool any = false;
        for (std::size_t r = 0; r < grid.size(); ++r) {
            columns = std::max(columns, grid[r].size());
            for (std::size_t c = 0; c < grid[r].size(); ++c) {
                // in aligned blocks a relation that starts a left-aligned cell keeps its space
                cells[r].push_back(join_items(grid[r][c], style, aligned && c % 2 == 1));
                any = any || !cells[r].back().empty();
            }
        }
        if (!any) throw Failure{};
        std::vector<int> column_width(columns, 0);
        for (const auto& row : cells) {
            for (std::size_t c = 0; c < row.size(); ++c) {
                column_width[c] = std::max(column_width[c], row[c].width);
            }
        }

        Box body;
        for (const auto& row : cells) {
            std::vector<Box> parts;
            for (std::size_t c = 0; c < columns; ++c) {
                const int gap = c == 0 ? 0 : aligned ? (c % 2 == 0 ? 2 : 0) : 2;
                if (gap) parts.push_back(spaces(gap));
                const Align align = cases ? Align::Left
                                    : aligned ? (c % 2 == 0 ? Align::Right : Align::Left)
                                              : Align::Centre;
                parts.push_back(padded(c < row.size() ? row[c] : Box{}, column_width[c], align));
            }
            const Box line = hjoin(parts);
            body.width = line.width;
            body.rows.insert(body.rows.end(), line.rows.begin(), line.rows.end());
            if (body.rows.size() > static_cast<std::size_t>(kMaxRows)) throw Failure{};
        }
        body.baseline = (static_cast<int>(body.rows.size()) - 1) / 2;

        Delim fence;
        if (env == "pmatrix") fence.fence = Fence::Paren;
        if (env == "bmatrix") fence.fence = Fence::Square;
        if (env == "vmatrix") fence.fence = Fence::Bar;
        if (env == "Vmatrix") fence.fence = Fence::DoubleBar;
        const int h = static_cast<int>(body.rows.size());
        std::vector<Box> parts;
        if (cases) {
            parts = {fence_box({Fence::Brace, false}, h, body.baseline), spaces(1), body};
        } else if (fence.fence != Fence::None) {
            Delim closing = fence;
            closing.closing = true;
            parts = {fence_box(fence, h, body.baseline), spaces(1), body, spaces(1),
                     fence_box(closing, h, body.baseline)};
        } else {
            parts = {body};
        }
        return hjoin(parts);
    }

    Item command(int depth, Style style) {
        count();
        ++at;  // the backslash
        if (at >= s.size()) return skipped();
        const std::string name = name_at(at);
        at += name.size();

        if (name == "," || name == ";" || name == ":" || name == " ") return space_item(1);
        if (name == "!") return skipped();
        if (name == "quad") return space_item(2);
        if (name == "qquad") return space_item(4);
        if (name == "limits" || name == "nolimits" || name == "displaystyle" ||
            name == "textstyle" || name == "scriptstyle") {
            return skipped();
        }

        Item it;
        if (name == "text" || name == "textrm" || name == "textbf" || name == "textit") {
            it.box = text_box(raw_group());
            return it;
        }
        if (name == "mathrm" || name == "mathbf" || name == "mathit" || name == "mathcal" ||
            name == "mathsf" || name == "operatorname" || name == "boldsymbol") {
            skip_space();
            if (at >= s.size()) throw Failure{};
            it.box = s[at] == '{' ? (++at, group(depth, style)) : atom(depth, style).box;
            return it;
        }
        if (name == "mathbb") {
            const std::string letter = raw_group();
            static const std::map<std::string, std::string> sets{
                {"N", "ℕ"}, {"Z", "ℤ"}, {"Q", "ℚ"}, {"R", "ℝ"}, {"C", "ℂ"}};
            const auto found = sets.find(letter);
            it.box = text_box(found == sets.end() ? letter : found->second);
            return it;
        }

        if (name == "frac" || name == "dfrac" || name == "tfrac") {
            it.box = fraction(depth, style);
            return it;
        }
        if (name == "sqrt") {
            it.box = root(depth, style);
            return it;
        }
        if (name == "left") {
            it.box = delimited(depth, style);
            return it;
        }
        if (name == "begin") {
            it.box = environment(depth, style);
            return it;
        }
        if (name == "overline" || name == "underline" || name == "hat" || name == "vec" ||
            name == "dot" || name == "tilde" || name == "bar") {
            it.box = decorated(name, depth, style);
            return it;
        }

        // a command that is one character: \{ \} \| \$ \% ...
        if (!std::isalpha(static_cast<unsigned char>(name[0]))) {
            const std::string shown = name == "|" ? "‖" : name;
            it.box = text_box(shown);
            it.kind = kind_of(shown);
            return it;
        }

        static const std::set<std::string> functions{"sin", "cos", "tan", "log", "ln",
                                                     "exp", "det", "lim", "max", "min",
                                                     "sup", "inf"};
        if (functions.count(name)) {
            it.box = text_box(name);
            it.kind = Kind::Func;
            it.limits = name == "lim" || name == "max" || name == "min" || name == "sup" ||
                        name == "inf";
            return it;
        }
        if (const auto symbol = math_symbol(name)) {
            it.box = text_box(*symbol);
            static const std::set<std::string> big{"∑", "∏", "∫", "∮", "⋃", "⋂"};
            it.kind = big.count(*symbol) ? Kind::Big : kind_of(*symbol);
            it.limits = *symbol == "∑" || *symbol == "∏" || *symbol == "⋃" || *symbol == "⋂";
            return it;
        }

        // unknown: written as it came, so no content is lost
        skip_space();
        const bool word_follows =
            at < s.size() && (std::isalnum(static_cast<unsigned char>(s[at])) || s[at] == '{' ||
                              s[at] == '\\');
        it.box = text_box("\\" + name + (word_follows ? " " : ""));
        return it;
    }

    Box top() {
        std::vector<Item> all;
        for (;;) {
            std::vector<Item> chunk = items(0, Style::Display);
            for (Item& it : chunk) all.push_back(std::move(it));
            skip_space();
            if (at >= s.size()) break;
            if (s[at] == '}') {  // a stray closing brace is skipped
                ++at;
                continue;
            }
            throw Failure{};  // `&`, `\\`, `\right` or `\end` outside their construct
        }
        return join_items(all, Style::Display, false);
    }
};

}  // namespace

std::vector<std::string> layout_math(const std::string& tex, int max_width) {
    if (tex.size() > kMaxChars || !clean_text(tex)) return {};
    try {
        Parser parser{tex};
        const Box box = parser.top();
        if (box.empty() || box.width == 0 || box.width > max_width) return {};
        return box.rows;
    } catch (...) {  // Failure, or running out of memory: either way, no drawing
        return {};
    }
}
