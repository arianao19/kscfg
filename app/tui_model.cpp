// SPDX-License-Identifier: GPL-3.0-or-later
#include "tui_model.h"

#include <algorithm>
#include <cstdio>

#include "descriptor.h"
#include "device_registry.h"
#include "presets.h"

namespace kinesis {

namespace {

std::string clip_line(const std::string &s, int cols) {
    const std::string safe = printable(s);
    if (cols <= 0 || static_cast<int>(safe.size()) <= cols) return safe;
    return safe.substr(0, static_cast<size_t>(cols));
}

// Moves *scroll so that `selected` is inside a window of `visible` rows.
void scroll_to(int selected, int visible, int *scroll) {
    if (selected < *scroll) *scroll = selected;
    if (selected >= *scroll + visible) *scroll = selected - visible + 1;
    if (*scroll < 0) *scroll = 0;
}

bool is_yes(const TuiKey &k) { return k.kind == TuiKey::CHAR && (k.ch == 'y' || k.ch == 'Y'); }
bool is_no(const TuiKey &k) {
    return k.kind == TuiKey::ESC || (k.kind == TuiKey::CHAR && (k.ch == 'n' || k.ch == 'N'));
}

std::string to_decimal(int v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d", v);
    return std::string(buf);
}

bool contains_ci(const std::string &haystack, const std::string &needle) {
    if (needle.empty()) return true;
    return ascii_lower(haystack).find(ascii_lower(needle)) != std::string::npos;
}

void split_words(const std::string &s, std::vector<std::string> *out) {
    out->clear();
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
        size_t start = i;
        while (i < s.size() && s[i] != ' ' && s[i] != '\t') ++i;
        if (i > start) out->push_back(s.substr(start, i - start));
    }
}

std::string layer_name(int layer) { return ascii_trim(adv360_layer_token(layer)); }

std::string format_entry(const Adv360Entry &e) {
    if (e.kind == ADV360_ENTRY_REMAP) {
        return "[" + e.position + "]>[" + e.action + "]";
    }
    if (e.kind == ADV360_ENTRY_TAPHOLD) {
        return "[" + e.taphold.position + "]>[" + e.taphold.tap + "][t&h" +
               to_decimal(e.taphold.ms) + "][" + e.taphold.hold + "]";
    }
    if (e.kind == ADV360_ENTRY_MACRO) {
        std::string out;
        if (e.macro.has_cotrigger) out += "{" + e.macro.cotrigger + "}";
        out += "{" + e.macro.trigger + "}>";
        for (size_t i = 0; i < e.macro.tokens.size(); ++i) out += "{" + e.macro.tokens[i] + "}";
        return out;
    }
    return "";
}

} // namespace

TuiModel::TuiModel(Adv360Workspace *ws, int initial_profile)
    : ws_(ws), profile_(initial_profile), layer_(0), selected_(0), scroll_(0),
      mode_(TUI_BROWSE), quit_(false), picker_selected_(0), picker_scroll_(0),
      prompt_kind_(TUI_PROMPT_JUMP), preset_selected_(0), backup_selected_(0),
      backup_scroll_(0), confirm_scroll_(0) {
    build_positions();
}

void TuiModel::build_positions() {
    positions_.clear();
    size_t count = 0;
    const Adv360PositionDef *positions = adv360_positions(&count);
    for (size_t i = 0; i < count; ++i) {
        if (positions[i].programmable) positions_.push_back(positions[i].token);
    }
    selected_ = 0;
    for (size_t i = 0; i < positions_.size(); ++i) {
        if (positions_[i] == "caps") {
            selected_ = static_cast<int>(i);
            break;
        }
    }
}

Error TuiModel::init() {
    if (!ws_) return make_error(ERR_INTERNAL, "no workspace");
    if (profile_ < 1 || profile_ > ADV360_PROFILE_COUNT) {
        const int active = ws_->active_profile();
        profile_ = (active >= 1 && active <= 9) ? active : 1;
    }
    Error e = ws_->load_profile(profile_);
    if (!e.ok()) return e;
    mode_ = TUI_BROWSE;
    quit_ = false;
    status_ = "ready";
    return Error();
}

void TuiModel::set_error(const Error &e) {
    status_ = "error: " + e.message;
    if (!e.detail.empty()) status_ += " (" + e.detail + ")";
}

std::string TuiModel::selected_position() const {
    if (selected_ < 0 || selected_ >= static_cast<int>(positions_.size())) return std::string();
    return positions_[static_cast<size_t>(selected_)];
}

std::string TuiModel::entry_summary_at(int position_index) const {
    if (!ws_ || profile_ == 0 || position_index < 0 ||
        position_index >= static_cast<int>(positions_.size())) {
        return std::string();
    }
    const std::string &pos = positions_[static_cast<size_t>(position_index)];
    size_t idx = 0;
    if (ws_->layout(profile_).find_effective_binding(layer_, pos, &idx)) {
        return format_entry(ws_->layout(profile_).line(idx).entry);
    }
    return std::string();
}

