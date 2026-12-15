#pragma once
#include <string>

// LaTeX math as readable text: symbols, superscripts and simple fractions. Anything it does
// not know stays as written.
std::string unicode_math(const std::string& tex);
