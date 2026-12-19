#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "diagram.hpp"

namespace fs = std::filesystem;

// A stand-in for mmdr, so the test does not need it installed.
static void fake_mmdr(const fs::path& dir, const std::string& body) {
    std::ofstream(dir / "mmdr") << "#!/bin/sh\n" << body << "\n";
    fs::permissions(dir / "mmdr", fs::perms::owner_all);
}

// Only syntax that mermaid-ascii is known to draw right reaches it; the rest stays source.
static void test_flowcharts() {
    const auto f = simple_flowchart;
    assert(f("graph LR\n  A[Markdown] --> B[Parser] --> C[Terminal]\n") ==
           "graph LR\nA[Markdown] --> B[Parser] --> C[Terminal]\n");
    // mermaid-ascii draws a box called "A -- ok" for this form
    assert(f("flowchart TD;\n C -- ok --> D;\n D -. may be .-> E\n E == sure ==> F") ==
           "flowchart TD\nC -->|ok| D\nD -.->|may be| E\nE ==>|sure| F\n");
    assert(f("graph LR; A-->B; C---D") == "graph LR\nA --> B\nC --- D\n");
    // every shape becomes a box
    assert(f("graph LR\n A(Round)-->B{Choice?}-->|yes|C[(Store)]\n C-->D((End))-->E[[Sub]]-->F{{Hex}}") ==
           "graph LR\nA[Round] --> B[Choice?] -->|yes| C[Store]\nC --> D[End] --> E[Sub] --> F[Hex]\n");
    assert(f("graph LR\n A>Flag] --> B([Stadium]) --> C[\"quoted (text)\"] --> D[two<br/>lines]") ==
           "graph LR\nA[Flag] --> B[Stadium] --> C[quoted (text)] --> D[two<br/>lines]\n");
    // styling would be drawn as boxes of its own
    assert(f("graph LR\n %% note\n A:::big --> B\n classDef big fill:#f00\n style B fill:#0f0\n"
             " click A \"http://x\"\n linkStyle 0 stroke:red\n class B big") == "graph LR\nA --> B\n");
    assert(f("graph TD\n subgraph one [Group]\n  A & B --> C\n end") ==
           "graph TD\nsubgraph one [Group]\nA & B --> C\nend\n");

    for (const char* other : {"sequenceDiagram\n A->>B: hi", "classDiagram\n A <|-- B", "graph LR",
                              "graph LR\n A --o B", "graph LR\n A --x B", "graph LR\n A ~~~ B",
                              "graph LR\n A@{ shape: x } --> B", "graph LR\n A[open --> B",
                              "graph LR\n A[x --> y] --> B", "graph LR\n A --> B nonsense",
                              "graph XY\n A --> B", "---\ntitle: t\n---\ngraph LR\n A-->B", ""}) {
        assert(f(other).empty());
    }
    std::string many = "graph LR\n";
    for (int i = 0; i < 101; ++i) many += "A --> B\n";
    assert(f(many).empty());
    assert(f("graph LR\n a&b&c&d&e&f&g&h&i&j&k --> l&m&n&o&p&q&r&s&t&u").empty());  // 110 arrows
    assert(f("graph LR\n A[" + std::string(5000, 'x') + "]").empty());
}

int main() {
    test_flowcharts();
    const fs::path dir = fs::temp_directory_path() / "ttymd-test-mmdr";
    fs::create_directories(dir);
    setenv("PATH", (dir.string() + ":/bin:/usr/bin").c_str(), 1);
    std::string error;

    // arguments arrive as mmdr documents them: -i IN -o OUT -e png
    // the theme follows the terminal: dark ink for light backgrounds is a different preset
    const auto wants = [&](const std::string& theme) {
        fake_mmdr(dir, "[ \"$1 $3 $5 $6 $7 $8\" = \"-i -o -e png -t " + theme +
                           "\" ] && grep -q 'A-->B' \"$2\" && cp '" + std::string(SAMPLE_DIR) +
                           "/photo.png' \"$4\"");
    };
    wants("dark");
    const Bitmap b = render_diagram("graph LR\n  A-->B", true, error);
    assert(error.empty() && b.width == 480 && b.height == 200);
    wants("default");
    assert(render_diagram("graph LR\n  A-->B", false, error).width == 480 && error.empty());
    wants("dark");
    assert(render_diagram("graph LR\n  A-->B", false, error).width == 0);  // wrong theme asked

    fake_mmdr(dir, "echo noise; exit 1");
    assert(render_diagram("nonsense", true, error).width == 0 && !error.empty());

    fake_mmdr(dir, "exec sleep 60");  // a hang is cut off
    assert(render_diagram("graph LR", true, error).width == 0 && !error.empty());

    fs::remove(dir / "mmdr");
    setenv("PATH", dir.c_str(), 1);
    assert(render_diagram("graph LR", true, error).width == 0 && error == "mmdr is not installed");

    // the text drawing: the program gets the rewritten source on stdin
    const auto fake_ascii = [&](const std::string& body) {
        std::ofstream(dir / "mermaid-ascii") << "#!/bin/sh\n" << body << "\n";
        fs::permissions(dir / "mermaid-ascii", fs::perms::owner_all);
    };
    setenv("PATH", (dir.string() + ":/bin:/usr/bin").c_str(), 1);
    const std::string chart = "graph LR\n A -- ok --> B";
    fake_ascii("grep -q 'A -->|ok| B' && printf 'one   \\ntwo\\n\\n'");
    std::vector<std::string> rows = draw_diagram_text(chart, 80);
    assert((rows == std::vector<std::string>{"one", "two"}));
    fake_ascii("cat >/dev/null; echo 123456789");
    assert(draw_diagram_text(chart, 8).empty());  // wider than the window: show the source
    assert(draw_diagram_text(chart, 9).size() == 1);
    fake_ascii("echo half; exit 1");
    assert(draw_diagram_text(chart, 80).empty());
    fake_ascii("exec sleep 60");
    assert(draw_diagram_text(chart, 80).empty());
    fake_ascii("yes");  // endless output is cut off
    assert(draw_diagram_text(chart, 80).empty());
    fake_ascii("echo ran");
    assert(draw_diagram_text("sequenceDiagram\n A->>B: hi", 80).empty());  // never asked
    fs::remove(dir / "mermaid-ascii");
    setenv("PATH", dir.c_str(), 1);
    assert(draw_diagram_text(chart, 80).empty());

    fs::remove_all(dir);
    std::puts("PASS");
}