std::string TuiModel::default_summary_at(int position_index) const {
    if (position_index < 0 || position_index >= static_cast<int>(positions_.size())) {
        return std::string();
    }
    std::string def;
    if (adv360_default_action(layer_, positions_[static_cast<size_t>(position_index)], &def)) {
        return def;
    }
    return "(uncertain)";
}

bool TuiModel::switch_profile(int delta) {
    int next = profile_ + delta;
    if (next < 0 || next > ADV360_PROFILE_COUNT) {
        set_status("profile out of range 0..9");
        return false;
    }
    if (next == 0) {
        profile_ = 0;
        selected_ = 0;
        scroll_ = 0;
        set_status("factory profile 0 is read-only");
        return true;
    }
    Error e = ws_->load_profile(next);
    if (!e.ok()) {
        set_status("profile " + to_decimal(next) + " unavailable: " + e.message);
        return false;
    }
    profile_ = next;
    set_status("profile " + to_decimal(profile_) + " loaded");
    return true;
}

void TuiModel::cycle_layer(int delta) {
    int next = layer_ + delta;
    while (next < 0) next += ADV360_LAYER_COUNT;
    while (next >= ADV360_LAYER_COUNT) next -= ADV360_LAYER_COUNT;
    layer_ = next;
    set_status("layer " + layer_name(layer_));
}

void TuiModel::move_selection(int delta) {
    if (positions_.empty()) return;
    int next = selected_ + delta;
    if (next < 0) next = 0;
    if (next >= static_cast<int>(positions_.size())) next = static_cast<int>(positions_.size()) - 1;
    selected_ = next;
}

void TuiModel::update_picker_results() {
    picker_results_.clear();
    size_t count = 0;
    const Adv360ActionDef *actions = adv360_actions(&count);
    for (size_t i = 0; i < count; ++i) {
        const Adv360ActionDef &a = actions[i];
        if (query_.empty() || contains_ci(a.token, query_) || contains_ci(a.description, query_) ||
            contains_ci(a.group, query_)) {
            picker_results_.push_back(&a);
        }
    }
    if (picker_selected_ >= static_cast<int>(picker_results_.size())) {
        picker_selected_ = picker_results_.empty() ? 0 : static_cast<int>(picker_results_.size()) - 1;
    }
    if (picker_selected_ < 0) picker_selected_ = 0;
}

void TuiModel::open_picker() {
    query_.clear();
    picker_selected_ = 0;
    picker_scroll_ = 0;
    update_picker_results();
    mode_ = TUI_PICKER;
    status_ = "assign action to " + selected_position() + " (type to search, Enter select, Esc cancel)";
}

void TuiModel::assign_picker_action() {
    if (picker_results_.empty()) {
        set_status("no matching actions");
        return;
    }
    const Adv360ActionDef *a = picker_results_[static_cast<size_t>(picker_selected_)];
    Error e = ws_->set_remap(profile_, layer_, selected_position(), a->token);
    if (!e.ok()) {
        set_error(e);
        return;
    }
    status_ = "assigned " + selected_position() + " -> " + a->token;
    mode_ = TUI_BROWSE;
}

void TuiModel::start_write() {
    if (profile_readonly() && !ws_->settings_dirty()) {
        set_status("profile 0 is factory read-only");
        return;
    }
    if (!ws_->any_dirty(profile_)) {
        set_status("no pending changes");
        return;
    }
    ValidationReport r = ws_->validation(profile_);
    if (r.has_errors()) {
        mode_ = TUI_ISSUES;
        set_status("validation errors block write");
        return;
    }
    confirm_scroll_ = 0;
    mode_ = TUI_CONFIRM_WRITE;
    set_status("review the plan and press y to write, n to cancel");
}

void TuiModel::confirm_write(const std::string &timestamp) {
    TransactionResult res;
    Error e = ws_->apply(profile_, timestamp, &res);
    if (!e.ok()) {
        if (e.code == ERR_BUSY) {
            set_status("write lock held; press L to review it (" + e.detail + ")");
        } else if (e.code != ERR_CANCELLED) {
            set_error(e);
        } else {
            set_status("write cancelled before device modification; no files changed");
        }
        mode_ = TUI_BROWSE;
        return;
    }
    backup_dir_ = res.backup_dir;
    status_ = "written and verified: " + to_decimal(static_cast<int>(res.written.size())) +
              " file(s); backup " + backup_dir_ + "; " +
              adv360_smartset_descriptor().reload_instruction;
    mode_ = TUI_BROWSE;
}

void TuiModel::start_unlock() {
    JournalInfo info;
    Error e = inspect_transaction_state(ws_->filesystem(), ws_->app_data_dir(), &info);
    if (!e.ok()) {
        set_error(e);
        return;
    }
    if (!info.lock_present) {
        set_status("no write lock");
        return;
    }
    lock_info_.clear();
    lock_info_.push_back("Clear the write lock? Another kscfg may be writing right now.");
    lock_info_.push_back("last phase: " + (info.phase.empty() ? std::string("-") : info.phase));
    lock_info_.push_back("backup: " + (info.backup_dir.empty() ? std::string("-") : info.backup_dir));
    lock_info_.push_back("If a write was interrupted, check the files and restore that backup.");
    mode_ = TUI_CONFIRM_UNLOCK;
}

