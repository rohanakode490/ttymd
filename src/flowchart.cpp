// The text is untrusted: everything is bounded and nothing recurses with the document.
//
// Layout: nodes get ranks (longest path, cycles turned around for this), long edges get a
// stand-in on every rank between, and subgraphs are laid out inside out as rigid blocks.
// Edges run down their own column, along their own track between two ranks, and down again,
// so two lines only ever meet by crossing.
#include "flowchart.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <tuple>

#include <ftxui/screen/string.hpp>

namespace {

constexpr std::size_t kSource = 4000, kArrows = 100, kNodes = 200, kGroups = 20,
                      kVertices = 600, kCells = 250'000;

// ---------------------------------------------------------------- parsing

struct Open {
    int group;
    std::vector<int> mentioned;
};

// Whether any code point of `text` passes `test`.
bool holds(const std::string& text, bool (*test)(unsigned)) {
    unsigned c = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const unsigned char b = text[i];
        c = (b & 0xC0) == 0x80 ? (c << 6) | (b & 0x3F)
            : b < 0x80         ? b
                               : b & (b >= 0xF0 ? 0x07 : b >= 0xE0 ? 0x0F : 0x1F);
        const bool last = i + 1 == text.size() || (text[i + 1] & 0xC0) != 0x80;
        if (last && test(c)) return true;
    }
    return false;
}

// Spaces other than the ASCII ones: in a name they would pass for none.
bool wide_space(unsigned c) {
    return c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
           c == 0x202F || c == 0x205F || c == 0x3000;
}

