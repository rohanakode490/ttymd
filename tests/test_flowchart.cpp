#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include <ftxui/screen/string.hpp>

#include "flowchart.hpp"

using Rows = std::vector<std::string>;

static std::string join(const Rows& rows) {
    std::string out;
    for (const std::string& row : rows) out += row + '\n';
    return out;
}

static void draws(const std::string& source, const std::string& expected, int width = 80) {
    const std::string got = join(draw_flowchart(source, width));
    if (got != expected) std::printf("--- source\n%s\n--- got\n%s", source.c_str(), got.c_str());
    assert(got == expected);
}

static void test_parse() {
    Flowchart c;
    assert(parse_flowchart("flowchart LR;\n A[Start] -- go --> B{Choice?} & C((End))\n"
                           " B -.-> C\n C ==>|sure| A\n A --- B <--> C; D", c));
    assert(c.way == "LR" && c.nodes.size() == 4 && c.edges.size() == 6);
    assert(c.nodes[0].text == Rows{"Start"} && c.nodes[3].text == Rows{"D"});
    assert(c.edges[0].label == "go" && c.edges[0].head_to && !c.edges[0].head_from);
    assert(c.edges[2].line == '.' && c.edges[3].line == '=' && c.edges[3].label == "sure");
    assert(!c.edges[4].head_to && c.edges[5].head_to && c.edges[5].head_from);

    assert(parse_flowchart("graph TB\n subgraph one [Group]\n  A & B --> C\n"
                           "  subgraph two\n   D\n  end\n end\n C --> D", c));
    assert(c.way == "TD" && c.groups.size() == 2 && c.groups[0].title == "Group");
    assert(c.groups[1].parent == 0 && c.nodes[0].group == 0 && c.nodes[3].group == 1);

    // styling is ignored, and a later label wins
    assert(parse_flowchart("graph LR\n %% note\n A:::big --> B\n classDef big fill:#f00\n"
                           " style B fill:#0f0\n click A \"http://x\"\n linkStyle 0 stroke:red\n"
                           " class B big\n B[\"quoted (text)\"] --> C[two<br/>lines] --> D[/slant/]",
                           c));
    assert(c.nodes.size() == 4 && c.nodes[1].text == Rows{"quoted (text)"});
    assert((c.nodes[2].text == Rows{"two", "lines"}) && c.nodes[3].text == Rows{"slant"});
    assert(parse_flowchart("graph LR\n A -->|x<br/>y| B -- <brown> --> C", c));
    assert(c.edges[0].label == "x y" && c.edges[1].label == "<brown>");
    assert(parse_flowchart("graph LR\n A>Flag] --> B([S]) --> C[(T)] --> D[[U]] --> E{{H}}", c));

    for (const char* other :
         {"sequenceDiagram\n A->>B: hi", "classDiagram\n A <|-- B", "graph LR", "",
          "graph LR\n A --o B", "graph LR\n A --x B", "graph LR\n A ~~~ B", "graph LR\n A---oB",
          "graph LR\n A@{ shape: x } --> B", "graph LR\n A[open --> B", "graph LR\n A[x --> y] --> B",
          "graph LR\n A --> B nonsense", "graph XY\n A --> B", "---\ntitle: t\n---\ngraph LR\n A-->B",
          "graph LR\n subgraph s\n A\n", "graph LR\n A\n end", "graph LR\n subgraph s\n end\n A",
          "graph LR\n subgraph s\n A\n end\n B --> s", "graph LR\n A -->", "graph LR\n A --> B &",
          "graph LR\n A[x\xe2\x80\x8dy]"}) {
        if (parse_flowchart(other, c)) std::printf("accepted: %s\n", other);
        assert(!parse_flowchart(other, c));
    }
}

