# More colour, code highlighting and themes

## Intent

The preview uses few colours, and a code block is one flat yellow. Make the parts of a
document and of its code easy to tell apart. Default to the terminal's own palette, so the
preview matches the user's theme; let them pick a built-in theme instead.

## Goals

- Colour for quotes, list bullets, task boxes, table headers, admonitions and inline code.
- Code coloured as keyword, string, comment or number, by the language on the fence.
- `--theme NAME`: `terminal` (default), `catppuccin-mocha`, `catppuccin-latte`, `gruvbox-dark`.

## Not goals

Type or function colouring, user-written theme files, a config file, painting the background.

## Approaches

- **A. Our own small highlighter (chosen).** No dependency, little to secure; unusual syntax
  is sometimes miscoloured.
- B. Tree-sitter. Accurate, but a grammar to fetch and build for every language.
- C. Calling `bat`. Many themes, but a second install and a subprocess fed untrusted code.

## Design

- **Highlighter** (`src/highlight.{hpp,cpp}`): takes the whole block and the fence language,
  returns runs of text with a kind (plain, keyword, string, comment, number). One scanner,
  with a small table per language: keywords, comment markers, quote characters. Single pass,
  so hostile input costs linear time. State carries across lines (block comments,
  multi-line strings).
- **Languages:** Python, JavaScript and TypeScript, C and C++, shell, Go, Rust, Lua, JSON,
  YAML. Anything else stays one colour.
- **Layout** marks each span with a meaning (a style bit), not a colour.
- **Themes** are one table from meaning to colour in `preview_main.cpp`. `terminal` uses the
  16 palette colours; the others use fixed RGB.
- What is displayed and what the copy button holds stay the same text, as now.
- `--light` keeps its meaning (dark formulas and diagrams). `catppuccin-latte` turns it on.
- An unknown theme name is an error that lists the names.
- Neovim: `vim.g.ttymd_args = { "--theme", "gruvbox-dark" }` already works.
- Piped output stays plain text.

## Tests

Highlighter: each kind per language, unterminated strings and comments, a large hostile
block within the time limit. Layout: highlighted code shows the same characters as before.
App: an unknown theme is rejected.