// Characters nobody sees, or whose width terminals disagree about.
bool hidden(unsigned c) {
    return c == 0xAD || c == 0x34F || c == 0x61C || c == 0x180E || (c >= 0x200B && c <= 0x200F) ||
           (c >= 0x2028 && c <= 0x202E) || (c >= 0x2060 && c <= 0x2069) ||
           (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF;
}

// One statement of a flowchart. Anything not listed here fails.
class Statement {
public:
    Statement(const std::string& line, std::size_t& at, Flowchart& chart,
              std::vector<Open>& open)
        : line_(line), at_(at), chart_(chart), open_(open) {}

    bool read() {
        std::vector<int> from = group();
        if (from.empty()) return false;
        while (true) {
            space();
            if (at_ == line_.size() || line_[at_] == ';') return true;
            FlowEdge edge;
            if (!link(edge)) return false;
            const std::vector<int> to = group();
            if (to.empty() || chart_.edges.size() + from.size() * to.size() > kArrows) return false;
            for (const int a : from) {
                for (const int b : to) {
                    edge.from = a, edge.to = b;
                    chart_.edges.push_back(edge);
                }
            }
            from = to;
        }
    }

    // Text that cannot be mistaken for syntax, without the space around it.
    static bool label(std::string& text) {
        const auto first = text.find_first_not_of(" \t\r"), last = text.find_last_not_of(" \t\r");
        if (first == std::string::npos) return false;
        text = text.substr(first, last - first + 1);
        std::replace(text.begin(), text.end(), '\t', ' ');
        if (text.find_first_of("[]{}|\";&") != std::string::npos) return false;
        for (const char* syntax : {"--", "==", "-.", ".-", ":::"}) {
            if (text.find(syntax) != std::string::npos) return false;
        }
        return !holds(text, hidden);
    }

    // The lines of a label, split at <br>.
    static std::vector<std::string> lines(std::string text) {
        std::vector<std::string> out;
        for (std::size_t at = 0; (at = text.find("<br", at)) != std::string::npos;) {
            std::size_t end = at + 3;
            while (end < text.size() && (text[end] == ' ' || text[end] == '/')) ++end;
            if (end == text.size() || text[end] != '>') {
                at = end;
                continue;
            }
            out.push_back(text.substr(0, at));
            text.erase(0, end + 1);
            at = 0;
        }
        out.push_back(text);
        return out;
    }

private:
    void space() {
        while (at_ < line_.size() && std::isspace(static_cast<unsigned char>(line_[at_]))) ++at_;
    }

    bool take(const std::string& what) {
        if (line_.compare(at_, what.size(), what) != 0) return false;
        at_ += what.size();
        return true;
    }

    bool word(std::string& out) {
        const std::size_t start = at_;
        while (at_ < line_.size()) {
            const unsigned char c = line_[at_];
            if (!std::isalnum(c) && c != '_' && c < 0x80) break;
            ++at_;
        }
        out = line_.substr(start, at_ - start);
        return at_ > start && !holds(out, wide_space) && !holds(out, hidden);
    }

    int node(const std::string& id) {
        std::size_t n = 0;
        while (n < chart_.nodes.size() && chart_.nodes[n].id != id) ++n;
        if (n == chart_.nodes.size()) {
            if (n == kNodes) return -1;
            chart_.nodes.push_back({id, {id}, -1});
        }
        if (!open_.empty()) open_.back().mentioned.push_back(static_cast<int>(n));
        return static_cast<int>(n);
    }

    // Nodes joined with &. Empty on failure.
    std::vector<int> group() {
        std::vector<int> out;
        while (out.size() <= kArrows) {
            space();
            std::string id, style;
            if (!word(id)) return {};
            // Mermaid takes none of these as a name
            for (const char* keyword :
                 {"style", "class", "classDef", "linkStyle", "click", "end", "subgraph"}) {
                if (id == keyword) return {};
            }
            const int n = node(id);
            if (n < 0 || !shape(chart_.nodes[n])) return {};
            out.push_back(n);
            if (take(":::") && !word(style)) return {};
            space();
            if (!take("&")) return out;
        }
        return {};
    }

    // Text drawings show every shape as a box; pictures use `FlowNode::shape`.
    bool shape(FlowNode& node) {
        static constexpr const char* shapes[][2] = {
            {"(((", ")))"}, {"((", "))"}, {"([", "])"}, {"[(", ")]"}, {"[[", "]]"},
            {"{{", "}}"},   {"[", "]"},   {"(", ")"},   {"{", "}"},   {">", "]"}};
        for (const auto& [open, close] : shapes) {
            if (!take(open)) continue;
            const bool quoted = take("\"");
            const std::string end = quoted ? "\"" + std::string(close) : std::string(close);
            const std::size_t stop = line_.find(end, at_);
            if (stop == std::string::npos) return false;
            std::string text = line_.substr(at_, stop - at_);
            at_ = stop + end.size();
            // [/slanted/] and [\slanted\]: the slashes are the shape
            const auto slash = [](char c) { return c == '/' || c == '\\'; };
            if (!quoted && std::string(open) == "[" && text.size() > 2 && slash(text.front()) &&
                slash(text.back())) {
                text = text.substr(1, text.size() - 2);
            }
            if (!label(text)) return false;
            node.text = lines(text);
            const std::string mark = open;
            node.shape = mark == "[" || mark == "[[" || mark == "{{" || mark == ">" ? '['
                         : mark == "("                                            ? '('
                         : mark == "(["                                           ? 's'
                         : mark == "[("                                           ? 'd'
                         : mark == "{"                                            ? '{'
                                                                                  : 'o';
            return true;
        }
        return true;
    }

    // An arrow, with its label if it has one.
    bool link(FlowEdge& edge) {
        const auto kind = [&](const std::string& arrow) {
            edge.line = arrow[0] == '=' ? '=' : arrow.find('.') != std::string::npos ? '.' : '-';
            edge.head_to = arrow.back() == '>';
            edge.head_from = arrow.front() == '<';
        };
        static constexpr const char* inline_forms[][3] = {
            {"-- ", "-->", "-->"}, {"-. ", ".->", "-.->"}, {"== ", "==>", "==>"}};
        for (const auto& [open, close, arrow] : inline_forms) {
            if (!take(open)) continue;
            const std::size_t stop = line_.find(close, at_);
            if (stop == std::string::npos) return false;
            edge.label = line_.substr(at_, stop - at_);
            at_ = stop + std::string(close).size();
            kind(arrow);
            // a longer arrow would leave its start in the label
            if (!edge.label.empty() && (edge.label.back() == '-' || edge.label.back() == '=')) {
                return false;
            }
            return one_line(edge.label);
        }
        for (const char* arrow : {"<-->", "-.->", "==>", "-->", "---"}) {
            if (!take(arrow)) continue;
            kind(arrow);
            if (at_ < line_.size() && (line_[at_] == '-' || line_[at_] == '>')) return false;
            // ---o and ---x are other arrows, not the start of a name
            if (!edge.head_to && at_ < line_.size() && (line_[at_] == 'o' || line_[at_] == 'x')) {
                return false;
            }
            space();
            if (!take("|")) return true;
            const std::size_t stop = line_.find('|', at_);
            if (stop == std::string::npos) return false;
            edge.label = line_.substr(at_, stop - at_);
            at_ = stop + 1;
            return one_line(edge.label);
        }
        return false;
    }

    // An edge label: quotes dropped, on one line, and none if there is nothing to see.
    static bool one_line(std::string& text) {
        const auto first = text.find_first_not_of(" \t"), last = text.find_last_not_of(" \t\r");
        if (first < last && last != std::string::npos && text[first] == '"' && text[last] == '"') {
            text = text.substr(first + 1, last - first - 1);
        }
        if (!label(text)) return false;
        const std::vector<std::string> parts = lines(text);
        text = parts[0];
        for (std::size_t i = 1; i < parts.size(); ++i) text += ' ' + parts[i];
        text.erase(text.find_last_not_of(' ') + 1);
        text.erase(0, text.find_first_not_of(' '));
        if (!holds(text, [](unsigned c) { return c != ' ' && !wide_space(c); })) text.clear();
        return true;
    }

    const std::string& line_;
    std::size_t& at_;
    Flowchart& chart_;
    std::vector<Open>& open_;
};

// "id [Title]", "Title words" or "\"Title\"".
bool subgraph(std::string rest, FlowGroup& group) {
    rest.erase(rest.find_last_not_of(" \t\r;") + 1);
    rest.erase(0, rest.find_first_not_of(" \t"));
    for (const unsigned char c : rest) {
        if (!std::isalnum(c) && c < 0x80 && std::string(" _-[]\"").find(c) == std::string::npos) {
            return false;
        }
    }
    const std::size_t open = rest.find('[');
    group.id = group.title = rest;
    if (open != std::string::npos) {
        if (rest.back() != ']') return false;
        group.id = rest.substr(0, open);
        group.id.erase(group.id.find_last_not_of(' ') + 1);
        group.title = rest.substr(open + 1, rest.size() - open - 2);
    }
    for (std::string* name : {&group.id, &group.title}) {
        if (name->size() > 1 && name->front() == '"' && name->back() == '"') {
            *name = name->substr(1, name->size() - 2);
        }
    }
    return !holds(group.id, wide_space) &&
           (group.title.empty() || Statement::label(group.title));
}

// ---------------------------------------------------------------- layout

std::vector<std::string> glyphs(const std::string& text) { return ftxui::Utf8ToGlyphs(text); }
int width_of(const std::string& text) { return static_cast<int>(glyphs(text).size()); }

struct Vertex {  // a node, or the stand-in of a long edge on a rank it passes
    int node = -1, group = -1, rank = 0;
    double key = 0;
    int order = 0;                           // position within its rank
    int u = 0, across = 1, reach = 1;        // reach: with the labels beside it
    std::vector<int> in, out;                // segments, in port order
};

struct Segment {
    int edge, a, b;  // vertices, a on the rank above b
    int pa = 0, pb = 0;
};

struct Item {  // a vertex or a whole subgraph, placed within its parent
    int r0, r1, u = 0, want = 0, width = 0;
    std::vector<std::pair<int, int>> vertices;  // vertex, offset within the item
    std::vector<std::pair<int, int>> frames;    // group, offset within the item
    std::vector<int> order_key;
};

struct Hop {  // the part of a segment that moves across, on a track of its own
    int segment, from, to, after = -1, track = 0;
    bool done = false;
};

int median(std::vector<int>& values) {
    std::sort(values.begin(), values.end());
    const std::size_t n = values.size();
    return (values[(n - 1) / 2] + values[n / 2]) / 2;
}

// Places of `slot.size()` ports across a box, `slot[i]` cells at least after port i.
std::vector<int> ports(const std::vector<int>& slot, int& across) {
    const int k = static_cast<int>(slot.size());
    int total = 0;
    for (int i = 0; i + 1 < k; ++i) total += slot[i];
    across = std::max(across, total + 3);
    std::vector<int> at;
    bool even = true;
    for (int i = 0; i < k; ++i) {
        at.push_back((i + 1) * (across - 1) / (k + 1));
        even = even && at[i] > 0 && (i == 0 || at[i] - at[i - 1] >= slot[i - 1]);
    }
    if (even) return at;
    for (int i = 0, next = std::max(1, (across - 1 - total) / 2); i < k; ++i) {
        at[i] = next;
        next += slot[i];
    }
    return at;
}

}  // namespace

