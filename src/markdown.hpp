#pragma once
#include <functional>
#include <string>
#include <vector>

#include "render.hpp"

enum Style : unsigned {
    kBold = 1,
    kItalic = 2,
    kStrike = 4,
    kCode = 8,
    kLink = 16,
    kDim = 32,
    kHeading1 = 64,
    kHeading2 = 128,
    kQuote = 256,
    kBullet = 512,
    kTask = 1024,
    kTableHead = 2048,
    kAdmonition = 4096,
    // parts of highlighted code
    kKeyword = 8192,
    kString = 16384,
    kComment = 32768,
    kNumber = 65536,
};

struct Span {
    std::string text;  // never contains control characters
    unsigned style = 0;
    std::string url;   // set for links
    std::string copy;  // set for a copy button: the text it copies
    int fold = 0;      // set for the summary line of a <details> section: its number
    bool open = false;  // and whether that section is shown
    int rows = 0;      // and how many lines of it follow
    // set for one row of an image: its source; `text` is then blanks as wide as the picture
    std::string image;
    int image_row = 0, image_rows = 0;
};
using Line = std::vector<Span>;

// An image source starting with this is a formula: the rest is its LaTeX. Control characters
// are removed from document text, so a document cannot forge it.
constexpr char kFormula = '\x01';
// Likewise for a Mermaid diagram: the rest is its source.
constexpr char kDiagram = '\x02';

// How many cells to give the image `src`, at most `max_cols` wide. `width_px` is the width the
// document asked for, or 0. {0, 0} means it cannot be shown, and its alt text is used.
using ImageSizer = std::function<Size(const std::string& src, int max_cols, int width_px)>;

// A Mermaid diagram as rows of text at most `max_cols` wide, or none to show its source.
using DiagramDrawer =
    std::function<std::vector<std::string>(const std::string& source, int max_cols)>;

// Whether <details> section number `id` (from 1, in document order) is shown; `open` is what
// the document asks for. Without one every section is shown, so that no text goes missing.
using FoldState = std::function<bool(int id, bool open)>;

// Where to scroll after sections opened or closed, so that the line `top` of `before` stays
// put; if it is gone, the summary that now hides it.
int keep_place(const std::vector<Line>& before, int top, const std::vector<Line>& after);

// Reads a document of at most 10 MB. On failure `out` is untouched and `error` says why.
bool read_document(const std::string& path, std::string& out, std::string& error);

// Text with control characters dropped and invalid UTF-8 replaced: what may be shown on screen.
std::string clean_for_display(const std::string& text);

// Markdown as screen lines wrapped to `width` cells. Without a sizer images show as alt text.
std::vector<Line> layout_markdown(const std::string& source, int width,
                                  const ImageSizer& images = {},
                                  const DiagramDrawer& diagrams = {},
                                  const FoldState& folds = {});
