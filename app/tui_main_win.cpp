// SPDX-License-Identifier: GPL-3.0-or-later
// Win32 console front-end for TuiModel (Windows XP+). Uses console API, not ANSI/VT, so it
// works on legacy Windows consoles. No curses dependency.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdio>
#include <algorithm>
#include <string>
#include <vector>

#include "adv360_catalog.h"
#include "descriptor.h"
#include "device_registry.h"
#include "platform/platform.h"
#include "tui_model.h"
#include "workspace.h"

using namespace kinesis;

namespace {

class ConsoleGuard {
public:
    ConsoleGuard() : active_(false), has_cursor_(false), in_(0), out_(0), saved_in_(0), saved_out_(0) {}
    ~ConsoleGuard() { restore(); }

    bool enter() {
        in_ = GetStdHandle(STD_INPUT_HANDLE);
        out_ = GetStdHandle(STD_OUTPUT_HANDLE);
        if (in_ == INVALID_HANDLE_VALUE || out_ == INVALID_HANDLE_VALUE) return false;
        if (!GetConsoleMode(in_, &saved_in_) || !GetConsoleMode(out_, &saved_out_)) return false;
        DWORD new_in = saved_in_ & ~static_cast<DWORD>(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT |
                                                       ENABLE_PROCESSED_INPUT | ENABLE_MOUSE_INPUT);
        if (!SetConsoleMode(in_, new_in)) return false;
        DWORD new_out = saved_out_;
        if (!SetConsoleMode(out_, new_out)) return false;
        if (GetConsoleCursorInfo(out_, &cin_)) {
            cout_ = cin_;
            has_cursor_ = true;
            cin_.bVisible = FALSE;
            SetConsoleCursorInfo(out_, &cin_);
        }
        active_ = true;
        return true;
    }

    void restore() {
        if (!active_) return;
        SetConsoleMode(in_, saved_in_);
        SetConsoleMode(out_, saved_out_);
        if (has_cursor_) SetConsoleCursorInfo(out_, &cout_);
        active_ = false;
    }

private:
    bool active_;
    bool has_cursor_;
    HANDLE in_, out_;
    CONSOLE_CURSOR_INFO cin_, cout_;
    DWORD saved_in_, saved_out_;
};

void console_size(int *rows, int *cols) {
    *rows = 25;
    *cols = 80;
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleScreenBufferInfo(out, &info)) {
        *cols = static_cast<int>(info.srWindow.Right - info.srWindow.Left + 1);
        *rows = static_cast<int>(info.srWindow.Bottom - info.srWindow.Top + 1);
    }
}

void draw(const std::vector<std::string> &lines, int rows, int cols) {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (cols < 2) cols = 2;
    const int width = cols - 1; // avoid wrap at last column on legacy consoles
    CONSOLE_SCREEN_BUFFER_INFO info;
    int top = 0;
    if (GetConsoleScreenBufferInfo(out, &info)) top = info.srWindow.Top;
    for (int r = 0; r < rows; ++r) {
        std::string line = (r < static_cast<int>(lines.size())) ? lines[static_cast<size_t>(r)]
                                                                : std::string();
        if (static_cast<int>(line.size()) > width) line.resize(static_cast<size_t>(width));
        while (static_cast<int>(line.size()) < width) line.push_back(' ');
        COORD pos;
        pos.X = 0;
        pos.Y = static_cast<SHORT>(top + r);
        SetConsoleCursorPosition(out, pos);
        DWORD written = 0;
        WriteConsoleA(out, line.data(), static_cast<DWORD>(line.size()), &written, 0);
    }
}