static void test_drawings() {
    draws("graph TD\n A --> B --> C",
          "┌───┐\n│ A │\n└─┬─┘\n  │\n  ▼\n┌───┐\n│ B │\n└─┬─┘\n  │\n  ▼\n┌───┐\n│ C │\n└───┘\n");
    draws("graph LR\n A[Markdown] --> B[Parser] --> C[Terminal]",
          "┌──────────┐   ┌────────┐   ┌──────────┐\n"
          "│ Markdown ├──►│ Parser ├──►│ Terminal │\n"
          "└──────────┘   └────────┘   └──────────┘\n");
    draws("graph TD\n A --> B & C\n B --> D\n C --> D",
          "    ┌───┐\n"
          "    │ A │\n"
          "    └┬─┬┘\n"
          "     │ │\n"
          "  ┌──┘ └──┐\n"
          "  ▼       ▼\n"
          "┌───┐   ┌───┐\n"
          "│ B │   │ C │\n"
          "└─┬─┘   └─┬─┘\n"
          "  │       │\n"
          "  │ ┌─────┘\n"
          "  ▼ ▼\n"
          " ┌───┐\n"
          " │ D │\n"
          " └───┘\n");  // branch and join
    draws("graph TD\n A --> B --> C --> A",
          "   ┌───┐\n"
          "   │ A │\n"
          "   └┬──┘\n"
          "    │ ▲\n"
          "  ┌─┘ └─┐\n"
          "  ▼     │\n"
          "┌───┐   │\n"
          "│ B │   │\n"
          "└─┬─┘   │\n"
          "  │     │\n"
          "  │ ┌───┘\n"
          "  ▼ │\n"
          " ┌──┴┐\n"
          " │ C │\n"
          " └───┘\n");                    // cycle
    draws("graph TD\n A --> A",
          "┌───┐\n"
          "│ A ├─┐\n"
          "│   │◄┘\n"
          "└───┘\n");                                // self-loop
    draws("graph TD\n subgraph s [Group]\n  A --> B\n end\n B --> C",
          "┌─ Group ─┐\n"
          "│ ┌───┐   │\n"
          "│ │ A │   │\n"
          "│ └─┬─┘   │\n"
          "│   │     │\n"
          "│   ▼     │\n"
          "│ ┌───┐   │\n"
          "│ │ B │   │\n"
          "│ └─┬─┘   │\n"
          "│   │     │\n"
          "└───┼─────┘\n"
          "    ▼\n"
          "  ┌───┐\n"
          "  │ C │\n"
          "  └───┘\n");
    draws("graph BT\n A -->|up| B",
          "┌───┐\n"
          "│ B │\n"
          "└───┘\n"
          "  ▲\n"
          "  │ up\n"
          "  │\n"
          "┌─┴─┐\n"
          "│ A │\n"
          "└───┘\n");
    draws("graph RL\n A -->|left| B",
          "┌───┐          ┌───┐\n"
          "│ B │◄─ left ──┤ A │\n"
          "└───┘          └───┘\n");
    // wide characters take two cells
    draws("graph TD\n a[日本語] -->|はい| b[ok]",
          "┌────────┐\n│ 日本語 │\n└───┬────┘\n    │\n    │ はい\n    ▼\n  ┌────┐\n  │ ok │\n  └────┘\n");
}

// --- reading a drawing back: follow each line from box to box ---

using Grid = std::vector<std::vector<std::string>>;

static int bits(const std::string& g) {  // up 1, down 2, left 4, right 8
    static const std::map<std::string, int> table = {
        {"│", 3},  {"┆", 3},  {"┃", 3},  {"─", 12}, {"┄", 12}, {"━", 12}, {"└", 9},
        {"┗", 9},  {"┘", 5},  {"┛", 5},  {"┌", 10}, {"┏", 10}, {"┐", 6},  {"┓", 6},
        {"├", 11}, {"┤", 7},  {"┬", 14}, {"┴", 13}, {"┼", 15}};
    const auto at = table.find(g);
    return at == table.end() ? 0 : at->second;
}

static std::string at(const Grid& grid, int x, int y) {
    if (y < 0 || y >= static_cast<int>(grid.size()) || x < 0 ||
        x >= static_cast<int>(grid[y].size())) {
        return " ";
    }
    return grid[y][x];
}

struct Box {
    int x0, y0, x1, y1;
    std::string name;
};

