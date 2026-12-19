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

int main() {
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

    // text drawings need no program
    assert(draw_diagram_text("graph LR\n A --> B", 80).size() == 3);
    assert(draw_diagram_text("sequenceDiagram\n A->>B: hi", 80).empty());

    fs::remove_all(dir);
    std::puts("PASS");
}