bool next_key(TuiKey *key, bool *ctrl_c) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    *ctrl_c = false;
    for (;;) {
        INPUT_RECORD rec;
        DWORD count = 0;
        if (!ReadConsoleInputW(in, &rec, 1, &count)) {
            *ctrl_c = true;
            return false;
        }
        if (count == 0 || rec.EventType != KEY_EVENT || !rec.Event.KeyEvent.bKeyDown) continue;
        const KEY_EVENT_RECORD &k = rec.Event.KeyEvent;
        const int vk = k.wVirtualKeyCode;
        if ((k.dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) && k.uChar.AsciiChar == 3) {
            *ctrl_c = true;
            return false;
        }
        if (vk == VK_UP) { *key = TuiKey::special(TuiKey::UP); return true; }
        if (vk == VK_DOWN) { *key = TuiKey::special(TuiKey::DOWN); return true; }
        if (vk == VK_LEFT) { *key = TuiKey::special(TuiKey::LEFT); return true; }
        if (vk == VK_RIGHT) { *key = TuiKey::special(TuiKey::RIGHT); return true; }
        if (vk == VK_RETURN) { *key = TuiKey::special(TuiKey::ENTER); return true; }
        if (vk == VK_ESCAPE) { *key = TuiKey::special(TuiKey::ESC); return true; }
        if (vk == VK_BACK) { *key = TuiKey::special(TuiKey::BACKSPACE); return true; }
        if (vk == VK_TAB) { *key = TuiKey::special(TuiKey::TAB); return true; }
        const char ch = k.uChar.AsciiChar;
        if (ch == 3) { *ctrl_c = true; return false; }
        if (ch >= 32 && ch < 127) { *key = TuiKey::character(ch); return true; }
    }
}

// Official app finds the v-Drive by its ADV360 label; prefer those, keep the folder fallback.
static bool volume_labelled_adv360(const VolumeInfo &v) {
    const DeviceDescriptor *d = find_descriptor_by_label(v.label);
    return d != 0 && d->id == "adv360-smartset";
}

bool find_default_source(std::string *source) {
    PlatformFileSystem fs;
    std::vector<VolumeInfo> volumes;
    Error e = platform_list_volumes(&volumes);
    if (!e.ok()) return false;
    std::stable_partition(volumes.begin(), volumes.end(), volume_labelled_adv360);
    for (size_t i = 0; i < volumes.size(); ++i) {
        bool settings_exists = false;
        bool is_dir = false;
        std::string base = volumes[i].path;
        if (!base.empty() && base[base.size() - 1] != '\\' && base[base.size() - 1] != '/') {
            base += "/";
        }
        if (!fs.stat(base + "settings/settings.txt", &settings_exists, &is_dir).ok()) continue;
        if (!settings_exists) continue;
        bool layouts_exists = false;
        if (!fs.stat(base + "layouts", &layouts_exists, &is_dir).ok()) continue;
        if (!layouts_exists) continue;
        *source = base;
        return true;
    }
    return false;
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
        if (a == "--help" || a == "-h") { print_usage(); return 0; }
        else if (a == "--source" && i + 1 < argc) source = argv[++i];
        else if (a == "--app-data" && i + 1 < argc) app_data = argv[++i];
        else if (a == "--profile" && i + 1 < argc) {
            const std::string v(argv[++i]);
            if (v.size() == 1 && v[0] >= '1' && v[0] <= '9') profile = v[0] - '0';
            else { std::fprintf(stderr, "error: --profile must be 1..9\n"); return 2; }
        } else { std::fprintf(stderr, "error: unknown argument %s\n", a.c_str()); return 2; }
    }
    if (app_data.empty()) app_data = platform_app_data_dir("kscfg");
    if (source.empty()) {
        if (!find_default_source(&source)) {
            std::fprintf(stderr, "error: no Advantage 360 SmartSet v-Drive detected\n%s\n",
                         adv360_smartset_descriptor().open_vdrive_instruction.c_str());
            return 1;
        }
    }
    PlatformFileSystem fs;
    Adv360Workspace ws;
    Error e = Adv360Workspace::open(&fs, source, app_data, &ws);
    if (!e.ok()) { print_error(e); return 1; }
    TuiModel model(&ws, profile);
    e = model.init();
    if (!e.ok()) { print_error(e); return 1; }
    ConsoleGuard guard;
    if (!guard.enter()) {
        std::fprintf(stderr, "error: TUI requires an interactive Windows console\n");
        return 2;
    }
    for (;;) {
        int rows = 25, cols = 80;
        console_size(&rows, &cols);
        draw(model.render_lines(rows, cols), rows, cols);
        if (model.quit()) break;
        TuiKey key;
        bool ctrl_c = false;
        if (!next_key(&key, &ctrl_c) || ctrl_c) break;
        model.handle_key(key, platform_timestamp_now());
        if (model.quit()) break;
    }
    guard.restore();
    return 0;
}
