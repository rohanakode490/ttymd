# Our own diagram drawing, and better images

## Intent
People should not need Rust or Go tools to see diagrams, and pictures should look better in
terminals without real pixels (GNOME Terminal). We improve both in rounds, then ship packages
for Homebrew and apt.

## Approaches
- Ready-made downloads of `mmdr` and `mermaid-ascii`: little work, still other people's tools.
- **Our own drawing (chosen):** more work and draws less at first, but nothing extra to install.

## Rounds
1. Flowcharts as text, replacing `mermaid-ascii`. Better block images.
2. The same flowchart layout drawn as a picture with Cairo, replacing `mmdr`.
3. Real shapes, better routing, sequence diagrams, iTerm2 and Sixel pictures.
4. Homebrew tap and a `.deb` on each release.

## Round 1

### Flowcharts (`src/flowchart.{hpp,cpp}`)
- `graph`/`flowchart` with TD, TB, BT, LR, RL; node shapes; `-->`, `---`, `-.->`, `==>`, `<-->`;
  labels in both forms; `&`; chains; `subgraph`; styling lines ignored; cycles and self-loops.
- Parsing, layout and drawing are separate, so round 2 reuses the parsed chart and the layout.
- `draw_diagram_text(source, max_cols)` in `diagram.hpp` keeps its signature. Empty means "show
  the source": unknown syntax, too wide, too big, or anything it cannot draw correctly. A wrong
  drawing is worse than none.
- Input is untrusted: at most 4000 bytes and 100 arrows, bounded time and memory, no recursion
  that a document can deepen. Columns are counted in terminal cells (wide characters).
- `mermaid-ascii` is removed, along with its mentions in the documents.

### Block images (`src/render.cpp`)
- Still six parts and two colours per cell. Choose the split and colours to match the picture
  more closely; measure before and after and keep only what measurably or visibly helps.
- `TTYMD_HALF_BLOCKS` still works. No new dependency. Scrolling stays smooth: cells are
  computed on every frame.

## Not in round 1
Pictures of diagrams (`mmdr` stays), other diagram types, packaging.

## Round 2

### Flowchart pictures (Kitty)
- Draw the parsed flowchart with Cairo and Pango (already dependencies), in dark or light ink to
  suit the terminal, sharp at the terminal's cell size.
- Real shapes for what people commonly write: box, rounded, diamond, circle, database; solid,
  dotted and thick lines; arrowheads; edge labels; subgraph frames.
- Order in Kitty: our picture, then `mmdr` if installed (other diagram types), then source.
  `mmdr` goes only once ours draws what people used it for.
- Same rules as text: a wrong drawing is worse than none, input is untrusted, time and size are
  bounded (draw in a child process).
