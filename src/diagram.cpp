// Linux and macOS only for now.
#include "diagram.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cctype>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "images.hpp"

namespace fs = std::filesystem;

namespace {

constexpr unsigned kSeconds = 5;
constexpr int kNotFound = 127;

// mermaid-ascii needs about 1 GB for 300 arrows, so both are kept well below that.
constexpr std::size_t kTextSource = 4000, kArrows = 100, kTextOutput = 200'000;
constexpr unsigned kTextSeconds = 3;

// One statement of a flowchart, rewritten as it is read. Anything not listed here fails.
class Statement {
public:
    Statement(const std::string& line, std::size_t& at, std::size_t& arrows)
        : line_(line), at_(at), arrows_(arrows) {}

    bool read(std::string& out) {
        int from = group(out);
        if (!from) return false;
        while (true) {
            space();
            if (at_ == line_.size() || line_[at_] == ';') return true;
            std::string arrow;
            if (!link(arrow)) return false;
            out += ' ' + arrow + ' ';
            const int to = group(out);
            if (!to) return false;
            arrows_ += static_cast<std::size_t>(from) * to;
            if (arrows_ > kArrows) return false;
            from = to;
        }
    }

private:
    void space() {
        while (at_ < line_.size() && std::isspace(static_cast<unsigned char>(line_[at_]))) ++at_;
    }

    bool take(const std::string& what) {
        if (line_.compare(at_, what.size(), what) != 0) return false;
        at_ += what.size();
        return true;
    }

    // Text that cannot be mistaken for syntax, without the space around it.
    static bool label(std::string& text) {
        const auto first = text.find_first_not_of(" \t"), last = text.find_last_not_of(" \t");
        if (first == std::string::npos) return false;
        text = text.substr(first, last - first + 1);
        if (text.find_first_of("[]{}|\";&") != std::string::npos) return false;
        for (const char* syntax : {"--", "==", "-.", ".-", ":::"}) {
            if (text.find(syntax) != std::string::npos) return false;
        }
        return true;
    }

    bool word(std::string& out) {
        const std::size_t start = at_;
        while (at_ < line_.size()) {
            const unsigned char c = line_[at_];
            if (!std::isalnum(c) && c != '_' && c < 0x80) break;
            ++at_;
        }
        out.append(line_, start, at_ - start);
        return at_ > start;
    }

    // Nodes joined with &. Returns how many, or 0 on failure.
    int group(std::string& out) {
        for (int count = 1;; ++count) {
            space();
            if (!word(out) || !shape(out)) return 0;
            std::string style;
            if (take(":::") && !word(style)) return 0;
            space();
            if (!take("&")) return count;
            out += " & ";
        }
    }

    // Any shape is written back as a box.
    bool shape(std::string& out) {
        static constexpr const char* shapes[][2] = {
            {"(((", ")))"}, {"((", "))"}, {"([", "])"}, {"[(", ")]"}, {"[[", "]]"},
            {"{{", "}}"},   {"[", "]"},   {"(", ")"},   {"{", "}"},   {">", "]"}};
        for (const auto& [open, close] : shapes) {
            if (!take(open)) continue;
            const bool quoted = take("\"");
            const std::string end = quoted ? "\"" + std::string(close) : std::string(close);
            const std::size_t stop = line_.find(end, at_);
            if (stop == std::string::npos) return false;
            std::string text = line_.substr(at_, stop - at_);
            at_ = stop + end.size();
            if (!label(text)) return false;
            out += '[' + text + ']';
            return true;
        }
        return true;
    }

    // An arrow, with its label if it has one, in the one form that draws right.
    bool link(std::string& out) {
        std::string text;
        static constexpr const char* inline_forms[][3] = {
            {"-- ", "-->", "-->"}, {"-. ", ".->", "-.->"}, {"== ", "==>", "==>"}};
        for (const auto& [open, close, arrow] : inline_forms) {
            if (!take(open)) continue;
            const std::size_t stop = line_.find(close, at_);
            if (stop == std::string::npos) return false;
            text = line_.substr(at_, stop - at_);
            at_ = stop + std::string(close).size();
            if (!label(text)) return false;
            out = std::string(arrow) + '|' + text + '|';
            return true;
        }
        for (const char* arrow : {"<-->", "-.->", "==>", "-->", "---"}) {
            if (!take(arrow)) continue;
            out = arrow;
            if (at_ < line_.size() && (line_[at_] == '-' || line_[at_] == '>')) return false;
            space();
            if (!take("|")) return true;
            const std::size_t stop = line_.find('|', at_);
            if (stop == std::string::npos) return false;
            text = line_.substr(at_, stop - at_);
            at_ = stop + 1;
            if (!label(text)) return false;
            out += '|' + text + '|';
            return true;
        }
        return false;
    }

