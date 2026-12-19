#undef NDEBUG
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "flowchart.hpp"
#include "flowchart_picture.hpp"

constexpr int kW = 10, kH = 20;

static bool overlap(const FlowBox& a, const FlowBox& b) {
    return a.x0 < b.x1 - 0.5 && b.x0 < a.x1 - 0.5 && a.y0 < b.y1 - 0.5 && b.y0 < a.y1 - 0.5;
}

// How far inside the shape a point is: 0 on the outline, positive within, negative outside.
static double depth(const FlowShape& n, FlowSpot p) {
    const double a = (n.box.x1 - n.box.x0) / 2, b = (n.box.y1 - n.box.y0) / 2;
    const double x = std::abs(p.x - n.box.x0 - a), y = std::abs(p.y - n.box.y0 - b);
    const double side = std::min(a - x, b - y);
    if (n.shape == '{') return (1 - x / a - y / b) * std::min(a, b);
    if (n.shape == 'o') return (1 - std::hypot(x / a, y / b)) * std::min(a, b);
    if (n.shape == '[') return side;
    if (n.shape == 'd') {  // a cylinder: its caps are half ellipses
        const double r = std::min(kH * 0.35, b / 3);
        return std::min(a - x, b - r + r * std::sqrt(std::max(0.0, 1 - x * x / a / a)) - y);
    }
    const double r = std::min({a, b, n.shape == 's' ? b : kH * 0.6});  // rounded corners
    const double dx = x - a + r, dy = y - b + r;
    return dx > 0 && dy > 0 ? r - std::hypot(dx, dy) : side;
}

// No line runs through a node, every line ends on its nodes, and words keep to themselves.
static void check(const std::string& source) {
    Flowchart chart;
    FlowScene s;
    assert(parse_flowchart(source, chart));
    if (!flowchart_scene(source, kW, kH, s)) return;
    assert(s.width > 0 && s.height > 0 && s.width <= 8000 && s.height <= 8000);
    assert(s.nodes.size() == chart.nodes.size() && s.edges.size() == chart.edges.size());
    const auto inside = [&](const FlowBox& b) {
        return b.x0 >= 0 && b.y0 >= 0 && b.x1 <= s.width && b.y1 <= s.height;
    };
    for (std::size_t n = 0; n < s.nodes.size(); ++n) {
        assert(inside(s.nodes[n].box));
        for (std::size_t m = 0; m < n; ++m) assert(!overlap(s.nodes[n].box, s.nodes[m].box));
    }
    for (std::size_t e = 0; e < s.edges.size(); ++e) {
        const std::vector<FlowSpot>& p = s.edges[e].points;
        assert(p.size() >= 2);
        const FlowSpot ends[2] = {p.front(), p.back()};
        const int a = chart.edges[e].from, b = chart.edges[e].to;
        for (const FlowSpot& end : ends) {
            const bool on = std::abs(depth(s.nodes[a], end)) < 1.5 ||
                            std::abs(depth(s.nodes[b], end)) < 1.5;
            if (!on) {
                std::printf("loose end %g %g\n%s\n", end.x, end.y, source.c_str());
                for (const int n : {a, b}) {
                    const FlowShape& f = s.nodes[n];
                    std::printf("node %c %g %g %g %g\n", f.shape, f.box.x0, f.box.y0, f.box.x1, f.box.y1);
                }
            }
            std::fflush(stdout);
            assert(on);
        }
        for (std::size_t i = 0; i + 1 < p.size(); ++i) {
            assert(p[i].x == p[i + 1].x || p[i].y == p[i + 1].y);
            for (int step = 0; step <= 100; ++step) {
                const FlowSpot at{p[i].x + (p[i + 1].x - p[i].x) * step / 100,
                                  p[i].y + (p[i + 1].y - p[i].y) * step / 100};
                assert(at.x >= 0 && at.y >= 0 && at.x <= s.width && at.y <= s.height);
                for (const FlowShape& node : s.nodes) {
                    if (depth(node, at) > 1.5) std::printf("through a node\n%s\n", source.c_str());
                    assert(depth(node, at) <= 1.5);
                }
            }
        }
    }
    std::vector<FlowBox> words;
    for (const auto* list : {&s.labels, &s.titles}) {
        for (const FlowWords& w : *list) {
            if (w.text.empty()) continue;
            assert(inside(w.box));
            for (const FlowShape& node : s.nodes) assert(!overlap(w.box, node.box));
            for (const FlowBox& other : words) assert(!overlap(w.box, other));
            words.push_back(w.box);
        }
    }
}

static const char* const kCharts[] = {
    "graph TD\n A --> B --> C",
    "graph LR\n A[Markdown] --> B(Parser) --> C([Terminal]) --> D[(Cache)] --> E((End))",
    "graph TD\n A{Is it working?} -->|yes| B[Ship it] & C{No idea} -->|no| D((?))\n C --> A",
    "graph BT\n A --> B & C & D\n B & C --> E{E}\n E -.->|again| A\n D ==> E",
    "graph RL\n A((go)) -->|a long label here| A\n A --> B{B} --> B",
    "graph TD\n A{loop} --> A\n A <--> B[(db)]",
    "flowchart LR\n subgraph one [Front end]\n  A[Browser] --> B{Cached?}\n end\n"
    " subgraph two [Back end]\n  C([API]) --> D[(Database)]\n end\n B -->|miss| C\n B -->|hit| A",
    "graph TD\n A{{h}} --> B>flag] --> C[[sub]] --> D(((twice)))\n A --- D",
};

