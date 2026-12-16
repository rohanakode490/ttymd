#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "images.hpp"

namespace fs = std::filesystem;

static void write(const fs::path& path, const std::string& content) {
    std::ofstream(path, std::ios::binary) << content;
}

int main() {
    std::vector<std::string> names{"photo.png", "photo.jpg", "photo.gif", "photo.bmp",
                                   "photo.webp", "photo.tiff", "shapes.svg"};
#ifdef HAVE_AVIF
    names.push_back("photo.avif");
#else
    std::puts("AVIF not built: install libavif-dev");
#endif
    std::string error;
    for (const std::string& name : names) {
        const Bitmap b = load_image(std::string(SAMPLE_DIR) + "/" + name, error);
        if (b.width != 480 || b.height != 200) {
            std::cerr << name << ": " << b.width << "x" << b.height << " " << error << "\n";
            assert(false);
        }
        assert(b.rgba.size() == 480u * 200 * 4);
        assert(b.rgba[(100 * 480 + 240) * 4 + 3] == 255);  // the middle is opaque
    }
    // channel order: the sample SVG's left circle is #f38ba8
    const Bitmap svg = load_image(std::string(SAMPLE_DIR) + "/shapes.svg", error);
    const auto* pink = &svg.rgba[(100 * 480 + 90) * 4];
    assert(pink[0] == 0xf3 && pink[1] == 0x8b && pink[2] == 0xa8);

    const fs::path dir = fs::temp_directory_path() / "ttymd-test-images";
    fs::create_directories(dir);
    const auto fails = [&](const fs::path& path) {
        error.clear();
        const Bitmap b = load_image(path.string(), error);
        return b.width == 0 && b.rgba.empty() && !error.empty();
    };
    assert(fails(dir / "missing.png"));
    assert(fails(dir));  // a directory
    assert(fails("/dev/zero"));
    write(dir / "junk.png", "not an image");
    assert(fails(dir / "junk.png"));
    write(dir / "cut.webp", std::string("RIFF\x10\0\0\0WEBPVP8 ", 16));
    assert(fails(dir / "cut.webp"));
    write(dir / "cut.tiff", std::string("II*\0\x08\0\0\0", 8));
    assert(fails(dir / "cut.tiff"));
    write(dir / "cut.avif", std::string("\0\0\0\x1c""ftypavif", 12));
    assert(fails(dir / "cut.avif"));
    write(dir / "huge.svg", "<svg xmlns='http://www.w3.org/2000/svg' width='1e9' height='1e9'/>");
    const Bitmap huge = load_image((dir / "huge.svg").string(), error);
    assert(huge.width <= 2000 && huge.height <= 2000);

    // an SVG must not pull in other files from the disk
    fs::copy_file(std::string(SAMPLE_DIR) + "/photo.png", dir / "secret.png",
                  fs::copy_options::overwrite_existing);
    write(dir / "spy.svg",
          "<svg xmlns='http://www.w3.org/2000/svg' width='10' height='10'>"
          "<image width='10' height='10' href='" + (dir / "secret.png").string() + "'/></svg>");
    const Bitmap spy = load_image((dir / "spy.svg").string(), error);
    assert(spy.width == 10);
    for (std::size_t i = 3; i < spy.rgba.size(); i += 4) assert(spy.rgba[i] == 0);

    // shrinking averages colour by opacity
    const std::uint8_t two[] = {200, 0, 0, 255, 0, 200, 0, 0};
    const Bitmap small = shrink({two, 2, 1}, 1, 1);
    assert(small.width == 1 && small.rgba[0] == 200 && small.rgba[1] == 0 && small.rgba[3] == 127);

    // a document's pictures share one memory budget, so many large ones cannot exhaust memory
    std::size_t left = 100;
    Bitmap first{std::vector<std::uint8_t>(64), 4, 4}, second = first, third{{1, 2, 3, 4}, 1, 1};
    assert(keep_within(first, left) && left == 36 && first.width == 4);
    assert(!keep_within(second, left) && second.width == 0 && second.rgba.empty() && left == 0);
    assert(!keep_within(third, left) && third.width == 0);  // once full, nothing more is kept

    fs::remove_all(dir);
    std::puts("PASS");
}
