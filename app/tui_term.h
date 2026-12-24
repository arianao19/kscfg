// SPDX-License-Identifier: GPL-3.0-or-later
// The terminal under the TUI: tui_term_posix.cpp (termios, ANSI) or tui_term_win.cpp (console API).
#ifndef KINESIS_TUI_TERM_H
#define KINESIS_TUI_TERM_H

#include <string>
#include <vector>

#include "tui_screen.h"

namespace kinesis {

bool tui_term_enter(); // false when this is not an interactive terminal
void tui_term_leave();
void tui_term_size(int *rows, int *cols);
void tui_term_draw(const std::vector<std::string> &lines, int rows, int cols);
bool tui_term_read_key(TuiKey *key); // false on Ctrl-C or a request to stop

} // namespace kinesis

#endif