bool parse_flowchart(const std::string& source, Flowchart& chart) {
    chart = {};
    if (source.size() > kSource) return false;
    std::istringstream lines(source);
    std::string line;
    std::vector<Open> open;
    bool header = false;
    while (std::getline(lines, line)) {
        std::size_t at = 0;
        const auto blank = [&] {
            return std::isspace(static_cast<unsigned char>(line[at])) != 0;
        };
        const auto skip = [&] {
            while (at < line.size() && (blank() || line[at] == ';')) ++at;
        };
        const auto next_word = [&] {
            while (at < line.size() && blank()) ++at;
            const std::size_t start = at;
            while (at < line.size() && std::isalpha(static_cast<unsigned char>(line[at]))) ++at;
            return line.substr(start, at - start);
        };
        for (skip(); at < line.size() && line.compare(at, 2, "%%") != 0; skip()) {
            const std::size_t start = at;
            const std::string first = next_word();
            if (!header) {
                if (first != "graph" && first != "flowchart") return false;
                const std::string way = next_word();
                if (way == "BT" || way == "LR" || way == "RL") {
                    chart.way = way;
                } else if (!way.empty() && way != "TD" && way != "TB") {
                    return false;
                }
                while (at < line.size() && blank()) ++at;
                if (at < line.size() && line[at] != ';') return false;
                header = true;
                continue;
            }
            const bool alone = at == line.size() || blank() || line[at] == ';';
            const std::size_t after = at;
            while (at < line.size() && blank()) ++at;
            bool linked = false;  // a link or `&` follows: the word names a node
            for (const char* link : {"&", "--", "==", "-.", "<--"}) {
                linked = linked || line.compare(at, std::string(link).size(), link) == 0;
            }
            const bool styling = first == "style" || first == "class" || first == "classDef" ||
                                 first == "linkStyle" || first == "click";
            const bool word_alone = alone && !linked;
            if (word_alone && styling) {  // to the next `;` outside quotes
                for (bool quoted = false; at < line.size() && (quoted || line[at] != ';'); ++at) {
                    quoted = quoted != (line[at] == '"');
                }
                continue;
            }
            if (word_alone && first == "direction") {
                std::string way = next_word();
                if (way == "TB") way = "TD";
                if (way == "TD" || way == "BT" || way == "LR" || way == "RL") {
                    while (at < line.size() && blank()) ++at;
                    if (at < line.size() && line[at] != ';' && line.compare(at, 2, "%%") != 0) {
                        return false;
                    }
                    // a subgraph going its own way is not drawn
                    if (!open.empty() && way != chart.way) return false;
                    continue;
                }
            }
            at = after;
            if (word_alone && first == "end") {
                if (open.empty()) return false;
                // as in Mermaid, a node belongs to the first subgraph to close around it
                for (const int n : open.back().mentioned) {
                    if (chart.nodes[n].group < 0) chart.nodes[n].group = open.back().group;
                }
                open.pop_back();
                continue;
            }
            if (word_alone && first == "subgraph") {
                FlowGroup group;
                if (chart.groups.size() == kGroups || !subgraph(line.substr(at), group)) return false;
                // a repeated id would draw two frames; titles with spaces get no id in Mermaid
                for (const FlowGroup& g : chart.groups) {
                    if (!g.id.empty() && g.id == group.id && g.id.find(' ') == std::string::npos) {
                        return false;
                    }
                }
                if (!open.empty()) group.parent = open.back().group;
                open.push_back({static_cast<int>(chart.groups.size()), {}});
                chart.groups.push_back(group);
                break;
            }
            at = start;
            if (!Statement(line, at, chart, open).read()) return false;
        }
    }
    if (!open.empty() || chart.nodes.empty()) return false;
    // an edge to a subgraph is not drawn, and an empty subgraph has no place
    std::vector<bool> filled(chart.groups.size());
    for (const FlowNode& n : chart.nodes) {
        for (const FlowGroup& g : chart.groups) {
            if (!g.id.empty() && g.id == n.id) return false;
        }
        if (n.group >= 0) filled[n.group] = true;
    }
    for (int g = static_cast<int>(chart.groups.size()) - 1; g >= 0; --g) {
        if (!filled[g]) return false;
        if (chart.groups[g].parent >= 0) filled[chart.groups[g].parent] = true;
    }
    return true;
}

