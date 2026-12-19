// Linux and macOS only for now.
#include "diagram.hpp"

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "flowchart.hpp"
#include "images.hpp"

namespace fs = std::filesystem;

namespace {

constexpr unsigned kSeconds = 5;
constexpr int kNotFound = 127;

// Runs mmdr without a shell, silently and with a time limit. Returns its exit status.
int run_mmdr(const std::string& input, const std::string& output, bool dark) {
    const pid_t child = fork();
    if (child < 0) return 1;
    if (child == 0) {
        const int null = open("/dev/null", O_RDWR);  // the parent owns the screen
        for (const int fd : {STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO}) dup2(null, fd);
        signal(SIGALRM, SIG_DFL);
        alarm(kSeconds);  // still counts after exec
        execlp("mmdr", "mmdr", "-i", input.c_str(), "-o", output.c_str(), "-e", "png", "-t",
               dark ? "dark" : "default", static_cast<char*>(nullptr));
        _exit(kNotFound);
    }
    int status = 0;
    while (waitpid(child, &status, 0) < 0) {
        if (errno != EINTR) return 1;
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

}  // namespace

std::vector<std::string> draw_diagram_text(const std::string& mermaid, int max_cols) {
    return draw_flowchart(mermaid, max_cols);
}

Bitmap render_diagram(const std::string& mermaid, bool dark, std::string& error) {
    error.clear();
    if (mermaid.size() > 100'000) {
        error = "diagram too long";
        return {};
    }
    // a private folder of our own: nobody else can plant or swap the files
    std::string folder = (fs::temp_directory_path() / "ttymd-XXXXXX").string();
    if (!mkdtemp(folder.data())) {
        error = "cannot create a temporary folder";
        return {};
    }
    const std::string input = folder + "/diagram.mmd", output = folder + "/diagram.png";
    Bitmap out;
    if (!(std::ofstream(input, std::ios::binary) << mermaid)) {
        error = "cannot write the diagram";
    } else if (const int status = run_mmdr(input, output, dark); status != 0) {
        error = status == kNotFound ? "mmdr is not installed" : "mmdr could not draw the diagram";
    } else {
        out = load_image(output, error);
    }
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    return out;
}