// The edges found, as "A>B:label/-" (head at B), "A-B:label/." (no head, dotted), "A<>B:label/=".
static std::multiset<std::string> trace(const Rows& rows, const std::vector<std::string>& names,
                                       bool upright,
                                       std::vector<Box>& boxes) {
    Grid grid;
    for (const std::string& row : rows) grid.push_back(ftxui::Utf8ToGlyphs(row));
    for (const std::string& name : names) {
        for (int y = 0; y < static_cast<int>(grid.size()); ++y) {
            for (int x = 0; x < static_cast<int>(grid[y].size()); ++x) {
                std::string here;
                const int cells = ftxui::string_width(name);
                for (int i = 0; i < cells; ++i) here += at(grid, x + i, y);
                if (here != name || at(grid, x - 1, y) != " " || at(grid, x + cells, y) != " ") {
                    continue;
                }
                // walk to the border around the name
                Box b{x, y, x, y, name};
                while (b.x0 >= 0 && !(bits(at(grid, b.x0, y)) & 3)) --b.x0;
                while (b.x1 < 5000 && !(bits(at(grid, b.x1, y)) & 3)) ++b.x1;
                while (b.y0 >= 0 && !(bits(at(grid, b.x0, b.y0)) == 10)) --b.y0;
                while (b.y1 < 5000 && !(bits(at(grid, b.x0, b.y1)) == 9)) ++b.y1;
                if (b.x0 < 0 || b.y0 < 0 || b.x1 >= 5000 || b.y1 >= 5000) continue;
                boxes.push_back(b);
            }
        }
    }
    if (boxes.size() != names.size()) std::printf("boxes: %s", join(rows).c_str());
    assert(boxes.size() == names.size());
    const auto box_at = [&](int x, int y) {
        for (std::size_t i = 0; i < boxes.size(); ++i) {
            const Box& b = boxes[i];
            if (x >= b.x0 && x <= b.x1 && y >= b.y0 && y <= b.y1) return static_cast<int>(i);
        }
        return -1;
    };
    static const int dx[] = {0, 0, -1, 1}, dy[] = {-1, 1, 0, 0}, back[] = {1, 0, 3, 2};
    const auto head = [](const std::string& g) {
        return g == "▲" ? 0 : g == "▼" ? 1 : g == "◄" ? 2 : g == "►" ? 3 : -1;
    };
    std::multiset<std::string> found;
    std::set<std::pair<int, int>> used;  // start and end cells of lines already followed
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        const Box& b = boxes[i];
        for (int y = b.y0; y <= b.y1; ++y) {
            for (int x = b.x0; x <= b.x1; ++x) {
                for (int d = 0; d < 4; ++d) {
                    int cx = x + dx[d], cy = y + dy[d];
                    if (box_at(cx, cy) >= 0 ||
                        (x != b.x0 && x != b.x1 && y != b.y0 && y != b.y1)) {
                        continue;
                    }
                    // a line starts with a junction on the border, or an arrow pointing at it
                    const bool headed = head(at(grid, cx, cy)) == back[d];
                    const bool joined = bits(at(grid, x, y)) & (1 << d) &&
                                        !(x == b.x0 && y == b.y0) && !(x == b.x1 && y == b.y1) &&
                                        !(x == b.x0 && y == b.y1) && !(x == b.x1 && y == b.y0) &&
                                        (bits(at(grid, x, y)) != 3 && bits(at(grid, x, y)) != 12);
                    if (!headed && !joined) continue;
                    if (used.count({x * 100000 + y, d})) continue;
                    int dir = d;
                    std::string label;
                    std::vector<std::pair<int, int>> cells;
                    bool end_head = false;
                    int steps = 0;
                    while (box_at(cx, cy) < 0) {
                        assert(++steps < 50000);
                        const std::string g = at(grid, cx, cy);
                        cells.push_back({cx, cy});
                        if (head(g) >= 0 && !(steps == 1 && headed)) {
                            assert(head(g) == dir);
                            end_head = true;
                            assert(box_at(cx + dx[dir], cy + dy[dir]) >= 0);
                        } else if (steps == 1 && headed) {
                        } else if (bits(g) == 15) {  // a crossing: straight on
                        } else if (bits(g)) {
                            assert(bits(g) & (1 << back[dir]));
                            const int out = bits(g) & ~(1 << back[dir]);
                            assert(out == 1 || out == 2 || out == 4 || out == 8);
                            dir = out == 1 ? 0 : out == 2 ? 1 : out == 4 ? 2 : 3;
                        } else {  // a label written on a level line
                            assert(dir >= 2 && g == " ");
                            std::string text;
                            for (cx += dx[dir]; !bits(at(grid, cx, cy)) && head(at(grid, cx, cy)) < 0;
                                 cx += dx[dir]) {
                                assert(++steps < 50000);
                                text = dir == 3 ? text + at(grid, cx, cy) : at(grid, cx, cy) + text;
                            }
                            label = text.substr(0, text.find_last_not_of(' ') + 1);
                            label.erase(0, label.find_first_not_of(' '));
                            continue;
                        }
                        cx += dx[dir], cy += dy[dir];
                    }
                    const int other = box_at(cx, cy);
                    used.insert({cx * 100000 + cy, back[dir]});
                    used.insert({x * 100000 + y, d});
                    // a label beside an upright line
                    for (const auto& [lx, ly] : cells) {
                        const int here = bits(at(grid, lx, ly));  // or the corner of a self-loop
                        if (upright && (here == 3 || ((here == 6 || here == 5) && other == static_cast<int>(i))) &&
                            at(grid, lx + 1, ly) == " " &&
                            at(grid, lx + 2, ly) != " " && !bits(at(grid, lx + 2, ly)) &&
                            head(at(grid, lx + 2, ly)) < 0 && box_at(lx + 2, ly) < 0) {
                            assert(label.empty());
                            for (int k = lx + 2; at(grid, k, ly) != " " && !bits(at(grid, k, ly));
                                 ++k) {
                                label += at(grid, k, ly);
                            }
                        }
                    }
                    // or under a self-loop that hangs below its box
                    for (const auto& [lx, ly] : cells) {
                        const int here = bits(at(grid, lx, ly));
                        const std::string under = at(grid, lx, ly + 1);
                        if (upright || other != static_cast<int>(i) || !label.empty() ||
                            (here != 9 && here != 5) || under == " " || bits(under) ||
                            head(under) >= 0 || box_at(lx, ly + 1) >= 0) {
                            continue;
                        }
                        int k = lx;
                        while (at(grid, k - 1, ly + 1) != " " && !bits(at(grid, k - 1, ly + 1))) --k;
                        for (; at(grid, k, ly + 1) != " " && !bits(at(grid, k, ly + 1)); ++k) {
                            label += at(grid, k, ly + 1);
                        }
                    }
                    const std::string a = boxes[i].name, z = boxes[other].name;
                    std::string e = headed && end_head ? std::min(a, z) + "<>" + std::max(a, z)
                                    : end_head         ? a + ">" + z
                                    : headed           ? z + ">" + a
                                                       : std::min(a, z) + "-" + std::max(a, z);
                    char style = '-';
                    for (const auto& [lx, ly] : cells) {
                        const std::string g = at(grid, lx, ly);
                        if (g == "┆" || g == "┄") style = '.';
                        for (const char* heavy : {"┃", "━", "┏", "┓", "┗", "┛"}) {
                            if (g == heavy) style = '=';
                        }
                    }
                    found.insert(e + ":" + label + "/" + style);
                }
            }
        }
    }
    return found;
}

