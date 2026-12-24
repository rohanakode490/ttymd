# ttymd

Read Markdown in your terminal, with images, math, diagrams and copy buttons for code.

- **Follows your window.** Text re-wraps to the terminal width when you resize it. There is no fixed width.
- **Images inline.** PNG, JPG, GIF, BMP, WebP, TIFF, SVG and AVIF, drawn where they appear in the text and scrolling with it. In terminals that speak the Kitty graphics protocol they are real pixels; elsewhere they are coloured blocks.
- **Math.** `$$ ... $$` blocks and `math` code fences are typeset as pictures where the terminal can show images, and drawn as 2D text everywhere else (stacked fractions, roots, sums with limits, matrices, `cases`). Inline `$ ... $` becomes readable symbols (`E = mc²`, `α + β ≤ γ`). Prices like `$5 and $10` stay as text.
- **Mermaid flowcharts** are drawn by `ttymd` itself, with nothing to install: as pictures in terminals that show images (Kitty), with box characters elsewhere. Other diagram types are drawn as pictures when [`mmdr`](https://github.com/1jehuang/mermaid-rs-renderer) is installed and the terminal can show images. Anything else shows as code.
- **Copy buttons.** Every code block has a `[ copy ]` button, and `c` copies the first block on screen. You get the code only, never the box around it.
- **Collapsible sections.** `<details>` blocks show as their summary. Click it to open or close one, or press `t` for all of them. Piped output shows everything.
- **Plain headings.** No `#` characters, just styling.
- **Safe on untrusted files.** Control characters are stripped, nothing is fetched from the network, and no document can run a command. See [SECURITY.md](SECURITY.md).

> **Status: early, 0.2.** Built and tested on Linux (Ubuntu 24.04) and seen working in Kitty inside tmux. On macOS it builds and passes its tests, but has not been tried in a real terminal there. Windows is not supported; see [Platforms](#platforms).

## Install

Homebrew, on macOS or Linux. It builds from source, which takes a few minutes:

```sh
brew install rohanakode490/ttymd/ttymd
```

Ubuntu 24.04: download the `.deb` from the [latest release](https://github.com/rohanakode490/ttymd/releases/latest), then:

```sh
sudo apt install ./ttymd_0.2.0_amd64.deb
```

Anywhere else, or to work on `ttymd`, build it yourself.

## Build from source

On Ubuntu or Debian (`libavif-dev` is optional, for AVIF images). `ttymd` installs to `~/.local/bin`, which needs to be on your `PATH`.

```sh
sudo apt install build-essential cmake git pkg-config \
    libcairo2-dev libpango1.0-dev libfontconfig-dev libwebp-dev libtiff-dev
sudo apt install libavif-dev

git clone https://github.com/rohanakode490/ttymd.git && cd ttymd
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=$HOME/.local
cmake --build build -j
ctest --test-dir build
cmake --install build

ttymd sample/README.md
```

The first configure downloads its dependencies (FTXUI, MD4C, MicroTeX, lunasvg, stb) from GitHub at pinned versions, so it needs network access. Choose the install prefix when you configure, not when you install: the math font location is built into the program.

Optional: `cargo install mermaid-rs-renderer --locked` draws Mermaid diagrams other than flowcharts, as pictures.

## Using it

```
ttymd [--light] [--theme NAME] FILE.md
```

Colours come from your terminal's own palette. `--theme` picks a built-in set instead: `catppuccin-mocha`, `catppuccin-latte` or `gruvbox-dark` (these need a truecolor terminal to look exact; they colour text only, not the background). In Neovim: `vim.g.ttymd_args = { "--theme", "gruvbox-dark" }`.

Code blocks are highlighted for Python, JavaScript, TypeScript, C, C++, shell, Go, Rust, Lua, JSON and YAML, up to 512 KB of code per document; the rest shows in one colour.

| Key | Action |
|---|---|
| `j` / `k`, arrows, mouse wheel | scroll |
| `space` / `b` | page down / up |
| `g` / `G` | top / bottom |
| `c` | copy the first code block on screen (or click its `[ copy ]`) |
| `t` | open or close all `<details>` sections (click a summary for one) |
| `r` | reload the file and its images |
| `q` | quit |

`--light` is for a light terminal background: formulas and diagrams are drawn with dark ink instead of light ink. `--version` and `--help` do what you expect.

When its output is not a terminal (a pipe, a file), `ttymd` prints plain text wrapped at 80 columns with no escape codes.

Image paths are relative to the Markdown file. Only local files are shown; `http(s)://` images, such as README badges, appear as `[image: alt text]`.

## What you see in which terminal

| Terminal | Images, `$$` math, diagrams | Everything else |
|---|---|---|
| Kitty | real pixels (tested) | full |
| Ghostty | real pixels (same protocol; **not tested yet**) | full |
| Other terminals (GNOME Terminal, Alacritty, WezTerm, iTerm2, ...) | images as coloured blocks; `$$` math as 2D text; flowcharts as text | full |
| Not a terminal | `[image: alt]`; `$$` math as 2D text | plain text |

### tmux

Real pixels inside tmux need passthrough enabled:

```sh
tmux set -g allow-passthrough on
```

That lasts until tmux restarts. To keep it, put `set -g allow-passthrough on` in `~/.tmux.conf`.

This lets programs in a pane send instructions straight to your terminal. That is what makes images possible, and it also means any text printed in that pane can do the same, for example a hostile file you `cat`. If you prefer, enable it for one pane only with `tmux set -p allow-passthrough on`. Without it, images fall back to blocks.

## Neovim

`cmake --install` also installs a small plugin to `<prefix>/share/nvim/site`, which Neovim already searches for `~/.local` and `/usr/local`. For another prefix, add `vim.opt.runtimepath:append("<prefix>/share/nvim/site")`.

- `:Ttymd` or `<leader>mp` in a Markdown buffer saves the file and opens it in `ttymd`: in a tmux split when Neovim runs inside tmux (so images and math work), otherwise in a Neovim terminal split (blocks only).
- `vim.g.ttymd_args = { "--light" }` passes options, `vim.g.ttymd_cmd` changes the program, and `vim.g.ttymd_no_maps = 1` skips the key mapping. Map your own key to `<Plug>(Ttymd)`.
- Press `r` in the preview after saving to pick up your edits.

## Platforms

| Platform | State |
|---|---|
| Linux | Built and tested on Ubuntu 24.04. |
| macOS | Builds and passes its tests in CI. **Not yet tried in a real terminal**, so reports are welcome. Install the dependencies with `brew install cmake pkgconf cairo pango fontconfig webp libtiff libavif`. Child processes have no memory limit here, so a hostile SVG can use a lot of memory until its time limit. |
| Windows | **Not supported yet.** Formula and diagram rendering run in a child process using `fork`, which needs a Windows equivalent. |

## Known limits

- A document may be at most 10 MB, and its decoded pictures at most 512 MB together, with 15 seconds to render them; pictures past that show as their alt text or source.
- Inline `$...$` math is symbols, not a picture: a drawn fraction does not fit in a one-line-high row. Unusual LaTeX appears as written.
- In terminals without images, `$$` math is drawn as 2D text only when it can be drawn exactly and fits the window. A formula that is too wide, too tall, or uses a construct the drawing does not know (a tall angle bracket, an unknown environment) falls back to one line of symbols. Tall braces need an odd number of rows.
- Block-character images are recognisable, not sharp. Each cell is split into six parts with two colours, and small pictures are drawn at up to twice their size. If your font shows junk instead of pictures, run `TTYMD_HALF_BLOCKS=1 ttymd FILE.md` for simpler, coarser blocks. Formulas in a terminal without the Kitty protocol are shown as symbols.
- GIF and WebP animation shows the first frame. Images inside table cells, and remote images, show their alt text.
- Mermaid pictures other than flowcharts (and flowcharts `ttymd` cannot draw) come from `mmdr`, which describes itself as early; some diagrams may differ from GitHub's.
- `ttymd`'s own drawing covers flowcharts only, and ignores styling. Pictures show boxes, rounded boxes, stadiums, diamonds, circles and databases (other shapes as boxes); text drawings show every node as a box, and are used only when they fit the window. A picture wider than the window is shrunk. A flowchart is not drawn, and shows as code (or as `mmdr` draws it), when it has:
  - more than 4,000 bytes, 100 arrows, 200 nodes or 20 subgraphs;
  - an arrow other than `-->`, `---`, `-.->`, `==>` and `<-->` (so no `-.-`, `===`, `<==>`, `--o`, `--x` or longer ones such as `--->`), or an arrow to a subgraph;
  - `[ ] { } | " ; &`, `--`, `==`, `-.`, `.-` or `:::` inside a label, or invisible characters;
  - punctuation other than `_` and `-` in a subgraph title, two subgraphs with one id, an empty subgraph, or a `direction` in a subgraph that differs from the chart's;
  - a node named `end`, `subgraph`, `style`, `class`, `classDef`, `linkStyle` or `click`, or two arrows from one node to itself;
  - lines that cannot be laid out without running into each other (and, for a picture, more than 8,000 pixels a side or 16 million in all).
- There is no search yet.

## More

- [CONTRIBUTING.md](CONTRIBUTING.md): build, test, and how to add a feature
- [SECURITY.md](SECURITY.md): what the program defends against, and how to report a problem
- [THIRD_PARTY.md](THIRD_PARTY.md): libraries and licences
- [docs/design.md](docs/design.md): the original design notes, written before the code; where the two disagree, the code wins
- [sample/README.md](sample/README.md): a document that exercises every feature, for trying it out

## License

MIT. See [LICENSE](LICENSE).
