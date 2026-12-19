// ttymd: read a Markdown file in the terminal.
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <csignal>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <random>
#include <string>

#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/string.hpp>
#include <ftxui/screen/terminal.hpp>

#include "diagram.hpp"
#include "flowchart_picture.hpp"
#include "formula.hpp"
#include "images.hpp"
#include "markdown.hpp"
#include "terminal.hpp"
#include "viewer.hpp"

using namespace ftxui;

namespace {

constexpr const char* kUsage =
    "usage: ttymd [--light] [--theme NAME] FILE.md   (also --version, --help)\n"
    "  --light  for a light terminal background (dark formulas and diagrams)\n"
    "  --theme  terminal (default: your terminal's colours), catppuccin-mocha,\n"
    "           catppuccin-latte or gruvbox-dark\n"
    "without real pictures, TTYMD_HALF_BLOCKS=1 helps fonts that show junk for them\n"
    "keys: j/k scroll, space/b page, g/G top/end, c copy code, t open/close sections,\n"
    "      r reload, q quit";

constexpr int kMargin = 4;  // columns left free on each side

// shortcut: decoded pictures of one document, then alt text; scale the stored pictures down
// if real documents ever reach it.
constexpr std::size_t kPictureBytes = std::size_t{512} << 20;
constexpr std::chrono::seconds kRenderTime{15};  // for all the pictures of one document

// The signal that ended the viewer, if one did.
volatile std::sig_atomic_t ended_by = 0;

// What each part of a document is drawn in. Themes colour text only.
struct Theme {
    Color heading1, heading2, link, code, quote, bullet, task, table_head, admonition;
    Color keyword, string, comment, number;
};

Color rgb(std::uint32_t c) { return Color::RGB(c >> 16, (c >> 8) & 255, c & 255); }

// Built once the terminal's colour support is known: FTXUI rounds RGB colours to it.
std::optional<Theme> theme_named(const std::string& name) {
    const auto fixed = [](const std::array<std::uint32_t, 13>& c) {
        return Theme{rgb(c[0]), rgb(c[1]), rgb(c[2]), rgb(c[3]),  rgb(c[4]),  rgb(c[5]), rgb(c[6]),
                     rgb(c[7]), rgb(c[8]), rgb(c[9]), rgb(c[10]), rgb(c[11]), rgb(c[12])};
    };
    if (name == "terminal") {  // palette colours, so the terminal's theme decides the shades
        return Theme{Color::MagentaLight, Color::CyanLight,  Color::BlueLight,
                     Color::YellowLight,  Color::Green,      Color::Cyan,
                     Color::GreenLight,   Color::Cyan,       Color::YellowLight,
                     Color::MagentaLight, Color::GreenLight, Color::Default,
                     Color::RedLight};
    }
    if (name == "catppuccin-mocha") {
        return fixed({0xcba6f7, 0x74c7ec, 0x89b4fa, 0xfab387, 0xa6e3a1, 0x94e2d5, 0xa6e3a1,
                      0xb4befe, 0xf9e2af, 0xcba6f7, 0xa6e3a1, 0x9399b2, 0xfab387});
    }
    if (name == "catppuccin-latte") {
        return fixed({0x8839ef, 0x209fb5, 0x1e66f5, 0xfe640b, 0x40a02b, 0x179299, 0x40a02b,
                      0x7287fd, 0xdf8e1d, 0x8839ef, 0x40a02b, 0x7c7f93, 0xfe640b});
    }
    if (name == "gruvbox-dark") {
        return fixed({0xfe8019, 0x8ec07c, 0x83a598, 0xfe8019, 0x8ec07c, 0x83a598, 0xb8bb26,
                      0xfabd2f, 0xfabd2f, 0xfb4934, 0xb8bb26, 0x928374, 0xd3869b});
    }
    return std::nullopt;
}

Element span_element(const Span& s, const Theme& theme) {
    Element e = text(s.text);
    if (s.style & kHeading1) e = e | bold | underlined;
    if (s.style & (kHeading2 | kBold)) e = e | bold;
    if (s.style & kItalic) e = e | italic;
    if (s.style & kStrike) e = e | strikethrough;
    // the terminal theme has no grey that is safe everywhere: comments are dimmed instead
    if (s.style & kDim || (s.style & kComment && theme.comment == Color(Color::Default))) {
        e = e | dim;
    }
    if (s.style & kLink) e = e | underlined | hyperlink(s.url);
    // one colour: the most specific thing this is
    const std::pair<unsigned, const Color*> colours[] = {
        {kLink, &theme.link},          {kCode, &theme.code},
        {kKeyword, &theme.keyword},    {kString, &theme.string},
        {kComment, &theme.comment},    {kNumber, &theme.number},
        {kAdmonition, &theme.admonition}, {kTask, &theme.task},
        {kBullet, &theme.bullet},      {kQuote, &theme.quote},
        {kTableHead, &theme.table_head}, {kHeading1, &theme.heading1},
        {kHeading2, &theme.heading2}};
    for (const auto& [bit, colour] : colours) {
        if (s.style & bit) return e | color(*colour);
    }
    return e;
}

// Something to click as last drawn: a copy button or the summary of a <details> section.
struct Clickable {
    Box box;
    const Span* span;
};

// The document's pictures: loaded once, and sent to Kitty when first seen at a size.
class Pictures {
public:
    Pictures(std::filesystem::path folder, const TermInfo& term, ScreenInteractive& screen)
        : folder_(std::move(folder)), term_(term), screen_(screen), next_(std::random_device{}()) {}