static std::multiset<std::string> wanted(const Flowchart& c) {
    std::multiset<std::string> out;
    for (const FlowEdge& e : c.edges) {
        const std::string a = c.nodes[e.from].text[0], z = c.nodes[e.to].text[0];
        const std::string s = e.head_from && e.head_to ? std::min(a, z) + "<>" + std::max(a, z)
                              : e.head_to ? a + ">" + z
                                          : std::min(a, z) + "-" + std::max(a, z);
        out.insert(s + ":" + e.label + "/" + e.line);
    }
    return out;
}

// A frame holds exactly the boxes of its subgraph.
static void check_frames(const Flowchart& c) {
    FlowLayout l;
    assert(layout_flowchart(c, std::vector<int>(c.groups.size()), l));
    for (std::size_t g = 0; g < c.groups.size(); ++g) {
        const FlowRect& f = l.frames[g];
        for (std::size_t n = 0; n < c.nodes.size(); ++n) {
            int of = c.nodes[n].group;
            while (of >= 0 && of != static_cast<int>(g)) of = c.groups[of].parent;
            const FlowRect& b = l.boxes[n];
            const bool inside = b.u > f.u && b.u + b.across < f.u + f.across && b.v > f.v &&
                                b.v + b.along < f.v + f.along;
            const bool apart = b.u >= f.u + f.across || b.u + b.across <= f.u ||
                               b.v >= f.v + f.along || b.v + b.along <= f.v;
            assert(of >= 0 ? inside : apart);
        }
    }
}

