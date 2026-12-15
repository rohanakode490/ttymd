#pragma once
#include <optional>
#include <string>

// LaTeX math as readable text: symbols, superscripts and simple fractions. Anything it does
// not know stays as written.
std::string unicode_math(const std::string& tex);

// The symbol for a command name without its backslash ("alpha" gives "α"), if there is one.
std::optional<std::string> math_symbol(const std::string& command);

// The small-letter form of `text` (x², xᵢ), only if every character has one.
std::optional<std::string> math_script(const std::string& text, bool super);
