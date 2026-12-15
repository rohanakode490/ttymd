#pragma once
#include <cstdint>
#include <string>

#include "render.hpp"

// Typesets a LaTeX formula. `text_px` is the font size in pixels, `rgb` the ink colour.
// On failure the bitmap is empty and `error` says why.
Bitmap render_formula(const std::string& tex, float text_px, std::uint32_t rgb,
                      std::string& error);
