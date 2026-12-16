#include "images.hpp"
#include "child.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>

#include <lunasvg.h>
#include <tiffio.h>
#include <webp/demux.h>
#ifdef HAVE_AVIF
#include <avif/avif.h>
#endif

#define STBI_MAX_DIMENSIONS 10000
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

namespace {

// Documents are untrusted: these bound what one image may make us allocate.
constexpr std::uintmax_t kMaxFile = 50 << 20;
constexpr long long kMaxPixels = 40'000'000;
constexpr int kMaxSide = 10000;
constexpr float kMaxSvgSide = 2000;

bool too_big(long long w, long long h) {
    return w <= 0 || h <= 0 || w > kMaxSide || h > kMaxSide || w * h > kMaxPixels;
}

Bitmap copy_of(const std::uint8_t* rgba, int w, int h, int stride) {
    Bitmap out;
    out.width = w;
    out.height = h;
    out.rgba.reserve(static_cast<std::size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y) {
        const std::uint8_t* row = rgba + static_cast<std::ptrdiff_t>(y) * stride;
        out.rgba.insert(out.rgba.end(), row, row + w * 4);
    }
    return out;
}

Bitmap webp(const std::string& data) {
    const WebPData input{reinterpret_cast<const std::uint8_t*>(data.data()), data.size()};
    int w = 0, h = 0;
    if (!WebPGetInfo(input.bytes, input.size, &w, &h) || too_big(w, h)) return {};
    // the animation decoder reads still pictures too, and gives the first frame of animations
    WebPAnimDecoderOptions options;
    if (!WebPAnimDecoderOptionsInit(&options)) return {};
    options.color_mode = MODE_RGBA;
    const std::unique_ptr<WebPAnimDecoder, void (*)(WebPAnimDecoder*)> decoder(
        WebPAnimDecoderNew(&input, &options), WebPAnimDecoderDelete);
    WebPAnimInfo info;
    std::uint8_t* frame = nullptr;
    int time = 0;
    if (!decoder || !WebPAnimDecoderGetInfo(decoder.get(), &info) ||
        too_big(info.canvas_width, info.canvas_height) ||
        !WebPAnimDecoderGetNext(decoder.get(), &frame, &time)) {
        return {};
    }
    const int cw = info.canvas_width, ch = info.canvas_height;
    return copy_of(frame, cw, ch, cw * 4);
}

Bitmap tiff(const std::string& path) {
    TIFFSetErrorHandler(nullptr);  // libtiff prints to the terminal by default
    TIFFSetWarningHandler(nullptr);
    const std::unique_ptr<TIFF, void (*)(TIFF*)> file(TIFFOpen(path.c_str(), "r"), TIFFClose);
    std::uint32_t w = 0, h = 0;
    if (!file || !TIFFGetField(file.get(), TIFFTAG_IMAGEWIDTH, &w) ||
        !TIFFGetField(file.get(), TIFFTAG_IMAGELENGTH, &h) || too_big(w, h)) {
        return {};
    }
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(w) * h);
    if (!TIFFReadRGBAImageOriented(file.get(), w, h, pixels.data(), ORIENTATION_TOPLEFT, 1)) {
        return {};
    }
    Bitmap out;
    out.width = w;
    out.height = h;
    out.rgba.reserve(pixels.size() * 4);
    for (const std::uint32_t p : pixels) {
        out.rgba.insert(out.rgba.end(),
                        {static_cast<std::uint8_t>(TIFFGetR(p)),
                         static_cast<std::uint8_t>(TIFFGetG(p)),
                         static_cast<std::uint8_t>(TIFFGetB(p)),
                         static_cast<std::uint8_t>(TIFFGetA(p))});
    }
    return out;
}

Bitmap draw_svg(const std::string& data) {
    const auto document = lunasvg::Document::loadFromData(data.data(), data.size());
    if (!document) return {};
    float w = document->width(), h = document->height();
    if (!(w > 0 && h > 0) || !std::isfinite(w) || !std::isfinite(h)) return {};
    const float scale = std::min({1.0f, kMaxSvgSide / w, kMaxSvgSide / h});
    lunasvg::Bitmap drawn =
        document->renderToBitmap(std::max(1.0f, std::ceil(w * scale)),
                                 std::max(1.0f, std::ceil(h * scale)));
    if (drawn.isNull()) return {};
    drawn.convertToRGBA();
    return copy_of(drawn.data(), drawn.width(), drawn.height(), drawn.stride());
}

