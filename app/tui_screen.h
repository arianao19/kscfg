// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_TUI_SCREEN_H
#define KINESIS_TUI_SCREEN_H

#include <string>
#include <vector>

#include "error.h"

namespace kinesis {

struct TuiKey {
    enum Kind {
        CHAR = 0,
        UP,
        DOWN,
        LEFT,
        RIGHT,
        ENTER,
        ESC,
        BACKSPACE,
        TAB
    };
    Kind kind;
    char ch;

    TuiKey() : kind(CHAR), ch(0) {}
    static TuiKey character(char c) {
        TuiKey k;
        k.kind = CHAR;
        k.ch = c;
        return k;
    }
    static TuiKey special(Kind kind) {
        TuiKey k;
        k.kind = kind;
        k.ch = 0;
        return k;
    }
};

// A headless-testable state machine: keys in, lines of text out. tui_term.h is the terminal.
class TuiScreen {
public:
    TuiScreen() : quit_(false) {}
    virtual ~TuiScreen() {}
    virtual void handle_key(const TuiKey &key, const std::string &timestamp) = 0;
    virtual std::vector<std::string> render_lines(int rows, int cols) const = 0;

    bool quit() const { return quit_; }
    const std::string &status() const { return status_; }
    const std::string &farewell() const { return farewell_; } // printed after the screen is gone

protected:
    bool quit_;
    std::string status_;
    std::string farewell_;

    void set_status(const std::string &s) { status_ = s; }
    void set_error(const Error &e);
};

// Printable text, cut to the width.
std::string tui_clip(const std::string &s, int cols);
bool tui_is_yes(const TuiKey &k);
bool tui_is_no(const TuiKey &k); // n or Esc
// Up/Down, and j/k when `letters`, inside a list of `count`. False for any other key.
bool tui_move(const TuiKey &k, bool letters, int count, int *selected);
// Typing and Backspace in one line of text. False for any other key.
bool tui_edit_text(const TuiKey &k, std::string *text);
// The rows of a list around `selected`, padded to `visible`; *scroll follows the selection.
void tui_list(const std::vector<std::string> &items, int selected, int visible, int cols, int *scroll,
              std::vector<std::string> *out);

} // namespace kinesis

#endif