bool layout_flowchart(const Flowchart& chart, const std::vector<int>& room, FlowLayout& out,
                      const std::vector<FlowPoint>& grow) {
    out = {};
    const bool upright = chart.way == "TD" || chart.way == "BT";
    const int nodes = static_cast<int>(chart.nodes.size());
    const int edges = static_cast<int>(chart.edges.size());
    const int groups = static_cast<int>(chart.groups.size());

    // Self-loops are drawn on the box; the other edges point down, except those closing a cycle.
    std::vector<int> loop(nodes, -1), top(edges), bottom(edges);
    std::vector<std::vector<int>> leaving(nodes);
    for (int e = 0; e < edges; ++e) {
        const FlowEdge& edge = chart.edges[e];
        top[e] = edge.from, bottom[e] = edge.to;
        if (edge.from != edge.to) {
            leaving[edge.from].push_back(e);
        } else if (loop[edge.from] >= 0) {
            return false;  // two loops on one box could not be told apart
        } else {
            loop[edge.from] = e;
        }
    }
    std::vector<int> state(nodes), next(nodes), stack, finished;
    for (int root = 0; root < nodes; ++root) {
        if (state[root]) continue;
        stack.push_back(root);
        state[root] = 1;
        while (!stack.empty()) {
            const int n = stack.back();
            if (next[n] == static_cast<int>(leaving[n].size())) {
                state[n] = 2;
                finished.push_back(n);
                stack.pop_back();
                continue;
            }
            const int e = leaving[n][next[n]++], to = chart.edges[e].to;
            if (state[to] == 1) {
                std::swap(top[e], bottom[e]);
            } else if (state[to] == 0) {
                state[to] = 1;
                stack.push_back(to);
            }
        }
    }
    std::vector<int> rank(nodes);
    for (int round = 0; round < nodes; ++round) {
        bool changed = false;
        for (auto it = finished.rbegin(); it != finished.rend(); ++it) {
            for (int e = 0; e < edges; ++e) {
                if (top[e] != bottom[e] && top[e] == *it && rank[bottom[e]] <= rank[*it]) {
                    rank[bottom[e]] = rank[*it] + 1;
                    changed = true;
                }
            }
        }
        if (!changed) break;
    }

    std::vector<Vertex> v(nodes);
    int ranks = 0;
    for (int n = 0; n < nodes; ++n) {
        v[n].node = n, v[n].group = chart.nodes[n].group, v[n].rank = rank[n];
        ranks = std::max(ranks, rank[n] + 1);
    }
    const auto chain = [&](int g) {  // a group and those around it, innermost first
        std::vector<int> all;
        for (; g >= 0; g = chart.groups[g].parent) all.push_back(g);
        return all;
    };
    std::vector<Segment> segments;
    for (int e = 0; e < edges; ++e) {
        if (top[e] == bottom[e]) continue;
        // a long edge stays in the subgraphs that hold both its ends
        int shared = -1;
        const std::vector<int> other = chain(v[bottom[e]].group);
        for (const int g : chain(v[top[e]].group)) {
            if (std::find(other.begin(), other.end(), g) != other.end()) {
                shared = g;
                break;
            }
        }
        int last = top[e];
        for (int r = rank[top[e]] + 1; r < rank[bottom[e]]; ++r) {
            if (v.size() == kVertices) return false;
            Vertex stand_in;
            stand_in.group = shared, stand_in.rank = r;
            segments.push_back({e, last, static_cast<int>(v.size())});
            last = static_cast<int>(v.size());
            v.push_back(stand_in);
        }
        segments.push_back({e, last, bottom[e]});
    }
    const int count = static_cast<int>(v.size());
    for (std::size_t s = 0; s < segments.size(); ++s) {
        v[segments[s].a].out.push_back(static_cast<int>(s));
        v[segments[s].b].in.push_back(static_cast<int>(s));
    }

    // Order within ranks: a few barycenter sweeps to cross fewer lines.
    std::vector<std::vector<int>> row(ranks);
    for (int i = 0; i < count; ++i) {
        v[i].order = static_cast<int>(row[v[i].rank].size());
        row[v[i].rank].push_back(i);
    }
    const auto renumber = [&](std::vector<int>& list) {
        for (std::size_t i = 0; i < list.size(); ++i) v[list[i]].order = static_cast<int>(i);
    };
    for (int sweep = 0; sweep < 4; ++sweep) {
        const bool down = sweep % 2 == 0;
        for (int i = 0; i < ranks; ++i) {
            std::vector<int>& list = row[down ? i : ranks - 1 - i];
            for (const int x : list) {
                double sum = 0;
                const std::vector<int>& links = down ? v[x].in : v[x].out;
                for (const int s : links) sum += v[down ? segments[s].a : segments[s].b].order;
                v[x].key = links.empty() ? v[x].order : sum / static_cast<double>(links.size());
            }
            std::stable_sort(list.begin(), list.end(),
                             [&](int a, int b) { return v[a].key < v[b].key; });
            renumber(list);
        }
    }
    // Keep each subgraph together: order by where its members are on average.
    std::vector<double> mean(groups), members(groups);
    for (int i = 0; i < count; ++i) {
        v[i].key = (v[i].order + 0.5) / static_cast<double>(row[v[i].rank].size());
        for (const int g : chain(v[i].group)) mean[g] += v[i].key, ++members[g];
    }
    for (int g = 0; g < groups; ++g) mean[g] /= std::max(1.0, members[g]);
    std::vector<int> spot(groups + count);  // one number for every group and vertex, in order
    {
        std::vector<std::pair<double, int>> all;
        for (int g = 0; g < groups; ++g) all.push_back({mean[g], g});
        for (int i = 0; i < count; ++i) all.push_back({v[i].key, groups + i});
        std::sort(all.begin(), all.end());
        for (std::size_t i = 0; i < all.size(); ++i) spot[all[i].second] = static_cast<int>(i);
    }
    const auto path_of = [&](int vertex) {
        std::vector<int> path{spot[groups + vertex]};
        for (const int g : chain(v[vertex].group)) path.push_back(spot[g]);
        std::reverse(path.begin(), path.end());
        return path;
    };
    for (std::vector<int>& list : row) {
        std::sort(list.begin(), list.end(), [&](int a, int b) { return path_of(a) < path_of(b); });
        renumber(list);
    }

    // Sizes of the boxes, and where on them the lines start.
    std::vector<int> thick(ranks, 1);
    for (int i = 0; i < count; ++i) {
        Vertex& x = v[i];
        const auto far = [&](int s, bool in) {
            const Vertex& y = v[in ? segments[s].a : segments[s].b];
            return std::make_tuple(y.order, segments[s].edge);
        };
        std::sort(x.in.begin(), x.in.end(), [&](int a, int b) { return far(a, true) < far(b, true); });
        std::sort(x.out.begin(), x.out.end(),
                  [&](int a, int b) { return far(a, false) < far(b, false); });
        if (x.node < 0) {
            for (const int s : x.in) segments[s].pb = 0;
            for (const int s : x.out) segments[s].pa = 0;
            continue;
        }
        const FlowNode& node = chart.nodes[x.node];
        int text = 0;
        for (const std::string& l : node.text) text = std::max(text, width_of(l));
        const int lines = static_cast<int>(node.text.size());
        x.across = upright ? text + 4 : lines + 2;
        int along = upright ? lines + 2 : text + 4;
        if (!grow.empty()) {
            x.across += upright ? grow[x.node].u : grow[x.node].v;
            along += upright ? grow[x.node].v : grow[x.node].u;
        }
        const int looped =
            loop[x.node] < 0 ? 0 : width_of(chart.edges[loop[x.node]].label);
        if (loop[x.node] >= 0) along = std::max(along, upright ? 4 : std::max(5, looped + 2));
        thick[x.rank] = std::max(thick[x.rank], along);

        // beside an upright line its label needs room
        std::vector<int> label_in, slot_in, slot_out(x.out.size(), 2);
        for (const int s : x.in) {
            const FlowEdge& edge = chart.edges[segments[s].edge];
            label_in.push_back(upright ? width_of(edge.label) : 0);
            slot_in.push_back(label_in.back() ? label_in.back() + 4 : 2);
        }
        ports(slot_out, x.across);  // only widens the box, before either side is placed
        const std::vector<int> at_in = ports(slot_in, x.across),
                               at_out = ports(slot_out, x.across);
        for (std::size_t k = 0; k < x.in.size(); ++k) segments[x.in[k]].pb = at_in[k];
        for (std::size_t k = 0; k < x.out.size(); ++k) segments[x.out[k]].pa = at_out[k];
        x.reach = x.across;
        for (std::size_t k = 0; k < x.in.size(); ++k) {
            if (label_in[k]) x.reach = std::max(x.reach, at_in[k] + 2 + label_in[k]);
        }
        if (loop[x.node] >= 0) {
            x.reach = std::max(x.reach, x.across + 2 + (looped ? (upright ? looped + 1 : 1) : 0));
        }
    }

    // Place across the ranks, the innermost subgraphs first; each then moves as one block.
    const int gap = upright ? 3 : 1;
    std::vector<Item> block(groups);
    std::vector<int> pad_low(groups), pad_high(groups);
    Item whole;
    for (int g = groups - 1; g >= -1; --g) {
        std::vector<Item> items;
        for (int i = 0; i < count; ++i) {
            if (v[i].group != g) continue;
            Item item{v[i].rank, v[i].rank, 0, 0, v[i].node < 0 ? 1 : v[i].reach, {{i, 0}}, {}, {}};
            item.order_key = {spot[groups + i]};
            items.push_back(item);
        }
        for (int c = g + 1; c < groups; ++c) {
            if (chart.groups[c].parent != g) continue;
            items.push_back(block[c]);
            items.back().order_key = {spot[c]};
        }
        std::sort(items.begin(), items.end(),
                  [](const Item& a, const Item& b) { return a.order_key < b.order_key; });
        const int n = static_cast<int>(items.size());
        std::vector<int> owner(count, -1), offset(count);
        for (int i = 0; i < n; ++i) {
            for (const auto& [x, at] : items[i].vertices) owner[x] = i, offset[x] = at;
        }
        const auto resolve = [&] {
            for (int i = 0; i < n; ++i) {
                bool any = false;
                int low = 0;
                for (int j = 0; j < i; ++j) {
                    if (items[j].r0 > items[i].r1 || items[j].r1 < items[i].r0) continue;
                    const int end = items[j].u + items[j].width + gap;
                    low = any ? std::max(low, end) : end;
                    any = true;
                }
                items[i].u = any ? std::max(items[i].want, low) : items[i].want;
            }
        };
        resolve();
        for (Item& item : items) item.want = item.u;
        // down to the parents, up to centre them over their children, down to straighten chains
        for (int pass = 0; pass < 3; ++pass) {
            const bool down = pass != 1;
            for (int step = 0; step < ranks; ++step) {
                const int r = down ? step : ranks - 1 - step;
                std::vector<int> moved;
                for (int i = 0; i < n; ++i) {
                    Item& item = items[i];
                    if ((down ? item.r0 : item.r1) != r) continue;
                    std::vector<int> wishes;
                    for (const auto& [x, at] : item.vertices) {
                        for (const int s : down ? v[x].in : v[x].out) {
                            const Segment& seg = segments[s];
                            const int far = down ? seg.a : seg.b;
                            if (owner[far] < 0 || owner[far] == i) continue;
                            if (pass == 2 && (v[x].in.size() != 1 || v[far].out.size() != 1)) continue;
                            const int there = items[owner[far]].u + offset[far] +
                                              (down ? seg.pa : seg.pb);
                            wishes.push_back(there - at - (down ? seg.pb : seg.pa));
                        }
                    }
                    if (wishes.empty()) continue;
                    item.want = median(wishes);
                    moved.push_back(i);
                }
                if (moved.empty()) continue;
                resolve();
                for (const int i : moved) items[i].want = items[i].u;
            }
        }
        int low = items[0].u, high = low;
        for (const Item& item : items) {
            low = std::min(low, item.u);
            high = std::max(high, item.u + item.width);
        }
        Item made{ranks, 0, 0, 0, 0, {}, {}, {}};
        int pad = 0, width = high - low;
        if (g >= 0) {
            pad = 2 + (upright ? room[g] : 0);
            const int title = upright ? width_of(chart.groups[g].title) : 0;
            width = std::max(width + pad + 2, title ? title + 6 : 0);
            made.frames.push_back({g, 0});
        }
        for (const Item& item : items) {
            const int at = item.u - low + pad;
            made.r0 = std::min(made.r0, item.r0);
            made.r1 = std::max(made.r1, item.r1);
            for (const auto& [x, o] : item.vertices) made.vertices.push_back({x, at + o});
            for (const auto& [f, o] : item.frames) made.frames.push_back({f, at + o});
        }
        made.width = width;
        if (g >= 0) {
            block[g] = made;
        } else {
            whole = made;
        }
    }
    for (const auto& [x, at] : whole.vertices) v[x].u = at;
    out.frames.resize(groups);
    for (const auto& [g, at] : whole.frames) {
        out.frames[g].u = at;
        out.frames[g].across = block[g].width;
    }
    for (Segment& s : segments) s.pa += v[s.a].u, s.pb += v[s.b].u;

    // Rows between the ranks: a stub, frames ending, tracks, labels, frames starting, a head.
    std::vector<int> tall(groups), deep(groups);
    for (int g = groups - 1; g >= 0; --g) {
        const int p = chart.groups[g].parent;
        if (p < 0) continue;
        if (block[g].r0 == block[p].r0) tall[p] = std::max(tall[p], tall[g] + 1);
        if (block[g].r1 == block[p].r1) deep[p] = std::max(deep[p], deep[g] + 1);
    }
    std::vector<int> rank_v(ranks), label_v(ranks + 1), top_v(groups), bottom_v(groups);
    std::vector<std::vector<int>> hop_row(segments.size());  // where a segment turns
    out.paths.resize(edges);
    out.labels.resize(edges);
    int at_v = 0;
    for (int c = 0; c <= ranks; ++c) {
        const auto channel_of = [&](const Segment& s) { return v[s.a].rank + 1 == c; };
        std::vector<Hop> here;
        int label_rows = 0;
        for (std::size_t s = 0; s < segments.size(); ++s) {
            if (!channel_of(segments[s])) continue;
            const FlowEdge& edge = chart.edges[segments[s].edge];
            if (segments[s].pa != segments[s].pb) {
                here.push_back({static_cast<int>(s), segments[s].pa, segments[s].pb});
            }
            if (!edge.label.empty() && v[segments[s].b].node >= 0) {
                label_rows = std::max(label_rows, upright ? 1 : width_of(edge.label) + 3);
            }
        }
        // A line turns off before another takes over its column; a circle of these gets a
        // dogleg through a free column.
        const auto waits_for = [&](int i) {
            for (int j = 0; j < static_cast<int>(here.size()); ++j) {
                if (here[j].done || j == i) continue;
                if (here[i].after == j ||
                    (here[j].segment != here[i].segment && here[j].from == here[i].to)) {
                    return j;
                }
            }
            return -1;
        };
        const int spacing = upright ? 1 : 2;
        int tracks = 0;
        std::vector<int> order;
        while (order.size() < here.size()) {
            int ready = -1;
            for (int i = 0; i < static_cast<int>(here.size()) && ready < 0; ++i) {
                if (!here[i].done && waits_for(i) < 0) ready = i;
            }
            if (ready < 0) {
                int i = 0;
                while (here[i].done) ++i;
                for (std::size_t step = 0; step < here.size(); ++step) i = waits_for(i);
                const auto taken = [&](int u) {
                    for (const Segment& s : segments) {
                        if (channel_of(s) && (std::abs(s.pa - u) < 2 || std::abs(s.pb - u) < 2)) {
                            return true;
                        }
                    }
                    for (const Hop& h : here) {
                        if (std::abs(h.to - u) < 2) return true;
                    }
                    for (int g = 0; g < groups; ++g) {
                        const FlowRect& f = out.frames[g];
                        if (block[g].r0 < c && block[g].r1 >= c &&
                            (std::abs(f.u - u) < 1 || std::abs(f.u + f.across - 1 - u) < 1)) {
                            return true;
                        }
                    }
                    return false;
                };
                const int middle = (here[i].from + here[i].to) / 2;
                int free = -1;
                for (int d = 0; free < 0; ++d) {
                    if (middle - d >= 0 && !taken(middle - d)) free = middle - d;
                    if (free < 0 && !taken(middle + d)) free = middle + d;
                }
                const Hop second{here[i].segment, free, here[i].to, i};
                here[i].to = free;
                here.push_back(second);
                continue;
            }
            Hop& h = here[ready];
            int track = 0;
            for (const int j : order) {
                if (h.after == j ||
                    (here[j].segment != h.segment && h.from == here[j].to)) {
                    continue;
                }
                if (here[j].segment != h.segment && here[j].from == h.to) {
                    track = std::max(track, here[j].track + 1);
                }
            }
            if (h.after >= 0) track = std::max(track, here[h.after].track + 1);
            const auto clashes = [&](int t) {
                for (const int j : order) {
                    if (here[j].track == t &&
                        std::max(std::min(h.from, h.to), std::min(here[j].from, here[j].to)) <=
                            std::min(std::max(h.from, h.to), std::max(here[j].from, here[j].to)) + 1) {
                        return true;
                    }
                }
                return false;
            };
            while (clashes(track)) ++track;
            h.track = track;
            h.done = true;
            tracks = std::max(tracks, track + 1);
            order.push_back(ready);
        }

        int ends = 0, starts = 0, extra = 0;
        for (int g = 0; g < groups; ++g) {
            if (block[g].r1 + 1 == c) ends = std::max(ends, deep[g] + 1);
            if (block[g].r0 == c) {
                starts = std::max(starts, tall[g] + 1);
                if (!upright) extra = std::max(extra, room[g]);
            }
        }
        const int stub = c > 0 && c < ranks, head = stub;
        int v_at = at_v + stub;
        for (int g = 0; g < groups; ++g) {
            if (block[g].r1 + 1 == c) bottom_v[g] = v_at + deep[g];
        }
        v_at += ends;
        if (stub && !upright) ++v_at;
        // two heads facing each other need a line between them
        if (upright && !tracks && !label_rows) {
            for (const Segment& g : segments) {
                const FlowEdge& edge = chart.edges[g.edge];
                if (channel_of(g) && edge.head_from && edge.head_to && v[g.a].node >= 0 &&
                    v[g.b].node >= 0) {
                    ++v_at;
                    break;
                }
            }
        }
        const int track_v = v_at;
        v_at += tracks ? (tracks - 1) * spacing + 1 : 0;
        label_v[c] = v_at;
        v_at += label_rows;
        v_at += extra;
        for (int g = 0; g < groups; ++g) {
            if (block[g].r0 == c) top_v[g] = v_at + starts - 1 - tall[g] - extra;
        }
        v_at += starts + head;
        // where each segment turns: one row, or two rows and the free column between them
        for (const Hop& h : here) {
            std::vector<int>& turns = hop_row[h.segment];
            if (h.after < 0) {
                turns = {track_v + h.track * spacing};
            } else {
                turns.push_back(h.from);
                turns.push_back(track_v + h.track * spacing);
                out.across = std::max(out.across, h.from + 1);
            }
        }
        at_v = v_at;
        if (c < ranks) {
            rank_v[c] = at_v;
            at_v += thick[c];
        }
    }
    out.along = at_v;

    out.boxes.resize(nodes);
    for (int n = 0; n < nodes; ++n) {
        out.boxes[n] = {v[n].u, rank_v[v[n].rank], v[n].across, thick[v[n].rank]};
    }
    for (int g = 0; g < groups; ++g) {
        out.frames[g].v = top_v[g];
        out.frames[g].along = bottom_v[g] - top_v[g] + 1;
        out.across = std::max(out.across, out.frames[g].u + out.frames[g].across);
    }
    for (std::size_t s = 0; s < segments.size(); ++s) {
        const Segment& seg = segments[s];
        std::vector<FlowPoint>& path = out.paths[seg.edge];
        const Vertex &a = v[seg.a], &b = v[seg.b];
        const int from = rank_v[a.rank] + thick[a.rank] - 1, to = rank_v[b.rank];
        if (path.empty()) path.push_back({seg.pa, from});
        const std::vector<int>& turns = hop_row[s];
        if (turns.size() == 1) {
            path.push_back({seg.pa, turns[0]});
            path.push_back({seg.pb, turns[0]});
        } else if (turns.size() == 3) {
            path.push_back({seg.pa, turns[0]});
            path.push_back({turns[1], turns[0]});
            path.push_back({turns[1], turns[2]});
            path.push_back({seg.pb, turns[2]});
        }
        path.push_back({seg.pb, to});
        if (b.node >= 0) {
            const FlowEdge& edge = chart.edges[seg.edge];
            if (!edge.label.empty()) {
                out.labels[seg.edge] = {upright ? seg.pb + 2 : seg.pb, label_v[b.rank]};
            }
        }
    }
    for (int n = 0; n < nodes; ++n) {
        out.across = std::max(out.across, v[n].u + v[n].reach);
        if (loop[n] < 0) continue;
        const FlowRect& b = out.boxes[n];
        const int u = b.u + b.across - 1, first = b.v + 1;
        const int second = upright ? b.v + 2 : b.v + b.along - 2;
        out.paths[loop[n]] = {{u, first}, {u + 2, first}, {u + 2, second}, {u, second}};
        out.labels[loop[n]] = upright ? FlowPoint{u + 4, first} : FlowPoint{u + 3, b.v + 1};
    }
    for (int i = 0; i < count; ++i) out.across = std::max(out.across, v[i].u + 1);
    return true;
}

