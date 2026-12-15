// Linux and macOS only for now.
#include "terminal.hpp"

#include <sys/ioctl.h>
#include <unistd.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>

#define STBI_MAX_DIMENSIONS 10000
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include "render.hpp"

namespace {

std::string output_of(const char* cmd) {
    std::string out;
    if (FILE* pipe = popen(cmd, "r")) {
        char buf[128];
        while (std::fgets(buf, sizeof buf, pipe)) out += buf;
        pclose(pipe);
    }
    while (!out.empty() && out.back() == '\n') out.pop_back();
    return out;
}

bool pipe_into(const char* cmd, const std::string& text) {
    FILE* pipe = popen(cmd, "w");
    if (!pipe) return false;
    const bool wrote = std::fwrite(text.data(), 1, text.size(), pipe) == text.size();
    return pclose(pipe) == 0 && wrote;
}

}  // namespace

TermInfo detect_terminal() {
    winsize ws{};
    ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws);
    TermInfo t{};
    t.cols = ws.ws_col ? ws.ws_col : 80;
    t.cell_w = ws.ws_xpixel && ws.ws_col ? ws.ws_xpixel / ws.ws_col : 10;
    t.cell_h = ws.ws_ypixel && ws.ws_row ? ws.ws_ypixel / ws.ws_row : 20;
    t.tty = isatty(STDOUT_FILENO);
    t.tmux = std::getenv("TMUX") != nullptr;

    const char* env = std::getenv("TERM");
    std::string term = env ? env : "";
    if (t.tmux) term = output_of("tmux display -p '#{client_termname}'");
    t.kitty = term == "xterm-kitty" || term == "xterm-ghostty";
    if (t.kitty && t.tmux && output_of("tmux show -Apv allow-passthrough") == "off") {
        std::fputs("mdpreview: tmux is blocking images; run: tmux set -g allow-passthrough on\n",
                   stderr);
        t.kitty = false;
    }
    return t;
}

Picture load_picture(const char* path, std::string& error) {
    Picture p{{nullptr, stbi_image_free}, 0, 0};
    p.rgba.reset(stbi_load(path, &p.width, &p.height, nullptr, 4));
    if (!p.rgba) error = stbi_failure_reason();
    return p;
}

bool copy_to_clipboard(const std::string& text) {
    std::signal(SIGPIPE, SIG_IGN);  // a missing clipboard tool must not kill us
    const bool remote = std::getenv("SSH_CONNECTION") != nullptr;
    // output is discarded so a clipboard daemon cannot hold on to our terminal
    if (!remote) {
        if (std::getenv("WAYLAND_DISPLAY") && pipe_into("wl-copy >/dev/null 2>&1", text))
            return true;
        if (std::getenv("DISPLAY") &&
            pipe_into("xclip -selection clipboard >/dev/null 2>&1", text))
            return true;
#ifdef __APPLE__
        if (pipe_into("pbcopy >/dev/null 2>&1", text)) return true;
#endif
    }
    const std::string osc = "\x1b]52;c;" +
                            base64(reinterpret_cast<const std::uint8_t*>(text.data()),
                                   text.size()) +
                            "\a";
    std::fwrite(osc.data(), 1, osc.size(), stdout);
    std::fflush(stdout);
    return false;
}
