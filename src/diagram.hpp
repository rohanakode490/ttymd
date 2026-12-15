#pragma once
#include <string>

#include "render.hpp"

// Draws a Mermaid diagram with the `mmdr` program, if it is installed. On failure the bitmap
// is empty and `error` says why.
Bitmap render_diagram(const std::string& mermaid, std::string& error);