void TuiModel::open_prompt(TuiPromptKind kind, const std::string &title) {
    prompt_kind_ = kind;
    prompt_input_.clear();
    prompt_title_ = title;
    mode_ = TUI_PROMPT;
    status_ = "Enter confirm, Esc cancel";
}

void TuiModel::submit_prompt() {
    const std::string input = ascii_trim(prompt_input_);
    Error e;
    if (prompt_kind_ == TUI_PROMPT_JUMP) {
        const std::string want = ascii_lower(input);
        for (size_t i = 0; i < positions_.size(); ++i) {
            if (positions_[i] == want) {
                selected_ = static_cast<int>(i);
                set_status("jumped to " + want);
                mode_ = TUI_BROWSE;
                return;
            }
        }
        set_status("unknown position: " + want);
        return;
    }
    if (profile_readonly() && prompt_kind_ != TUI_PROMPT_SETTING) {
        set_status("profile 0 is factory read-only");
        mode_ = TUI_BROWSE;
        return;
    }
    if (prompt_kind_ == TUI_PROMPT_TAPHOLD) {
        std::vector<std::string> w;
        split_words(input, &w);
        int ms = 0;
        if (w.size() != 3 || !parse_uint(w[2], &ms)) {
            set_status("expected: tap hold ms");
            return;
        }
        e = ws_->set_taphold(profile_, layer_, selected_position(), w[0], ms, w[1]);
    } else if (prompt_kind_ == TUI_PROMPT_MACRO) {
        std::vector<std::string> w;
        split_words(input, &w);
        if (w.size() < 3) {
            set_status("expected: trigger cotrigger(- none) token [token...]");
            return;
        }
        // Same token rules as the CLI and GUI: commas or blanks, braces optional.
        const size_t second = input.find_first_not_of(" \t", input.find_first_of(" \t"));
        const size_t rest = input.find_first_of(" \t", second);
        std::vector<std::string> tokens;
        if (!split_tokens(ascii_trim(input.substr(rest)), &tokens)) {
            set_status("macro needs at least one token");
            return;
        }
        const std::string cotrigger = (w[1] == "-") ? std::string() : w[1];
        e = ws_->set_macro(profile_, layer_, w[0], cotrigger, tokens);
    } else if (prompt_kind_ == TUI_PROMPT_LED) {
        std::vector<std::string> w;
        split_words(input, &w);
        int indicator = 0;
        if (w.size() < 2 || !parse_uint(w[0], &indicator) || indicator < 1 ||
            indicator > 6) {
            set_status("expected: indicator(1..6) func [r,g,b]");
            return;
        }
        const std::string func = ascii_lower(w[1]);
        bool has_rgb = false;
        int r = 0, g = 0, b = 0;
        if (w.size() >= 3) {
            if (!parse_rgb(w[2], &r, &g, &b)) {
                set_status("rgb must be R,G,B in 0..255");
                return;
            }
            has_rgb = true;
        }
        e = ws_->set_led(profile_, indicator - 1, func, has_rgb, r, g, b);
    } else if (prompt_kind_ == TUI_PROMPT_SETTING) {
        std::vector<std::string> w;
        split_words(input, &w);
        if (w.size() != 2) {
            set_status("expected: key value");
            return;
        }
        e = ws_->patch_setting(w[0], w[1]);
    } else if (prompt_kind_ == TUI_PROMPT_EXPORT) {
        if (input.empty()) {
            set_status("export directory required");
            return;
        }
        e = ws_->export_snapshot(profile_, input);
        if (e.ok()) {
            status_ = "exported profile " + to_decimal(profile_) + " to " + input;
            mode_ = TUI_BROWSE;
            return;
        }
    } else if (prompt_kind_ == TUI_PROMPT_IMPORT) {
        if (input.empty()) {
            set_status("import directory required");
            return;
        }
        e = ws_->import_snapshot(profile_, input);
        if (e.ok()) {
            status_ = "imported draft from " + input;
            mode_ = TUI_BROWSE;
            return;
        }
    }
    if (!e.ok()) {
        set_error(e);
        return;
    }
    status_ = "draft updated; press w to review and write";
    mode_ = TUI_BROWSE;
}

