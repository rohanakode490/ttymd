# Terminal Markdown preview with images and math: design

Status: historical. This was written on 2026-12-14, before the code existed, and parts of it
(milestones, timings, the Windows and macOS plans) are still goals rather than facts. The
[README](../README.md) describes what exists today; where they disagree, the code wins.

## 1. Intent

A Markdown command that works on any OS and any terminal, shows images and `$` math where the
terminal allows it, and follows the terminal width.

## 2. Feasibility

**Readable everywhere: yes. Real pictures everywhere: no.** A terminal that has no image protocol
cannot show pixels, and no program can change that. So the promise is: the best picture each
terminal can manage, and never garbage.

| Tier | Terminals (examples) | Images and display math |
|---|---|---|
| Real pixels, Kitty protocol | Kitty, Ghostty | full quality |
| Real pixels, iTerm2 or Sixel | iTerm2, WezTerm, foot, xterm, Konsole, Windows Terminal 1.22+, VS Code (setting) | full quality |
| Character blocks | GNOME Terminal and other VTE, Alacritty, macOS Terminal.app, old Windows console | recognisable only |
| Not a terminal (pipe, `TERM=dumb`, CI) | | alt text and LaTeX source |

tmux needs `allow-passthrough on` for Kitty and iTerm2, or a Sixel-enabled build for Sixel.
screen and mosh: treat as blocks.

Sources: arewesixelyet.com, ratatui-image compatibility table. Not tested here except Kitty + tmux.

## 3. Prior art

| Tool | Already does | Gap seen in its page |
|---|---|---|
| markless (Rust) | Kitty/Sixel/iTerm2/blocks auto-detect, `$$` math as images (Typst), inline `$` as Unicode, reflow on resize, Mermaid, TUI | full-screen app; no print-to-scrollback mode listed |
| leaf (Rust) | cross-platform, math as Unicode, TUI | no images listed |
| mdfried (Rust) | images, large headings | math not mentioned |
| gloss, termtex, terminal-math | math as real graphics | gloss and termtex name Kitty-protocol terminals |
| glow | good text layout | no images, fixed width cap |

These are claims from project pages. None has been run here. **Step one is to try markless.**

A new tool is worth building if at least one of these matters to you:
- print mode (like `cat`): output stays in scrollback and works in pipes;
- inline math drawn as graphics, not Unicode approximation;
- learning, or a portfolio project. That is a fully valid reason.

### Tried: markless 0.9.29 on the sample document (2026-12-14)

Reported by the user: SVG and AVIF do not show, code blocks have no copy button, headings keep
their `#` marks. These are now requirements.

## 4. Goals and non-goals

Goals
- One binary for Linux, macOS, Windows. No runtime installs (no TeX, chafa, Node, Python).
- Full-screen viewer first: scroll, reflow on resize, a clickable copy button on each code block
  (and a key for it). Print mode (`--print`) follows and has no buttons.
- Headings without `#` marks, told apart by colour, weight and underline. Larger text only where
  the terminal supports it (Kitty 0.40+ text sizing; the installed 0.32.2 does not).
- SVG and AVIF must show.
- GitHub-flavoured Markdown, local images (PNG, JPG, GIF still, WebP, SVG), `$` and `$$` math.
- Automatic capability detection, with `--images=auto|kitty|iterm2|sixel|blocks|none`.

Non-goals for version 1
- Editor, file browser, search, animation, Mermaid, themes beyond light and dark, Neovim.

Anti-goals
- Escape codes printed as text on an unsupported terminal.
- A Markdown file that can control your terminal.

## 5. Approaches

| | Approach | For | Against |
|---|---|---|---|
| A | Rust (ratatui, ratatui-image) | terminal detection and image protocols largely done for you; easiest releases | not the language wanted |
| B | Go (glamour) | good text styling | image and math layers mostly your own |
| C | Script around chafa (grow `img`) | working in days | weak on Windows, users install tools |
| D | Fix markless upstream | least work | less of it is yours |
| **E (chosen)** | **C++17** | what you want to learn; mature C image libraries | more to build yourself, harder builds on three OSes |

