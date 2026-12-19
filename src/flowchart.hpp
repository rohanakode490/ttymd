// Mermaid flowcharts: parsing, layout and drawing with box characters.
#pragma once
#include <string>
#include <vector>

struct FlowNode {
    std::string id;
    std::vector<std::string> text;  // the lines of its label
    int group = -1;                 // the innermost subgraph holding it
    // for pictures: '[' box, '(' rounded, 's' stadium, '{' diamond, 'o' circle, 'd' database
    char shape = '[';
};
struct FlowEdge {
    int from = 0, to = 0;
    std::string label;
    char line = '-';  // '-' solid, '.' dotted, '=' thick
    bool head_from = false, head_to = false;
};
struct FlowGroup {
    std::string id, title;
    int parent = -1;  // always an earlier group
};
struct Flowchart {
    std::string way = "TD";  // TD, BT, LR or RL
    std::vector<FlowNode> nodes;
    std::vector<FlowEdge> edges;
    std::vector<FlowGroup> groups;
};

// False for anything that is not understood completely: better the source than a wrong picture.
bool parse_flowchart(const std::string& source, Flowchart& chart);

// Positions in cells: `u` runs across the ranks and `v` from rank to rank (not yet mirrored
// for BT and RL). For TD that is x and y, for LR y and x.
struct FlowPoint {
    int u = 0, v = 0;
};
struct FlowRect {
    int u = 0, v = 0, across = 0, along = 0;
};
struct FlowLayout {
    std::vector<FlowRect> boxes;   // per node
    std::vector<FlowRect> frames;  // per group
    // per edge: corners of the line, from one box border to the other
    std::vector<std::vector<FlowPoint>> paths;
    std::vector<FlowPoint> labels;  // per edge, where its label starts
    int across = 0, along = 0;
};

// `room` widens the groups whose title found no place. `grow`, if given, makes each node's box
// that many cells wider (u) and taller (v) on the screen. False when the chart is too big.
bool layout_flowchart(const Flowchart& chart, const std::vector<int>& room, FlowLayout& layout,
                      const std::vector<FlowPoint>& grow = {});

struct FlowCells {  // screen cells in one row
    int x = 0, y = 0, width = 0;
};
struct FlowDrawing {
    std::vector<std::string> rows;  // as box characters
    FlowLayout layout;
    std::vector<FlowCells> labels, titles;  // where each edge label and group title went
};

// Lays the chart out and draws it, checking that nothing runs into anything else. False when
// it cannot be drawn correctly.
bool draw_chart(const Flowchart& chart, const std::vector<FlowPoint>& grow, FlowDrawing& drawing);

// The chart as rows of text at most `max_cols` cells wide, or none.
std::vector<std::string> draw_flowchart(const std::string& source, int max_cols);
