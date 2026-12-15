// mdpreview: read a Markdown file in the terminal.
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <deque>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>

#include "markdown.hpp"
#include "terminal.hpp"

using namespace ftxui;

namespace {

// Palette colours, so the terminal's theme decides the actual shades.
Element span_element(const Span& s) {
    Element e = text(s.text);
    if (s.style & kHeading1) e = e | bold | underlined | color(Color::MagentaLight);
    if (s.style & kHeading2) e = e | bold | color(Color::CyanLight);
    if (s.style & kBold) e = e | bold;
    if (s.style & kItalic) e = e | italic;
    if (s.style & kStrike) e = e | strikethrough;
    if (s.style & kCode) e = e | color(Color::YellowLight);
    if (s.style & kDim) e = e | dim;
    if (s.style & kLink) e = e | underlined | color(Color::BlueLight) | hyperlink(s.url);
    return e;
}

// A copy button as last drawn: where it is and what it copies.
struct CopyButton {
    Box box;
    const std::string* code;
};

Element line_element(const Line& line, std::deque<CopyButton>& buttons) {
    if (line.empty()) return text("");  // an empty row still takes a row
    Elements parts;
    for (const Span& s : line) {
        Element e = span_element(s);
        if (!s.copy.empty()) {
            buttons.push_back({{}, &s.copy});  // a deque never moves what reflect() points at
            e = e | reflect(buttons.back().box);
        }
        parts.push_back(std::move(e));
    }
    return hbox(std::move(parts));
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fputs("usage: mdpreview FILE.md\n", stderr);
        return 2;
    }
    std::ifstream file(argv[1], std::ios::binary);
    const std::string source{std::istreambuf_iterator<char>(file), {}};
    if (!file.is_open() || file.bad()) {
        std::fprintf(stderr, "mdpreview: cannot read %s\n", argv[1]);
        return 1;
    }
    if (!isatty(STDOUT_FILENO)) {  // piped: plain text, no escape codes
        for (const Line& line : layout_markdown(source, 80)) {
            for (const Span& s : line) std::cout << s.text;
            std::cout << '\n';
        }
        return 0;
    }

    auto screen = ScreenInteractive::Fullscreen();
    std::vector<Line> lines;
    int width = 0, offset = 0;
    std::deque<CopyButton> buttons;
    std::string status;
    const auto copy = [&](const std::string& code) {
        const auto count = std::count(code.begin(), code.end(), '\n') + 1;
        const std::string what = std::to_string(count) + (count == 1 ? " line" : " lines");
        status = copy_to_clipboard(code) ? "copied " + what
                                         : "sent " + what + " to the terminal (it may ignore it)";
    };

    auto page = Renderer([&] {
        const int height = std::max(1, screen.dimy() - 1);
        if (screen.dimx() != width) {
            const std::size_t before = lines.size();
            width = std::max(1, screen.dimx());
            lines = layout_markdown(source, width);
            // stay at roughly the same place in the document
            if (before) offset = static_cast<int>(offset * lines.size() / before);
        }
        const int total = static_cast<int>(lines.size());
        const int last = std::max(0, total - height);
        offset = std::clamp(offset, 0, last);
        Elements visible;
        buttons.clear();
        for (int i = offset; i < std::min(total, offset + height); ++i) {
            visible.push_back(line_element(lines[i], buttons));
        }
        const int percent = last ? offset * 100 / last : 100;
        const std::string help = "j/k scroll  space page  c copy  q quit";
        return vbox({vbox(std::move(visible)) | flex,
                     text(" " + std::to_string(percent) + "%  " +
                          (status.empty() ? help : status)) |
                         inverted});
    });

    page |= CatchEvent([&](Event event) {
        const int page_step = std::max(1, screen.dimy() - 2);
        int step = 0;
        if (event.is_mouse()) {
            const Mouse& mouse = event.mouse();
            if (mouse.button == Mouse::Left && mouse.motion == Mouse::Pressed) {
                for (const CopyButton& b : buttons) {
                    if (!b.box.Contain(mouse.x, mouse.y)) continue;
                    copy(*b.code);
                    return true;
                }
            }
            if (event.mouse().button == Mouse::WheelDown) step = 3;
            if (event.mouse().button == Mouse::WheelUp) step = -3;
        }
        if (event == Event::Character('j') || event == Event::ArrowDown) step = 1;
        if (event == Event::Character('k') || event == Event::ArrowUp) step = -1;
        if (event == Event::PageDown || event == Event::Character(' ')) step = page_step;
        if (event == Event::PageUp || event == Event::Character('b')) step = -page_step;
        if (event == Event::Home || event == Event::Character('g')) step = -offset;
        if (event == Event::End || event == Event::Character('G')) step = lines.size();
        if (event == Event::Character('c') && !buttons.empty()) {
            copy(*buttons.front().code);  // the first code block on screen
            return true;
        }
        if (step) {
            status.clear();
            offset += step;  // clamped on the next draw
            return true;
        }
        if (event == Event::Character('q')) {
            screen.ExitLoopClosure()();
            return true;
        }
        return false;
    });
    screen.Loop(page);
}