static void test_scenes() {
    FlowScene s;
    for (const char* source : kCharts) {
        check(source);
        assert(flowchart_scene(source, kW, kH, s));
    }
    // shapes survive, and a diamond is bigger than a box with the same words
    assert(flowchart_scene("graph LR\n A{word} --> B[word] --> C(word) --> D([word]) --> E((w))"
                           " --> F[(word)]", kW, kH, s));
    const std::string shapes = {s.nodes[0].shape, s.nodes[1].shape, s.nodes[2].shape,
                                s.nodes[3].shape, s.nodes[4].shape, s.nodes[5].shape};
    assert(shapes == "{[(sod");
    assert(s.nodes[0].box.y1 - s.nodes[0].box.y0 > s.nodes[1].box.y1 - s.nodes[1].box.y0);
    // text keeps the size of the terminal's: the picture follows the cell
    FlowScene big;
    assert(flowchart_scene("graph TD\n A --> B", kW, kH, s));
    assert(flowchart_scene("graph TD\n A --> B", 2 * kW, 2 * kH, big));
    assert(big.width == 2 * s.width && big.height == 2 * s.height);
    // wide characters get their two cells
    FlowScene wide;
    assert(flowchart_scene("graph LR\n A[abcd] --> B", kW, kH, s));
    assert(flowchart_scene("graph LR\n A[\xe6\x97\xa5\xe6\x9c\xac] --> B", kW, kH, wide));
    assert(s.width == wide.width);
    // not a flowchart, not drawable, or too big
    assert(!flowchart_scene("sequenceDiagram\n A->>B: hi", kW, kH, s));
    assert(!flowchart_scene("graph TD\n A --> A\n A --> A", kW, kH, s));
    std::string chain = "graph TD\n n0";
    for (int i = 1; i < 90; ++i) chain += " --> n" + std::to_string(i);
    assert(!flowchart_scene(chain, 32, 64, s));
}

// Random charts: whatever is accepted keeps the promises.
static void test_random() {
    std::mt19937 random(7);
    const auto pick = [&](int n) { return static_cast<int>(random() % n); };
    const char* shapes[][2] = {{"[", "]"}, {"{", "}"}, {"((", "))"}, {"(", ")"}, {"[(", ")]"}};
    const char* arrows[] = {"-->", "---", "-.->", "==>", "<-->"};
    const char* ways[] = {"TD", "BT", "LR", "RL"};
    for (int round = 0; round < 1500; ++round) {
        std::string source = std::string("graph ") + ways[pick(4)] + '\n';
        const int nodes = 2 + pick(7);
        const bool grouped = pick(3) == 0;
        for (int n = 0; n < nodes; ++n) {
            const int shape = pick(5);
            if (grouped && n == 0) source += "subgraph s [Group]\n";
            source += "n" + std::to_string(n) + shapes[shape][0] +
                      std::string(1 + pick(14), 'x') + shapes[shape][1] + '\n';
            if (grouped && n == nodes / 2) source += "end\n";
        }
        for (int e = 1 + pick(9); e > 0; --e) {
            source += "n" + std::to_string(pick(nodes)) + ' ' + arrows[pick(5)];
            if (pick(3) == 0) source += "|" + std::string(1 + pick(9), 'y') + "|";
            source += " n" + std::to_string(pick(nodes)) + '\n';
        }
        check(source);
    }
}

static std::size_t inked(const Bitmap& b, bool light) {
    std::size_t n = 0;
    for (std::size_t i = 0; i < b.rgba.size(); i += 4) {
        n += b.rgba[i + 3] > 200 && (b.rgba[i + 1] > 130) == light;
    }
    return n;
}

static void test_pictures() {
    std::string error;
    for (const char* source : kCharts) {
        FlowScene s;
        assert(flowchart_scene(source, kW, kH, s));
        const Bitmap b = render_flowchart(source, kW, kH, true, error);
        if (!error.empty()) std::printf("%s\n", error.c_str());
        assert(error.empty() && b.width == s.width && b.height == s.height);
        assert(b.rgba.size() == static_cast<std::size_t>(b.width) * b.height * 4);
        assert(b.rgba[3] == 0);  // a clear background
        assert(inked(b, true) > 100 && inked(b, false) == 0);
    }
    const Bitmap light = render_flowchart(kCharts[0], kW, kH, false, error);
    assert(inked(light, false) > 100 && inked(light, true) == 0);
    // words no cell wide leave the rest of the picture drawn
    for (const char* source : {"graph TD\n A -->|\xcc\x81| B", "graph TD\n subgraph \xcc\x81\n A\n end"}) {
        assert(render_flowchart(source, kW, kH, true, error).width > 0 && error.empty());
    }
    // Pango markup is just text
    assert(render_flowchart("graph TD\n A[\"<span size='99999999'>x</span>\"]", kW, kH, true,
                            error).width < 1000);
    assert(render_flowchart("pie\n \"a\": 1", kW, kH, true, error).width == 0 && error.empty());
}

int main() {
    test_scenes();
    test_random();
    test_pictures();
    std::puts("ok");
}