// An edge that closes no cycle goes the way the chart does.
static void check_direction(const Flowchart& c, const std::vector<Box>& boxes) {
    for (const FlowEdge& e : c.edges) {
        std::set<int> reached{e.to};
        for (std::size_t round = 0; round < c.nodes.size(); ++round) {
            for (const FlowEdge& f : c.edges) {
                if (reached.count(f.from)) reached.insert(f.to);
            }
        }
        if (reached.count(e.from)) continue;
        const Box &a = boxes[e.from], &b = boxes[e.to];  // in the order of the names
        const bool onward = c.way == "TD"   ? b.y0 > a.y1
                            : c.way == "BT" ? b.y1 < a.y0
                            : c.way == "LR" ? b.x0 > a.x1
                                            : b.x1 < a.x0;
        assert(onward);
    }
}

// Draws the chart and reads it back. False when it was not drawn.
static bool check(const std::string& source, int width = 1000) {
    Flowchart c;
    assert(parse_flowchart(source, c));
    const Rows rows = draw_flowchart(source, width);
    if (rows.empty()) return false;
    std::vector<std::string> names;
    for (const FlowNode& n : c.nodes) names.push_back(n.text[0]);
    for (const std::string& row : rows) assert(ftxui::string_width(row) <= width);
    std::vector<Box> boxes;
    const auto found = trace(rows, names, c.way == "TD" || c.way == "BT", boxes);
    check_frames(c);
    if (found != wanted(c)) {
        std::printf("--- source\n%s\n--- drawing\n%s--- found\n", source.c_str(), join(rows).c_str());
        for (const auto& e : found) std::printf("%s\n", e.c_str());
    }
    assert(found == wanted(c));
    check_direction(c, boxes);
    return true;
}

static const char* kCharts[] = {
    // branch and join
    "graph TD\n A[Start] --> B{Ok?}\n B -->|yes| C[Run]\n B -->|no| D[Stop]\n C --> E[End]\n D --> E",
    // cycle, both ways, parallel edges
    "graph TD\n A --> B --> C --> A",
    "graph LR\n A -->|there| B\n B -->|back| A\n A --- B",
    // self-loops
    "graph TD\n A --> A",
    "graph LR\n X --> Retry -->|again| Retry --> Y",
    // every line kind, crossing edges
    "graph TD\n A -.-> C\n A ==> D\n B <--> C\n B --- D",
    "graph LR\n A & B & C --> D & E & F",
    // long edges over other ranks
    "graph TD\n A --> B --> C --> D\n A -->|skip| D\n D -->|again| A\n B --> D",
    // subgraphs, nested, with edges in and out
    "graph TD\n Start --> A\n subgraph one [First group]\n  A --> B\n end\n B --> C\n C --> End",
    "graph LR\n subgraph outer [One very long title for this group]\n  subgraph inner\n   A\n  end\n"
    "  A --> B\n end\n C --> A\n B --> D",
    "graph TD\n subgraph left\n  A --> B\n end\n subgraph right\n  C --> D\n end\n A --> D\n C --> B\n"
    " E --> A",
};

static void test_directions() {
    for (const char* chart : kCharts) {
        for (const char* way : {"TD", "BT", "LR", "RL"}) {
            std::string source = chart;
            source.replace(6, 2, way);
            const bool drawn = check(source);
            if (!drawn) std::printf("not drawn: %s\n", source.c_str());
            assert(drawn);
        }
    }
}