void TuiModel::handle_key(const TuiKey &key, const std::string &timestamp) {
    if (mode_ == TUI_HELP) {
        if (key.kind == TuiKey::ESC || key.kind == TuiKey::ENTER ||
            (key.kind == TuiKey::CHAR && key.ch == 'q')) {
            mode_ = TUI_BROWSE;
        }
        return;
    }
    if (mode_ == TUI_ISSUES) {
        if (key.kind == TuiKey::ESC || key.kind == TuiKey::ENTER ||
            (key.kind == TuiKey::CHAR && key.ch == 'q')) {
            mode_ = TUI_BROWSE;
        }
        return;
    }
    if (mode_ == TUI_CONFIRM_WRITE) {
        if (is_yes(key)) {
            confirm_write(timestamp);
        } else if (key.kind == TuiKey::DOWN || (key.kind == TuiKey::CHAR && key.ch == 'j')) {
            ++confirm_scroll_; // render_confirm keeps it in range
        } else if (key.kind == TuiKey::UP || (key.kind == TuiKey::CHAR && key.ch == 'k')) {
            if (confirm_scroll_ > 0) --confirm_scroll_;
        } else if (is_no(key)) {
            mode_ = TUI_BROWSE;
            set_status("write cancelled");
        }
        return;
    }
    if (mode_ == TUI_CONFIRM_RELOAD) {
        if (is_yes(key)) {
            Error e = ws_->reload_profile(profile_);
            if (e.ok()) e = ws_->reload_settings();
            if (!e.ok()) set_error(e);
            else set_status("reloaded from disk; pending edits discarded");
            mode_ = TUI_BROWSE;
        } else if (is_no(key)) {
            mode_ = TUI_BROWSE;
            set_status("reload cancelled");
        }
        return;
    }
    if (mode_ == TUI_CONFIRM_UNLOCK) {
        if (is_yes(key)) {
            Error e = ws_->clear_write_lock();
            if (!e.ok()) set_error(e);
            else set_status("write lock cleared; press w to write again");
            mode_ = TUI_BROWSE;
        } else if (is_no(key)) {
            mode_ = TUI_BROWSE;
            set_status("write lock kept");
        }
        return;
    }
    if (mode_ == TUI_CONFIRM_QUIT) {
        if (is_yes(key)) quit_ = true;
        else if (is_no(key)) mode_ = TUI_BROWSE;
        return;
    }
    if (mode_ == TUI_PROMPT) {
        if (key.kind == TuiKey::ESC) {
            mode_ = TUI_BROWSE;
            set_status("cancelled");
        } else if (key.kind == TuiKey::ENTER) {
            submit_prompt();
        } else if (key.kind == TuiKey::BACKSPACE) {
            if (!prompt_input_.empty()) prompt_input_.erase(prompt_input_.size() - 1);
        } else if (key.kind == TuiKey::CHAR && key.ch >= 32 && key.ch < 127) {
            if (prompt_input_.size() < 512) prompt_input_.push_back(key.ch);
        }
        return;
    }
    if (mode_ == TUI_PRESET) {
        size_t count = 0;
        const Adv360PresetDef *presets = adv360_presets(&count);
        if (key.kind == TuiKey::ESC) {
            mode_ = TUI_BROWSE;
            set_status("cancelled");
        } else if (key.kind == TuiKey::UP || (key.kind == TuiKey::CHAR && key.ch == 'k')) {
            if (preset_selected_ > 0) --preset_selected_;
        } else if (key.kind == TuiKey::DOWN || (key.kind == TuiKey::CHAR && key.ch == 'j')) {
            if (preset_selected_ + 1 < static_cast<int>(count)) ++preset_selected_;
        } else if (key.kind == TuiKey::ENTER) {
            if (profile_readonly()) {
                set_status("profile 0 is factory read-only");
                mode_ = TUI_BROWSE;
                return;
            }
            Error e = ws_->apply_preset(profile_, presets[preset_selected_].id);
            if (!e.ok()) {
                set_error(e);
            } else {
                status_ = std::string("preset ") + presets[preset_selected_].id +
                          " applied as draft; review with w";
                mode_ = TUI_BROWSE;
            }
        }
        return;
    }
    if (mode_ == TUI_BACKUP) {
        if (key.kind == TuiKey::ESC) {
            mode_ = TUI_BROWSE;
            set_status("cancelled");
        } else if (key.kind == TuiKey::UP || (key.kind == TuiKey::CHAR && key.ch == 'k')) {
            if (backup_selected_ > 0) --backup_selected_;
        } else if (key.kind == TuiKey::DOWN || (key.kind == TuiKey::CHAR && key.ch == 'j')) {
            if (backup_selected_ + 1 < static_cast<int>(backup_entries_.size())) ++backup_selected_;
        } else if (key.kind == TuiKey::ENTER) {
            if (profile_readonly()) {
                set_status("profile 0 is factory read-only");
                mode_ = TUI_BROWSE;
                return;
            }
            if (backup_entries_.empty()) {
                mode_ = TUI_BROWSE;
                return;
            }
            Error e = ws_->restore_backup(profile_, backup_entries_[static_cast<size_t>(backup_selected_)]);
            if (!e.ok()) {
                set_error(e);
            } else {
                status_ = "backup restored as draft; review with w";
                mode_ = TUI_BROWSE;
            }
        }
        return;
    }
    if (mode_ == TUI_PICKER) {
        if (key.kind == TuiKey::ESC) {
            mode_ = TUI_BROWSE;
            set_status("cancelled");
        } else if (key.kind == TuiKey::UP) {
            if (picker_selected_ > 0) --picker_selected_;
        } else if (key.kind == TuiKey::DOWN) {
            if (picker_selected_ + 1 < static_cast<int>(picker_results_.size())) ++picker_selected_;
        } else if (key.kind == TuiKey::ENTER) {
            assign_picker_action();
        } else if (key.kind == TuiKey::BACKSPACE) {
            if (!query_.empty()) query_.erase(query_.size() - 1);
            picker_selected_ = 0;
            update_picker_results();
        } else if (key.kind == TuiKey::CHAR && key.ch >= 32 && key.ch < 127) {
            query_.push_back(key.ch);
            picker_selected_ = 0;
            update_picker_results();
        }
        return;
    }

    // Browse mode.
    if (key.kind == TuiKey::UP || (key.kind == TuiKey::CHAR && key.ch == 'k')) {
        move_selection(-1);
    } else if (key.kind == TuiKey::DOWN || (key.kind == TuiKey::CHAR && key.ch == 'j')) {
        move_selection(1);
    } else if (key.kind == TuiKey::LEFT || (key.kind == TuiKey::CHAR && key.ch == 'p')) {
        switch_profile(-1);
    } else if (key.kind == TuiKey::RIGHT || (key.kind == TuiKey::CHAR && key.ch == 'P')) {
        switch_profile(1);
    } else if (key.kind == TuiKey::TAB || (key.kind == TuiKey::CHAR && key.ch == 'l')) {
        cycle_layer(1);
    } else if (key.kind == TuiKey::CHAR && key.ch >= '1' && key.ch <= '5') {
        layer_ = key.ch - '1';
        set_status("layer " + layer_name(layer_));
    } else if (key.kind == TuiKey::ENTER) {
        if (profile_readonly()) set_status("profile 0 is factory read-only");
        else open_picker();
    } else if (key.kind == TuiKey::CHAR && (key.ch == 'x' || key.ch == 'd')) {
        if (profile_readonly()) set_status("profile 0 is factory read-only");
        else {
            Error e = ws_->disable_binding(profile_, layer_, selected_position());
            if (!e.ok()) set_error(e);
            else set_status("disabled " + selected_position());
        }
    } else if (key.kind == TuiKey::CHAR && key.ch == 'u') {
        if (profile_readonly()) set_status("profile 0 is factory read-only");
        else {
            Error e = ws_->undo(profile_);
            if (!e.ok()) set_error(e);
            else set_status("undo");
        }
    } else if (key.kind == TuiKey::CHAR && key.ch == 'r') {
        if (profile_readonly()) set_status("profile 0 is factory read-only");
        else {
            Error e = ws_->redo(profile_);
            if (!e.ok()) set_error(e);
            else set_status("redo");
        }
    } else if (key.kind == TuiKey::CHAR && key.ch == 'w') {
        start_write();
    } else if (key.kind == TuiKey::CHAR && key.ch == 'v') {
        mode_ = TUI_ISSUES;
    } else if (key.kind == TuiKey::CHAR && key.ch == '?') {
        mode_ = TUI_HELP;
    } else if (key.kind == TuiKey::CHAR && key.ch == 't') {
        if (profile_readonly()) set_status("profile 0 is factory read-only");
        else open_prompt(TUI_PROMPT_TAPHOLD, "Tap-and-hold for " + selected_position() + ": tap hold ms");
    } else if (key.kind == TuiKey::CHAR && key.ch == 'm') {
        if (profile_readonly()) set_status("profile 0 is factory read-only");
        else open_prompt(TUI_PROMPT_MACRO, "Macro: trigger cotrigger(- none) tokens...");
    } else if (key.kind == TuiKey::CHAR && key.ch == 'i') {
        if (profile_readonly()) set_status("profile 0 is factory read-only");
        else open_prompt(TUI_PROMPT_LED, "LED: indicator(1..6) func [r,g,b]");
    } else if (key.kind == TuiKey::CHAR && key.ch == 'L') {
        start_unlock();
    } else if (key.kind == TuiKey::CHAR && key.ch == 'g') {
        if (adv360_smartset_descriptor().settings_writable_by_user) {
            open_prompt(TUI_PROMPT_SETTING, "Setting: profile|status|lock value");
        } else {
            set_status("settings.txt is read-only; on the keyboard: SmartSet + 1-9 = profile, "
                       "SmartSet + Right Ctrl + L = lock");
        }
    } else if (key.kind == TuiKey::CHAR && key.ch == '/') {
        open_prompt(TUI_PROMPT_JUMP, "Jump to position token");
    } else if (key.kind == TuiKey::CHAR && key.ch == 'c') {
        preset_selected_ = 0;
        mode_ = TUI_PRESET;
    } else if (key.kind == TuiKey::CHAR && key.ch == 'b') {
        backup_entries_ = ws_->list_backups();
        if (backup_entries_.empty()) {
            set_status("no backups");
        } else {
            std::reverse(backup_entries_.begin(), backup_entries_.end()); // newest first
            backup_selected_ = 0;
            backup_scroll_ = 0;
            mode_ = TUI_BACKUP;
        }
    } else if (key.kind == TuiKey::CHAR && key.ch == 'E') {
        if (profile_readonly()) set_status("profile 0 is factory read-only");
        else open_prompt(TUI_PROMPT_EXPORT, "Export profile snapshot to directory");
    } else if (key.kind == TuiKey::CHAR && key.ch == 'I') {
        if (profile_readonly()) set_status("profile 0 is factory read-only");
        else open_prompt(TUI_PROMPT_IMPORT, "Import profile snapshot from directory");
    } else if (key.kind == TuiKey::CHAR && key.ch == 'f') {
        if (profile_readonly()) set_status("profile 0 is factory read-only");
        else mode_ = TUI_CONFIRM_RELOAD;
    } else if (key.kind == TuiKey::CHAR && (key.ch == 'q' || key.ch == 'Q')) {
        if (ws_->has_unsaved()) mode_ = TUI_CONFIRM_QUIT;
        else quit_ = true;
    } else if (key.kind == TuiKey::ESC) {
        set_status("press ? for help, q to quit");
    }
}

