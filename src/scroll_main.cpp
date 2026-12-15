// mdscroll: spike for milestone 0, an image and a copy button inside a scrolling view.
#include <algorithm>
#include <cstdio>
#include <iostream>
#include <random>
#include <string>

#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/screen/terminal.hpp>

#include "images.hpp"
#include "terminal.hpp"
#include "viewer.hpp"

using namespace ftxui;

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fputs("usage: mdscroll IMAGE\n", stderr);
        return 2;
    }
    std::string error;
    const Bitmap picture = load_image(argv[1], error);
    if (!error.empty()) {
        std::fprintf(stderr, "mdscroll: cannot read %s: %s\n", argv[1], error.c_str());
        return 1;
    }
    const TermInfo term = detect_terminal();
    if (!term.tty) {
        std::fputs("mdscroll: needs a terminal\n", stderr);
        return 1;
    }
    const Image image{picture.rgba.data(), picture.width, picture.height};
    std::random_device random;
    const std::uint32_t id = random() % 0xFFFFFF + 1;
    // the image id is a 24-bit colour, so it must not be rounded to a palette
    if (term.kitty) ftxui::Terminal::SetColorSupport(ftxui::Terminal::Color::TrueColor);

    auto screen = ScreenInteractive::Fullscreen();
    const std::string code = "for f in images/*; do echo \"$f\"; done";
    std::string status = "j/k or wheel: scroll   c or click: copy   q: quit";
    const auto copy = [&] {
        status = copy_to_clipboard(code) ? "copied" : "sent to terminal (it may ignore it)";
    };
    auto button = Button(" copy ", copy, ButtonOption::Ascii());

    int offset = 0;
    Size sent{0, 0};
    auto page = Renderer(button, [&] {
        const int width = screen.dimx(), height = std::max(1, screen.dimy() - 1);
        const Size size = fit(image.width, image.height, term.cell_w, term.cell_h,
                              std::max(1, width), kMaxRows);
        if (term.kitty && (size.cols != sent.cols || size.rows != sent.rows)) {
            sent = size;
            // after drawing, and on the alternate screen, where Kitty keeps its own images
            screen.Post([&, size] {
                std::cout << kitty_transmit(image, size, id, term.tmux) << std::flush;
            });
        }
        Elements lines{text("Scroll test") | bold, text("")};
        for (int i = 1; i <= 8; ++i) lines.push_back(text("line above " + std::to_string(i)));
        lines.push_back(image_element(image, size, term.kitty, id));
        lines.push_back(text(""));
        lines.push_back(hbox({text("bash") | dim, filler(), button->Render()}));
        lines.push_back(text(code));
        lines.push_back(text(""));
        for (int i = 1; i <= 30; ++i) lines.push_back(text("line below " + std::to_string(i)));

        auto body = vbox(std::move(lines));
        body->ComputeRequirement();
        offset = std::clamp(offset, 0, std::max(0, body->requirement().min_y - height));
        return vbox({scrolled(body, offset, height) | flex, text(status) | inverted});
    });

    page |= CatchEvent([&](Event event) {
        const int step_page = std::max(1, screen.dimy() - 2);
        int step = 0;
        if (event.is_mouse()) {
            if (event.mouse().button == Mouse::WheelDown) step = 3;
            if (event.mouse().button == Mouse::WheelUp) step = -3;
        }
        if (event == Event::Character('j') || event == Event::ArrowDown) step = 1;
        if (event == Event::Character('k') || event == Event::ArrowUp) step = -1;
        if (event == Event::PageDown || event == Event::Character(' ')) step = step_page;
        if (event == Event::PageUp || event == Event::Character('b')) step = -step_page;
        if (step) {
            offset += step;  // clamped on the next draw
            return true;
        }
        if (event == Event::Character('c')) {
            copy();
            return true;
        }
        if (event == Event::Character('q')) {
            if (term.kitty) std::cout << kitty_delete(id, term.tmux) << std::flush;
            screen.ExitLoopClosure()();
            return true;
        }
        return false;  // mouse clicks go on to the button
    });
    screen.Loop(page);
}
