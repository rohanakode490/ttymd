#pragma once
#include <string>
#include <vector>

enum Style : unsigned {
    kBold = 1,
    kItalic = 2,
    kStrike = 4,
    kCode = 8,
    kLink = 16,
    kDim = 32,
    kHeading1 = 64,
    kHeading2 = 128,
};

struct Span {
    std::string text;  // never contains control characters
    unsigned style = 0;
    std::string url;   // set for links
    std::string copy;  // set for a copy button: the text it copies
};
using Line = std::vector<Span>;

// Markdown as screen lines wrapped to `width` cells.
std::vector<Line> layout_markdown(const std::string& source, int width);
