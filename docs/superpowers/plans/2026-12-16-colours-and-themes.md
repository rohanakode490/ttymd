# Colours, Code Highlighting and Themes Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Colour the parts of a document and of its code, from the terminal's palette by default or a built-in theme.

**Architecture:** A one-pass scanner labels each byte of a code block. Layout turns labels and document roles into style bits on spans. `preview_main.cpp` maps style bits to colours through one table per theme.

**Tech Stack:** C++17, FTXUI colours, CMake/CTest. No new dependency.

**Spec:** `docs/superpowers/specs/2026-12-16-colours-and-themes-design.md`

## Global Constraints

- Themes: `terminal` (default), `catppuccin-mocha`, `catppuccin-latte`, `gruvbox-dark`.
- Languages: Python, JavaScript, TypeScript, C, C++, shell, Go, Rust, Lua, JSON, YAML.
- Single pass over code: linear time on any input.
- Text on screen and text the copy button holds do not change.
- Themes colour text only; no background is painted. Piped output stays plain.
- Do not commit unless the user asks (user's global rule).
- Run memory-hungry tests under `systemd-run --user --scope -q -p MemoryMax=2500M -p MemorySwapMax=0`.

## Review Focus

- Unterminated string or block comment: colouring runs to the end of the block, no crash.
- `'` in shell, Rust lifetimes (`'a`) and apostrophes in comments: the rest of the block is not swallowed.
- Fence names in other forms (`Python`, `py`, `c++`, `sh`, `python title=x`): recognised.
- A 3 MB block of quotes or comment openers: finishes within the test time limit.
- A terminal without truecolor or with a light background: text stays readable.

---

### Task 1: Highlighter

**Files:**
- Create: `src/highlight.hpp`, `src/highlight.cpp`, `tests/test_highlight.cpp`
- Modify: `CMakeLists.txt` (add `src/highlight.cpp` to the `markdown` library; test `highlight`, TIMEOUT 10)

**Interfaces:**
- Produces:
  - `enum class Token : unsigned char { plain, keyword, string, comment, number };`
  - `std::vector<Token> highlight(const std::string& code, const std::string& lang);`
    One entry per byte of `code`. Empty when the language is unknown.

- [ ] **Step 1: Write the failing test.** Helper `marks(code, lang)` returns one letter per byte (`.kscn`). Assert:
  - `marks("def f(): # hi", "python") == "kkk......cccc"`
  - `marks("x = \"a#b\" + 10", "py") == "....sssss...nn"`
  - `marks("a /* x\ny */ b", "c")`: `/*` through `*/` is comment across the newline.
  - `marks("`t\n${a}`", "js")`: all string.
  - `marks("\"\"\"doc\n# x\n\"\"\"", "python")`: all string.
  - `marks("fn f<'a>(x: &'a str) {}", "rust")`: no byte is string.
  - `marks("echo don\\'t # c", "sh")`: ends in comment, no string.
  - `marks("x1 = y2", "python")`: no number.
  - `marks("-- c\n[[s]]", "lua")`: comment, then string.
  - `marks("{\"a\": true, \"b\": 1}", "json")`: strings, keyword, number.
  - `marks("k: v # c", "yaml")`: comment at the end; `a#b` is not a comment.
  - `highlight("x", "brainfuck").empty()`; `Python`, `C++`, `python title=x` are recognised.
  - Unterminated `"` and `/*`: the call returns, size equals input size.
  - `std::string(3 << 20, '"')` and `"/*"` repeated: the CTest timeout is the assertion.
- [ ] **Step 2: Run it.** `ctest --test-dir build -R highlight`. Expected: build fails, `highlight` not declared.
- [ ] **Step 3: Implement.** One scanner driven by a per-language table: keywords, line comment, block comment pair, quote characters, multi-line quote forms. `'` in Rust is a string only as `'x'` or `'\x'`. Ordinary quotes end at a newline.
- [ ] **Step 4: Run it.** Expected: PASS.

### Task 2: Styles in layout

**Files:**
- Modify: `src/markdown.hpp` (enum `Style`), `src/markdown.cpp` (`prefix`, `code_block`, `enter_block`)
- Test: `tests/test_markdown.cpp`

**Interfaces:**
- Consumes: `highlight()` from Task 1.
- Produces: style bits `kQuote=256, kBullet=512, kTask=1024, kTableHead=2048, kAdmonition=4096, kKeyword=8192, kString=16384, kComment=32768, kNumber=65536`.

- [ ] **Step 1: Write the failing tests** with the existing `style_of` helper:
  - `"> q"`: the `│` span has `kQuote`. `"- a"`: `•` has `kBullet`. `"- [x] a"`: `✓` has `kTask`.
  - A table: header text has `kTableHead`. `"> [!WARNING]\n> x"`: `WARNING` has `kAdmonition`.
  - ```` ```py ```` with `def f(): # hi`: `def` has `kKeyword` and not `kCode`; `# hi` has `kComment`; `f` has neither.
  - ```` ```nope ````: the text has `kCode`, as now.
  - For a highlighted block with tabs, a wrapped long string and CJK text: the displayed characters and `buttons()` equal those of the same block with no language (apart from the header).
- [ ] **Step 2: Run.** Expected: FAIL to compile on the new bits.
- [ ] **Step 3: Implement.** In `code_block`, build tokens alongside the tab-expanded line; a row becomes a `Line` filled with `add()`; find each glyph's byte with `source_line.find(glyph, at)`.
- [ ] **Step 4: Run the whole suite.** Expected: all pass.

### Task 3: Themes and `--theme`

**Files:**
- Modify: `src/preview_main.cpp`, `tests/test_app.py`, `README.md`
- Test: `tests/test_app.py`

**Interfaces:**
- Consumes: the style bits from Task 2.
- Produces: `struct Theme` (one `ftxui::Color` per role), `--theme NAME`.

- [ ] **Step 1: Write the failing tests.**
  - `--theme nope`: exit code 2, stderr lists all four names. `--theme` with no name: exit code 2.
  - Under a pty with `COLORTERM=truecolor`, a ```` ```py ```` block with `--theme catppuccin-mocha` emits `38;2;203;166;247` (keyword); without `--theme` it emits no `38;2;` sequence.
- [ ] **Step 2: Run.** `ctest --test-dir build -R app`. Expected: FAIL, unknown option.
- [ ] **Step 3: Implement.** `span_element` takes the theme. `terminal` uses palette colours. The others use the published Catppuccin Mocha, Catppuccin Latte and Gruvbox Dark values; keyword is mauve (Mocha, Latte) or red (Gruvbox), string green, comment grey, number peach or purple. `catppuccin-latte` sets `light`.
- [ ] **Step 4: Run the whole suite.** Expected: all pass.
- [ ] **Step 5: Document** `--theme` in `kUsage` and in README "Using it", with the Neovim `vim.g.ttymd_args` form.