static void test_random() {
    std::mt19937 random(20261218);
    const auto below = [&](int n) { return static_cast<int>(random() % n); };
    int drawn = 0;
    constexpr int kRuns = 3000;
    for (int run = 0; run < kRuns; ++run) {
        const char* ways[] = {"TD", "BT", "LR", "RL"};
        std::string source = std::string("graph ") + ways[below(4)] + "\n";
        const int nodes = 1 + below(7), edges = below(10);
        const bool grouped = below(4) == 0 && nodes > 2;
        const bool nested = grouped && below(2);
        for (int i = 0; i < nodes; ++i) {
            if (grouped && i == 0) source += "subgraph g [group]\n";
            if (nested && i == 1) source += "subgraph h\n";
            source += "n" + std::to_string(i) + "[N" + std::to_string(i) +
                      std::string(below(4), 'x') + "]\n";
            if (nested && i == 1) source += "end\n";
            if (grouped && i == nodes / 2) source += "end\n";
        }
        std::set<int> loops;
        for (int i = 0; i < edges; ++i) {
            const int a = below(nodes), b = below(nodes);
            if (a == b && !loops.insert(a).second) continue;
            const char* arrows[] = {"-->", "---", "-.->", "==>", "<-->"};
            source += "n" + std::to_string(a) + " " + arrows[below(5)];
            if (below(3) == 0) source += "|l" + std::to_string(i) + "|";
            source += " n" + std::to_string(b) + "\n";
        }
        drawn += check(source);
    }
    std::printf("random: %d of %d drawn\n", drawn, kRuns);
    assert(drawn == kRuns);
}

static void test_hostile() {
    const auto f = [](const std::string& s) { return draw_flowchart(s, 80); };
    assert(f("graph LR\n A[" + std::string(5000, 'x') + "]").empty());
    std::string many = "graph LR\n";
    for (int i = 0; i < 101; ++i) many += "A --> B\n";
    assert(f(many).empty());
    assert(f("graph LR\n a&b&c&d&e&f&g&h&i&j&k --> l&m&n&o&p&q&r&s&t&u").empty());  // 110 arrows
    std::string chain = "graph TD\n n0";  // deep: no recursion, still bounded
    for (int i = 1; i <= 100; ++i) chain += "-->n" + std::to_string(i);
    draw_flowchart(chain, 80);
    std::string back = chain;  // every edge closes a long cycle
    draw_flowchart(back + "\n n100 --> n0", 80);
    std::string deep = "graph TD\n";
    for (int i = 0; i < 200; ++i) deep += "subgraph s" + std::to_string(i) + "\n";
    deep += "A\n";
    for (int i = 0; i < 200; ++i) deep += "end\n";
    assert(f(deep).empty());
    std::string lone = "graph TD\n";
    for (int i = 0; i < 700; ++i) lone += "n" + std::to_string(i) + ";";
    assert(f(lone).empty());
    // many long edges would need a great many cells
    std::string dense = "graph TD\n" + chain.substr(9, 0);
    for (int i = 0; i < 50; ++i) dense += "n" + std::to_string(i) + "-->n" + std::to_string(i + 1) + "\n";
    for (int i = 0; i < 49; ++i) dense += "n0 -->n" + std::to_string(i + 2) + "\n";
    draw_flowchart(dense, 1000000);
    assert(f(dense).empty());
    for (const char* bad : {"graph TD\n A[\x1b[31m]", "graph TD\n A[\xff\xfe]", "graph TD\n \xc3",
                            "graph TD\n A[", "graph TD\n subgraph", "graph TD\n A -- ", "\0"}) {
        for (const std::string& row : draw_flowchart(bad, 80)) {
            assert(row.find('\x1b') == std::string::npos);
        }
    }
    assert(f("graph LR\n A[too wide for this] --> B[too wide for this]").size() == 3);
    assert(draw_flowchart("graph LR\n A --> B", 12).empty());
    assert(draw_flowchart("graph LR\n A --> B", 13).size() == 3);
    assert(draw_flowchart("graph LR\n A --> B", 0).empty());
    assert(draw_flowchart("graph LR\n A --> A\n A --> A", 80).empty());  // two loops on one box
}

