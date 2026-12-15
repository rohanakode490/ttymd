#include "viewer.hpp"

#include <ftxui/dom/node.hpp>
#include <ftxui/screen/screen.hpp>

using namespace ftxui;

namespace {

Color to_colour(const Rgb& c) { return Color::RGB(c.r, c.g, c.b); }

class ImageNode : public Node {
public:
    ImageNode(const Image& image, Size size, bool kitty, std::uint32_t id, int first, int rows)
        : image_(image), size_(size), kitty_(kitty), id_(id), first_(first), rows_(rows) {}

    void ComputeRequirement() override {
        requirement_.min_x = size_.cols;
        requirement_.min_y = rows_;
    }

    // Cells outside the visible area are dropped by the screen's stencil.
    void Render(Screen& screen) override {
        for (int line = 0; line < rows_; ++line) {
            const int row = first_ + line;  // row of the picture
            for (int col = 0; col < size_.cols; ++col) {
                const int x = box_.x_min + col, y = box_.y_min + line;
                if (x > box_.x_max || y > box_.y_max) continue;
                auto& cell = screen.CellAt(x, y);
                if (kitty_) {
                    cell.character = kitty_cell(row, col == 0);
                    cell.foreground_color =
                        Color::RGB((id_ >> 16) & 255, (id_ >> 8) & 255, id_ & 255);
                    continue;
                }
                const auto [top, bottom] = block_cell(image_, size_, col, row);
                if (top.visible) {
                    cell.character = "\xE2\x96\x80";  // upper half
                    cell.foreground_color = to_colour(top);
                    if (bottom.visible) cell.background_color = to_colour(bottom);
                } else if (bottom.visible) {
                    cell.character = "\xE2\x96\x84";  // lower half
                    cell.foreground_color = to_colour(bottom);
                }
            }
        }
    }

private:
    Image image_;
    Size size_;
    bool kitty_;
    std::uint32_t id_;
    int first_, rows_;
};

}  // namespace

Element image_element(const Image& image, Size size, bool kitty, std::uint32_t id,
                      int first_row, int rows) {
    return std::make_shared<ImageNode>(image, size, kitty, id, first_row,
                                       rows < 0 ? size.rows - first_row : rows);
}

Element scrolled(Element body, int offset, int height) {
    // frame centres the focused line, so focus the middle of the wanted window
    return std::move(body) | focusPosition(0, offset + (height - 1) / 2) | frame;
}