std::vector<std::string> TuiModel::render_lines(int rows, int cols) const {
    switch (mode_) {
    case TUI_PICKER: return render_picker(rows, cols);
    case TUI_CONFIRM_WRITE: return render_confirm(rows, cols);
    case TUI_ISSUES: return render_issues(rows, cols);
    case TUI_HELP: return render_help(rows, cols);
    case TUI_PROMPT: return render_prompt(rows, cols);
    case TUI_PRESET: return render_preset(rows, cols);
    case TUI_BACKUP: return render_backup(rows, cols);
    case TUI_CONFIRM_RELOAD:
        return render_question(std::vector<std::string>(1, "Discard pending edits for profile " +
                                   to_decimal(profile_) + " and settings, then reload from disk?"),
                               rows, cols);
    case TUI_CONFIRM_UNLOCK: return render_question(lock_info_, rows, cols);
    case TUI_CONFIRM_QUIT:
        return render_question(std::vector<std::string>(1, "Quit and lose the edits that are not "
                                   "written to the keyboard yet?"), rows, cols);
    default: return render_browse(rows, cols);
    }
}

std::vector<std::string> TuiModel::render_browse(int rows, int cols) const {
    std::vector<std::string> out;
    if (rows < 6) rows = 6;
    ValidationReport report;
    if (!profile_readonly()) report = ws_->validation(profile_);
    std::string head = "kscfg  profile " + to_decimal(profile_) + "/9  layer " +
                       layer_name(layer_) + "  [" +
                       (profile_readonly() ? "factory read-only" :
                        (ws_->any_dirty(profile_) ? "dirty" : "clean")) +
                       "]  E" + to_decimal(report.count(SEV_ERROR)) + " W" +
                       to_decimal(report.count(SEV_WARNING));
    out.push_back(clip_line(head, cols));
    out.push_back(clip_line("source: " + ws_->device_root(), cols));
    const int body_rows = rows - 4;
    scroll_to(selected_, body_rows, &scroll_);
    for (int row = 0; row < body_rows; ++row) {
        const int idx = scroll_ + row;
        if (idx >= static_cast<int>(positions_.size())) {
            out.push_back("");
            continue;
        }
        const std::string &pos = positions_[static_cast<size_t>(idx)];
        const std::string custom = entry_summary_at(idx);
        std::string line;
        line += (idx == selected_) ? "> " : "  ";
        line += pos;
        while (line.size() < 8) line += ' ';
        if (!custom.empty()) {
            line += "custom  " + custom;
        } else {
            line += "default " + default_summary_at(idx);
        }
        out.push_back(clip_line(line, cols));
    }
    const std::string sel_pos = selected_position();
    const std::string custom = entry_summary_at(selected_);
    std::string detail = "selected " + sel_pos + "  current: " +
                         (custom.empty() ? ("default " + default_summary_at(selected_)) : custom) +
                         "  default: " + default_summary_at(selected_);
    out.push_back(clip_line(detail, cols));
    std::string status_line = status_;
    if (status_line.empty()) status_line = "ready";
    out.push_back(clip_line(status_line +
                            " | j/k move  p/P profile  Tab layer  1-5  Enter assign  x disable  "
                            "u/r undo/redo  t m i g  c presets  b backups  ? help  q quit",
                            cols));
    if (static_cast<int>(out.size()) > rows) out.resize(static_cast<size_t>(rows));
    return out;
}

