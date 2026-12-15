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
    const fs::path dir = fs::temp_directory_path() / "mdpreview-test-mmdr";
    fs::create_directories(dir);
    setenv("PATH", (dir.string() + ":/bin:/usr/bin").c_str(), 1);
    std::string error;

    // arguments arrive as mmdr documents them: -i IN -o OUT -e png
    fake_mmdr(dir, "[ \"$1 $3 $5 $6\" = \"-i -o -e png\" ] && grep -q 'A-->B' \"$2\" && cp '" +
                       std::string(SAMPLE_DIR) + "/photo.png' \"$4\"");
    const Bitmap b = render_diagram("graph LR\n  A-->B", error);
    assert(error.empty() && b.width == 480 && b.height == 200);

    fake_mmdr(dir, "echo noise; exit 1");
    assert(render_diagram("nonsense", error).width == 0 && !error.empty());

    fake_mmdr(dir, "exec sleep 60");  // a hang is cut off
    assert(render_diagram("graph LR", error).width == 0 && !error.empty());

    fs::remove(dir / "mmdr");
    setenv("PATH", dir.c_str(), 1);
    assert(render_diagram("graph LR", error).width == 0 && error == "mmdr is not installed");

    fs::remove_all(dir);
    std::puts("PASS");
}
