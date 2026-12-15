// mdshow: spike for milestone 0, draws one image.
#include <cstdio>
#include <string>
#include <vector>
#include <cstring>
#include <random>

#include "formula.hpp"
#include "images.hpp"
#include "markdown.hpp"
#include "math_layout.hpp"
#include "render.hpp"
#include "terminal.hpp"
#include "unicode_math.hpp"

int main(int argc, char** argv) {
    const bool math = argc == 3 && std::strcmp(argv[1], "--math") == 0;
    if (argc != 2 && !math) {
        std::fputs("usage: mdshow FILE | mdshow --math LATEX\n", stderr);
        return 2;
    }
    const TermInfo term = detect_terminal();
    if (math && !term.kitty) {
        // Block characters drop thin strokes, so a formula would vanish: draw it as text.
        const std::string tex = clean_for_display(argv[2]);  // never raw bytes onto the screen
        std::vector<std::string> rows = layout_math(tex, term.cols - 2);
        if (rows.empty()) rows = {unicode_math(tex)};
        for (std::string& row : rows) {
            while (!row.empty() && row.back() == ' ') row.pop_back();
            std::printf("%s\n", row.c_str());
        }
        return 0;
    }
    std::string error;
    Bitmap bitmap;
    if (math) {
        // shortcut: white ink for dark terminals; ask the terminal for its colours in the viewer.
        bitmap = render_formula(argv[2], term.cell_h * 1.1f, 0xffffff, error);
    } else {
        bitmap = load_image(argv[1], error);
    }
    const Image image{bitmap.rgba.data(), bitmap.width, bitmap.height};
    if (!error.empty()) {
        std::fprintf(stderr, "mdshow: cannot %s %s: %s\n", math ? "typeset" : "read",
                     argv[argc - 1], error.c_str());
        return 1;
    }
    if (!term.tty) {  // never put escape codes into a pipe
        std::printf("%s\n", math ? argv[2] : "[image]");
        return 0;
    }
    const Size size =
        fit(image.width, image.height, term.cell_w, term.cell_h, term.cols, kMaxRows);
    std::random_device random;
    const std::string out = term.kitty
                                ? kitty_image(image, size, random() % 0xFFFFFF + 1, term.tmux)
                                : block_image(image, size);
    std::fwrite(out.data(), 1, out.size(), stdout);
}