std::vector<std::string> TuiModel::render_picker(int rows, int cols) const {
    std::vector<std::string> out;
    if (rows < 5) rows = 5;
    out.push_back(clip_line("Assign action to [" + selected_position() + "] on " +
                            layer_name(layer_) + " (profile " + to_decimal(profile_) + ")", cols));
    out.push_back(clip_line("Search: " + query_ + "_", cols));
    const int body_rows = rows - 4;
    scroll_to(picker_selected_, body_rows, &picker_scroll_);
    for (int row = 0; row < body_rows; ++row) {
        const int idx = picker_scroll_ + row;
        if (idx >= static_cast<int>(picker_results_.size())) {
            out.push_back("");
            continue;
        }
        const Adv360ActionDef *a = picker_results_[static_cast<size_t>(idx)];
        std::string line = (idx == picker_selected_) ? "> " : "  ";
        line += a->token;
        while (line.size() < 10) line += ' ';
        line += " ";
        line += a->description;
        out.push_back(clip_line(line, cols));
    }
    out.push_back(clip_line(status_, cols));
    out.push_back(clip_line("type search  Up/Down select  Enter assign  Backspace delete  Esc cancel",
                            cols));
    if (static_cast<int>(out.size()) > rows) out.resize(static_cast<size_t>(rows));
    return out;
}

