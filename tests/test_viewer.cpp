#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

#include <ftxui/screen/screen.hpp>

#include "viewer.hpp"

using namespace ftxui;

int main() {
    std::vector<std::uint8_t> pixels(40 * 100 * 4, 255);
    const Image image{pixels.data(), 40, 100};
    const Size size{4, 5};
    // two text lines, the 5-row image, ten text lines; the viewport shows 4 lines
    const auto draw = [&](int offset, bool kitty) {
        Elements lines{text("title"), text("")};
        lines.push_back(image_element(image, size, kitty, 0x010203));
        for (int i = 0; i < 10; ++i) lines.push_back(text("after " + std::to_string(i)));
        auto screen = Screen::Create(Dimension::Fixed(20), Dimension::Fixed(4));
        Render(screen, scrolled(vbox(std::move(lines)), offset, 4));
        return screen;
    };

    auto top = draw(0, true);
    assert(top.CellAt(0, 0).character == "t");
    assert(top.CellAt(0, 2).character == kitty_cell(0, true));
    assert(top.CellAt(3, 3).character == kitty_cell(1, false));
    assert(top.CellAt(4, 2).character != kitty_cell(0, false));  // nothing past the image
    assert(top.CellAt(0, 2).foreground_color == Color::RGB(1, 2, 3));

    // scrolled halfway into the image, the remaining rows are still the right ones
    auto mid = draw(4, true);
    assert(mid.CellAt(0, 0).character == kitty_cell(2, true));
    assert(mid.CellAt(0, 2).character == kitty_cell(4, true));
    assert(mid.CellAt(0, 3).character == "a");

    assert(draw(0, false).CellAt(0, 2).character == "\xE2\x96\x88");  // one colour: full block

    // a single row of an image, as a document line shows it
    auto one = Screen::Create(Dimension::Fixed(20), Dimension::Fixed(1));
    Render(one, image_element(image, size, true, 0x010203, 3, 1));
    assert(one.CellAt(0, 0).character == kitty_cell(3, true));

    std::puts("PASS");
}