// ---------------------------------------------------------------- drawing

namespace {

constexpr int kUp = 1, kDown = 2, kLeft = 4, kRight = 8;

struct Cell {
    std::string text = " ";  // empty for the second half of a wide character
    int bits = 0;            // the directions a line leaves it in
    char style = '-';        // of the line: '-', '.' or '='
    bool solid = false;      // a box or text: no line may pass
};

class Canvas {
public:
    Canvas(const Flowchart& chart, const FlowLayout& layout)
        : upright_(chart.way == "TD" || chart.way == "BT"),
          flipped_(chart.way == "BT" || chart.way == "RL"),
          along_(layout.along),
          width_(upright_ ? layout.across : layout.along),
          height_(upright_ ? layout.along : layout.across) {
        if (static_cast<std::size_t>(width_) * height_ <= kCells) {
            cells_.resize(static_cast<std::size_t>(width_) * height_);
        }
    }

    bool ok() const { return !cells_.empty() && !failed_; }
    bool upright() const { return upright_; }

    FlowPoint screen(int u, int v) const {  // returns {x, y}
        if (flipped_) v = along_ - 1 - v;
        return upright_ ? FlowPoint{u, v} : FlowPoint{v, u};
    }

    Cell& at(int x, int y) {
        if (x < 0 || y < 0 || x >= width_ || y >= height_ || cells_.empty()) {
            failed_ = true;
            return spare_;
        }
        return cells_[static_cast<std::size_t>(y) * width_ + x];
    }

