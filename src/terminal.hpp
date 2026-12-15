#pragma once
#include <string>

struct TermInfo {
    int cols, cell_w, cell_h;
    bool tty, tmux, kitty;
};
TermInfo detect_terminal();

// True if the system clipboard took the text. False if it was only handed to the
// terminal (OSC 52), which may ignore it.
bool copy_to_clipboard(const std::string& text);
