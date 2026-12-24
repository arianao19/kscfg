// SPDX-License-Identifier: GPL-3.0-or-later
// Windows XP and later. Uses the console API, not ANSI/VT, so it works on legacy consoles.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "tui_term.h"

namespace kinesis {

namespace {

DWORD g_saved_in = 0;
CONSOLE_CURSOR_INFO g_saved_cursor;
bool g_has_cursor = false;

} // namespace

bool tui_term_enter() {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD out_mode = 0;
    if (!GetConsoleMode(in, &g_saved_in) || !GetConsoleMode(out, &out_mode)) return false;
    const DWORD cooked = ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT | ENABLE_MOUSE_INPUT;
    if (!SetConsoleMode(in, g_saved_in & ~cooked)) return false;
    g_has_cursor = GetConsoleCursorInfo(out, &g_saved_cursor) != 0;
    if (g_has_cursor) {
        CONSOLE_CURSOR_INFO hidden = g_saved_cursor;
        hidden.bVisible = FALSE;
        SetConsoleCursorInfo(out, &hidden);
    }
    return true;
}

void tui_term_leave() {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    SetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), g_saved_in);
    if (g_has_cursor) SetConsoleCursorInfo(out, &g_saved_cursor);
    DWORD written = 0;
    WriteConsoleA(out, "\r\n", 2, &written, 0); // the screen stays, so go on below it
}

void tui_term_size(int *rows, int *cols) {
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info)) {
        *cols = static_cast<int>(info.srWindow.Right - info.srWindow.Left + 1);
        *rows = static_cast<int>(info.srWindow.Bottom - info.srWindow.Top + 1);
    }
}

void tui_term_draw(const std::vector<std::string> &lines, int rows, int cols) {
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

bool tui_term_read_key(TuiKey *key) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    for (;;) {
        INPUT_RECORD rec;
        DWORD count = 0;
        if (!ReadConsoleInputW(in, &rec, 1, &count)) return false;
        if (count == 0 || rec.EventType != KEY_EVENT || !rec.Event.KeyEvent.bKeyDown) continue;
        const KEY_EVENT_RECORD &k = rec.Event.KeyEvent;
        const int vk = k.wVirtualKeyCode;
        if (vk == VK_UP) { *key = TuiKey::special(TuiKey::UP); return true; }
        if (vk == VK_DOWN) { *key = TuiKey::special(TuiKey::DOWN); return true; }
        if (vk == VK_LEFT) { *key = TuiKey::special(TuiKey::LEFT); return true; }
        if (vk == VK_RIGHT) { *key = TuiKey::special(TuiKey::RIGHT); return true; }
        if (vk == VK_RETURN) { *key = TuiKey::special(TuiKey::ENTER); return true; }
        if (vk == VK_ESCAPE) { *key = TuiKey::special(TuiKey::ESC); return true; }
        if (vk == VK_BACK) { *key = TuiKey::special(TuiKey::BACKSPACE); return true; }
        if (vk == VK_TAB) { *key = TuiKey::special(TuiKey::TAB); return true; }
        // Not AsciiChar: its low byte would turn other scripts' letters into commands.
        const wchar_t ch = k.uChar.UnicodeChar;
        if (ch == 3) return false; // Ctrl-C
        if (ch >= 32 && ch < 127) { *key = TuiKey::character(static_cast<char>(ch)); return true; }
    }
}

} // namespace kinesis
