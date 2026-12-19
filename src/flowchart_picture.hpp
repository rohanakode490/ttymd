// Flowcharts as pictures, for terminals that show real images.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "render.hpp"

// What gets painted, in pixels.
struct FlowBox {
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
struct FlowShape {
    FlowBox box;
    char shape = '[';  // as FlowNode::shape
    std::vector<std::string> text;
};
struct FlowSpot {
    double x = 0, y = 0;
};
struct FlowStroke {
    std::vector<FlowSpot> points;  // from one node's outline to the other's
    char line = '-';
    bool head_start = false, head_end = false;
};
struct FlowWords {
    FlowBox box;  // the text is centred in it, and made smaller if need be
    std::string text;
    bool left = false;  // start at the box's left side instead
};
struct FlowScene {
    int width = 0, height = 0;
    std::vector<FlowShape> nodes;
    std::vector<FlowStroke> edges;  // as in the chart
    std::vector<FlowBox> frames;
    std::vector<FlowWords> labels, titles;
};

// Places a Mermaid flowchart on a grid of the terminal's cells. False when it is not one, or
// cannot be drawn correctly or within the size limits.
bool flowchart_scene(const std::string& source, int cell_w, int cell_h, FlowScene& scene);

// The picture, on a clear background, drawn in a child process. `dark` picks light ink.
// Empty with no `error` when flowchart_scene() says no.
Bitmap render_flowchart(const std::string& source, int cell_w, int cell_h, bool dark,
                        std::string& error);
