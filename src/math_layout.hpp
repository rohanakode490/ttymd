#pragma once
#include <string>
#include <vector>

// A 2D drawing of display math as rows of text, all the same display width, or an empty
// vector if the formula cannot be drawn exactly (unsupported construct, wider than
// max_width, too tall, or hostile input).
std::vector<std::string> layout_math(const std::string& tex, int max_width);
