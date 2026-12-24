// SPDX-License-Identifier: GPL-3.0-or-later
#include "tui_model.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "presets.h"

namespace kinesis {

namespace {

std::string to_decimal(int v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d", v);
    return std::string(buf);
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

} // namespace

TuiModel::TuiModel(SmartSetWorkspace *ws, Adv360Workspace *adv, EjectFn eject_fn, int initial_profile)
    : ws_(ws), adv_(adv), eject_(eject_fn), profile_(initial_profile), layer_(0), selected_(0),
      scroll_(0), mode_(TUI_BROWSE), picker_selected_(0), picker_scroll_(0),
      prompt_kind_(TUI_PROMPT_JUMP), preset_selected_(0), backup_selected_(0), backup_scroll_(0),
      confirm_scroll_(0) {
    build_positions();
    for (size_t i = 0; i < positions_.size(); ++i) {
        if (positions_[i] == "caps") selected_ = static_cast<int>(i);
    }
}

// The other models name keys per layer.
void TuiModel::build_positions() {
    positions_ = ws_->positions(layer_);
    const int count = static_cast<int>(positions_.size());
    if (selected_ >= count) selected_ = count > 0 ? count - 1 : 0;
}

Error TuiModel::init() {
    if (profile_ == 0) {
        profile_ = ws_->active_profile();
        if (profile_ < ws_->first_profile() || profile_ > ws_->last_profile()) profile_ = ws_->first_profile();
    }
    Error e = ws_->load_profile(profile_);
    if (e.ok()) set_status("ready");
    return e;
}

std::string TuiModel::selected_position() const {
    if (selected_ < 0 || selected_ >= static_cast<int>(positions_.size())) return std::string();
    return positions_[static_cast<size_t>(selected_)];
}

bool TuiModel::switch_profile(int delta) {
    const int next = profile_ + delta;
    if (next < (adv_ ? 0 : ws_->first_profile()) || next > ws_->last_profile()) {
        set_status("no such profile");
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

void TuiModel::select_layer(int layer) {
    if (layer < 0 || layer >= ws_->layer_count()) return;
    layer_ = layer;
    build_positions();
    set_status("layer " + ws_->layer_label(layer_));
}

void TuiModel::finish_edit(const Error &e, const std::string &done) {
    if (e.ok()) set_status(done);
    else set_error(e);
}

void TuiModel::ask(TuiMode mode, const std::string &question) {
    question_.assign(1, question);
    mode_ = mode;
}

void TuiModel::eject() {
    mode_ = TUI_BROWSE;
    const Error e = eject_(ws_->device_root());
    if (!e.ok()) {
        set_error(e);
        return;
    }
    farewell_ = "ejected " + ws_->device_root() + ". " + ws_->descriptor().reload_instruction;
    quit_ = true;
}

void TuiModel::update_picker_results() {
    picker_results_ = ws_->find_actions(query_);
    picker_selected_ = 0;
}

void TuiModel::open_picker() {
    query_.clear();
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
    const ActionChoice &a = picker_results_[static_cast<size_t>(picker_selected_)];
    Error e = ws_->set_remap(profile_, layer_, selected_position(), a.token);
    if (!e.ok()) {
        set_error(e);
        return;
    }
    status_ = "assigned " + selected_position() + " -> " + a.token;
    mode_ = TUI_BROWSE;
}

void TuiModel::start_write() {
    if (profile_readonly()) {
        set_status("profile 0 is factory read-only");
        return;
    }
    if (!ws_->profile_dirty(profile_)) {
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
    status_ = "written and verified: " + to_decimal(static_cast<int>(res.written.size())) +
              " file(s); press e to eject; backup " + res.backup_dir;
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
    question_.clear();
    question_.push_back("Clear the write lock? Another kscfg may be writing right now.");
    question_.push_back("last phase: " + (info.phase.empty() ? std::string("-") : info.phase));
    question_.push_back("backup: " + (info.backup_dir.empty() ? std::string("-") : info.backup_dir));
    question_.push_back("If a write was interrupted, check the files and restore that backup.");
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
            if (ascii_lower(positions_[i]) == want) {
                selected_ = static_cast<int>(i);
                set_status("jumped to " + want);
                mode_ = TUI_BROWSE;
                return;
            }
        }
        set_status("unknown position: " + want);
        return;
    }
    if (profile_readonly()) {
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
    } else if (prompt_kind_ == TUI_PROMPT_REMOVE_MACRO) {
        std::vector<std::string> w;
        split_words(input, &w);
        if (w.empty() || w.size() > 2) {
            set_status("expected: trigger [cotrigger]");
            return;
        }
        e = ws_->reset_macro(profile_, layer_, w[0], w.size() > 1 ? w[1] : std::string());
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
        e = adv_->set_led(profile_, indicator - 1, func, has_rgb, r, g, b);
    } else if (prompt_kind_ == TUI_PROMPT_EXPORT) {
        if (input.empty()) {
            set_status("export directory required");
            return;
        }
        e = adv_->export_snapshot(profile_, input);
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
        e = adv_->import_snapshot(profile_, input);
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
        if (tui_is_yes(key)) {
            confirm_write(timestamp);
        } else if (key.kind == TuiKey::DOWN || (key.kind == TuiKey::CHAR && key.ch == 'j')) {
            ++confirm_scroll_; // render_confirm keeps it in range
        } else if (key.kind == TuiKey::UP || (key.kind == TuiKey::CHAR && key.ch == 'k')) {
            if (confirm_scroll_ > 0) --confirm_scroll_;
        } else if (tui_is_no(key)) {
            mode_ = TUI_BROWSE;
            set_status("write cancelled");
        }
        return;
    }
    if (mode_ == TUI_CONFIRM_RELOAD) {
        if (tui_is_yes(key)) {
            Error e = ws_->reload_profile(profile_);
            if (e.ok() && adv_) e = adv_->reload_settings();
            if (!e.ok()) set_error(e);
            else set_status("reloaded from disk; pending edits discarded");
            mode_ = TUI_BROWSE;
        } else if (tui_is_no(key)) {
            mode_ = TUI_BROWSE;
            set_status("reload cancelled");
        }
        return;
    }
    if (mode_ == TUI_CONFIRM_UNLOCK) {
        if (tui_is_yes(key)) {
            Error e = ws_->clear_write_lock();
            if (!e.ok()) set_error(e);
            else set_status("write lock cleared; press w to write again");
            mode_ = TUI_BROWSE;
        } else if (tui_is_no(key)) {
            mode_ = TUI_BROWSE;
            set_status("write lock kept");
        }
        return;
    }
    if (mode_ == TUI_CONFIRM_EJECT) {
        if (tui_is_yes(key)) eject();
        else if (tui_is_no(key)) mode_ = TUI_BROWSE;
        return;
    }
    if (mode_ == TUI_CONFIRM_QUIT) {
        if (tui_is_yes(key)) quit_ = true;
        else if (tui_is_no(key)) mode_ = TUI_BROWSE;
        return;
    }
    if (mode_ == TUI_PROMPT) {
        if (key.kind == TuiKey::ESC) {
            mode_ = TUI_BROWSE;
            set_status("cancelled");
        } else if (key.kind == TuiKey::ENTER) {
            submit_prompt();
        } else {
            tui_edit_text(key, &prompt_input_);
        }
        return;
    }
    if (mode_ == TUI_PRESET) {
        size_t count = 0;
        const Adv360PresetDef *presets = adv360_presets(&count);
        if (key.kind == TuiKey::ESC) {
            mode_ = TUI_BROWSE;
            set_status("cancelled");
        } else if (tui_move(key, true, static_cast<int>(count), &preset_selected_)) {
            return;
        } else if (key.kind == TuiKey::ENTER) {
            if (profile_readonly()) {
                set_status("profile 0 is factory read-only");
                mode_ = TUI_BROWSE;
                return;
            }
            Error e = adv_->apply_preset(profile_, presets[preset_selected_].id);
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
        } else if (tui_move(key, true, static_cast<int>(backup_entries_.size()), &backup_selected_)) {
            return;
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
        } else if (key.kind == TuiKey::ENTER) {
            assign_picker_action();
        } else if (!tui_move(key, false, static_cast<int>(picker_results_.size()), &picker_selected_) &&
                   tui_edit_text(key, &query_)) {
            update_picker_results();
        }
        return;
    }

    // Browse mode.
    if (tui_move(key, true, static_cast<int>(positions_.size()), &selected_)) return;
    switch (key.kind) {
    case TuiKey::LEFT: switch_profile(-1); return;
    case TuiKey::RIGHT: switch_profile(1); return;
    case TuiKey::TAB: select_layer((layer_ + 1) % ws_->layer_count()); return;
    case TuiKey::ESC: set_status("press ? for help, q to quit"); return;
    case TuiKey::ENTER: browse_command('\r'); return;
    case TuiKey::CHAR: browse_command(key.ch); return;
    default: return;
    }
}

void TuiModel::browse_command(char c) {
    if (profile_readonly() && std::strchr("\rxdtmMiurEIf", c)) {
        set_status("profile 0 is factory read-only");
        return;
    }
    if (!adv_ && std::strchr("iEIcg", c)) {
        set_status("only for the Advantage 360 here; other models: layout and pedal files only");
        return;
    }
    const std::string position = selected_position();
    switch (c) {
    case 'p': switch_profile(-1); break;
    case 'P': switch_profile(1); break;
    case 'l': select_layer((layer_ + 1) % ws_->layer_count()); break;
    case '1': case '2': case '3': case '4': case '5': select_layer(c - '1'); break;
    case '\r': open_picker(); break;
    case 'd':
        finish_edit(ws_->reset_binding(profile_, layer_, position), "reset " + position + " to its default");
        break;
    case 'x':
        finish_edit(ws_->disable_key(profile_, layer_, position),
                    "disabled " + position + "; it does nothing now");
        break;
    case 'u': finish_edit(ws_->undo(profile_), "undo"); break;
    case 'r': finish_edit(ws_->redo(profile_), "redo"); break;
    case 'w': start_write(); break;
    case 'v': mode_ = TUI_ISSUES; break;
    case '?': mode_ = TUI_HELP; break;
    case 't': open_prompt(TUI_PROMPT_TAPHOLD, "Tap-and-hold for " + position + ": tap hold ms"); break;
    case 'm': open_prompt(TUI_PROMPT_MACRO, "Macro: trigger cotrigger(- none) tokens..."); break;
    case 'M':
        open_prompt(TUI_PROMPT_REMOVE_MACRO, "Remove macro: trigger [cotrigger]");
        prompt_input_ = position;
        if (adv_) {
            const std::vector<Adv360Macro> macros = adv_->layout(profile_).macros_on(layer_, position);
            if (!macros.empty() && macros[0].has_cotrigger) prompt_input_ += " " + macros[0].cotrigger;
        }
        break;
    case 'i': open_prompt(TUI_PROMPT_LED, "LED: indicator(1..6) func [r,g,b]"); break;
    case 'L': start_unlock(); break;
    case 'g':
        set_status("settings.txt is read-only; on the keyboard: SmartSet + 1-9 = profile, "
                   "SmartSet + Right Ctrl + L = lock");
        break;
    case '/': open_prompt(TUI_PROMPT_JUMP, "Jump to position token"); break;
    case 'c':
        preset_selected_ = 0;
        mode_ = TUI_PRESET;
        break;
    case 'b':
        backup_entries_ = ws_->list_backups();
        if (backup_entries_.empty()) {
            set_status("no backups");
            break;
        }
        std::reverse(backup_entries_.begin(), backup_entries_.end()); // newest first
        backup_selected_ = 0;
        backup_scroll_ = 0;
        mode_ = TUI_BACKUP;
        break;
    case 'E': open_prompt(TUI_PROMPT_EXPORT, "Export profile snapshot to directory"); break;
    case 'I': open_prompt(TUI_PROMPT_IMPORT, "Import profile snapshot from directory"); break;
    case 'f':
        ask(TUI_CONFIRM_RELOAD, "Discard pending edits for profile " + to_decimal(profile_) +
                                    ", then reload from disk?");
        break;
    case 'e':
        ask(TUI_CONFIRM_EJECT, "Eject " + ws_->device_root() + " and quit?" +
                                   (ws_->has_unsaved() ? " Edits not written yet are lost." : ""));
        break;
    case 'q': case 'Q':
        if (ws_->has_unsaved()) {
            ask(TUI_CONFIRM_QUIT, "Quit and lose the edits that are not written to the keyboard yet?");
        } else {
            quit_ = true;
        }
        break;
    default: break;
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
    case TUI_CONFIRM_UNLOCK:
    case TUI_CONFIRM_EJECT:
    case TUI_CONFIRM_QUIT: return render_question(rows, cols);
    default: return render_browse(rows, cols);
    }
}

std::vector<std::string> TuiModel::render_browse(int rows, int cols) const {
    std::vector<std::string> out;
    if (rows < 6) rows = 6;
    ValidationReport report;
    if (!profile_readonly()) report = ws_->validation(profile_);
    std::string head = "kscfg  profile " + to_decimal(profile_) + "/" +
                       to_decimal(ws_->last_profile()) + "  layer " +
                       ws_->layer_label(layer_) + "  [" +
                       (profile_readonly() ? "factory read-only" :
                        (ws_->profile_dirty(profile_) ? "dirty" : "clean")) +
                       "]  E" + to_decimal(report.count(SEV_ERROR)) + " W" +
                       to_decimal(report.count(SEV_WARNING));
    out.push_back(tui_clip(head, cols));
    out.push_back(tui_clip(ws_->descriptor().display_name + ": " + ws_->device_root(), cols));
    const int body_rows = rows - 4;
    std::vector<std::string> keys;
    for (size_t i = 0; i < positions_.size(); ++i) {
        bool custom = false;
        const std::string text = ws_->describe(profile_, layer_, positions_[i], &custom);
        std::string line = positions_[i];
        while (line.size() < 6) line += ' ';
        keys.push_back(line + (custom ? " custom  " : " default ") + text);
    }
    tui_list(keys, selected_, body_rows, cols, &scroll_, &out);
    out.push_back(tui_clip("selected " + selected_position() + "  now: " +
                               ws_->describe(profile_, layer_, selected_position(), 0) + "  default: " +
                               ws_->describe(0, layer_, selected_position(), 0), cols));
    std::string status_line = status_;
    if (status_line.empty()) status_line = "ready";
    out.push_back(tui_clip(status_line +
                            " | Enter assign  d default  x disable  w write  e eject  ? help",
                            cols));
    if (static_cast<int>(out.size()) > rows) out.resize(static_cast<size_t>(rows));
    return out;
}

std::vector<std::string> TuiModel::render_picker(int rows, int cols) const {
    std::vector<std::string> out;
    if (rows < 5) rows = 5;
    out.push_back(tui_clip("Assign action to [" + selected_position() + "] on " +
                            ws_->layer_label(layer_) + " (profile " + to_decimal(profile_) + ")", cols));
    out.push_back(tui_clip("Search: " + query_ + "_", cols));
    const int body_rows = rows - 4;
    std::vector<std::string> items;
    for (size_t i = 0; i < picker_results_.size(); ++i) {
        std::string line = picker_results_[i].token;
        while (line.size() < 8) line += ' ';
        items.push_back(line + " " + picker_results_[i].label);
    }
    tui_list(items, picker_selected_, body_rows, cols, &picker_scroll_, &out);
    out.push_back(tui_clip(status_, cols));
    out.push_back(tui_clip("type search  Up/Down select  Enter assign  Backspace delete  Esc cancel",
                            cols));
    if (static_cast<int>(out.size()) > rows) out.resize(static_cast<size_t>(rows));
    return out;
}

std::vector<std::string> TuiModel::render_confirm(int rows, int cols) const {
    std::vector<std::string> out;
    const bool roomy = rows >= 8; // short terminals drop the hints, never the question
    const std::vector<FileDiffPreview> previews = ws_->preview(profile_);
    out.push_back(tui_clip("Review write plan for profile " + to_decimal(profile_) +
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
        out.push_back(tui_clip(diff[static_cast<size_t>(i)], cols));
    }
    out.push_back(tui_clip(total <= visible ? std::string("end of diff") :
                            "diff " + to_decimal(confirm_scroll_ + 1) + "-" + to_decimal(end) + " of " +
                            to_decimal(total) + ", " + to_decimal(total - end) +
                            " more below (j/k scroll)", cols));
    if (roomy) {
        out.push_back(tui_clip("Backup path: " + ws_->app_data_dir() + "/backups/<timestamp>", cols));
        const std::string note = ws_->write_note();
        out.push_back(tui_clip(note.empty() ? ws_->descriptor().reload_instruction : note, cols));
    }
    out.push_back(tui_clip("Eject/unmount v-Drive after write, reload, re-open to verify. Apply? [y/N]", cols));
    out.push_back(tui_clip(status_, cols));
    return out;
}

std::vector<std::string> TuiModel::render_issues(int rows, int cols) const {
    std::vector<std::string> out;
    if (rows < 5) rows = 5;
    ValidationReport r = ws_->validation(profile_);
    out.push_back(tui_clip("Validation for profile " + to_decimal(profile_) + ": E" +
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
        out.push_back(tui_clip(line, cols));
    }
    out.push_back(tui_clip("Esc/Enter back", cols));
    if (static_cast<int>(out.size()) > rows) out.resize(static_cast<size_t>(rows));
    return out;
}

std::vector<std::string> TuiModel::render_help(int rows, int cols) const {
    static const char *kHelp[] = {
        "kscfg TUI help (Esc closes; * = Advantage 360 only)",
        "  Up/Down or j/k     select key",
        "  Left/Right or p/P  profile (0 is the read-only factory layout *)",
        "  Tab or l, 1..5     next layer, or that layer",
        "  /                  jump to position token",
        "  Enter              search and assign action",
        "  d                  default: remove the remap or tap-and-hold",
        "  x                  disable: the key does nothing",
        "  t                  tap-and-hold (tap hold ms)",
        "  m / M              set / remove a macro (or the actions of a pedal)",
        "  i                  LED editor (indicator func [r,g,b]) *",
        "  g                  global settings (read-only; keyboard shortcuts) *",
        "  c                  presets (layouts, Mac/Linux thumb keys) as draft *",
        "  E / I              export / import snapshot (draft) *",
        "  b                  backups list; Enter restores as draft",
        "  u / r              undo / redo",
        "  v                  show validation issues",
        "  w                  review diff and write (y/N confirm)",
        "  e                  eject the v-Drive, needed after a write",
        "  f                  reload from disk (discard pending edits)",
        "  L                  clear lock left by an interrupted write",
        "  q                  quit"};
    std::vector<std::string> out;
    for (size_t i = 0; i < sizeof(kHelp) / sizeof(kHelp[0]); ++i) out.push_back(tui_clip(kHelp[i], cols));
    if (static_cast<int>(out.size()) > rows) out.resize(static_cast<size_t>(rows));
    return out;
}

std::vector<std::string> TuiModel::render_prompt(int rows, int cols) const {
    std::vector<std::string> out;
    out.push_back(tui_clip(prompt_title_, cols));
    out.push_back(tui_clip("> " + prompt_input_ + "_", cols));
    out.push_back(tui_clip(status_, cols));
    out.push_back(tui_clip("Enter confirm  Backspace delete  Esc cancel", cols));
    if (static_cast<int>(out.size()) > rows) out.resize(static_cast<size_t>(rows));
    return out;
}

std::vector<std::string> TuiModel::render_preset(int rows, int cols) const {
    std::vector<std::string> out;
    size_t count = 0;
    const Adv360PresetDef *presets = adv360_presets(&count);
    out.push_back(tui_clip("Apply preset draft to profile " + to_decimal(profile_) +
                            " base layer (w to review/write)", cols));
    for (size_t i = 0; i < count; ++i) {
        std::string line = (static_cast<int>(i) == preset_selected_) ? "> " : "  ";
        line += presets[i].id;
        line += "  ";
        line += presets[i].label;
        line += "  - ";
        line += presets[i].description;
        out.push_back(tui_clip(line, cols));
    }
    out.push_back(tui_clip("Up/Down select  Enter apply draft  Esc cancel", cols));
    if (static_cast<int>(out.size()) > rows) out.resize(static_cast<size_t>(rows));
    return out;
}

std::vector<std::string> TuiModel::render_backup(int rows, int cols) const {
    std::vector<std::string> out;
    out.push_back(tui_clip("Backups for profile " + to_decimal(profile_) +
                            " (Enter restores as draft)", cols));
    const int visible = rows > 4 ? rows - 3 : 1;
    tui_list(backup_entries_, backup_selected_, visible, cols, &backup_scroll_, &out);
    out.push_back(tui_clip(status_, cols));
    out.push_back(tui_clip("Up/Down select  Enter restore draft  Esc cancel", cols));
    if (static_cast<int>(out.size()) > rows) out.resize(static_cast<size_t>(rows));
    return out;
}

std::vector<std::string> TuiModel::render_question(int rows, int cols) const {
    std::vector<std::string> out;
    for (size_t i = 0; i < question_.size(); ++i) out.push_back(tui_clip(question_[i], cols));
    out.push_back(tui_clip("Continue? [y/N]", cols));
    if (static_cast<int>(out.size()) > rows) out.resize(static_cast<size_t>(rows));
    return out;
}

} // namespace kinesis