std::vector<std::string> TuiModel::render_confirm(int rows, int cols) const {
    std::vector<std::string> out;
    const bool roomy = rows >= 8; // short terminals drop the hints, never the question
    const std::vector<FileDiffPreview> previews = ws_->preview(profile_);
    out.push_back(clip_line("Review write plan for profile " + to_decimal(profile_) +
                            "  changed lines: " + to_decimal(ws_->changed_line_count(profile_)) +
                            "  files: " + to_decimal(static_cast<int>(previews.size())), cols));
    std::vector<std::string> diff;
    for (size_t i = 0; i < previews.size(); ++i) {
        diff.push_back("--- " + previews[i].rel_path + " (" + to_decimal(previews[i].changed_lines) +
                       " changed)");
        for (size_t r = 0; r < previews[i].rows.size(); ++r) {
            const DiffLine &d = previews[i].rows[r];
            if (d.kind == DiffLine::DELETE_LINE) diff.push_back("- " + d.text);
            else if (d.kind == DiffLine::INSERT_LINE) diff.push_back("+ " + d.text);
        }
    }
    const int total = static_cast<int>(diff.size());
    const int visible = std::max(1, rows - (roomy ? 6 : 4));
    if (confirm_scroll_ > total - visible) confirm_scroll_ = total - visible;
    if (confirm_scroll_ < 0) confirm_scroll_ = 0;
    const int end = std::min(total, confirm_scroll_ + visible);
    for (int i = confirm_scroll_; i < end; ++i) {
        out.push_back(clip_line(diff[static_cast<size_t>(i)], cols));
    }
    out.push_back(clip_line(total <= visible ? std::string("end of diff") :
                            "diff " + to_decimal(confirm_scroll_ + 1) + "-" + to_decimal(end) + " of " +
                            to_decimal(total) + ", " + to_decimal(total - end) +
                            " more below (j/k scroll)", cols));
    if (roomy) {
        out.push_back(clip_line("Backup path: " + ws_->app_data_dir() + "/backups/<timestamp>", cols));
        out.push_back(clip_line(adv360_smartset_descriptor().reload_instruction, cols));
    }
    out.push_back(clip_line("Eject/unmount v-Drive after write, reload, re-open to verify. Apply? [y/N]", cols));
    out.push_back(clip_line(status_, cols));
    return out;
}

std::vector<std::string> TuiModel::render_issues(int rows, int cols) const {
    std::vector<std::string> out;
    if (rows < 5) rows = 5;
    ValidationReport r = ws_->validation(profile_);
    out.push_back(clip_line("Validation for profile " + to_decimal(profile_) + ": E" +
                            to_decimal(r.count(SEV_ERROR)) + " W" +
                            to_decimal(r.count(SEV_WARNING)), cols));
    if (r.issues.empty()) out.push_back("No issues.");
    for (size_t i = 0; i < r.issues.size() && static_cast<int>(out.size()) < rows - 2; ++i) {
        const ValidationIssue &is = r.issues[i];
        std::string sev = is.severity == SEV_ERROR ? "ERROR" :
                          (is.severity == SEV_WARNING ? "WARN" : "INFO");
        std::string line = sev + " " + is.code;
        if (is.line > 0) line += " line " + to_decimal(is.line);
        line += ": " + is.message;
        out.push_back(clip_line(line, cols));
    }
    out.push_back(clip_line("Esc/Enter back", cols));
    if (static_cast<int>(out.size()) > rows) out.resize(static_cast<size_t>(rows));
    return out;
}

