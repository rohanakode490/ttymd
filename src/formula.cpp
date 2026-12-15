#include "formula.hpp"

#include <cairo.h>

#include <algorithm>
#include <memory>

#include "graphic_cairo.h"
#include "microtex.h"

namespace {

constexpr int kMaxSide = 4000;  // a document must not make us allocate without bound

void start_microtex() {
    static const bool started = [] {
        microtex::PlatformFactory::registerFactory(
            "cairo", std::make_unique<microtex::PlatformFactory_cairo>());
        microtex::PlatformFactory::activate("cairo");
        const microtex::FontSrcFile font{MATH_FONT_DIR "/latinmodern-math.clm2",
                                         MATH_FONT_DIR "/latinmodern-math.otf"};
        microtex::MicroTeX::init(font);
        return true;
    }();
    (void)started;
}

}  // namespace

Bitmap render_formula(const std::string& tex, float text_px, std::uint32_t rgb,
                      std::string& error) {
    error.clear();
    Bitmap out;
    try {
        start_microtex();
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