## 6. Architecture (C++)

    file/stdin -> parse (MD4C) -> blocks -> layout(width) -> viewer (FTXUI)
                                              |                 ^
                                              v                 |
                               assets: decode / SVG / math -> encoder <- capabilities

| Job | Choice | Note |
|---|---|---|
| Markdown | MD4C (MIT) | has `MD_FLAG_LATEXMATHSPANS` for `$` |
| Viewer, mouse, copy button | FTXUI | Linux, macOS, Windows; no built-in images, so we place them |
| PNG, JPG, GIF, BMP | stb_image | |
| WebP, AVIF, TIFF | libwebp, libavif, libtiff | |
| SVG | lunasvg | |
| Math | MicroTeX, **to be proven** | its README lists Windows and Linux, macOS only planned; needs a drawing backend |
| Images on screen | own encoder: Kitty (with tmux placeholders) and blocks first, then iTerm2 and Sixel | the main new work |
| Build | CMake with vcpkg | |

notcurses (Apache-2.0) is the alternative to FTXUI plus our own encoder: it already draws Kitty
and Sixel. The spike compares the two, especially on Windows.

- **capabilities:** one struct (protocol, cell pixel size, colour depth, tmux, is a TTY), detected
  once and overridable, so tests can fake any terminal.
- **inline math:** Unicode in the text line. A line is one cell high, so drawn fractions do not fit.
- **copy:** system clipboard when local, OSC 52 over SSH. VTE terminals ignore OSC 52; tmux needs
  `set-clipboard on`.

## 7. Safety

- Strip control characters from all document text, link targets and alt text.
- No network by default; `--remote-images` to opt in, with size and time limits.
- Image paths resolve from the document's folder. Cap decoded pixel size.
- A broken image or formula falls back to its source text and never aborts the page.
- C++ parses untrusted files here: build tests with AddressSanitizer and UBSan, and fuzz the
  parser and layout.

## 8. Testing

- Golden-output tests per protocol and width, using faked capabilities.
- Unit tests for width handling: CJK, emoji, long words, wide tables.
- CI builds and tests on Linux, macOS, Windows.
- Manual checklist per real terminal before a release. CI cannot see pixels.

## 9. Milestones

Effort is a rough guess for part-time work, higher if C++ is new to you.

| # | Deliverable | Done when | Effort |
|---|---|---|---|
| 0 | Spike: one PNG and one formula on screen; FTXUI vs notcurses; MicroTeX | works in Kitty and Kitty+tmux, builds on Linux, macOS, Windows in CI | 2 weeks |
| 1 | Viewer: text, headings, reflow, copy button | your own READMEs read well at 60 and 200 columns; copy works in and out of tmux | 4 weeks |
| 2 | Images with detection and fallbacks, including SVG and AVIF | correct in the spike terminals | 3 weeks |
| 3 | Math: `$$` as pictures, `$` as Unicode | a maths-heavy note is readable in picture and block tiers | 3 weeks |
| 4 | Release: binaries for three OSes, install docs | a clean machine can install and run it | 2 weeks |
| 5 | Later, separately: print mode, search; then Neovim | | |

Neovim 0.12 has `vim.ui.img`, Kitty protocol only. markview and snacks.nvim already cover much of
this, so re-check before building a plugin.

## 10. Risks

- Math is the least certain part: MicroTeX's platform support and backends. Fallback: Unicode math.
- Placing images inside FTXUI while scrolling, especially under tmux. Milestone 0 covers it.
- Windows builds and terminals. You need a machine or a volunteer to check the pictures.
- AVIF pulls in a native decoder, which enlarges the build.

## 11. What happens to `img`

It stays as a working prototype. Later its job becomes `ttymd photo.png`.

## Open decisions (yours)

1. Approve this plan so milestone 0 can start.
