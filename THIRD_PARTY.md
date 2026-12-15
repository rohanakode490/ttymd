# Third-party software

`ttymd` is MIT licensed (see [LICENSE](LICENSE)). It builds on the projects below. Licences are as stated by each project; check upstream before you redistribute binaries.

## Downloaded at build time (pinned commits in `CMakeLists.txt`)

| Project | Used for | Licence |
|---|---|---|
| [FTXUI](https://github.com/ArthurSonzogni/FTXUI) | full-screen terminal UI | MIT |
| [MD4C](https://github.com/mity/md4c) | Markdown parser | MIT |
| [MicroTeX](https://github.com/NanoMichael/MicroTeX) (`openmath` branch) | typesetting LaTeX formulas | MIT |
| [lunasvg](https://github.com/sammycage/lunasvg) (includes plutovg) | SVG images | MIT |
| [stb_image](https://github.com/nothings/stb) | PNG, JPG, GIF, BMP decoding | MIT or public domain |

## Installed alongside the program

| Project | Used for | Licence |
|---|---|---|
| Latin Modern Math font (GUST) | math fonts for MicroTeX | GUST Font License (an instance of the LaTeX Project Public License). Its notice is installed next to the font files. |

## System libraries (not bundled, linked from your system)

Cairo, Pango and Fontconfig (formula drawing), libwebp, libtiff, and optionally libavif. Each is installed from your package manager under its own licence.

## Optional external program

[`mmdr`](https://github.com/1jehuang/mermaid-rs-renderer) (MIT) draws Mermaid diagrams. It is not bundled; `ttymd` runs it if it is on your `PATH`.
