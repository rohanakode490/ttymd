# Contributing to ttymd

Thank you for helping. Bug reports, fixes, docs and ports to new platforms are all welcome. For anything bigger than a small fix, open an issue first so we can agree on the shape before you spend time on it.

Be kind and assume good faith. Disagree about code, not about people.

## Reporting a bug

Please include:

- the output of `ttymd --version`
- your OS, your terminal and its version, and whether you run tmux (`tmux -V`, and `tmux show -gv allow-passthrough`)
- the smallest Markdown file that shows the problem, and what you expected to see
- a screenshot if the problem is visual

Security problems go through [SECURITY.md](SECURITY.md), not a public issue.

## Building and testing

You need a C++17 compiler, CMake 3.28 or newer, and the libraries listed in the [README](README.md#build-from-source).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build --output-on-failure
```

All tests must pass before you open a pull request. The first configure downloads the pinned dependencies, so it needs network access.

## How the code is organised

| File | Job |
|---|---|
| `src/markdown.{hpp,cpp}` | Turns Markdown into lines of styled spans for a given width. Pure: no terminal access, so it is fully testable. Images and formulas arrive through an `ImageSizer` callback. |
| `src/unicode_math.{hpp,cpp}` | LaTeX to readable Unicode symbols, for inline math and as a fallback. |
| `src/images.{hpp,cpp}` | Loads any supported image into RGBA, with size limits. |
| `src/formula.{hpp,cpp}` | Typesets LaTeX with MicroTeX in a child process with a time limit. |
| `src/diagram.{hpp,cpp}` | Draws Mermaid by running `mmdr` in a child process with a time limit. |
| `src/render.{hpp,cpp}` | Sizing, the Kitty graphics protocol (with tmux passthrough), the block-character fallback. |
| `src/terminal.{hpp,cpp}` | Detects the terminal, and copies to the clipboard. |
| `src/viewer.{hpp,cpp}` | Puts a picture into the FTXUI layout so it scrolls correctly. |
| `src/preview_main.cpp` | The `ttymd` program: screen, keys, mouse, loading pictures. |
| `src/main.cpp`, `src/scroll_main.cpp` | `mdshow` and `mdscroll`: small programs from the early experiments, useful for trying one piece alone. |
| `plugin/`, `ftplugin/` | The Neovim plugin. |

## Making a change

1. **Write the test first.** Tests are plain `assert`s in `tests/test_*.cpp` (each file starts with `#undef NDEBUG` so asserts stay on in every build type). A new test file needs an `add_executable`, `target_link_libraries` and `add_test` entry in `CMakeLists.txt`; copy the existing ones. Run it and watch it fail for the right reason.
2. Make it pass with the smallest change that works.
3. Run the whole suite.
4. **Try it in a real terminal**, because tests cannot tell you whether a picture looks right. To avoid disturbing your own session, use a throwaway tmux server:

   ```sh
   tmux -L scratch -f /dev/null new-session -d -x 80 -y 40 "./build/ttymd sample/README.md"
   tmux -L scratch capture-pane -p        # read what it drew
   tmux -L scratch send-keys q; tmux -L scratch kill-server
   ```

   Unset `DISPLAY` and `WAYLAND_DISPLAY` for that command if you click copy buttons, so tests do not overwrite your clipboard. The real-pixel path needs an actual Kitty-protocol terminal.
5. Say in your pull request what you tested, on which OS and terminal, and what you could not test.

### Style

- Match the surrounding code: 4-space indent, lines around 100 columns, short functions.
- Comments explain *why*, not what.
- No new dependency without discussing it first. It must be pinned to a commit, have a licence compatible with MIT, and be listed in [THIRD_PARTY.md](THIRD_PARTY.md).
- Commit messages: a short imperative first line (`Add ...`, `Fix ...`), then a paragraph on why when it is not obvious. Keep commits small and focused.

## The rule that matters most: documents are untrusted

People will open Markdown files and images from strangers. Any change that touches parsing, images, formulas, diagrams or the clipboard must keep these promises:

- **No control characters from a document reach the terminal.** Text passes through `clean()` in `markdown.cpp`; copied code is cleaned too. A document must not be able to send escape sequences, change the clipboard, or draw outside its place.
- **No network and no shell.** Images are local files only, and external programs are started with an argument list, never a shell string.
- **Everything is bounded.** File sizes, pixel counts, formula length, recursion depth, and run time of child processes all have limits. A new input path needs its own, plus a test with hostile input (huge, deeply nested, empty, malformed).
- **External renderers run in a child process** with a timeout, never inside the viewer.

If your change adds an input path, include a hostile-input test in the same pull request.

## Good places to start

- **macOS:** CI builds and tests it, but nobody has used it in a real terminal there. Try it, fix what breaks, and report back. This is the single most useful contribution right now.
- **Windows:** a replacement for the `fork`-based child process in `formula.cpp` and `diagram.cpp`.
- **Ghostty and other terminals:** check the Kitty-protocol path and tell us what you see; iTerm2 and Sixel output are not implemented yet.
- Remote images (with an explicit opt-in), animated GIF and WebP, images inside table cells.
- A `--print` mode that writes the rendering into your scrollback like `cat`.
- Search, and reloading automatically when the file changes.
- Reading the terminal's colours so `--light` is not needed.
- More LaTeX constructs in the 2D text drawing: `src/math_layout.cpp` (one function per construct; every drawing character sits in the `glyph` table at the top, and `tests/test_math_layout.cpp` pins each drawing exactly).
