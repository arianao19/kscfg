// SPDX-License-Identifier: GPL-3.0-or-later
// POSIX terminal front-end for TuiModel. No curses dependency; raw termios + ANSI sequences.
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <string>
#include <vector>

#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

#include "adv360_catalog.h"
#include "descriptor.h"
#include "device_registry.h"
#include "platform/posix/posix_env.h"
#include "platform/posix/posix_fs.h"
#include "tui_model.h"
#include "workspace.h"

using namespace kinesis;

namespace {

volatile sig_atomic_t g_stop = 0;

void on_signal(int) { g_stop = 1; }

class TerminalGuard {
public:
    TerminalGuard() : active_(false) {}
    ~TerminalGuard() { restore(); }

    bool enter() {
        if (tcgetattr(STDIN_FILENO, &saved_) != 0) return false;
        struct termios raw = saved_;
        raw.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));
        raw.c_iflag &= static_cast<tcflag_t>(~(IXON | ICRNL));
        raw.c_cc[VMIN] = 0;
        raw.c_cc[VTIME] = 0;
        if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0) return false;
        active_ = true;
        const char *enter_seq = "\x1b[?1049h\x1b[?25l";
        ssize_t ignored = ::write(STDOUT_FILENO, enter_seq, std::strlen(enter_seq));
        (void)ignored;
        return true;
    }

    void restore() {
        if (!active_) return;
        const char *leave_seq = "\x1b[?25h\x1b[?1049l";
        ssize_t ignored = ::write(STDOUT_FILENO, leave_seq, std::strlen(leave_seq));
        (void)ignored;
        tcsetattr(STDIN_FILENO, TCSANOW, &saved_);
        active_ = false;
    }

private:
    struct termios saved_;
    bool active_;
};

bool wait_input(int timeout_ms) {
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(STDIN_FILENO, &fds);
    struct timeval tv;
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    int rc = ::select(STDIN_FILENO + 1, &fds, 0, 0, &tv);
    return rc > 0;
}

bool read_byte(unsigned char *c) {
    if (!wait_input(100)) return false;
    ssize_t n = 0;
    do {
        n = ::read(STDIN_FILENO, c, 1);
    } while (n < 0 && errno == EINTR);
    return n == 1;
}

// Returns false on Ctrl-C / stop request; otherwise fills key.
bool read_key(TuiKey *out, bool *ctrl_c) {
    *ctrl_c = false;
    unsigned char c = 0;
    for (;;) {
        if (g_stop) {
            *ctrl_c = true;
            return false;
        }
        if (read_byte(&c)) break;
        if (g_stop) {
            *ctrl_c = true;
            return false;
        }
    }
    if (c == 3) { // Ctrl-C
        *ctrl_c = true;
        return false;
    }
    if (c == 0x1b) {
        if (!wait_input(40)) {
            *out = TuiKey::special(TuiKey::ESC);
            return true;
        }
        unsigned char next = 0;
        if (!read_byte(&next)) {
            *out = TuiKey::special(TuiKey::ESC);
            return true;
        }
        if (next == '[' || next == 'O') {
            unsigned char code = 0;
            if (!wait_input(40) || !read_byte(&code)) {
                *out = TuiKey::special(TuiKey::ESC);
                return true;
            }
            if (code == 'A') *out = TuiKey::special(TuiKey::UP);
            else if (code == 'B') *out = TuiKey::special(TuiKey::DOWN);
            else if (code == 'C') *out = TuiKey::special(TuiKey::RIGHT);
            else if (code == 'D') *out = TuiKey::special(TuiKey::LEFT);
            else *out = TuiKey::special(TuiKey::ESC);
            return true;
        }
        *out = TuiKey::special(TuiKey::ESC);
        return true;
    }
    if (c == '\r' || c == '\n') {
        *out = TuiKey::special(TuiKey::ENTER);
        return true;
    }
    if (c == 0x7f || c == 0x08) {
        *out = TuiKey::special(TuiKey::BACKSPACE);
        return true;
    }
    if (c == '\t') {
        *out = TuiKey::special(TuiKey::TAB);
        return true;
    }
    if (c >= 32 && c < 127) {
        *out = TuiKey::character(static_cast<char>(c));
        return true;
    }
    *out = TuiKey::special(TuiKey::ESC);
    return true;
}

// Official app finds the v-Drive by its ADV360 label; prefer those, keep the folder fallback.
static bool volume_labelled_adv360(const VolumeInfo &v) {
    const DeviceDescriptor *d = find_descriptor_by_label(v.label);
    return d != 0 && d->id == "adv360-smartset";
}