    const std::string& line_;
    std::size_t &at_, &arrows_;
};

// Runs mermaid-ascii without a shell, within a time, memory and output limit.
bool run_ascii(const std::string& source, int max_cols, std::string& output) {
    int in[2], out[2];
    if (pipe(in) != 0) return false;
    if (pipe(out) != 0) {
        close(in[0]), close(in[1]);
        return false;
    }
    // the source is far smaller than a pipe holds, so this cannot block
    const bool wrote = write(in[1], source.data(), source.size()) ==
                       static_cast<ssize_t>(source.size());
    close(in[1]);
    const std::string width = std::to_string(max_cols);
    const pid_t child = wrote ? fork() : -1;
    if (child == 0) {
        const int null = open("/dev/null", O_WRONLY);
        dup2(in[0], STDIN_FILENO);
        dup2(out[1], STDOUT_FILENO);
        dup2(null, STDERR_FILENO);
        close(in[0]), close(out[0]), close(out[1]);
        signal(SIGALRM, SIG_DFL);
        signal(SIGPIPE, SIG_DFL);
        alarm(kTextSeconds);
#ifdef __linux__
        const rlimit data{512 << 20, 512 << 20};  // Go crashes under an address space limit
        setrlimit(RLIMIT_DATA, &data);
#endif
        execlp("mermaid-ascii", "mermaid-ascii", "-f", "-", "-p", "0", "-x", "4", "-y", "2",
               "--max-width", width.c_str(), static_cast<char*>(nullptr));
        _exit(kNotFound);
    }
    close(in[0]), close(out[1]);
    char buffer[4096];
    while (child > 0 && output.size() <= kTextOutput) {
        const ssize_t n = read(out[0], buffer, sizeof buffer);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        output.append(buffer, n);
    }
    close(out[0]);  // ends a program that is still writing
    if (child < 0) return false;
    int status = 0;
    while (waitpid(child, &status, 0) < 0) {
        if (errno != EINTR) return false;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 && output.size() <= kTextOutput;
}

// Cells a row takes. The program draws with characters of one cell; labels may hold wider ones.
int cells(const std::string& row) {
    int n = 0;
    for (std::size_t i = 0; i < row.size(); ++i) {
        const unsigned char c = row[i];
        if ((c & 0xC0) != 0x80) n += c >= 0xF0 ? 2 : 1;
    }
    return n;
}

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

std::string simple_flowchart(const std::string& mermaid) {
    if (mermaid.size() > kTextSource) return "";
    std::istringstream lines(mermaid);
    std::string line, out;
    std::size_t arrows = 0;
    bool header = false, any = false;
    while (std::getline(lines, line)) {
        std::size_t at = 0;
        const auto skip = [&] {
            while (at < line.size() && (std::isspace(static_cast<unsigned char>(line[at])) ||
                                        line[at] == ';')) {
                ++at;
            }
        };
        const auto next_word = [&] {
            while (at < line.size() && std::isspace(static_cast<unsigned char>(line[at]))) ++at;
            const std::size_t start = at;
            while (at < line.size() && std::isalpha(static_cast<unsigned char>(line[at]))) ++at;
            return line.substr(start, at - start);
        };
        for (skip(); at < line.size() && line.compare(at, 2, "%%") != 0; skip()) {
            const std::size_t start = at;
            const std::string first = next_word();
            if (!header) {
                if (first != "graph" && first != "flowchart") return "";
                const std::string way = next_word();
                if (!way.empty() && way != "TD" && way != "TB" && way != "BT" && way != "LR" &&
                    way != "RL") {
                    return "";
                }
                while (at < line.size() && std::isspace(static_cast<unsigned char>(line[at]))) ++at;
                if (at < line.size() && line[at] != ';') return "";
                out += first + (way.empty() ? "" : " " + way) + '\n';
                header = true;
                continue;
            }
            const bool alone = at == line.size() ||
                               std::isspace(static_cast<unsigned char>(line[at])) || line[at] == ';';
            if (alone && (first == "style" || first == "class" || first == "classDef" ||
                          first == "linkStyle" || first == "click" || first == "direction")) {
                break;  // the rest of the line only styles the picture
            }
            if (alone && first == "end") {
                out += "end\n";
                continue;
            }
            if (alone && first == "subgraph") {
                const std::string title = line.substr(start);
                for (const unsigned char c : title) {
                    if (!std::isalnum(c) && c < 0x80 && std::string(" _-[]\"\r\t").find(c) ==
                                                           std::string::npos) {
                        return "";
                    }
                }
                out += title + '\n';
                break;
            }
            at = start;
            std::string statement;
            if (!Statement(line, at, arrows).read(statement)) return "";
            out += statement + '\n';
            any = true;
        }
    }
    return any ? out : "";
}

std::vector<std::string> draw_diagram_text(const std::string& mermaid, int max_cols) {
    const std::string source = simple_flowchart(mermaid);
    std::string output;
    if (source.empty() || max_cols <= 0 || !run_ascii(source, max_cols, output)) return {};
    std::vector<std::string> rows;
    std::istringstream lines(output);
    for (std::string row; std::getline(lines, row);) {
        row.erase(row.find_last_not_of(' ') + 1);
        if (cells(row) > max_cols) return {};
        rows.push_back(std::move(row));
    }
    while (!rows.empty() && rows.back().empty()) rows.pop_back();
    return rows;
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