    // Cells for the image, or {0, 0} to show its alt text instead.
    Size size(const std::string& src, int max_cols, int width_px) {
        // block characters cannot show a formula legibly: let it fall back to symbols
        // the same for diagrams, which then show as their source
        if (!term_.kitty && !src.empty() && (src[0] == kFormula || src[0] == kDiagram)) {
            return {0, 0};
        }
        const Bitmap& bitmap = load(src);
        if (bitmap.width == 0) return {0, 0};
        int w = bitmap.width, h = bitmap.height;
        if (width_px > 0) {
            h = std::max<long long>(1, static_cast<long long>(h) * width_px / w);
            w = width_px;
        }
        // block characters are coarse, so small pictures get twice their size to stay readable
        return fit(w, h, term_.cell_w, term_.cell_h, max_cols, kMaxRows, term_.kitty ? 1 : 2);
    }

    // A diagram as text, for when it cannot be a picture.
    std::vector<std::string> diagram_text(const std::string& source, int max_cols) {
        const auto [at, is_new] = drawn_.try_emplace({source, max_cols});
        if (is_new) time_.run([&] { at->second = draw_diagram_text(source, max_cols); });
        return at->second;
    }

    // Light ink for a dark terminal (the usual one), dark ink for a light one.
    bool dark = true;

    // Why a diagram was left as code, for the status line.
    const std::string& problem() const { return problem_; }

    // One row of a picture that size() accepted.
    Element row(const std::string& src, Size size, int row) {
        const Bitmap& bitmap = load(src);
        const Image image{bitmap.rgba.data(), bitmap.width, bitmap.height};
        std::uint32_t id = 0;
        if (term_.kitty) {
            auto [at, is_new] = sent_.try_emplace({src, size.cols, size.rows}, 0);
            if (is_new) {
                at->second = next_++ % 0xFFFFFF + 1;
                send(image, size, at->second);
            }
            id = at->second;
        }
        return image_element(image, size, term_.kitty, id, row, 1);
    }

    // Frees everything held by the terminal. Sizes change when the window does.
    void forget() {
        for (const auto& [key, id] : sent_) std::cout << kitty_delete(id, term_.tmux);
        std::cout << std::flush;
        sent_.clear();
    }

