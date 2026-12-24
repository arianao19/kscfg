// SPDX-License-Identifier: GPL-3.0-or-later
// No curses dependency; raw termios and ANSI sequences.
#include "tui_term.h"

#include <cerrno>
#include <csignal>
#include <cstring>

#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

namespace kinesis {

namespace {

volatile sig_atomic_t g_stop = 0;
struct termios g_saved;

void on_signal(int) { g_stop = 1; }

void put(const std::string &s) {
    const ssize_t ignored = ::write(STDOUT_FILENO, s.data(), s.size());
    (void)ignored;
}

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

} // namespace

bool tui_term_enter() {
    if (!::isatty(STDOUT_FILENO) || tcgetattr(STDIN_FILENO, &g_saved) != 0) return false;
    struct termios raw = g_saved;
    raw.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));
    raw.c_iflag &= static_cast<tcflag_t>(~(IXON | ICRNL));
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    raw.c_cc[VSUSP] = _POSIX_VDISABLE; // Ctrl-Z would leave the shell in raw mode
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);
    std::signal(SIGHUP, on_signal);
    std::signal(SIGQUIT, on_signal);
    if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0) return false;
    put("\x1b[?1049h\x1b[?25l");
    return true;
}

void tui_term_leave() {
    put("\x1b[?25h\x1b[?1049l");
    tcsetattr(STDIN_FILENO, TCSANOW, &g_saved);
}

void tui_term_size(int *rows, int *cols) {
    struct winsize wsz;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &wsz) == 0 && wsz.ws_row > 0 && wsz.ws_col > 0) {
        *rows = static_cast<int>(wsz.ws_row);
        *cols = static_cast<int>(wsz.ws_col);
    }
}

void tui_term_draw(const std::vector<std::string> &lines, int rows, int) {
    std::string buf = "\x1b[H";
    for (size_t i = 0; i < lines.size(); ++i) {
        buf += lines[i];
        buf += "\x1b[K";
        if (static_cast<int>(i) + 1 < rows) buf += "\r\n";
    }
    put(buf + "\x1b[J");
}

bool tui_term_read_key(TuiKey *out) {
    unsigned char c = 0;
    do {
        if (g_stop) return false;
    } while (!read_byte(&c));
    if (c == 3) return false; // Ctrl-C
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
            else {
                // Swallow the rest (F5 is ESC [ 1 5 ~), or its digits would act as commands.
                while (next == '[' && (code < 0x40 || code > 0x7e) && wait_input(40) &&
                       read_byte(&code)) {
                }
                *out = TuiKey::special(TuiKey::ESC);
            }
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

} // namespace kinesis
