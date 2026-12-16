// Linux and macOS only for now.
#include "child.hpp"

#include <fcntl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstdio>

namespace {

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

// Allows the child `headroom` bytes of address space beyond what it inherited.
void limit_memory(rlim_t headroom) {
#ifndef __SANITIZE_ADDRESS__  // AddressSanitizer reserves terabytes of address space
    unsigned long pages = 0;
    if (std::FILE* statm = std::fopen("/proc/self/statm", "r")) {  // Linux only
        if (std::fscanf(statm, "%lu", &pages) != 1) pages = 0;
        std::fclose(statm);
    }
    if (!pages) return;
    const rlim_t limit = static_cast<rlim_t>(pages) * sysconf(_SC_PAGESIZE) + headroom;
    const rlimit memory{limit, limit};
    setrlimit(RLIMIT_AS, &memory);
#endif
}

}  // namespace

ChildResult draw_in_child(const std::function<Bitmap(std::string& error)>& draw, unsigned seconds,
                          Bitmap& out, std::string& error) {
    out = {};
    error.clear();
    int ends[2];
    if (pipe(ends) != 0) return ChildResult::crashed;
    const pid_t child = fork();
    if (child == 0) {
        close(ends[0]);
        // the parent owns the screen
        const int null = open("/dev/null", O_WRONLY);
        dup2(null, STDOUT_FILENO);
        dup2(null, STDERR_FILENO);
        // not the viewer's handlers: FTXUI's puts the real terminal back into line mode
        for (const int s : {SIGALRM, SIGSEGV, SIGABRT, SIGFPE, SIGILL, SIGBUS, SIGINT, SIGTERM}) {
            signal(s, SIG_DFL);
        }
        alarm(seconds);
        limit_memory(rlim_t{1} << 30);
        try {
            std::string why;
            const Bitmap b = draw(why);
            const Header header{b.width, b.height, static_cast<int>(why.size())};
            send(ends[1], &header, sizeof header);
            send(ends[1], why.data(), why.size());
            send(ends[1], b.rgba.data(), b.rgba.size());
            _exit(0);
        } catch (...) {
            _exit(1);
        }
    }
    close(ends[1]);
    Header header{};
    // the child has been reading a hostile document: believe nothing it sends without bounds
    bool ok = child > 0 && receive(ends[0], &header, sizeof header) && header.width >= 0 &&
              header.width <= 10000 && header.height >= 0 && header.height <= 10000 &&
              static_cast<long long>(header.width) * header.height <= 40'000'000 &&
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
    if (ok) return ChildResult::ok;
    out = {};
    error.clear();
    return WIFSIGNALED(status) && WTERMSIG(status) == SIGALRM ? ChildResult::timed_out
                                                               : ChildResult::crashed;
}
