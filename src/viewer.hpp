#pragma once
#include <ftxui/dom/elements.hpp>

#include "render.hpp"

// The image as layout cells, so scrolling and clipping work like text. `rows` of the picture
// are drawn, starting at `first_row`; by default all of them. `image.rgba` must outlive it.
ftxui::Element image_element(const Image& image, Size size, bool kitty, std::uint32_t id,
                             int first_row = 0, int rows = -1);

// Shows `body` scrolled down by `offset` lines in a viewport of `height` lines.
ftxui::Element scrolled(ftxui::Element body, int offset, int height);
