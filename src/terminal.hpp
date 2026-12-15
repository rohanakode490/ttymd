#pragma once
#include <memory>
#include <string>

struct TermInfo {
    int cols, cell_w, cell_h;
    bool tty, tmux, kitty;
};
TermInfo detect_terminal();

struct Picture {
    std::unique_ptr<unsigned char, void (*)(void*)> rgba;
    int width, height;
};
// rgba is null on failure; `error` then says why.
Picture load_picture(const char* path, std::string& error);

// True if the system clipboard took the text. False if it was only handed to the
// terminal (OSC 52), which may ignore it.
bool copy_to_clipboard(const std::string& text);
