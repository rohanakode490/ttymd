# Security

`ttymd` opens files that may come from anyone, so it treats every document and image as hostile.

## What it defends against

- **Terminal escape sequences in a document.** Control characters and invalid UTF-8 are stripped before text reaches the screen, and again from code you copy. A file cannot reprogram your terminal or write to your clipboard.
- **Network access.** Remote image URLs are never fetched; they show their alt text.
- **Reading other files through an SVG.** The SVG library can normally open any local path an SVG points to; the build patches that out (`cmake/no_svg_file_links.cmake`) and a test covers it.
- **Resource exhaustion.** A document is limited to 10 MB. Image files are limited to 50 MB, 40 million pixels and 10,000 pixels a side (SVG: 2,000), all the decoded pictures of one document to 512 MB, the laid-out text to 256 MB, and one table to 200,000 cells. No new picture is rendered once a document has used 15 seconds. Formulas are limited to 4,000 characters, and nesting depth is capped.
- **Hangs and crashes in renderers.** Formulas (MicroTeX), SVG pictures (lunasvg) and diagrams (`mmdr`, `mermaid-ascii`) run in a child process with a time limit (2 s, 5 s, 5 s and 3 s). Formulas, SVG and `mermaid-ascii` also have a memory limit, on Linux only. A formula that never finishes cannot freeze the viewer. After three formulas that hang or crash, or three diagrams that fail, the viewer stops trying that kind.
- **Shell injection.** No text from a document or a file name is passed to a shell. Diagrams run `mmdr` and `mermaid-ascii` with an argument list; the clipboard and tmux helpers are fixed commands. Diagram files are written to a private temporary folder that is removed afterwards.

## What it does not defend against

- **tmux passthrough.** If you enable `allow-passthrough`, any text printed in that pane can talk to your terminal directly. That is a tmux setting, not something `ttymd` can control. See the README.
- **Bugs in image decoders.** Raster images are decoded in the viewer's own process by libwebp, libtiff, libavif and stb_image (SVG runs in a child process, but not in a sandbox). A flaw in one of them could be exploited by a crafted image. Keep your system libraries up to date.
- **The `mmdr` and `mermaid-ascii` programs** are third-party software that receive the text of `mermaid` blocks in the document (`mermaid-ascii` gets a rewritten copy of flowcharts only). Each is run only if you installed it.

## Reporting a vulnerability

Please do not open a public issue. Use GitHub's private vulnerability reporting for this repository (the Security tab, then "Report a vulnerability"). If that is not available, open an issue that says only that you have a security report and ask for a private way to send it.

Include the version (`ttymd --version`), what you did, and what happened. Only the latest release is supported while the project is at 0.x.