    void box(int x0, int y0, int x1, int y1) {
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                Cell& c = at(x, y);
                if (c.solid || c.bits) failed_ = true;
                c.solid = true;
                const bool side = x == x0 || x == x1, edge = y == y0 || y == y1;
                if (side && edge) {
                    c.bits = (x == x0 ? kRight : kLeft) | (y == y0 ? kDown : kUp);
                } else if (edge) {
                    c.bits = kLeft | kRight;
                } else if (side) {
                    c.bits = kUp | kDown;
                }
            }
        }
    }

    void text(int x, int y, const std::string& words) {
        for (const std::string& glyph : glyphs(words)) {
            Cell& c = at(x++, y);
            c.text = glyph;
            c.bits = 0;
            c.solid = true;
        }
    }

    // A line through the corners given. It may cross another, never run along or turn on one.
    void line(const std::vector<FlowPoint>& corners, char style, bool head_start, bool head_end) {
        std::vector<FlowPoint> cells;
        for (std::size_t i = 0; i + 1 < corners.size(); ++i) {
            const FlowPoint a = screen(corners[i].u, corners[i].v);
            const FlowPoint b = screen(corners[i + 1].u, corners[i + 1].v);
            const int dx = (b.u > a.u) - (b.u < a.u), dy = (b.v > a.v) - (b.v < a.v);
            if (cells.empty()) cells.push_back(a);
            while (cells.back().u != b.u || cells.back().v != b.v) {
                cells.push_back({cells.back().u + dx, cells.back().v + dy});
                if (cells.size() > 100'000 || (!dx && !dy)) return void(failed_ = true);
            }
        }
        if (cells.size() < 3) return void(failed_ = true);
        const auto towards = [](FlowPoint a, FlowPoint b) {
            return b.u > a.u ? kRight : b.u < a.u ? kLeft : b.v > a.v ? kDown : kUp;
        };
        const std::size_t last = cells.size() - 1;
        for (std::size_t i = 1; i < last; ++i) {
            const int bits = towards(cells[i], cells[i - 1]) | towards(cells[i], cells[i + 1]);
            Cell& c = at(cells[i].u, cells[i].v);
            const bool straight = bits == (kUp | kDown) || bits == (kLeft | kRight);
            if (c.solid) {
                failed_ = true;
            } else if (!c.bits) {
                c.bits = bits;
                c.style = style;
            } else if (straight && c.bits == (bits ^ (kUp | kDown | kLeft | kRight))) {
                c.bits |= bits;
            } else {
                failed_ = true;
            }
        }
        // the ends: a mark on the border, or an arrow pointing at it
        const auto end = [&](std::size_t border, std::size_t next, bool head) {
            if (!head) {
                at(cells[border].u, cells[border].v).bits |= towards(cells[border], cells[next]);
                return;
            }
            Cell& c = at(cells[next].u, cells[next].v);
            if (c.solid || (c.bits != (kUp | kDown) && c.bits != (kLeft | kRight))) failed_ = true;
            const int way = towards(cells[next], cells[border]);
            c.text = way == kUp ? "▲" : way == kDown ? "▼" : way == kLeft ? "◄" : "►";
            c.bits = 0;
            c.solid = true;
        };
        end(0, 1, head_start);
        end(last, last - 1, head_end);
    }

    std::vector<std::string> rows() const {
        std::vector<std::string> out;
        for (int y = 0; y < height_; ++y) {
            std::string row;
            for (int x = 0; x < width_; ++x) {
                const Cell& c = cells_[static_cast<std::size_t>(y) * width_ + x];
                row += c.bits ? glyph(c) : c.text;
            }
            row.erase(row.find_last_not_of(' ') + 1);
            out.push_back(std::move(row));
        }
        return out;
    }

    void fail() { failed_ = true; }

private:
    static std::string glyph(const Cell& c) {
        static constexpr const char* light[16] = {" ", "│", "│", "│", "─", "┘", "┐", "┤",
                                                  "─", "└", "┌", "├", "─", "┴", "┬", "┼"};
        if (c.style == '=') {
            if (c.bits == 3) return "┃";
            if (c.bits == 12) return "━";
            if (c.bits == 9) return "┗";
            if (c.bits == 5) return "┛";
            if (c.bits == 10) return "┏";
            if (c.bits == 6) return "┓";
        }
        if (c.style == '.') {
            if (c.bits == 3) return "┆";
            if (c.bits == 12) return "┄";
        }
        return light[c.bits];
    }

    bool upright_, flipped_, failed_ = false;
    int along_, width_, height_;
    std::vector<Cell> cells_;
    Cell spare_;
};

