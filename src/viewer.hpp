#pragma once
#include <ftxui/dom/elements.hpp>

#include "render.hpp"

// The image as layout cells, so scrolling and clipping work like text.
// `image.rgba` must outlive the element.
ftxui::Element image_element(const Image& image, Size size, bool kitty, std::uint32_t id);

// Shows `body` scrolled down by `offset` lines in a viewport of `height` lines.
ftxui::Element scrolled(ftxui::Element body, int offset, int height);
