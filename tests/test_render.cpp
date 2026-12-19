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

    // red above blue in a single cell
    const std::uint8_t two[] = {255, 0, 0, 255, 0, 0, 255, 255};
    assert(block_image({two, 1, 2}, {1, 1}) ==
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
