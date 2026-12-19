#include "render.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace {

// Kitty's row marks for Unicode placeholders, index = row number.
constexpr char32_t kRowMarks[kMaxRows] = {
    0x0305, 0x030D, 0x030E, 0x0310, 0x0312, 0x033D, 0x033E, 0x033F, 0x0346, 0x034A,
    0x034B, 0x034C, 0x0350, 0x0351, 0x0352, 0x0357, 0x035B, 0x0363, 0x0364, 0x0365,
    0x0366, 0x0367, 0x0368, 0x0369, 0x036A, 0x036B, 0x036C, 0x036D, 0x036E, 0x036F,
    0x0483, 0x0484, 0x0485, 0x0486, 0x0487, 0x0592, 0x0593, 0x0594, 0x0595, 0x0597,
    0x0598, 0x0599, 0x059C, 0x059D, 0x059E, 0x059F, 0x05A0, 0x05A1, 0x05A8, 0x05A9,
    0x05AB, 0x05AC, 0x05AF, 0x05C4, 0x0610, 0x0611, 0x0612, 0x0613, 0x0614, 0x0615,
    0x0616, 0x0617, 0x0657, 0x0658, 0x0659, 0x065A, 0x065B, 0x065D, 0x065E, 0x06D6,
    0x06D7, 0x06D8, 0x06D9, 0x06DA, 0x06DB, 0x06DC, 0x06DF, 0x06E0, 0x06E1, 0x06E2,
    0x06E4, 0x06E7, 0x06E8, 0x06EB, 0x06EC, 0x0730, 0x0732, 0x0733, 0x0735, 0x0736,
    0x073A, 0x073D, 0x073F, 0x0740, 0x0741, 0x0743, 0x0745, 0x0747, 0x0749, 0x074A};

void utf8(std::string& out, char32_t c) {
    if (c < 0x800) {
        out += static_cast<char>(0xC0 | (c >> 6));
    } else {
        if (c < 0x10000) {
            out += static_cast<char>(0xE0 | (c >> 12));
        } else {
            out += static_cast<char>(0xF0 | (c >> 18));
            out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        }
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
    }
    out += static_cast<char>(0x80 | (c & 0x3F));
}

std::string rgb(int r, int g, int b) {
    return std::to_string(r) + ';' + std::to_string(g) + ';' + std::to_string(b);
}

// One graphics command; tmux needs it wrapped, with every ESC doubled.
void command(std::string& out, const std::string& body, bool tmux) {
    if (tmux) out += "\x1bPtmux;\x1b";
    out += "\x1b_G" + body;
    if (tmux) out += '\x1b';
    out += "\x1b\\";
    if (tmux) out += "\x1b\\";
}

// Average over the area of sample (x, y) of a w x h grid; a pixel partly inside counts in part,
// so a grid that does not divide the picture, or is finer than it, neither shifts nor drops pixels.
Rgb sample(const Image& img, int x, int y, int w, int h) {
    // edges in units of 1/w and 1/h of a pixel, which keeps them whole numbers
    const long long left = static_cast<long long>(x) * img.width, right = left + img.width;
    const long long top = static_cast<long long>(y) * img.height, bottom = top + img.height;
    const long long first = left / w, last = (right - 1) / w;
    long long r = 0, g = 0, b = 0, a = 0;
    for (long long py = top / h; py * h < bottom; ++py) {
        const long long tall = std::min((py + 1) * h, bottom) - std::max(py * h, top);
        const std::uint8_t* line = img.rgba + py * img.width * 4;
        const auto add = [&](long long px, long long weight) {
            const std::uint8_t* p = line + px * 4;
            weight *= p[3];
            r += p[0] * weight;
            g += p[1] * weight;
            b += p[2] * weight;
            a += weight;
        };
        add(first, tall * (std::min((first + 1) * w, right) - left));
        if (last == first) continue;
        add(last, tall * (right - last * w));
        // the whole pixels between, which are nearly all of them in a large picture: one row
        // of at most 60000 of them fits in 32 bits, and this loop is the hot one
        std::uint32_t rs = 0, gs = 0, bs = 0, as = 0;
        for (const std::uint8_t* p = line + (first + 1) * 4; p < line + last * 4; p += 4) {
            rs += p[0] * p[3];
            gs += p[1] * p[3];
            bs += p[2] * p[3];
            as += p[3];
        }
        const long long weight = tall * w;
        r += rs * weight;
        g += gs * weight;
        b += bs * weight;
        a += as * weight;
    }
    if (a < 128LL * img.width * img.height) return {0, 0, 0, false};
    return {static_cast<int>((r + a / 2) / a), static_cast<int>((g + a / 2) / a),
            static_cast<int>((b + a / 2) / a), true};
}

}  // namespace