std::vector<std::string> TuiModel::render_help(int rows, int cols) const {
    std::vector<std::string> out;
    out.push_back(clip_line("kscfg TUI help", cols));
    out.push_back(clip_line("  Up/Down or j/k     select key", cols));
    out.push_back(clip_line("  Left/Right or p/P  profile 0(factory read-only)..9", cols));
    out.push_back(clip_line("  Tab or l, 1..5     cycle/select layer", cols));
    out.push_back(clip_line("  Enter              search and assign action", cols));
    out.push_back(clip_line("  x or d             disable selected binding (* marker)", cols));
    out.push_back(clip_line("  t                  tap-and-hold editor (tap hold ms)", cols));
    out.push_back(clip_line("  m                  macro editor (trigger cotrigger tokens...)", cols));
    out.push_back(clip_line("  i                  LED editor (indicator func [r,g,b])", cols));
    out.push_back(clip_line("  g                  global settings (read-only; keyboard shortcuts)", cols));
    out.push_back(clip_line("  /                  jump to position token", cols));
    out.push_back(clip_line("  c                  presets (layouts, Mac/Linux thumb keys) as draft", cols));
    out.push_back(clip_line("  b                  backups list; Enter restores as draft", cols));
    out.push_back(clip_line("  E / I              export / import snapshot (draft)", cols));
    out.push_back(clip_line("  u / r              undo / redo layout or LED edit", cols));
    out.push_back(clip_line("  w                  review diff and write (y/N confirm)", cols));
    out.push_back(clip_line("  f                  reload from disk (discard pending edits)", cols));
    out.push_back(clip_line("  v                  show validation issues", cols));
    out.push_back(clip_line("  L                  clear lock left by an interrupted write", cols));
    out.push_back(clip_line("  ?                  this help; Esc back", cols));
    out.push_back(clip_line("  q                  quit", cols));
    if (static_cast<int>(out.size()) > rows) out.resize(static_cast<size_t>(rows));
    return out;
}

std::vector<std::string> TuiModel::render_prompt(int rows, int cols) const {
    std::vector<std::string> out;
    out.push_back(clip_line(prompt_title_, cols));
    out.push_back(clip_line("> " + prompt_input_ + "_", cols));
    out.push_back(clip_line(status_, cols));
    out.push_back(clip_line("Enter confirm  Backspace delete  Esc cancel", cols));
    if (static_cast<int>(out.size()) > rows) out.resize(static_cast<size_t>(rows));
    return out;
}

std::vector<std::string> TuiModel::render_preset(int rows, int cols) const {
    std::vector<std::string> out;
    size_t count = 0;
    const Adv360PresetDef *presets = adv360_presets(&count);
    out.push_back(clip_line("Apply preset draft to profile " + to_decimal(profile_) +
                            " base layer (w to review/write)", cols));
    for (size_t i = 0; i < count; ++i) {
        std::string line = (static_cast<int>(i) == preset_selected_) ? "> " : "  ";
        line += presets[i].id;
        line += "  ";
        line += presets[i].label;
        line += "  - ";
        line += presets[i].description;
        out.push_back(clip_line(line, cols));
    }
    out.push_back(clip_line("Up/Down select  Enter apply draft  Esc cancel", cols));
    if (static_cast<int>(out.size()) > rows) out.resize(static_cast<size_t>(rows));
    return out;
}

std::vector<std::string> TuiModel::render_backup(int rows, int cols) const {
    std::vector<std::string> out;
    out.push_back(clip_line("Backups for profile " + to_decimal(profile_) +
                            " (Enter restores as draft)", cols));
    const int visible = rows > 4 ? rows - 3 : 1;
    scroll_to(backup_selected_, visible, &backup_scroll_);
    const int count = static_cast<int>(backup_entries_.size());
    for (int i = backup_scroll_; i < count && i < backup_scroll_ + visible; ++i) {
        out.push_back(clip_line((i == backup_selected_ ? "> " : "  ") +
                                backup_entries_[static_cast<size_t>(i)], cols));
    }
    out.push_back(clip_line(status_, cols));
    out.push_back(clip_line("Up/Down select  Enter restore draft  Esc cancel", cols));
    if (static_cast<int>(out.size()) > rows) out.resize(static_cast<size_t>(rows));
    return out;
}

std::vector<std::string> TuiModel::render_question(const std::vector<std::string> &text, int rows,
                                                   int cols) const {
    std::vector<std::string> out;
    for (size_t i = 0; i < text.size(); ++i) out.push_back(clip_line(text[i], cols));
    out.push_back(clip_line("Continue? [y/N]", cols));
    if (static_cast<int>(out.size()) > rows) out.resize(static_cast<size_t>(rows));
    return out;
}

// Official app finds the v-Drive by its ADV360 label; prefer those, keep the folder fallback.
static bool volume_labelled_adv360(const VolumeInfo &v) {
    const DeviceDescriptor *d = find_descriptor_by_label(v.label);
    return d != 0 && d->id == "adv360-smartset";
}

bool tui_find_source(FileSystem &fs, std::vector<VolumeInfo> volumes, std::string *source) {
    std::stable_partition(volumes.begin(), volumes.end(), volume_labelled_adv360);
    for (size_t i = 0; i < volumes.size(); ++i) {
        std::string base = volumes[i].path;
        if (!base.empty() && base[base.size() - 1] != '\\' && base[base.size() - 1] != '/') {
            base += "/";
        }
        bool exists = false;
        bool is_dir = false;
        if (!fs.stat(base + "settings/settings.txt", &exists, &is_dir).ok() || !exists) continue;
        if (!fs.stat(base + "layouts", &exists, &is_dir).ok() || !exists || !is_dir) continue;
        *source = base;
        return true;
    }
    return false;
}

} // namespace kinesis