// The title on the upper border of its frame, clear of every line. False if it has no place.
bool write_title(Canvas& canvas, int x0, int x1, int y, const std::string& title,
                 FlowCells& where) {
    const int need = width_of(title) + 2;
    for (int x = x0 + 2; x + need <= x1 - 1; ++x) {
        int i = 0;
        while (i < need && canvas.at(x + i, y).bits == (kLeft | kRight) &&
               !canvas.at(x + i, y).solid) {
            ++i;
        }
        if (i < need) continue;
        canvas.text(x, y, " " + title + " ");
        where = {x + 1, y, need - 2};
        return true;
    }
    return false;
}

}  // namespace

bool draw_chart(const Flowchart& chart, const std::vector<FlowPoint>& grow, FlowDrawing& out) {
    out = {};
    std::vector<int> room(chart.groups.size());
    for (int attempt = 0; attempt < 2; ++attempt) {
        FlowLayout& layout = out.layout;
        if (!layout_flowchart(chart, room, layout, grow)) return false;
        out.labels.assign(chart.edges.size(), {});
        out.titles.assign(chart.groups.size(), {});
        Canvas canvas(chart, layout);
        if (!canvas.ok()) return false;
        const auto corners = [&](const FlowRect& r) {  // on the screen
            const FlowPoint a = canvas.screen(r.u, r.v),
                            b = canvas.screen(r.u + r.across - 1, r.v + r.along - 1);
            return std::make_tuple(std::min(a.u, b.u), std::min(a.v, b.v), std::max(a.u, b.u),
                                   std::max(a.v, b.v));
        };
        for (const FlowRect& f : layout.frames) {
            const auto [x0, y0, x1, y1] = corners(f);
            // a frame is lines that others may cross
            for (int x = x0; x <= x1; ++x) {
                for (const int y : {y0, y1}) {
                    Cell& c = canvas.at(x, y);
                    const int bits = x == x0 || x == x1
                                         ? (x == x0 ? kRight : kLeft) | (y == y0 ? kDown : kUp)
                                         : kLeft | kRight;
                    if (c.bits) canvas.fail();
                    c.bits = bits;
                }
            }
            for (int y = y0 + 1; y < y1; ++y) {
                for (const int x : {x0, x1}) {
                    Cell& c = canvas.at(x, y);
                    if (c.bits) canvas.fail();
                    c.bits = kUp | kDown;
                }
            }
        }
        for (std::size_t n = 0; n < chart.nodes.size(); ++n) {
            const auto [x0, y0, x1, y1] = corners(layout.boxes[n]);
            canvas.box(x0, y0, x1, y1);
            const std::vector<std::string>& text = chart.nodes[n].text;
            int y = y0 + (y1 - y0 + 1 - static_cast<int>(text.size())) / 2;
            for (const std::string& words : text) {
                canvas.text(x0 + (x1 - x0 + 1 - width_of(words)) / 2, y++, words);
            }
        }
        for (std::size_t e = 0; e < chart.edges.size(); ++e) {
            const FlowEdge& edge = chart.edges[e];
            const std::vector<FlowPoint>& path = layout.paths[e];
            // the path starts at the upper end, which closes a cycle when it is the target
            const FlowRect& first = layout.boxes[edge.from];
            const bool forward = edge.from == edge.to ||
                                 (path[0].v == first.v + first.along - 1 && path[0].u >= first.u &&
                                  path[0].u < first.u + first.across);
            canvas.line(path, edge.line, forward ? edge.head_from : edge.head_to,
                        forward ? edge.head_to : edge.head_from);
        }
        // labels last, when every line is in place
        for (std::size_t e = 0; e < chart.edges.size(); ++e) {
            const std::string& words = chart.edges[e].label;
            if (words.empty()) continue;
            const int size = width_of(words);
            const FlowPoint at = layout.labels[e];
            const bool loop = chart.edges[e].from == chart.edges[e].to;
            if (canvas.upright()) {
                const FlowPoint p = canvas.screen(at.u, at.v);
                for (int i = 0; i < size; ++i) {
                    const Cell& c = canvas.at(p.u + i, p.v);
                    if (c.bits || c.solid) canvas.fail();
                }
                canvas.text(p.u, p.v, words);
                out.labels[e] = {p.u, p.v, size};
                continue;
            }
            // on the level line itself, or under a loop
            const int span = loop ? size : size + 2;
            const FlowPoint a = canvas.screen(at.u, at.v), b = canvas.screen(at.u, at.v + span - 1);
            const int x = std::min(a.u, b.u);
            for (int i = 0; i < span; ++i) {
                const Cell& c = canvas.at(x + i, a.v);
                if (c.solid || c.bits != (loop ? 0 : kLeft | kRight)) canvas.fail();
            }
            canvas.text(x, a.v, loop ? words : " " + words + " ");
            out.labels[e] = {loop ? x : x + 1, a.v, size};
        }
        bool titled = true;
        for (std::size_t g = 0; g < chart.groups.size(); ++g) {
            const std::string& title = chart.groups[g].title;
            if (title.empty()) continue;
            const auto [x0, y0, x1, y1] = corners(layout.frames[g]);
            if (!write_title(canvas, x0, x1, y0, title, out.titles[g])) {
                room[g] = width_of(title) + 4;
                titled = false;
            }
        }
        if (!canvas.ok()) return false;
        if (!titled) continue;
        out.rows = canvas.rows();
        while (!out.rows.empty() && out.rows.back().empty()) out.rows.pop_back();
        return true;
    }
    return false;
}

std::vector<std::string> draw_flowchart(const std::string& source, int max_cols) {
    Flowchart chart;
    FlowDrawing drawing;
    if (max_cols <= 0 || !parse_flowchart(source, chart) || !draw_chart(chart, {}, drawing)) {
        return {};
    }
    for (const std::string& row : drawing.rows) {
        if (ftxui::string_width(row) > max_cols) return {};
    }
    return drawing.rows;
}