Size fit(int width, int height, int cell_w, int cell_h, int max_cols, int max_rows,
         double max_scale) {
    const double scale = std::min({max_scale, static_cast<double>(max_cols) * cell_w / width,
                                   static_cast<double>(max_rows) * cell_h / height});
    const auto cells = [](double pixels, int cell, int max) {
        return std::clamp(static_cast<int>(std::ceil(pixels / cell - 1e-9)), 1, std::max(1, max));
    };
    return {cells(width * scale, cell_w, max_cols), cells(height * scale, cell_h, max_rows)};
}

std::string base64(const std::uint8_t* data, std::size_t len) {
    static constexpr char table[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((len + 2) / 3 * 4);
    for (std::size_t i = 0; i < len; i += 3) {
        const std::size_t left = len - i;
        const std::uint32_t n = (data[i] << 16) | ((left > 1 ? data[i + 1] : 0) << 8) |
                                (left > 2 ? data[i + 2] : 0);
        out += table[n >> 18];
        out += table[(n >> 12) & 63];
        out += left > 1 ? table[(n >> 6) & 63] : '=';
        out += left > 2 ? table[n & 63] : '=';
    }
    return out;
}

std::string kitty_transmit(const Image& img, Size size, std::uint32_t id, bool tmux) {
    // shortcut: sends raw pixels; use compression or PNG when large documents feel slow.
    const std::string data =
        base64(img.rgba, static_cast<std::size_t>(img.width) * img.height * 4);
    constexpr std::size_t chunk = 4096;
    std::string out;
    for (std::size_t i = 0; i < data.size(); i += chunk) {
        std::string head;
        if (i == 0) {
            head = "a=T,U=1,q=2,f=32,s=" + std::to_string(img.width) +
                   ",v=" + std::to_string(img.height) + ",c=" + std::to_string(size.cols) +
                   ",r=" + std::to_string(size.rows) + ",i=" + std::to_string(id) + ",";
        } else {
            head = "q=2,";
        }
        head += i + chunk < data.size() ? "m=1;" : "m=0;";
        command(out, head + data.substr(i, chunk), tmux);
    }
    return out;
}

std::string kitty_cell(int row, bool first) {
    std::string out;
    utf8(out, 0x10EEEE);
    if (first) {
        utf8(out, kRowMarks[std::clamp(row, 0, kMaxRows - 1)]);
        utf8(out, kRowMarks[0]);  // column 0
    }
    return out;
}

std::string kitty_delete(std::uint32_t id, bool tmux) {
    std::string out;
    command(out, "a=d,d=I,q=2,i=" + std::to_string(id), tmux);
    return out;
}

Bitmap pad(const Image& img, int width, int height) {
    Bitmap out;
    out.width = std::max(width, img.width);
    out.height = std::max(height, img.height);
    out.rgba.assign(static_cast<std::size_t>(out.width) * out.height * 4, 0);
    for (int y = 0; y < img.height; ++y) {
        const std::uint8_t* from = img.rgba + static_cast<std::size_t>(y) * img.width * 4;
        std::copy(from, from + static_cast<std::size_t>(img.width) * 4,
                  out.rgba.begin() + static_cast<std::size_t>(y) * out.width * 4);
    }
    return out;
}

Bitmap shrink(const Image& img, int width, int height) {
    Bitmap out;
    out.width = std::clamp(width, 1, img.width);
    out.height = std::clamp(height, 1, img.height);
    out.rgba.reserve(static_cast<std::size_t>(out.width) * out.height * 4);
    for (int y = 0; y < out.height; ++y) {
        const int y0 = static_cast<long>(y) * img.height / out.height;
        const int y1 = static_cast<long>(y + 1) * img.height / out.height;
        for (int x = 0; x < out.width; ++x) {
            const int x0 = static_cast<long>(x) * img.width / out.width;
            const int x1 = static_cast<long>(x + 1) * img.width / out.width;
            long r = 0, g = 0, b = 0, a = 0;
            for (int py = y0; py < y1; ++py) {
                for (int px = x0; px < x1; ++px) {
                    const std::uint8_t* p =
                        img.rgba + (static_cast<std::size_t>(py) * img.width + px) * 4;
                    r += p[0] * p[3];
                    g += p[1] * p[3];
                    b += p[2] * p[3];
                    a += p[3];
                }
            }
            for (const long c : {r, g, b}) out.rgba.push_back(a ? c / a : 0);
            out.rgba.push_back(a / (static_cast<long>(x1 - x0) * (y1 - y0)));
        }
    }
    return out;
}

std::string utf8(char32_t c) {
    std::string out;
    utf8(out, c);
    return out;
}

BlockCell block_cell(const Image& img, Size size, int col, int row) {
    constexpr Rgb none{0, 0, 0, false};
    if (std::getenv("TTYMD_HALF_BLOCKS")) {
        const Rgb top = sample(img, col, row * 2, size.cols, size.rows * 2);
        const Rgb bottom = sample(img, col, row * 2 + 1, size.cols, size.rows * 2);
        if (top.visible) return {0x2580, top, bottom};       // upper half
        if (bottom.visible) return {0x2584, bottom, none};  // lower half
        return {' ', none, none};
    }

    Rgb part[6];  // two across, three down
    for (int i = 0; i < 6; ++i) {
        part[i] = sample(img, col * 2 + i % 2, row * 3 + i / 2, size.cols * 2, size.rows * 3);
    }
    int shown = 0;
    for (int i = 0; i < 6; ++i) shown |= part[i].visible << i;

    // A cell has two colours. With clear parts one of them is the background; otherwise take
    // the split with the least colour error: the one with the largest |sum|^2 / count over
    // both groups (times 60, to stay in integers). Part 0 is always in the first group, and
    // the unsplit cell is tried first, so a flat cell stays whole.
    int mask = shown;
    if (shown == 63) {
        // sums of every subset of the parts, each from a smaller one
        int r[64] = {}, g[64] = {}, b[64] = {}, count[64] = {};
        for (int set = 1; set < 64; ++set) {
            const int i = __builtin_ctz(set), rest = set & (set - 1);
            r[set] = r[rest] + part[i].r, g[set] = g[rest] + part[i].g;
            b[set] = b[rest] + part[i].b, count[set] = count[rest] + 1;
        }
        constexpr int share[] = {0, 60, 30, 20, 15, 12, 10};  // 60 / count
        const auto value = [&](int set) {
            return (r[set] * r[set] + g[set] * g[set] + b[set] * b[set]) * share[count[set]];
        };
        int best = -1;
        for (int split = 63; split > 0; split -= 2) {
            const int score = value(split) + value(63 - split);
            if (score > best) best = score, mask = split;
        }
    }
    if (mask == 0) return {' ', none, none};

    const auto average = [&](int which) {
        int r = 0, g = 0, b = 0, n = 0;
        for (int i = 0; i < 6; ++i) {
            if (which & (1 << i)) r += part[i].r, g += part[i].g, b += part[i].b, ++n;
        }
        return n ? Rgb{(r + n / 2) / n, (g + n / 2) / n, (b + n / 2) / n, true} : none;
    };
    // Unicode numbers the six-part characters by mask, leaving out the three that the older
    // block characters already cover.
    const char32_t glyph = mask == 63   ? 0x2588                            // full
                           : mask == 21 ? 0x258C                            // left half
                           : mask == 42 ? 0x2590                            // right half
                                        : 0x1FB00 + mask - 1 - (mask > 21) - (mask > 42);
    return {glyph, average(mask), average(shown & ~mask)};
}

std::string kitty_image(const Image& img, Size size, std::uint32_t id, bool tmux) {
    std::string out = kitty_transmit(img, size, id, tmux);

    const std::string colour =
        "\x1b[38;2;" + rgb((id >> 16) & 255, (id >> 8) & 255, id & 255) + "m";
    for (int row = 0; row < std::min(size.rows, kMaxRows); ++row) {
        out += colour;
        for (int col = 0; col < size.cols; ++col) out += kitty_cell(row, col == 0);
        out += "\x1b[39m\n";
    }
    return out;
}

std::string block_image(const Image& img, Size size) {
    std::string out;
    for (int row = 0; row < size.rows; ++row) {
        for (int col = 0; col < size.cols; ++col) {
            const auto [glyph, fg, bg] = block_cell(img, size, col, row);
            if (fg.visible) out += "\x1b[38;2;" + rgb(fg.r, fg.g, fg.b) + "m";
            if (bg.visible) out += "\x1b[48;2;" + rgb(bg.r, bg.g, bg.b) + "m";
            utf8(out, glyph);
            out += "\x1b[0m";
        }
        out += '\n';
    }
    return out;
}