bool find_default_source(std::string *source) {
    PosixFileSystem fs;
    std::vector<VolumeInfo> volumes;
    Error e = posix_list_volumes(&volumes);
    if (!e.ok()) return false;
    std::stable_partition(volumes.begin(), volumes.end(), volume_labelled_adv360);
    for (size_t i = 0; i < volumes.size(); ++i) {
        bool settings_exists = false;
        bool is_dir = false;
        if (!fs.stat(volumes[i].path + "/settings/settings.txt", &settings_exists, &is_dir).ok())
            continue;
        if (!settings_exists) continue;
        bool layouts_exists = false;
        if (!fs.stat(volumes[i].path + "/layouts", &layouts_exists, &is_dir).ok()) continue;
        if (!layouts_exists) continue;
        *source = volumes[i].path;
        return true;
    }
    return false;
}

void draw(const std::vector<std::string> &lines, int rows) {
    std::string buf;
    buf += "\x1b[H";
    for (size_t i = 0; i < lines.size(); ++i) {
        buf += lines[i];
        buf += "\x1b[K";
        if (static_cast<int>(i) + 1 < rows) buf += "\r\n";
    }
    buf += "\x1b[J";
    ssize_t ignored = ::write(STDOUT_FILENO, buf.data(), buf.size());
    (void)ignored;
}

void print_usage() {
    std::printf("kscfg TUI\n"
                "Usage: kscfg-tui [--source DIR] [--profile 1..9] [--app-data DIR]\n"
                "Without --source, scans mounted volumes for an ADV360 v-Drive.\n");
}

void print_error(const Error &e) {
    std::fprintf(stderr, "error: %s", e.message.c_str());
    if (!e.detail.empty()) std::fprintf(stderr, " (%s)", e.detail.c_str());
    std::fprintf(stderr, "\n");
}

} // namespace

int main(int argc, char **argv) {
    std::string source;
    std::string app_data;
    int profile = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string a(argv[i]);
        if (a == "--help" || a == "-h") {
            print_usage();
            return 0;
        } else if (a == "--source" && i + 1 < argc) {
            source = argv[++i];
        } else if (a == "--app-data" && i + 1 < argc) {
            app_data = argv[++i];
        } else if (a == "--profile" && i + 1 < argc) {
            const std::string v(argv[++i]);
            if (v.size() == 1 && v[0] >= '1' && v[0] <= '9') profile = v[0] - '0';
            else {
                std::fprintf(stderr, "error: --profile must be 1..9\n");
                return 2;
            }
        } else {
            std::fprintf(stderr, "error: unknown argument %s\n", a.c_str());
            return 2;
        }
    }
    if (!::isatty(STDIN_FILENO) || !::isatty(STDOUT_FILENO)) {
        std::fprintf(stderr, "error: TUI requires an interactive terminal (use kscfg-cli for scripts)\n");
        return 2;
    }
    if (app_data.empty()) app_data = posix_app_data_dir("kscfg");
    if (source.empty()) {
        if (!find_default_source(&source)) {
            std::fprintf(stderr, "error: no Advantage 360 SmartSet v-Drive detected\n%s\n",
                         adv360_smartset_descriptor().open_vdrive_instruction.c_str());
            return 1;
        }
    }

    PosixFileSystem fs;
    Adv360Workspace ws;
    Error e = Adv360Workspace::open(&fs, source, app_data, &ws);
    if (!e.ok()) {
        print_error(e);
        return 1;
    }
    TuiModel model(&ws, profile);
    e = model.init();
    if (!e.ok()) {
        print_error(e);
        return 1;
    }

    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);

    TerminalGuard term;
    if (!term.enter()) {
        std::fprintf(stderr, "error: cannot configure terminal\n");
        return 1;
    }

    for (;;) {
        struct winsize wsz;
        int rows = 24;
        int cols = 80;
        if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &wsz) == 0 && wsz.ws_row > 0 && wsz.ws_col > 0) {
            rows = static_cast<int>(wsz.ws_row);
            cols = static_cast<int>(wsz.ws_col);
        }
        draw(model.render_lines(rows, cols), rows);
        if (model.quit() || g_stop) break;
        TuiKey key;
        bool ctrl_c = false;
        if (!read_key(&key, &ctrl_c) || ctrl_c) break;
        model.handle_key(key, posix_timestamp_now());
        if (model.quit()) break;
    }
    term.restore();
    return 0;
}