// The SVG library has no limits of its own, and small files crash it or exhaust memory.
Bitmap svg(const std::string& data) {
    Bitmap out;
    std::string unused;
    draw_in_child([&](std::string&) { return draw_svg(data); }, 5, out, unused);
    return out;
}

#ifdef HAVE_AVIF
Bitmap avif(const std::string& data) {
    const std::unique_ptr<avifDecoder, void (*)(avifDecoder*)> decoder(avifDecoderCreate(),
                                                                       avifDecoderDestroy);
    const std::unique_ptr<avifImage, void (*)(avifImage*)> image(avifImageCreateEmpty(),
                                                                 avifImageDestroy);
    if (!decoder || !image) return {};
    decoder->imageSizeLimit = kMaxPixels;
    if (avifDecoderReadMemory(decoder.get(), image.get(),
                              reinterpret_cast<const std::uint8_t*>(data.data()),
                              data.size()) != AVIF_RESULT_OK ||
        too_big(image->width, image->height)) {
        return {};
    }
    Bitmap out;
    out.width = image->width;
    out.height = image->height;
    out.rgba.resize(static_cast<std::size_t>(out.width) * out.height * 4);
    avifRGBImage rgb;
    avifRGBImageSetDefaults(&rgb, image.get());
    rgb.depth = 8;
    rgb.pixels = out.rgba.data();
    rgb.rowBytes = out.width * 4;
    if (avifImageYUVToRGB(image.get(), &rgb) != AVIF_RESULT_OK) return {};
    return out;
}
#endif

Bitmap raster(const std::string& data) {
    const auto* bytes = reinterpret_cast<const stbi_uc*>(data.data());
    int w = 0, h = 0, channels = 0;
    if (!stbi_info_from_memory(bytes, data.size(), &w, &h, &channels) || too_big(w, h)) return {};
    const std::unique_ptr<stbi_uc, void (*)(void*)> pixels(
        stbi_load_from_memory(bytes, data.size(), &w, &h, &channels, 4), stbi_image_free);
    return pixels ? copy_of(pixels.get(), w, h, w * 4) : Bitmap{};
}

Bitmap decode(const std::string& path, const std::string& data) {
    const auto starts = [&](const char* magic, std::size_t n, std::size_t at = 0) {
        return data.size() >= at + n && data.compare(at, n, magic, n) == 0;
    };
    if (starts("RIFF", 4) && starts("WEBP", 4, 8)) return webp(data);
    if (starts("II*\0", 4) || starts("MM\0*", 4)) return tiff(path);
    if (starts("ftypavi", 7, 4)) {
#ifdef HAVE_AVIF
        return avif(data);
#else
        return {};
#endif
    }
    const auto first = data.find_first_not_of(" \t\r\n\xEF\xBB\xBF");
    if (first != std::string::npos && data[first] == '<' &&
        data.substr(0, 4096).find("<svg") != std::string::npos) {
        return svg(data);
    }
    return raster(data);
}

}  // namespace

Bitmap load_image(const std::string& path, std::string& error) {
    error.clear();
    std::error_code code;
    // regular files only: reading a device or a pipe could never end
    if (!std::filesystem::is_regular_file(path, code)) {
        error = "no such file";
        return {};
    }
    const std::uintmax_t size = std::filesystem::file_size(path, code);
    if (code || size > kMaxFile) {
        error = "file too large";
        return {};
    }
    std::string data(size, '\0');
    std::ifstream file(path, std::ios::binary);
    if (!file.read(data.data(), size)) {
        error = "cannot read file";
        return {};
    }
    Bitmap out;
    try {
        out = decode(path, data);
    } catch (const std::bad_alloc&) {
        out = {};
    }
    if (out.width == 0) error = "unsupported or damaged image";
    return out;
}

bool keep_within(Bitmap& bitmap, std::size_t& left) {
    if (bitmap.rgba.size() > left) {
        bitmap = {};
        left = 0;
        return false;
    }
    left -= bitmap.rgba.size();
    return true;
}
