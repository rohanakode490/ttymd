#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "render.hpp"

static std::size_t count(const std::string& s, const std::string& what) {
    std::size_t n = 0;
    for (auto p = s.find(what); p != std::string::npos; p = s.find(what, p + what.size())) ++n;
    return n;
}

static std::string b64(const std::string& s) {
    return base64(reinterpret_cast<const std::uint8_t*>(s.data()), s.size());
}

int main() {
    assert(b64("") == "");
    assert(b64("f") == "Zg==");
    assert(b64("fo") == "Zm8=");
    assert(b64("foobar") == "Zm9vYmFy");

    // small images keep their size, big ones shrink, nothing becomes 0 cells
    assert(fit(100, 40, 10, 20, 80, 50).cols == 10 && fit(100, 40, 10, 20, 80, 50).rows == 2);
    assert(fit(2000, 1000, 10, 20, 80, 50).cols == 80 && fit(2000, 1000, 10, 20, 80, 50).rows == 20);
    assert(fit(100, 4000, 10, 20, 80, 50).rows == 50);
    assert(fit(1, 1, 10, 20, 80, 50).cols == 1 && fit(1, 1, 10, 20, 80, 50).rows == 1);

    std::vector<std::uint8_t> pixels(64 * 64 * 4, 255);
    const Image image{pixels.data(), 64, 64};
    const std::string cell = "\xF4\x8E\xBB\xAE";  // U+10EEEE

    const std::string plain = kitty_image(image, {4, 3}, 0x010203, false);
    assert(plain.rfind("\x1b_Ga=T,U=1,q=2,f=32,s=64,v=64,c=4,r=3,i=66051,m=1;", 0) == 0);
    assert(count(plain, cell) == 12);
    assert(count(plain, "\x1b[38;2;1;2;3m") == 3);  // the id travels as the colour
    assert(count(plain, "Ptmux") == 0);
    // 16384 bytes -> 21848 base64 characters -> 6 chunks of at most 4096
    assert(count(plain, "\x1b_G") == 6);
    assert(count(plain, "m=0;") == 1);

    const std::string mux = kitty_image(image, {4, 3}, 7, true);
    assert(count(mux, "\x1bPtmux;\x1b\x1b_G") == 6);
    assert(count(mux, cell) == 12);

    // images in small terminals may be drawn larger than life
    assert(fit(40, 40, 10, 20, 80, 50, 2).cols == 8 && fit(40, 40, 10, 20, 80, 50, 2).rows == 4);
    assert(fit(2000, 1000, 10, 20, 80, 50, 2).cols == 80);

    // one cell of 2 x 3 samples; '.' is clear
    const auto one_cell = [](const char* picture) {
        std::vector<std::uint8_t> px;
        for (const char* c = picture; *c; ++c) {
            const bool red = *c == 'r', blue = *c == 'b';
            for (const int v : {red ? 255 : 0, 0, blue ? 255 : 0, red || blue ? 255 : 0}) {
                px.push_back(v);
            }
        }
        return block_cell({px.data(), 2, 3}, {1, 1}, 0, 0);
    };
    BlockCell c = one_cell("rrbbbb");
    assert(c.glyph == 0x1FB02 && c.fg.r == 255 && c.bg.b == 255 && c.bg.visible);
    assert(one_cell("rbrbrb").glyph == 0x258C);  // the left half has its own character
    assert(one_cell("brbrbr").glyph == 0x258C);
    assert(one_cell(".r.r.r").glyph == 0x2590);  // and so has the right half
    assert(one_cell(".rr.r.").glyph == 0x1FB00 + 22 - 2);
    assert(one_cell("......").glyph == ' ');
    assert(one_cell("rrrrrr").glyph == 0x2588);
    c = one_cell("rrrr..");  // clear parts keep the terminal's background
    assert(c.glyph == 0x1FB0E && c.fg.r == 255 && !c.bg.visible);

    // the split with the least colour error, not the one around the two most different parts:
    // 120 is nearer to 0 than to 255, yet belongs with the 140s
    std::vector<std::uint8_t> greys;
    for (const int v : {0, 120, 140, 140, 140, 255}) {
        for (const int channel : {v, v, v, 255}) greys.push_back(channel);
    }
    c = block_cell({greys.data(), 2, 3}, {1, 1}, 0, 0);
    assert(c.glyph == 0x1FB00 && c.fg.r == 0 && c.bg.r == 159);

    // a part that covers half a pixel takes half of its colour: columns 0, 90, 255 in two parts
    std::vector<std::uint8_t> thirds;
    for (int y = 0; y < 3; ++y) {
        for (const int v : {0, 90, 255}) {
            for (const int channel : {v, v, v, 255}) thirds.push_back(channel);
        }
    }
    c = block_cell({thirds.data(), 3, 3}, {1, 1}, 0, 0);
    assert(c.glyph == 0x258C && c.fg.r == 30 && c.bg.r == 200);

    // one cell of a grey picture, given as its pixels' values row by row
    const auto grey_cell = [](int width, int height, const std::vector<int>& values, int alpha) {
        std::vector<std::uint8_t> px;
        for (const int v : values) {
            for (const int channel : {v, v, v, alpha}) px.push_back(channel);
        }
        return block_cell({px.data(), width, height}, {1, 1}, 0, 0);
    };

    // the whole pixels between a part's two edge pixels count too: parts five pixels wide
    std::vector<int> wide;
    for (int y = 0; y < 3; ++y) {
        for (const int v : {0, 100, 100, 100, 0, 200, 200, 200, 200, 200}) wide.push_back(v);
    }
    c = grey_cell(10, 3, wide, 255);
    assert(c.glyph == 0x258C && c.fg.r == 60 && c.bg.r == 200);

    // partial pixels count in part downwards too: the bottom third of four rows is a third of
    // the third row and all of the fourth
    c = grey_cell(2, 4, {0, 0, 0, 0, 0, 0, 240, 240}, 255);
    assert(c.glyph == 0x1FB0E && c.fg.r == 0 && c.bg.r == 180);

    // averages round to the nearest value: 100.5 is 101
    c = grey_cell(4, 3, {100, 101, 100, 101, 100, 101, 100, 101, 100, 101, 100, 101}, 255);
    assert(c.glyph == 0x2588 && c.fg.r == 101);

    // a part shows from half coverage up
    assert(grey_cell(2, 3, std::vector<int>(6, 200), 127).glyph == ' ');
    assert(grey_cell(2, 3, std::vector<int>(6, 200), 128).glyph == 0x2588);

    // red above blue in a single cell
    const std::uint8_t two[] = {255, 0, 0, 255, 0, 0, 255, 255};
    const std::uint8_t three[] = {255, 0, 0, 255, 255, 0, 0, 255, 0, 0, 255, 255};
    assert(block_image({three, 1, 3}, {1, 1}) ==
           "\x1b[38;2;255;0;0m\x1b[48;2;0;0;255m\xF0\x9F\xAC\x8E\x1b[0m\n");
    // for fonts without the six-part characters
    setenv("TTYMD_HALF_BLOCKS", "1", 1);
    assert(block_image({two, 1, 2}, {1, 1}) ==
           "\x1b[38;2;255;0;0m\x1b[48;2;0;0;255m\xE2\x96\x80\x1b[0m\n");
    unsetenv("TTYMD_HALF_BLOCKS");

    // padding keeps the pixels where they are and adds clear space right and below
    const Bitmap padded = pad({two, 1, 2}, 2, 3);
    assert(padded.width == 2 && padded.height == 3 && padded.rgba.size() == 24);
    assert(padded.rgba[0] == 255 && padded.rgba[8 + 2] == 255 && padded.rgba[7] == 0 &&
           padded.rgba[23] == 0);

    std::puts("PASS");
}
