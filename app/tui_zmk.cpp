// SPDX-License-Identifier: GPL-3.0-or-later
#include "tui_zmk.h"

#include "adv360_catalog.h"

namespace kinesis {

namespace {

bool takes(const ZmkBehavior &b, int which) {
    for (size_t s = 0; s < b.sets.size(); ++s) {
        const std::vector<ZmkParam> &p = which == 1 ? b.sets[s].param1 : b.sets[s].param2;
        for (size_t i = 0; i < p.size(); ++i) if (p[i].kind != ZmkParam::NIL) return true;
    }
    return false;
}

} // namespace

ZmkTui::ZmkTui(ZmkRpc *rpc)
    : rpc_(rpc), mode_(BROWSE), layer_(0), key_(0), key_scroll_(0), choice_(0), choice_scroll_(0),
      unsaved_(false) {}

Error ZmkTui::init() {
    Error e = rpc_->get_device_info(&info_);
    if (e.ok()) e = rpc_->get_keymap(&keymap_);
    if (e.ok()) e = rpc_->get_behaviors(&behaviors_);
    if (e.ok() && keymap_.layers.empty()) e = make_error(ERR_PARSE, "keyboard reports no layers");
    if (e.ok()) set_status("ready");
    return e;
}

void ZmkTui::select_layer(int next) {
    if (next < 0 || next >= static_cast<int>(keymap_.layers.size())) return;
    layer_ = next;
    const int count = static_cast<int>(layer().bindings.size());
    if (key_ >= count) key_ = count > 0 ? count - 1 : 0;
}

void ZmkTui::enter(Mode mode) {
    mode_ = mode;
    input_.clear();
    set_status("");
}

void ZmkTui::search() {
    found_.clear();
    choice_ = 0;
    for (size_t i = 0; i < behaviors_.size(); ++i) {
        if (ascii_lower(behaviors_[i].name).find(ascii_lower(input_)) != std::string::npos) found_.push_back(i);
    }
}

void ZmkTui::browse(const TuiKey &key) {
    if (tui_move(key, true, static_cast<int>(layer().bindings.size()), &key_)) return;
    const char c = key.kind == TuiKey::CHAR ? key.ch : '\0';
    const int layers = static_cast<int>(keymap_.layers.size());
    if (key.kind == TuiKey::TAB || key.kind == TuiKey::RIGHT || c == 'l') {
        select_layer((layer_ + 1) % layers);
    } else if (key.kind == TuiKey::LEFT) {
        select_layer((layer_ + layers - 1) % layers);
    } else if (c >= '1' && c <= '9') {
        select_layer(c - '1');
    } else if (c == '/') {
        enter(JUMP);
    } else if (c == 'q' || c == 'Q') {
        quit_ = true; // nothing is pending: every change was saved or refused
    } else if (key.kind == TuiKey::ENTER && !layer().bindings.empty()) {
        enter(FUNCTION);
        search();
    }
}

void ZmkTui::handle_key(const TuiKey &key, const std::string &) {
    if (mode_ == BROWSE) {
        browse(key);
    } else if (mode_ == CONFIRM) {
        if (tui_is_yes(key)) {
            write();
        } else if (tui_is_no(key)) {
            enter(BROWSE);
            set_status("cancelled; nothing changed");
        }
    } else if (key.kind == TuiKey::ESC) {
        enter(BROWSE);
        set_status("cancelled; nothing changed");
    } else if (key.kind == TuiKey::ENTER) {
        next_step();
    } else if (mode_ == FUNCTION && tui_move(key, false, static_cast<int>(found_.size()), &choice_)) {
        return;
    } else if (tui_edit_text(key, &input_) && mode_ == FUNCTION) {
        search();
    }
}

void ZmkTui::next_step() {
    const std::string text = ascii_trim(input_);
    if (mode_ == JUMP) {
        int want = 0;
        if (!parse_uint(text, &want) || want >= static_cast<int>(layer().bindings.size())) {
            set_status("no such key number");
            return;
        }
        key_ = want;
        enter(BROWSE);
    } else if (mode_ == FUNCTION) {
        if (found_.empty()) return;
        param1_.clear();
        if (takes(chosen(), 1)) enter(PARAM1);
        else if (takes(chosen(), 2)) enter(PARAM2);
        else prepare("");
    } else if (mode_ == PARAM1) {
        param1_ = text;
        if (takes(chosen(), 2)) enter(PARAM2);
        else prepare("");
    } else {
        prepare(text);
    }
}

void ZmkTui::prepare(const std::string &param2) {
    const std::string id = format_uint(static_cast<int>(chosen().id));
    Error e = zmk_make_binding(behaviors_, keymap_, id, param1_, param2, &wanted_);
    if (e.ok()) e = rpc_->check_unsaved_changes(&unsaved_);
    if (!e.ok()) {
        set_error(e);
        // param1 can be the wrong one; the user sees only the last question, so start there.
        if (mode_ == PARAM2 && takes(chosen(), 1)) mode_ = PARAM1;
        input_.clear();
        return;
    }
    if (zmk_same_binding(layer().bindings[static_cast<size_t>(key_)], wanted_)) {
        enter(BROWSE);
        set_status("the key already does this");
        return;
    }
    enter(CONFIRM);
}

void ZmkTui::write() {
    const ZmkBinding old = layer().bindings[static_cast<size_t>(key_)];
    const Error e = zmk_write_binding(rpc_, layer().id, key_, old, wanted_);
    enter(BROWSE);
    if (e.ok()) set_status("saved in the keyboard and read back");
    else set_error(e);
    ZmkKeymap fresh;
    const Error re = rpc_->get_keymap(&fresh);
    if (!re.ok() || fresh.layers.empty()) {
        // Without a fresh keymap the list would show guesses.
        farewell_ = status_ + "\nthe keymap could not be read again: " + re.message;
        quit_ = true;
        return;
    }
    keymap_ = fresh;
    select_layer(layer_ < static_cast<int>(keymap_.layers.size()) ? layer_ : 0);
}

std::vector<std::string> ZmkTui::render_lines(int rows, int cols) const {
    if (rows < 8) rows = 8;
    const std::string where = printable(layer().name.empty() ? format_uint(static_cast<int>(layer().id)) : layer().name);
    std::vector<std::string> out;
    out.push_back(tui_clip("kscfg  ZMK " + info_.name + "  layer " + format_uint(layer_ + 1) + "/" +
                               format_uint(static_cast<int>(keymap_.layers.size())) + " " + where, cols));
    std::vector<std::string> items;
    if (mode_ == BROWSE || mode_ == JUMP) {
        const std::vector<ZmkBinding> &b = layer().bindings;
        for (size_t i = 0; i < b.size(); ++i) {
            std::string line = format_uint(static_cast<int>(i));
            while (line.size() < 4) line += ' ';
            items.push_back(line + zmk_describe_binding(b[i], behaviors_, keymap_));
        }
        tui_list(items, key_, rows - 3, cols, &key_scroll_, &out);
        out.push_back(tui_clip(mode_ == JUMP ? "Jump to key number: " + input_ + "_" : status_, cols));
        out.push_back(tui_clip(mode_ == JUMP ? status_ : "j/k key  Tab or 1-9 layer  Enter change key  / jump  q quit", cols));
        return out;
    }
    const ZmkBinding &old = layer().bindings[static_cast<size_t>(key_)];
    out.push_back(tui_clip("key " + format_uint(key_) + "  now: " + zmk_describe_binding(old, behaviors_, keymap_), cols));
    if (mode_ == FUNCTION) {
        for (size_t i = 0; i < found_.size(); ++i) items.push_back(behaviors_[found_[i]].name);
        out.push_back(tui_clip("Function: " + input_ + "_", cols));
        tui_list(items, choice_, rows - 5, cols, &choice_scroll_, &out);
        out.push_back(tui_clip(status_, cols));
        out.push_back(tui_clip("type to search  Up/Down select  Enter choose  Esc cancel", cols));
        return out;
    }
    if (mode_ == CONFIRM) {
        out.push_back(tui_clip("- " + zmk_describe_binding(old, behaviors_, keymap_), cols));
        out.push_back(tui_clip("+ " + zmk_describe_binding(wanted_, behaviors_, keymap_), cols));
        if (unsaved_) {
            out.push_back(tui_clip("Note: the keyboard reports unsaved changes; saving keeps those too", cols));
            out.push_back(tui_clip("(normal before the first save on new firmware)", cols));
        }
        out.push_back(tui_clip("Save in the keyboard? [y/N]", cols));
        return out;
    }
    out.push_back(tui_clip(chosen().name + (mode_ == PARAM1 ? "  param1: " : "  param2: ") + input_ + "_", cols));
    out.push_back(tui_clip(status_, cols));
    const std::vector<std::string> help = zmk_describe_parameters(chosen());
    out.insert(out.end(), help.begin(), help.end());
    for (size_t i = 4; i < out.size(); ++i) out[i] = tui_clip(out[i], cols);
    if (static_cast<int>(out.size()) > rows - 2) out.resize(static_cast<size_t>(rows - 2));
    out.push_back(tui_clip("KEY is a token such as a, lshf+a, spc or vol+, or a ZMK code like 0x70004", cols));
    out.push_back(tui_clip("Enter confirm  Esc cancel", cols));
    return out;
}

} // namespace kinesis