    // For after the screen has gone, when a signal ended it: Kitty keeps the pictures with the
    // alternate screen, so go back to it to delete them.
    void forget_left_behind() {
        if (sent_.empty()) return;
        std::cout << "\x1b[?1049h";
        forget();
        std::cout << "\x1b[?1049l" << std::flush;
    }

    // Images on disk may have changed.
    void reload() {
        forget();
        loaded_.clear();
        drawn_.clear();
        problem_.clear();
        formula_failures_ = diagram_failures_ = flowchart_failures_ = 0;
        left_ = kPictureBytes;
        time_ = {kRenderTime};
    }

private:
    const Bitmap& load(const std::string& src) {
        const auto [at, is_new] = loaded_.try_emplace(src);
        if (is_new && left_ > 0) {
            if (!time_.run([&] { at->second = decode(src); })) {
                problem_ = "pictures took too long: some show as text";
            } else if (!keep_within(at->second, left_)) {
                problem_ = "too many large pictures: some show as text";
            }
        }
        return at->second;
    }

    Bitmap decode(const std::string& src) {
        std::string error;
        // a document full of renderers that fail must not freeze the viewer: give up after three
        if (!src.empty() && src[0] == kFormula) {
            if (formula_failures_ >= 3) return {};
            Bitmap out = render_formula(src.substr(1), term_.cell_h * 1.1f,
                                        dark ? 0xffffff : 0x000000, error);
            // a hang or a crash; a formula that is merely wrong fails at once and is not counted
            if (error == "formula took too long" || error == "formula could not be typeset") {
                ++formula_failures_;
            }
            return out;
        }
        if (!src.empty() && src[0] == kDiagram) {
            // flowcharts are ours to draw; `mmdr` gets everything else
            if (flowchart_failures_ < 3) {
                Bitmap own = render_flowchart(src.substr(1), term_.cell_w, term_.cell_h, dark, error);
                if (own.width > 0) return own;
                if (!error.empty()) {
                    problem_ = error;
                    ++flowchart_failures_;
                }
            }
            if (diagram_failures_ >= 3) return {};
            Bitmap out = render_diagram(src.substr(1), dark, error);
            if (!error.empty()) {
                problem_ = error;
                ++diagram_failures_;
            }
            return out;
        }
        // Local files only. A document must not make the viewer go on the network.
        if (src.find("://") != std::string::npos || src.rfind("data:", 0) == 0) return {};
        return load_image((folder_ / unescape(src)).string(), error);
    }

    static std::string unescape(const std::string& url) {  // "my%20pic.png"
        std::string out;
        for (std::size_t i = 0; i < url.size(); ++i) {
            if (url[i] == '%' && i + 2 < url.size() && std::isxdigit((unsigned char)url[i + 1]) &&
                std::isxdigit((unsigned char)url[i + 2])) {
                out += static_cast<char>(std::stoi(url.substr(i + 1, 2), nullptr, 16));
                i += 2;
            } else {
                out += url[i];
            }
        }
        return out;
    }

    void send(const Image& image, Size size, std::uint32_t id) {
        // Kitty scales a picture to fill its cells. Shrink to fit inside them, then pad to
        // their exact size, so nothing is stretched or blurred.
        const int box_w = size.cols * term_.cell_w, box_h = size.rows * term_.cell_h;
        const double scale = std::min({1.0, static_cast<double>(box_w) / image.width,
                                       static_cast<double>(box_h) / image.height});
        const Bitmap shrunk = shrink(image, image.width * scale, image.height * scale);
        Bitmap small = pad({shrunk.rgba.data(), shrunk.width, shrunk.height}, box_w, box_h);
        // after drawing, and on the alternate screen, where Kitty keeps its own images
        screen_.Post([this, small = std::move(small), size, id] {
            std::cout << kitty_transmit({small.rgba.data(), small.width, small.height}, size, id,
                                        term_.tmux)
                      << std::flush;
        });
    }

