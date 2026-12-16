#pragma once
#include <string>

#include "render.hpp"

// Decodes PNG, JPG, GIF (first frame), BMP, WebP, TIFF, SVG and, if built in, AVIF.
// The type is taken from the content, not the name. On failure the bitmap is empty and
// `error` says why.
Bitmap load_image(const std::string& path, std::string& error);

// Takes the bitmap's memory out of what is `left` for a document. One that does not fit is
// emptied, and nothing is kept after it.
bool keep_within(Bitmap& bitmap, std::size_t& left);
