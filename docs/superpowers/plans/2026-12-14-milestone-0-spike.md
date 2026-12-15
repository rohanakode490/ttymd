# Milestone 0 (spike) plan

Goal: prove the risky parts before building the viewer. Spec: `../../design.md`.
Spike code may be thrown away. No commits (the owner commits by hand).

Constraints: C++17, CMake 3.28; third-party code pinned to a commit; Linux first.

- [x] **Task 1: one image on screen from our own code.** `mdshow FILE` draws PNG/JPG/GIF/BMP with
  Kitty placeholders (in and out of tmux) and half-blocks elsewhere.
  Files: `CMakeLists.txt`, `src/render.{hpp,cpp}`, `src/main.cpp`, `tests/test_render.cpp`.
  Done when: `ctest` passes and the picture looks right in Kitty + tmux.
- [x] **Task 2: scroll an image inside FTXUI**, with one clickable button that copies text.
  Compare with notcurses. Done when the picture scrolls without leftovers in Kitty + tmux.
- [x] **Task 3: one formula to pixels with MicroTeX.** Done when `$$x=\frac{a}{b}$$` shows through
  Task 1's encoder. If it does not build, try the next library or fall back to Unicode.
- [ ] **Task 4: build on Linux, macOS, Windows in CI.** Needs a Git repository on GitHub
  (owner's decision).

Review focus: tall image (more than 100 rows), pipe instead of terminal, unreadable file,
tmux with passthrough off, image smaller than one cell.

## Results (Linux)
- Task 1, 2: Kitty placeholders work inside FTXUI (owner confirmed). notcurses not needed so far.
- Task 3: MicroTeX `openmath` branch, Cairo backend, Latin Modern Math. Needs cairo, pango and
  fontconfig. Its GTK build (master) was rejected as too heavy.
- Open: white ink only; font read from the build tree; formulas are unreadable as blocks, so the
  block tier should show Unicode text.