    std::filesystem::path folder_;
    const TermInfo& term_;
    ScreenInteractive& screen_;
    std::uint32_t next_;
    int formula_failures_ = 0, diagram_failures_ = 0, flowchart_failures_ = 0;
    std::size_t left_ = kPictureBytes;
    TimeBudget time_{kRenderTime};
    std::string problem_;
    std::map<std::string, Bitmap> loaded_;
    std::map<std::pair<std::string, int>, std::vector<std::string>> drawn_;
    std::map<std::tuple<std::string, int, int>, std::uint32_t> sent_;
};

Element line_element(const Line& line, std::deque<Clickable>& buttons, Pictures& pictures,
                     const Theme& theme) {
    if (line.empty()) return text("");  // an empty row still takes a row
    Elements parts;
    for (const Span& s : line) {
        if (!s.image.empty()) {
            const Size size{static_cast<int>(s.text.size()), s.image_rows};
            parts.push_back(pictures.row(s.image, size, s.image_row));
            continue;
        }
        Element e = span_element(s, theme);
        if (!s.copy.empty() || s.fold) {
            buttons.push_back({{}, &s});  // a deque never moves what reflect() points at
            e = e | reflect(buttons.back().box);
        }
        parts.push_back(std::move(e));
    }
    return hbox(std::move(parts));
}

}  // namespace

