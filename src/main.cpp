// mdshow: spike for milestone 0, draws one image.
#include <cstdio>
#include <cstring>
#include <random>

#include "formula.hpp"
#include "render.hpp"
#include "terminal.hpp"

int main(int argc, char** argv) {
    const bool math = argc == 3 && std::strcmp(argv[1], "--math") == 0;
    if (argc != 2 && !math) {
        std::fputs("usage: mdshow FILE | mdshow --math LATEX\n", stderr);
        return 2;
    }
    const TermInfo term = detect_terminal();
    std::string error;
    Picture picture{{nullptr, nullptr}, 0, 0};
    Bitmap formula;
    Image image{};
    if (math) {
        // shortcut: white ink for dark terminals; ask the terminal for its colours in the viewer.
        formula = render_formula(argv[2], term.cell_h * 1.1f, 0xffffff, error);
        image = {formula.rgba.data(), formula.width, formula.height};
    } else {
        picture = load_picture(argv[1], error);
        image = {picture.rgba.get(), picture.width, picture.height};
    }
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
