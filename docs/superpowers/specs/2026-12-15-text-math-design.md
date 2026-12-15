# Math drawn as 2D text: design

Status: approved and implemented. Date: 2026-12-15.

## Intent

In a terminal that cannot show pictures (GNOME Terminal, Alacritty, macOS Terminal.app, any pipe or SSH session), a `$$ ... $$` formula is shown today as one flattened line: `x = (-b ± √(b² - 4ac))/(2a)`. Fractions, roots, sums and matrices lose their shape, and that is what makes math readable.

Draw display math as several lines of ordinary characters instead, so a formula looks like a formula in any terminal:

```
      -b ± √(b² − 4ac)            n
x  =  ─────────────────           ∑  i      ⎛ a  b ⎞
             2a                  i=1        ⎝ c  d ⎠
```

**Why this and not pictures (the user chose it, from four options):** it is the only approach that reaches every terminal, including ones that will never get an image protocol, and the result is still text you can select and copy. Pictures stay as they are in Kitty-protocol terminals; a Sixel tier may come later and is a separate piece of work.

## Goals

- Display math (`$$ ... $$` and ```` ```math ```` blocks) in terminals without real images is drawn in 2D: stacked fractions with a bar, roots with an overbar, sums, products and integrals with limits, sub- and superscripts, tall brackets around tall content, matrices and cases.
- It works everywhere the program prints text: a terminal, a pipe (`ttymd file.md | less`), a file.
- It never claims more than it knows: if a formula cannot be drawn exactly (a construct we do not support, or too wide for the window), the one-line symbol form is shown instead, as today.
- Hostile input cannot crash it, hang it or make it allocate without limit.

## Non-goals

- Inline `$...$` math. A line is one cell high; it stays as one-line symbols.
- Pixel-perfect TeX. No macros (`\newcommand`), no `\begin{tikzpicture}`, no colour or font styles.
- Wrapping one long formula across several lines.
- Formulas inside table cells (a cell is one line).
- Changing the Kitty-protocol picture path.

## Anti-goals (would make this a failure even if it technically works)

- A 2D drawing with misaligned bars, brackets or baselines that misleads the reader. Better one honest line than a crooked picture.
- Silently dropping part of a formula. An unknown command appears as written (`\foo`).
- Slow or heavy: a document full of formulas must stay as responsive as today.

## Constraints

- C++17, no new dependency, no terminal I/O in the new code: it is a pure function so it is fully testable, like `markdown.cpp`.
- Display width is measured with `ftxui::string_width`, as elsewhere, so wide and combining characters line up.
- Output characters must exist in common monospace fonts. The set used is listed in one table in the code so it is easy to change. Box drawing (`─ │`), `√ ∑ ∏ ∫ ± × ≤`, Greek and the sets (`ℝ ℕ`) are widely covered; the tall bracket pieces (`⎛ ⎜ ⎝ ⎧ ⎨ ⎩ ⎡ ⎢ ⎣`) are the ones to check in GNOME Terminal's font.
- Same safety rules as the rest of the project (see CONTRIBUTING): bounded input, bounded recursion, bounded output, and a hostile-input test.

## Approaches considered

1. **A small layout engine of our own (chosen).** Parse the LaTeX subset into a tree, lay each node out as a block of text rows with a baseline, join blocks side by side or stacked. About 600 to 900 lines with tests; a few days of part-time work, a rough guess.
2. **Reuse MicroTeX's layout.** It already computes where every glyph goes, but in pixels and font units for drawing with Cairo. Mapping that onto a character grid loses precision exactly where it matters, and it would tie the text path to the Cairo stack and the child-process sandbox. Rejected.
3. **Improve the one-line form only.** Cheapest, but it cannot stack a fraction, so it does not solve the problem. Rejected.

## Design

### New module `src/math_layout.{hpp,cpp}`

```cpp
// A 2D drawing of display math as rows of text, all the same display width, or an empty
// vector if the formula cannot be drawn exactly (unsupported construct, wider than
// max_width, too tall, or hostile).
std::vector<std::string> layout_math(const std::string& tex, int max_width);
```

Inside, a `Box` is `{ rows, width, baseline }`: equal-width rows and the index of the row where the main line (the `=` sign) sits. Joining boxes side by side aligns their baselines and pads with spaces; stacking centres them.

Symbols (Greek, relations, arrows) and the small Unicode super- and subscript letters are shared with `unicode_math.cpp`, which exposes them from its header (`math_symbol(name)`, `math_script(text, super)`) instead of both files keeping a copy.

### How each construct is drawn

| LaTeX | Drawing |
|---|---|
| `\frac{a}{b}` | numerator centred over a `─` bar one column wider than the wider side on each end, denominator centred below; baseline is the bar row. Nests. |
| `\sqrt{x}`, `\sqrt[n]{x}` | radical `√` on the radicand's baseline row, an overbar row above it exactly as wide as the radicand; the index sits small above the radical. Exact glyphs for the bar are chosen by looking at real output. |
| `x^2`, `x_i`, `x_{max}` | the existing Unicode small letters when every character has one (`x²`, `xᵢ`); otherwise the script goes on the row above or below, to the right of the base. Scripts of scripts fall back to `^(…)` after one level. |
| `\sum`, `\prod`, `\lim`, `\max` | symbol on the baseline, limits centred above and below. |
| `\int`, `\oint` | symbol with limits to the right, as sub- and superscripts. |
| `\left( … \right)` and `[ ] { } \| \langle \rangle` | one-row content gets plain characters; taller content gets the stacked bracket pieces. A bracket height that cannot be drawn exactly falls back to the one-line form. |
| `pmatrix bmatrix vmatrix Vmatrix matrix` | grid, entries centred in columns, columns two spaces apart, tall brackets around it. |
| `cases` | tall `{` on the left, rows left-aligned, `&` separates value and condition. |
| `aligned`, `align*`, `split` | rows aligned at `&`: left part right-aligned, right part left-aligned. |
| `\text{..}`, `\mathrm`, `\mathbf`, `\mathit`, `\operatorname`, `\mathbb`, `\mathcal` | plain text; `\mathbb` letters become `ℝ ℕ ℤ ℚ ℂ`. |
| `\overline{x}`, `\underline{x}` | a bar row above or below, as wide as the content. |
| `\hat \bar \vec \dot \tilde` | a combining accent on a single-letter base; otherwise a small row above. |
| `\, \; \: \! \quad \qquad ~` | spacing. |
| anything else | written as `\name`. An unknown environment sends the whole formula to the one-line fallback. |

Spacing between items follows TeX's classes in simplified form: a space on each side of relations and binary operators (`= ≤ + − ×`), a space after a comma, nothing elsewhere. Source spaces are ignored, as in TeX. Inline math keeps its source spacing, so the same formula can differ in spacing slightly between inline and display.

### Where it is used

`Layout::display_math` in `markdown.cpp`, in the branch that today shows `unicode_math(...)`. Indent each row by two spaces as now. If `layout_math` returns nothing, keep the current one-line, word-wrapped form. The plain-text path (piped output at 80 columns) takes the same route. `mdshow --math` in a terminal without pictures also uses it, which fixes the blank output it shows today.

### Limits, so hostile input is safe

Formula text at most 4,000 characters (the same limit as the picture path). Nesting depth at most 24. At most 3,000 tree nodes. At most 40 rows and the available width. Past any limit it returns empty and the caller falls back. It never throws and never recurses past the depth limit.

### Tests (written first)

- **Golden drawings:** exact expected rows for about fifteen formulas: the quadratic formula, a nested fraction, a sum with limits, an integral with limits, a root with and without an index, a matrix, cases, an aligned block, a tall bracket around a fraction, scripts that need rows, `\text` with spaces, and the CJK width case.
- **Invariants over many formulas:** every row has the same display width; the bar of a fraction is exactly as wide as its box; the baseline row is inside the box.
- **Hostile inputs:** 100,000 braces, deeply nested fractions and roots, huge matrices, unterminated constructs, control characters. Each must return in bounded time with empty or valid output.
- **Integration:** display math in a document without pictures gives indented multi-line output; a window too narrow for the drawing falls back to one line; the piped output shows the drawing.

### Docs

Update the README's "Known limits" and the terminal table, and the CONTRIBUTING "good places to start" list.

## Calls I made (please check)

- Display math only; inline math stays one line.
- Fall back to the one-line form rather than wrap or squeeze a 2D drawing.
- TeX-style spacing in display math, so it can differ slightly from the inline form.
- Accents use combining characters on one-letter bases, which most terminals draw correctly.
- Not committed: the spec stays uncommitted until you say so, per your git rule.

## Left to the builder

The exact glyphs for the root's overbar and for a two-row brace; the internal node types; how to join rows of different heights in a matrix; and the names inside the module.

## One thing only you can check

The tall bracket pieces depend on your GNOME Terminal font. Paste this line into it and tell me if anything looks broken or misaligned. If so, I will pick a different set for those characters:

```
⎛ ⎜ ⎝   ⎧ ⎨ ⎩   ⎡ ⎢ ⎣   ─ │ √ ∑ ∏ ∫ ℝ ℕ ± ≤
```