int main(int argc, char** argv) {
    bool light = false;
    std::string theme_name = "terminal";
    const char* file = nullptr;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--light") {
            light = true;
        } else if (arg == "--theme") {
            theme_name = i + 1 < argc ? argv[++i] : "";
            if (!theme_named(theme_name)) {
                std::fprintf(stderr, "ttymd: unknown theme \"%s\"\n%s\n",
                             clean_for_display(theme_name).c_str(), kUsage);
                return 2;
            }
        } else if (arg == "--version") {
            std::puts("ttymd " TTYMD_VERSION);
            return 0;
        } else if (arg == "-h" || arg == "--help") {
            std::puts(kUsage);
            return 0;
        } else if (arg.size() > 1 && arg[0] == '-') {
            std::fprintf(stderr, "ttymd: unknown option %s\n%s\n",
                         clean_for_display(arg).c_str(), kUsage);
            return 2;
        } else if (file) {
            std::fprintf(stderr, "%s\n", kUsage);
            return 2;
        } else {
            file = argv[i];
        }
    }
    if (!file) {
        std::fprintf(stderr, "%s\n", kUsage);
        return 2;
    }
    std::string source, error;
    if (!read_document(file, source, error)) {
        std::fprintf(stderr, "ttymd: %s: %s\n", clean_for_display(file).c_str(), error.c_str());
        return 1;
    }
    if (!isatty(STDOUT_FILENO)) {  // piped: plain text, no escape codes
        for (const Line& line : layout_markdown(source, 80, {}, draw_diagram_text)) {
            for (const Span& s : line) std::cout << s.text;
            std::cout << '\n';
        }
        return 0;
    }

    const TermInfo term = detect_terminal();
    // image ids travel as 24-bit colours, so they must not be rounded to a palette
    if (term.kitty) ftxui::Terminal::SetColorSupport(ftxui::Terminal::Color::TrueColor);
    const Theme theme = *theme_named(theme_name);
    auto screen = ScreenInteractive::Fullscreen();
    Pictures pictures(std::filesystem::path(file).parent_path(), term, screen);
    pictures.dark = !light && theme_name != "catppuccin-latte";
    const auto sizer = [&](const std::string& src, int max_cols, int width_px) {
        return pictures.size(src, max_cols, width_px);
    };
    const auto diagrams = [&](const std::string& src, int max_cols) {
        return pictures.diagram_text(src, max_cols);
    };
    std::vector<Line> lines;
    int width = 0, offset = 0;
    bool stale = true;  // the layout needs to be redone
    std::deque<Clickable> buttons;
    // <details> sections: what a click chose for one, or t for all of them
    std::map<int, bool> chosen;
    std::optional<bool> all_open;
    bool has_folds = false;
    bool refolded = false;  // t changes what is above the screen
    const auto folds = [&](int id, bool open) {
        has_folds = true;
        const auto at = chosen.find(id);
        return at != chosen.end() ? at->second : all_open.value_or(open);
    };
    std::string status;
    const auto copy = [&](const std::string& code) {
        const auto count = std::count(code.begin(), code.end(), '\n') + 1;
        const std::string what = std::to_string(count) + (count == 1 ? " line" : " lines");
        status = copy_to_clipboard(code) ? "copied " + what
                                         : "sent " + what + " to the terminal (it may ignore it)";
    };

    auto page = Renderer([&] {
        const int height = std::max(1, screen.dimy() - 1);
        const int columns = std::max(1, screen.dimx() - 2 * kMargin);
        if (stale || columns != width) {
            const std::vector<Line> old = std::move(lines);
            const std::size_t before = old.size();
            const bool resized = columns != width;
            width = columns;
            stale = false;
            if (resized) pictures.forget();  // a section toggled keeps the pictures' sizes
            has_folds = false;
            lines = layout_markdown(source, width, sizer, diagrams, folds);
            if (!pictures.problem().empty()) status = pictures.problem();
            if (refolded) offset = keep_place(old, offset, lines);
            refolded = false;
            // after a resize, stay at roughly the same place in the document
            if (before && resized) offset = static_cast<int>(offset * lines.size() / before);
        }
        const int total = static_cast<int>(lines.size());
        const int last = std::max(0, total - height);
        offset = std::clamp(offset, 0, last);
        Elements visible;
        buttons.clear();
        for (int i = offset; i < std::min(total, offset + height); ++i) {
            visible.push_back(hbox({text(std::string(kMargin, ' ')),
                                    line_element(lines[i], buttons, pictures, theme)}));
        }
        const int percent = last ? offset * 100 / last : 100;
        const std::string help = std::string("j/k scroll  space page  c copy  ") +
                                 (has_folds ? "t toggle  " : "") + "r reload  q quit";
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
                for (const Clickable& b : buttons) {
                    if (!b.box.Contain(mouse.x, mouse.y)) continue;
                    if (b.span->fold) {
                        chosen[b.span->fold] = !b.span->open;
                        stale = true;
                        status.clear();
                    } else {
                        copy(b.span->copy);
                    }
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
        if (event == Event::Character('c')) {
            for (const Clickable& b : buttons) {
                if (b.span->copy.empty()) continue;
                copy(b.span->copy);  // the first code block on screen
                return true;
            }
        }
        if (event == Event::Character('t') && has_folds) {
            // open everything if anything on the page is closed
            all_open = false;
            for (const Line& line : lines) {
                for (const Span& s : line) {
                    if (s.fold && !s.open) all_open = true;
                }
            }
            refolded = true;
            chosen.clear();
            stale = true;
            status.clear();
            return true;
        }
        if (step) {
            status.clear();
            offset += step;  // clamped on the next draw
            return true;
        }
        if (event == Event::Character('r')) {
            if (read_document(file, source, error)) {
                pictures.reload();
                stale = true;
                status = "reloaded";
            } else {
                status = "not reloaded: " + error;
            }
            return true;
        }
        if (event == Event::Character('q') || event == Event::CtrlC) {
            pictures.forget();
            screen.ExitLoopClosure()();
            return true;
        }
        return false;
    });
    screen.ForceHandleCtrlC(false);  // ours to handle, or FTXUI redraws after we clean up
    // FTXUI catches these, restores the screen and raises them again for whoever was there
    // before: be there, so that the pictures can still be deleted
    for (const int s : {SIGINT, SIGTERM, SIGHUP, SIGQUIT}) {
        std::signal(s, [](int got) { ended_by = got; });
    }
    screen.Loop(page);
    pictures.forget_left_behind();
    if (ended_by) {  // now die of it, as the caller expects
        std::signal(ended_by, SIG_DFL);
        std::raise(ended_by);
    }
}
