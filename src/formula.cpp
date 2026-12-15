#include "formula.hpp"

#include <cairo.h>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <csignal>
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

struct Header {
    int width, height, error_size;
};

void send(int fd, const void* data, std::size_t size) {
    const char* at = static_cast<const char*>(data);
    while (size > 0) {
        const ssize_t n = write(fd, at, size);
        if (n <= 0) _exit(1);
        at += n;
        size -= n;
    }
}

bool receive(int fd, void* data, std::size_t size) {
    char* at = static_cast<char*>(data);
    while (size > 0) {
        const ssize_t n = read(fd, at, size);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;  // the child died
        at += n;
        size -= n;
    }
    return true;
}

}  // namespace

// Typesets in a child process, so that a hang or crash costs one formula and not the program.
// shortcut: fork() is POSIX only; Windows needs a worker process of its own.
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
    int ends[2];
    if (pipe(ends) != 0) {
        error = "cannot start the typesetter";
        return {};
    }
    const pid_t child = fork();
    if (child == 0) {
        close(ends[0]);
        // the parent owns the screen
        const int null = open("/dev/null", O_WRONLY);
        dup2(null, STDOUT_FILENO);
        dup2(null, STDERR_FILENO);
        signal(SIGALRM, SIG_DFL);
        alarm(kSeconds);
        const rlimit memory{1ul << 31, 1ul << 31};
        setrlimit(RLIMIT_AS, &memory);
        std::string why;
        const Bitmap b = typeset(tex, text_px, rgb, why);
        const Header header{b.width, b.height, static_cast<int>(why.size())};
        send(ends[1], &header, sizeof header);
        send(ends[1], why.data(), why.size());
        send(ends[1], b.rgba.data(), b.rgba.size());
        _exit(0);
    }
    close(ends[1]);
    Bitmap out;
    Header header{};
    bool ok = child > 0 && receive(ends[0], &header, sizeof header) && header.width >= 0 &&
              header.width <= kMaxSide && header.height >= 0 && header.height <= kMaxSide &&
              header.error_size >= 0 && header.error_size <= 100000;
    if (ok) {
        error.resize(header.error_size);
        out.width = header.width;
        out.height = header.height;
        out.rgba.resize(static_cast<std::size_t>(out.width) * out.height * 4);
        ok = receive(ends[0], error.data(), error.size()) &&
             receive(ends[0], out.rgba.data(), out.rgba.size());
    }
    close(ends[0]);
    int status = 0;
    while (child > 0 && waitpid(child, &status, 0) < 0 && errno == EINTR) {
    }
    if (!ok) {
        out = {};
        error = WIFSIGNALED(status) && WTERMSIG(status) == SIGALRM ? "formula took too long"
                                                                   : "formula could not be typeset";
    }
    return out;
}
