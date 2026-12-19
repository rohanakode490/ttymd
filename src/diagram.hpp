#pragma once
#include <string>
#include <vector>

#include "render.hpp"

// Draws a Mermaid diagram with the `mmdr` program, if it is installed. `dark` picks light
// ink for dark terminals. On failure the bitmap is empty and `error` says why.
Bitmap render_diagram(const std::string& mermaid, bool dark, std::string& error);

// Draws a flowchart as rows of text. Empty when it cannot be drawn correctly, or not
// within `max_cols` cells.
std::vector<std::string> draw_diagram_text(const std::string& mermaid, int max_cols);
