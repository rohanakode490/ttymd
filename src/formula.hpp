#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Bitmap {
    std::vector<std::uint8_t> rgba;  // straight alpha, transparent background
    int width = 0, height = 0;       // 0 x 0 on failure
};

// Typesets a LaTeX formula. `text_px` is the font size in pixels, `rgb` the ink colour.
// On failure the bitmap is empty and `error` says why.
Bitmap render_formula(const std::string& tex, float text_px, std::uint32_t rgb,
                      std::string& error);
