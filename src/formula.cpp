#include "formula.hpp"
#include "child.hpp"

#include <cairo.h>
#include <algorithm>
#include <memory>

#include "graphic_cairo.h"
#include <filesystem>
#include <string>

#include "microtex.h"

namespace {

constexpr int kMaxSide = 4000;  // a document must not make us allocate without bound

// The installed copy first, then the one in the build tree, so both a `cmake --install` and a
// plain build folder work.
std::string font_dir() {
    for (const char* dir : {MATH_FONT_INSTALL_DIR, MATH_FONT_DIR}) {
        if (std::filesystem::exists(std::string(dir) + "/latinmodern-math.otf")) return dir;
    }
    return MATH_FONT_DIR;
}

void start_microtex() {
    static const bool started = [] {
        microtex::PlatformFactory::registerFactory(
            "cairo", std::make_unique<microtex::PlatformFactory_cairo>());
        microtex::PlatformFactory::activate("cairo");
        const std::string dir = font_dir();
        const microtex::FontSrcFile font{dir + "/latinmodern-math.clm2",
                                         dir + "/latinmodern-math.otf"};
        microtex::MicroTeX::init(font);
        return true;
    }();
    (void)started;
}

// Runs in the child process. MicroTeX must already be started.
Bitmap typeset(const std::string& tex, float text_px, std::uint32_t rgb, std::string& error) {
    Bitmap out;
    try {
        const std::unique_ptr<microtex::Render> render(microtex::MicroTeX::parse(
            tex, kMaxSide, text_px, text_px / 3, 0xff000000 | rgb, false,
            {true, microtex::TexStyle::display}));
        const int width = std::min(render->getWidth() + 2, kMaxSide);  // 1px margin
        const int height = std::min(render->getHeight() + 2, kMaxSide);
        if (render->getWidth() <= 0 || render->getHeight() <= 0) {
            error = "empty formula";
            return out;
        }

        const std::unique_ptr<cairo_surface_t, void (*)(cairo_surface_t*)> surface(
            cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height), cairo_surface_destroy);
        const std::unique_ptr<cairo_t, void (*)(cairo_t*)> context(cairo_create(surface.get()),
                                                                   cairo_destroy);
        if (cairo_status(context.get()) != CAIRO_STATUS_SUCCESS) {
            error = cairo_status_to_string(cairo_status(context.get()));
            return out;
        }
        {
            microtex::Graphics2D_cairo graphics(context.get());
            render->draw(graphics, 1, 1);
        }
        cairo_surface_flush(surface.get());

        // Cairo stores premultiplied ARGB words; terminals want straight RGBA bytes.
        const unsigned char* data = cairo_image_surface_get_data(surface.get());
        const int stride = cairo_image_surface_get_stride(surface.get());
        out.rgba.reserve(static_cast<std::size_t>(width) * height * 4);
        for (int y = 0; y < height; ++y) {
            const auto* row = reinterpret_cast<const std::uint32_t*>(data + y * stride);
            for (int x = 0; x < width; ++x) {
                const std::uint32_t a = row[x] >> 24;
                for (const int shift : {16, 8, 0}) {
                    const std::uint32_t c = (row[x] >> shift) & 255;
                    out.rgba.push_back(a ? std::min<std::uint32_t>(255, (c * 255 + a / 2) / a) : 0);
                }
                out.rgba.push_back(a);
            }
        }
        out.width = width;
        out.height = height;
    } catch (const std::exception& e) {
        error = e.what();
        out = {};
    }
    return out;
}

// Formulas come from untrusted documents and MicroTeX has no limits of its own: some loop
// forever, and deep nesting can overflow its stack.
constexpr unsigned kSeconds = 2;

}  // namespace

// Typesets in a child process: see child.hpp.
Bitmap render_formula(const std::string& tex, float text_px, std::uint32_t rgb,
                      std::string& error) {
    error.clear();
    if (tex.size() > 4000) {
        error = "formula too long";
        return {};
    }
    try {
        start_microtex();  // once, here, so every child inherits the loaded font
    } catch (const std::exception& e) {
        error = e.what();
        return {};
    }
    Bitmap out;
    const ChildResult result = draw_in_child(
        [&](std::string& why) { return typeset(tex, text_px, rgb, why); }, kSeconds, out, error);
    if (result != ChildResult::ok) {
        error = result == ChildResult::timed_out ? "formula took too long"
                                                 : "formula could not be typeset";
    }
    return out;
}
