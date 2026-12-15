#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Image {
    const std::uint8_t* rgba;  // width * height * 4 bytes
    int width, height;
};

struct Size {
    int cols, rows;
};

struct Bitmap {
    std::vector<std::uint8_t> rgba;  // straight alpha
    int width = 0, height = 0;       // 0 x 0 when there is no picture
};

// The image on a clear canvas at least as large, anchored top left.
Bitmap pad(const Image& image, int width, int height);

// A smaller copy, so large pictures are not sent to the terminal at full size.
Bitmap shrink(const Image& image, int width, int height);

// Terminal cells for an image: natural size, shrunk to fit, aspect ratio kept.
Size fit(int width, int height, int cell_w, int cell_h, int max_cols, int max_rows);

// Kitty rows beyond this have no placeholder mark.
constexpr int kMaxRows = 100;

std::string base64(const std::uint8_t* data, std::size_t len);

// Sends the pixels to Kitty. They stay invisible until placeholder cells are printed.
std::string kitty_transmit(const Image& image, Size size, std::uint32_t id, bool tmux);
// One placeholder cell; its foreground colour must be the image id as RGB. Only the first
// cell of a row carries the row number; the rest continue from their left neighbour.
std::string kitty_cell(int row, bool first);
// Frees the image in the terminal.
std::string kitty_delete(std::uint32_t id, bool tmux);

struct Rgb {
    int r, g, b;
    bool visible;
};
struct BlockCell {
    Rgb top, bottom;
};
BlockCell block_cell(const Image& image, Size size, int col, int row);

// Sends the pixels to Kitty and prints the placeholder cells that show them.
std::string kitty_image(const Image& image, Size size, std::uint32_t id, bool tmux);

// Fallback for any colour terminal: two pixels per cell using the upper half block.
std::string block_image(const Image& image, Size size);
