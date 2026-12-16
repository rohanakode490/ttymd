#pragma once
#include <string>
#include <vector>

enum class Token : unsigned char { plain, keyword, string, comment, number };

// What each byte of a code block is, one entry per byte, by the language on its fence.
// Empty when the language is unknown. One pass, so hostile input costs linear time.
// shortcut: no real parsing (no nested templates, regex literals or here-documents); use
// tree-sitter if miscolouring ever matters.
std::vector<Token> highlight(const std::string& code, const std::string& lang);
