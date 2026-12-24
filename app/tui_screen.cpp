// SPDX-License-Identifier: GPL-3.0-or-later
#include "tui_screen.h"

#include "adv360_catalog.h"

namespace kinesis {

void TuiScreen::set_error(const Error &e) {
    status_ = "error: " + e.message;
    if (!e.detail.empty()) status_ += " (" + e.detail + ")";
}

std::string tui_clip(const std::string &s, int cols) {
    const std::string safe = printable(s);
    if (cols <= 0 || static_cast<int>(safe.size()) <= cols) return safe;
    return safe.substr(0, static_cast<size_t>(cols));
}

bool tui_is_yes(const TuiKey &k) { return k.kind == TuiKey::CHAR && (k.ch == 'y' || k.ch == 'Y'); }
bool tui_is_no(const TuiKey &k) {
    return k.kind == TuiKey::ESC || (k.kind == TuiKey::CHAR && (k.ch == 'n' || k.ch == 'N'));
}

bool tui_move(const TuiKey &k, bool letters, int count, int *selected) {
    const char ch = letters && k.kind == TuiKey::CHAR ? k.ch : '\0';
    if (k.kind == TuiKey::UP || ch == 'k') {
        if (*selected > 0) --*selected;
        return true;
    }
    if (k.kind == TuiKey::DOWN || ch == 'j') {
        if (*selected + 1 < count) ++*selected;
        return true;
    }
    return false;
}

bool tui_edit_text(const TuiKey &k, std::string *text) {
    if (k.kind == TuiKey::BACKSPACE) {
        if (!text->empty()) text->erase(text->size() - 1);
        return true;
    }
    if (k.kind != TuiKey::CHAR || k.ch < 32 || k.ch >= 127) return false;
    if (text->size() < 512) text->push_back(k.ch);
    return true;
}

void tui_list(const std::vector<std::string> &items, int selected, int visible, int cols, int *scroll,
              std::vector<std::string> *out) {
    if (selected < *scroll) *scroll = selected;
    if (selected >= *scroll + visible) *scroll = selected - visible + 1;
    if (*scroll < 0) *scroll = 0;
    for (int i = *scroll; i < *scroll + visible; ++i) {
        const bool present = i < static_cast<int>(items.size());
        out->push_back(present ? tui_clip((i == selected ? "> " : "  ") + items[static_cast<size_t>(i)], cols)
                               : std::string());
    }
}

} // namespace kinesis