static int failures = 0;
#define EXPECT(x) \
    ((x) ? void() : void((std::printf("line %d failed: %s\n", __LINE__, #x), ++failures)))

static bool parses(const std::string& source) {
    Flowchart c;
    return parse_flowchart(source, c);
}

static std::size_t edges_of(const std::string& source) {
    Flowchart c;
    return parse_flowchart(source, c) ? c.edges.size() : 0;
}

static void test_review() {
    Flowchart c;
    // a styling statement ends at its `;`, not at the end of the line
    EXPECT(edges_of("graph TD\n A --> B\n style A fill:#f9f; B --> C") == 2);
    EXPECT(edges_of("graph TD; A-->B; classDef x fill:#f00; B-->C") == 2);
    EXPECT(edges_of("graph TD; A-->B; click A \"http://x/;y\"; B-->C; linkStyle 0 x:y; C-->D") == 3);
    EXPECT(edges_of("graph TD\n direction --> B\n direction & B --> C") == 3);
    for (const char* word : {"click", "style", "class", "classDef", "linkStyle", "end", "subgraph"}) {
        EXPECT(!parses(std::string("graph TD\n A --> B\n ") + word + " --> C"));
        EXPECT(!parses(std::string("graph TD\n ") + word + " & A --> C"));
        EXPECT(!parses(std::string("graph TD\n A --> ") + word));
    }
    // a quoted subgraph name is still its id
    EXPECT(!parses("graph TD\n subgraph \"one\"\n  A\n end\n B --> one"));
    // spaces that are not ASCII would make a second box of the same name
    EXPECT(!parses("graph TD\n A\xc2\xa0--> B\n A --> C"));
    EXPECT(!parses("graph TD\n A\xe3\x80\x80--> B"));
    EXPECT(!parses("graph TD\n subgraph one\xc2\xa0\n  A\n end\n B --> one"));
    // nor may invisible characters
    for (const char* odd : {"\xe2\x80\x8b", "\xc2\xad", "\xe2\x81\xa0", "\xef\xbb\xbf"}) {
        EXPECT(!parses(std::string("graph TD\n A") + odd + " --> B"));
        EXPECT(!parses(std::string("graph TD\n A[x") + odd + "y] --> B"));
        EXPECT(!parses(std::string("graph TD\n A -->|x") + odd + "y| B"));
    }
    // a subgraph going its own way is not drawn
    EXPECT(!parses("graph TD\n subgraph s\n  direction LR\n  A --> B\n end"));
    EXPECT(parses("graph TD\n subgraph s\n  direction TB\n  A --> B\n end"));
    EXPECT(parses("graph LR\n subgraph s\n  direction LR;A --> B\n end"));
    // a label with nothing to see is no label
    for (const char* blank : {"<br>", " <br/> <br> ", "\xc2\xa0"}) {
        const std::string md = std::string("graph LR\n A -->|") + blank + "| B";
        EXPECT(parse_flowchart(md, c) && c.edges[0].label.empty());
        EXPECT(draw_flowchart(md, 80) == draw_flowchart("graph LR\n A --> B", 80));
    }
    // two heads need a line between them
    for (const char* way : {"TD", "BT"}) {
        const Rows rows = draw_flowchart(std::string("graph ") + way + "\n A <--> B", 80);
        EXPECT(join(rows).find("\xe2\x96\xb2\n  \xe2\x94\x82\n  \xe2\x96\xbc") != std::string::npos);
    }
    // the end of a longer arrow is not part of the label
    for (const char* cut : {"A-. a -.->B", "A -- a --->B", "A == a ===>B"}) {
        EXPECT(!parses(std::string("graph TD\n ") + cut));
    }
    // two frames of one name
    EXPECT(!parses("graph TD\n subgraph s\n  A\n end\n subgraph s\n  B\n end"));
    EXPECT(!parses("graph TD\n subgraph s [One]\n  A\n end\n subgraph \"s\"\n  B\n end"));
    // quotes around an edge label
    EXPECT(parse_flowchart("graph TD\n A -->|\"yes\"| B -- \"no (never)\" --> C", c) &&
           c.edges[0].label == "yes" && c.edges[1].label == "no (never)");
}

int main() {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);  // so a failing assert leaves its drawing
    test_parse();
    test_drawings();
    test_directions();
    test_random();
    test_hostile();
    test_review();
    assert(failures == 0);
    std::puts("PASS");
}
