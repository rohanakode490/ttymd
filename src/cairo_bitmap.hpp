// A finished Cairo picture as a Bitmap.
#pragma once
#include <cairo.h>

#include <algorithm>

#include "render.hpp"

// Cairo stores premultiplied ARGB words; terminals want straight RGBA bytes.
inline Bitmap bitmap_from(cairo_surface_t* surface) {
    cairo_surface_flush(surface);
    Bitmap out;
    const unsigned char* data = cairo_image_surface_get_data(surface);
    if (!data) return out;
    const int width = cairo_image_surface_get_width(surface);
    const int height = cairo_image_surface_get_height(surface);
    const int stride = cairo_image_surface_get_stride(surface);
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
    return out;
}
