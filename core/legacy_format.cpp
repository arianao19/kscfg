// SPDX-License-Identifier: GPL-3.0-or-later
#include "legacy_format.h"

#include "adv360_catalog.h"

namespace kinesis {

namespace {

bool starts_with_ci(const std::string &s, const std::string &prefix) {
    if (s.size() < prefix.size()) return false;
    return ascii_lower(s.substr(0, prefix.size())) == ascii_lower(prefix);
}

} // namespace

LegacyLayout::LegacyLayout() : dialect_(LEGACY_DIALECT_FS), family_(0), layer_base_(0) {}

LegacyLayout LegacyLayout::parse(const std::string &bytes, LegacyDialect dialect,
                                 const FamilyDef *family, int layer_base) {
    LegacyLayout out;
    out.dialect_ = dialect;
    out.family_ = family;
    out.layer_base_ = layer_base;
    out.doc_ = LineDocument::parse(bytes);
    out.rebuild();
    return out;
}

void LegacyLayout::rebuild() {
    lines_.clear();
    for (size_t i = 0; i < doc_.line_count(); ++i) {
        LegacyLine l = parse_line(doc_.line(i).text);
        l.raw = doc_.line(i);
        lines_.push_back(l);
    }
}

std::string LegacyLayout::serialize() const { return doc_.serialize(); }

namespace {

// Splits "{a}{b}>{c}{d}" into the braces before '>' and the braces after it.
bool split_macro(const std::string &t, std::vector<std::string> *head,
                 std::vector<std::string> *body) {
    size_t pos = 0;
    bool after = false;
    while (pos < t.size()) {
        if (!after && t[pos] == '>') {
            after = true;
            ++pos;
            continue;
        }
        if (t[pos] != '{') return false;
        size_t end = t.find('}', pos + 1);
        if (end == std::string::npos) return false;
        const std::string inner = t.substr(pos + 1, end - pos - 1);
        if (inner.find('{') != std::string::npos || inner.find('[') != std::string::npos ||
            inner.find(']') != std::string::npos) {
            return false;
        }
        (after ? body : head)->push_back(inner);
        pos = end + 1;
    }
    return after && !head->empty() && !body->empty() && !head->back().empty();
}

bool digits_from(const std::string &t, size_t from) {
    if (t.size() <= from) return false;
    for (size_t i = from; i < t.size(); ++i) {
        if (t[i] < '0' || t[i] > '9') return false;
    }
    return true;
}

// u_const.pas: d001..d999 fixed delays, dran random delay.
bool is_delay_token(const std::string &t) {
    return t == "dran" || (t.size() == 4 && t[0] == 'd' && digits_from(t, 1));
}

// Macro-only tokens: speed/repeat (FS/RGB/TKO "sN"/"xN", Advantage2 "speedN"), delays, and the
// press/release marker " ". The official apps never offer them as a key's action.
bool is_macro_only_token(const std::string &token) {
    const std::string t = ascii_lower(token);
    if (t.empty()) return false;
    if (t == " " || is_delay_token(t)) return true;
    if ((t[0] == 's' || t[0] == 'x') && digits_from(t, 1)) return true;
    return t.compare(0, 5, "speed") == 0 && digits_from(t, 5);
}

// Leading speed/repeat token as the official save code writes it: prefix + one digit 1..9.
bool is_lead_token(const std::string &token, const char *prefix) {
    const std::string t = ascii_lower(token);
    const std::string pre(prefix);
    return t.size() == pre.size() + 1 && t.compare(0, pre.size(), pre) == 0 &&
           t[pre.size()] >= '1' && t[pre.size()] <= '9';
}

std::string strip_kp(const std::string &token, bool *had) {
    if (starts_with_ci(token, "kp-") && token.size() > 3) {
        if (had) *had = true;
        return token.substr(3);
    }
    if (had) *had = false;
    return token;
}

} // namespace

LegacyLine LegacyLayout::parse_line(const std::string &text_in) const {
    LegacyLine l;
    Adv360Entry &e = l.entry;
    std::string t = ascii_trim(text_in);
    if (t.empty()) {
        e.kind = ADV360_ENTRY_BLANK;
        return l;
    }
    if (t[0] == '*') {
        e.disabled = true;
        t = ascii_trim(t.substr(1));
    }
    int layer = 0;
    if (dialect_ == LEGACY_DIALECT_FS && starts_with_ci(t, "fn ")) {
        layer = 1;
        t = ascii_trim(t.substr(3));
    }
    e.kind = ADV360_ENTRY_UNPARSED;
    std::string position;
    if (!t.empty() && t[0] == '[') {
        size_t end = t.find(']');
        if (end != std::string::npos) {
            bool had = false;
            std::string pos = t.substr(1, end - 1);
            if (dialect_ == LEGACY_DIALECT_ADV2) pos = strip_kp(pos, &had);
            if (had) layer = 1;
            const std::string norm = "[" + pos + t.substr(end);
            Adv360TapHold th;
            std::string action;
            if (adv360_parse_taphold_text(norm, &th)) {
                e.kind = ADV360_ENTRY_TAPHOLD;
                e.position = th.position;
                e.taphold = th;
                position = th.position;
            } else if (adv360_parse_remap_text(norm, &pos, &action)) {
                e.kind = ADV360_ENTRY_REMAP;
                e.position = pos;
                e.action = action;
                position = pos;
            }
        }
    } else if (!t.empty() && t[0] == '{') {
        std::vector<std::string> head;
        std::vector<std::string> body;
        if (split_macro(t, &head, &body)) {
            bool had = false;
            for (size_t i = 0; i < head.size(); ++i) {
                bool h = false;
                if (dialect_ == LEGACY_DIALECT_ADV2) head[i] = strip_kp(head[i], &h);
                if (i + 1 == head.size()) had = h;
            }
            if (had) layer = 1;
            e.kind = ADV360_ENTRY_MACRO;
            e.macro.trigger = head.back();
            head.pop_back();
            l.cotriggers = head;
            e.macro.has_cotrigger = !head.empty();
            if (!head.empty()) e.macro.cotrigger = head.back();
            e.macro.tokens = body;
            position = e.macro.trigger;
        }
    }
    // Advantage2 KeyPadException keys are written without "kp-" but live on the keypad layer
    // (u_key_service.pas KeyPadException). Other unprefixed keypad-only tokens stay on the top
    // layer, where the official loader drops them.
    if (dialect_ == LEGACY_DIALECT_ADV2 && layer == 0 && family_ && !position.empty() &&
        !family_find_key(*family_, layer_base_, position)) {
        const FamilyKeyDef *k = family_find_key(*family_, layer_base_ + 1, position);
        if (k && (k->marker_mask & (1u << (layer_base_ + 1))) == 0) layer = 1;
    }
    l.entry_layer = layer;
    e.layer = layer;
    return l;
}

bool LegacyLayout::find_effective_binding(int layer, const std::string &position,
                                          size_t *line_index) const {
    const std::string want = ascii_lower(position);
    bool found = false;
    size_t found_idx = 0;
    for (size_t i = 0; i < lines_.size(); ++i) {
        const Adv360Entry &e = lines_[i].entry;
        if (e.disabled || lines_[i].entry_layer != layer) continue;
        if (e.kind == ADV360_ENTRY_REMAP || e.kind == ADV360_ENTRY_TAPHOLD) {
            if (ascii_lower(e.position) == want) {
                found = true;
                found_idx = i;
            }
        }
    }
    if (found && line_index) *line_index = found_idx;
    return found;
}

bool LegacyLayout::find_effective_macro(int layer, const std::string &trigger,
                                        size_t *line_index) const {
    const std::string want = ascii_lower(trigger);
    bool found = false;
    for (size_t i = 0; i < lines_.size(); ++i) {
        const LegacyLine &l = lines_[i];
        if (l.entry.disabled || l.entry_layer != layer || l.entry.kind != ADV360_ENTRY_MACRO) {
            continue;
        }
        if (ascii_lower(l.entry.macro.trigger) == want) {
            found = true;
            if (line_index) *line_index = i;
        }
    }
    return found;
}

std::string LegacyLayout::line_prefix(int layer) const {
    return (dialect_ == LEGACY_DIALECT_FS && layer == 1) ? std::string("fn ") : std::string();
}

// Token as written inside brackets: Advantage2 keypad layer adds "kp-" unless the official
// app treats the key as a KeyPadException (marker bit clear in the catalog).
std::string LegacyLayout::marked(int layer, const std::string &token, char open) const {
    std::string t = token;
    if (dialect_ == LEGACY_DIALECT_ADV2 && layer == 1) {
        bool prefix = true;
        if (family_) {
            const FamilyKeyDef *k = family_find_key(*family_, layer_base_ + 1, token);
            if (k && (k->marker_mask & (1u << (layer_base_ + 1))) == 0) prefix = false;
        }
        if (prefix) t = "kp-" + t;
    }
    const char close = (open == '[') ? ']' : '}';
    return std::string(1, open) + t + std::string(1, close);
}

Error LegacyLayout::check_position(int layer, const std::string &position) const {
    if (layer < 0 || layer > 1) return make_error(ERR_INVALID_ARGUMENT, "invalid layer");
    if (position.empty()) return make_error(ERR_INVALID_ARGUMENT, "empty position");
    if (family_) {
        const FamilyKeyDef *k = family_find_key(*family_, layer_base_ + layer, position);
        if (!k) return make_error(ERR_INVALID_ARGUMENT, "unknown position", 0, position);
        if ((k->editable_mask & (1u << (layer_base_ + layer))) == 0) {
            return make_error(ERR_INVALID_ARGUMENT, "key is not programmable", 0, position);
        }
    }
    return Error();
}

Error LegacyLayout::check_action(const std::string &action) const {
    if (action.empty()) return make_error(ERR_INVALID_ARGUMENT, "empty action");
    if (is_macro_only_token(action)) {
        return make_error(ERR_INVALID_ARGUMENT, "speed, repeat and delay tokens only work in macros",
                          0, action);
    }
    if (family_ && !family_is_action(*family_, action)) {
        return make_error(ERR_INVALID_ARGUMENT, "unknown action", 0, action);
    }
    return Error();
}

bool legacy_is_delay_token(const std::string &token) { return is_delay_token(ascii_lower(token)); }

Error check_legacy_macro_key(const FamilyDef *family, const std::string &token) {
    if (token.empty() || token.find_first_of("{}[]") != std::string::npos) {
        return make_error(ERR_INVALID_ARGUMENT, "invalid macro token", 0, token);
    }
    if (token == " ") {
        // "{ }" press/release marker the official macro editor writes (u_key_service.pas).
        if (!family || family_is_action(*family, token)) return Error();
        return make_error(ERR_INVALID_ARGUMENT, "unknown action", 0, token);
    }
    const bool prefixed = (token[0] == '-' || token[0] == '+') && token.size() > 1;
    const std::string base = prefixed ? token.substr(1) : token;
    const std::string low = ascii_lower(base);
    if (is_delay_token(low)) {
        if (prefixed) {
            return make_error(ERR_INVALID_ARGUMENT, "a delay cannot be pressed or released", 0, token);
        }
        // d001..d999 need the family's delay support; dran must be in its action list.
        if (!family || family_is_action(*family, low)) return Error();
        return make_error(ERR_INVALID_ARGUMENT, "delay must be d001..d999 or dran for this model",
                          0, token);
    }
    if (is_macro_only_token(low)) {
        return make_error(ERR_INVALID_ARGUMENT,
                          "speed is 1..9 and goes first in a macro (repeat after it)", 0, token);
    }
    if (family && !family_is_action(*family, base)) {
        return make_error(ERR_INVALID_ARGUMENT, "unknown action", 0, token);
    }
    return Error();
}

namespace {

// Catalog spelling (the official SaveValue): the official save code writes this, never the
// user's typing (e.g. "MENU" would miss the case-sensitive KeyPadException list).
std::string canon_action(const FamilyDef *family, const std::string &token) {
    if (!family || token == " ") return token;
    const bool prefixed = (token[0] == '-' || token[0] == '+') && token.size() > 1;
    const std::string base = prefixed ? token.substr(1) : token;
    std::string out = ascii_lower(base);
    if (!is_delay_token(out)) {
        const FamilyActionDef *a = family_find_action(*family, base);
        out = a ? std::string(a->token) : base;
    }
    return prefixed ? token.substr(0, 1) + out : out;
}

bool is_top_row_alnum(const std::string &key) {
    // OriginalKey VK_A..VK_Z / VK_0..VK_9 (u_form_main_*: tap-and-hold not allowed on the top layer)
    if (key.size() != 1) return false;
    const char c = key[0];
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

} // namespace

std::string LegacyLayout::canon_position(int layer, const std::string &position) const {
    if (!family_) return position;
    const FamilyKeyDef *k = family_find_key(*family_, layer_base_ + layer, position);
    return k ? std::string(k->position[layer_base_ + layer]) : position;
}

bool LegacyLayout::find_macro_exact(int layer, const std::vector<std::string> &cotriggers,
                                    const std::string &trigger, size_t *line_index) const {
    const std::string want = ascii_lower(trigger);
    bool found = false;
    for (size_t i = 0; i < lines_.size(); ++i) {
        const LegacyLine &l = lines_[i];
        if (l.entry.disabled || l.entry_layer != layer || l.entry.kind != ADV360_ENTRY_MACRO ||
            ascii_lower(l.entry.macro.trigger) != want || l.cotriggers.size() != cotriggers.size()) {
            continue;
        }
        bool same = true;
        for (size_t c = 0; c < cotriggers.size(); ++c) {
            if (ascii_lower(l.cotriggers[c]) != ascii_lower(cotriggers[c])) same = false;
        }
        if (same) {
            found = true;
            if (line_index) *line_index = i;
        }
    }
    return found;
}

Error LegacyLayout::check_taphold_rules(int layer, const std::string &position) const {
    size_t idx = 0;
    const bool already = find_effective_binding(layer, position, &idx) &&
                         lines_[idx].entry.kind == ADV360_ENTRY_TAPHOLD;
    if (!family_) return Error();
    const FamilyKeyDef *k = family_find_key(*family_, layer_base_ + layer, position);
    if (!k) return Error();
    const int other = 1 - layer;
    const std::string other_pos = k->position[layer_base_ + other];
    if (!other_pos.empty() && find_effective_binding(other, other_pos, &idx) &&
        lines_[idx].entry.kind == ADV360_ENTRY_TAPHOLD) {
        return make_error(ERR_INVALID_ARGUMENT,
                          "a key cannot have tap-and-hold in both layers", 0, position);
    }
    if (find_effective_macro(layer, position, &idx)) {
        return make_error(ERR_INVALID_ARGUMENT, "a macro trigger key cannot have tap-and-hold", 0,
                          position);
    }
    if (layer == 0 && is_top_row_alnum(k->default_action[layer_base_])) {
        return make_error(ERR_INVALID_ARGUMENT,
                          "tap-and-hold is not allowed on A-Z and 0-9 in the top layer", 0, position);
    }
    if (!already && count_tapholds() >= 10) { // MAX_TAP_HOLD
        return make_error(ERR_INVALID_ARGUMENT, "this profile already has 10 tap-and-hold keys");
    }
    return Error();
}

int LegacyLayout::count_tapholds() const {
    int n = 0;
    for (size_t i = 0; i < lines_.size(); ++i) {
        const Adv360Entry &e = lines_[i].entry;
        size_t idx = 0;
        if (!e.disabled && e.kind == ADV360_ENTRY_TAPHOLD &&
            find_effective_binding(lines_[i].entry_layer, e.position, &idx) && idx == i) {
            ++n;
        }
    }
    return n;
}

Error LegacyLayout::set_remap(int layer, const std::string &position,
                              const std::string &action) {
    Error e = check_position(layer, position);
    if (!e.ok()) return e;
    e = check_action(action);
    if (!e.ok()) return e;
    const std::string text = line_prefix(layer) + marked(layer, canon_position(layer, position), '[') +
                             ">[" + canon_action(family_, action) + "]";
    size_t idx = 0;
    if (find_effective_binding(layer, position, &idx)) {
        doc_.replace_line_text(idx, text);
    } else {
        doc_.append_line(text);
    }
    rebuild();
    return Error();
}

Error LegacyLayout::set_taphold(int layer, const std::string &position, const std::string &tap,
                                int ms, const std::string &hold) {
    Error e = check_position(layer, position);
    if (!e.ok()) return e;
    e = check_action(tap);
    if (!e.ok()) return e;
    e = check_action(hold);
    if (!e.ok()) return e;
    if (ms < 1 || ms > 999) return make_error(ERR_INVALID_ARGUMENT, "tap-and-hold ms must be 1..999");
    e = check_taphold_rules(layer, position);
    if (!e.ok()) return e;
    std::string digits;
    for (int v = ms; v > 0; v /= 10) digits.insert(digits.begin(), static_cast<char>('0' + v % 10));
    const std::string text = line_prefix(layer) + marked(layer, canon_position(layer, position), '[') +
                             ">[" + canon_action(family_, tap) + "][t&h" + digits + "][" +
                             canon_action(family_, hold) + "]";
    size_t idx = 0;
    if (find_effective_binding(layer, position, &idx)) {
        doc_.replace_line_text(idx, text);
    } else {
        doc_.append_line(text);
    }
    rebuild();
    return Error();
}

Error LegacyLayout::set_macro(int layer, const std::vector<std::string> &cotriggers,
                              const std::string &trigger,
                              const std::vector<std::string> &tokens) {
    Error e = check_position(layer, trigger);
    if (!e.ok()) return e;
    if (family_) {
        const FamilyKeyDef *k = family_find_key(*family_, layer_base_ + layer, trigger);
        if (k && (k->macro_mask & (1u << (layer_base_ + layer))) == 0) {
            // u_form_main_*: CanAssignMacro
            return make_error(ERR_INVALID_ARGUMENT, "a macro cannot be assigned to a modifier key",
                              0, trigger);
        }
        size_t th = 0;
        const std::string fid = family_->id;
        if ((fid == "tko" || fid == "freestyle-edge-rgb") && find_effective_binding(layer, trigger, &th) &&
            lines_[th].entry.kind == ADV360_ENTRY_TAPHOLD) {
            // u_form_main_tko.pas / u_form_main_rgb.pas CanAssignMacro
            return make_error(ERR_INVALID_ARGUMENT, "a tap-and-hold key cannot trigger a macro", 0,
                              trigger);
        }
    }
    std::string text = line_prefix(layer);
    for (size_t i = 0; i < cotriggers.size(); ++i) {
        e = check_position(layer, cotriggers[i]);
        if (!e.ok()) return e;
        text += marked(layer, canon_position(layer, cotriggers[i]), '{');
    }
    text += marked(layer, canon_position(layer, trigger), '{') + ">";
    // Speed (and FS repeat) go first, as ConvertToTextFileFmt* write them: {sN}{xN} / {speedN}.
    size_t first = 0;
    if (dialect_ == LEGACY_DIALECT_ADV2) {
        if (first < tokens.size() && is_lead_token(tokens[first], "speed")) ++first;
    } else {
        if (first < tokens.size() && is_lead_token(tokens[first], "s")) ++first;
        if (first < tokens.size() && is_lead_token(tokens[first], "x")) ++first;
    }
    if (first >= tokens.size()) return make_error(ERR_INVALID_ARGUMENT, "macro needs at least one key");
    for (size_t i = 0; i < tokens.size(); ++i) {
        if (i >= first) {
            e = check_legacy_macro_key(family_, tokens[i]);
            if (!e.ok()) return e;
        }
        text += "{" + (i < first ? ascii_lower(tokens[i]) : canon_action(family_, tokens[i])) + "}";
    }
    size_t idx = 0;
    if (find_macro_exact(layer, cotriggers, trigger, &idx)) {
        doc_.replace_line_text(idx, text);
    } else {
        doc_.append_line(text);
    }
    rebuild();
    return Error();
}

Error LegacyLayout::reset_binding(int layer, const std::string &position) {
    const std::string want = ascii_lower(position);
    bool removed = false;
    // Every active line for the key, so an older duplicate cannot take over (last line wins).
    for (size_t i = lines_.size(); i-- > 0;) {
        const LegacyLine &l = lines_[i];
        if (l.entry.disabled || l.entry_layer != layer) continue;
        if ((l.entry.kind == ADV360_ENTRY_REMAP || l.entry.kind == ADV360_ENTRY_TAPHOLD) &&
            ascii_lower(l.entry.position) == want) {
            doc_.remove_line(i);
            removed = true;
        }
    }
    if (!removed) return make_error(ERR_NOT_FOUND, "no remap or tap-and-hold for position", 0, position);
    rebuild();
    return Error();
}

Error LegacyLayout::reset_macro(int layer, const std::vector<std::string> &cotriggers,
                                const std::string &trigger) {
    const std::string want = ascii_lower(trigger);
    bool removed = false;
    for (size_t i = lines_.size(); i-- > 0;) {
        const LegacyLine &l = lines_[i];
        if (l.entry.disabled || l.entry_layer != layer || l.entry.kind != ADV360_ENTRY_MACRO ||
            ascii_lower(l.entry.macro.trigger) != want || l.cotriggers.size() != cotriggers.size()) {
            continue;
        }
        bool same = true;
        for (size_t c = 0; c < cotriggers.size(); ++c) {
            if (ascii_lower(l.cotriggers[c]) != ascii_lower(cotriggers[c])) same = false;
        }
        if (same) {
            doc_.remove_line(i);
            removed = true;
        }
    }
    if (!removed) return make_error(ERR_NOT_FOUND, "no macro with these triggers", 0, trigger);
    rebuild();
    return Error();
}

namespace {

void check_token(const FamilyDef *f, const std::string &tok, int ln, ValidationReport *report) {
    if (!f) return;
    std::string base = tok;
    if (!base.empty() && (base[0] == '-' || base[0] == '+') && base.size() > 1) base = base.substr(1);
    const std::string low = ascii_lower(base);
    if (is_macro_only_token(low) || family_is_action(*f, base)) return;
    report->add(SEV_WARNING, "unknown-action", ln,
                "action not in the official app's list (line kept unchanged): " + tok);
}

void check_pos(const FamilyDef *f, int layer, const std::string &pos, int ln,
               ValidationReport *report) {
    if (!f) return;
    if (!family_find_key(*f, layer, pos)) {
        report->add(SEV_WARNING, "unknown-position", ln,
                    "position not in the official app's layout (line kept unchanged): " + pos);
    }
}

} // namespace

LegacyLimits legacy_limits_for(const std::string &family_id) {
    LegacyLimits l;
    const std::string id = ascii_lower(family_id);
    if (id == "freestyle-pro" || id == "freestyle-edge") {
        // KB900 manual: 24 macros x 300 chars; firmware 1.0.340+ (u_form_main_fs.pas:1008): 100.
        l.max_macros = 100;
        l.soft_max_macros = 24;
        l.max_macro_keys = 300;
        l.max_total_macro_keys = 7200;
        l.max_tapholds = 10;
    } else if (id == "freestyle-edge-rgb" || id == "tko") {
        // Edge RGB manual / TKO DPG: 7,200 chars across up to 100 macros, 300 each, 10 tap-hold.
        l.max_macros = 100;
        l.max_macro_keys = 300;
        l.max_total_macro_keys = 7200;
        l.max_tapholds = 10;
    } else if (id == "advantage2") {
        // Adv2 manual: "hundreds" of ~200-char macros; app caps tap-hold at 10 (MAX_TAP_HOLD).
        l.max_tapholds = 10;
    }
    return l;
}

void validate_legacy_layout(const LegacyLayout &layout, const LegacyLimits &limits,
                            ValidationReport *report) {
    const FamilyDef *f = layout.family();
    int macros = 0;
    int tapholds = 0;
    int total_keys = 0;
    for (size_t i = 0; i < layout.line_count(); ++i) {
        const LegacyLine &l = layout.line(i);
        const Adv360Entry &e = l.entry;
        const int ln = static_cast<int>(i) + 1;
        const int fl = layout.layer_base() + l.entry_layer;
        if (e.kind == ADV360_ENTRY_BLANK) continue;
        if (e.kind == ADV360_ENTRY_UNPARSED) {
            report->add(SEV_WARNING, "unparsed-line", ln, "line is not a recognized directive");
            continue;
        }
        if (e.disabled) continue;
        if (e.kind == ADV360_ENTRY_REMAP) {
            check_pos(f, fl, e.position, ln, report);
            check_token(f, e.action, ln, report);
        } else if (e.kind == ADV360_ENTRY_TAPHOLD) {
            ++tapholds;
            check_pos(f, fl, e.taphold.position, ln, report);
            check_token(f, e.taphold.tap, ln, report);
            check_token(f, e.taphold.hold, ln, report);
            if (e.taphold.ms < limits.taphold_min || e.taphold.ms > limits.taphold_max) {
                report->add(SEV_ERROR, "taphold-range", ln, "tap-and-hold delay out of range");
            }
            if (limits.max_tapholds > 0 && tapholds == limits.max_tapholds + 1) {
                report->add(SEV_ERROR, "too-many-tapholds", ln,
                            "each layout supports up to 10 tap-and-hold actions");
            }
        } else if (e.kind == ADV360_ENTRY_MACRO) {
            ++macros;
            if (limits.max_macros > 0 && macros == limits.max_macros + 1) {
                report->add(SEV_ERROR, "too-many-macros", ln, "too many macros for one layout");
            } else if (limits.soft_max_macros > 0 && macros == limits.soft_max_macros + 1) {
                report->add(SEV_WARNING, "macros-need-firmware", ln,
                            "more than 24 macros needs firmware 1.0.340 or newer");
            }
            check_pos(f, fl, e.macro.trigger, ln, report);
            for (size_t c = 0; c < l.cotriggers.size(); ++c) {
                check_pos(f, fl, l.cotriggers[c], ln, report);
            }
            int keys = 0;
            for (size_t t = 0; t < e.macro.tokens.size(); ++t) {
                check_token(f, e.macro.tokens[t], ln, report);
                const std::string &mt = e.macro.tokens[t];
                if (!mt.empty() && mt[0] != '-' && mt[0] != '+' && !is_macro_only_token(mt)) ++keys;
            }
            total_keys += keys;
            if (limits.max_macro_keys > 0 && keys > limits.max_macro_keys) {
                report->add(SEV_ERROR, "macro-too-long", ln, "macro is longer than 300 keystrokes");
            }
        }
    }
    if (limits.max_total_macro_keys > 0 && total_keys > limits.max_total_macro_keys) {
        report->add(SEV_ERROR, "macro-total-too-long", 0,
                    "layout macros exceed 7,200 total keystrokes");
    }
}

LegacyLedFile LegacyLedFile::parse(const std::string &bytes) {
    LegacyLedFile f;
    f.doc_ = LineDocument::parse(bytes);
    for (size_t i = 0; i < f.doc_.line_count(); ++i) {
        LegacyLedLine l;
        l.raw = f.doc_.line(i);
        std::string t = ascii_trim(l.raw.text);
        if (t.empty()) {
            l.valid = true;
        } else {
            if (t[0] == '*') { l.disabled = true; t = ascii_trim(t.substr(1)); }
            if (starts_with_ci(t, "fn ")) { l.layer = 1; t = ascii_trim(t.substr(3)); }
            if (!t.empty() && t[0] == '[' && t.find("]>") != std::string::npos) l.valid = true;
        }
        f.lines_.push_back(l);
    }
    return f;
}

std::string LegacyLedFile::serialize() const { return doc_.serialize(); }

void LegacyLedFile::validate(ValidationReport *report) const {
    for (size_t i = 0; i < lines_.size(); ++i) {
        if (!lines_[i].valid) {
            report->add(SEV_WARNING, "unparsed-line", static_cast<int>(i) + 1,
                        "line is not a recognized LED directive");
        }
    }
}

Se2PedalsFile Se2PedalsFile::parse(const std::string &bytes) {
    Se2PedalsFile f;
    f.doc_ = LineDocument::parse(bytes);
    f.rebuild();
    return f;
}

void Se2PedalsFile::rebuild() {
    lines_.clear();
    for (size_t i = 0; i < doc_.line_count(); ++i) {
        PedalLine l;
        l.raw = doc_.line(i);
        std::string t = ascii_trim(l.raw.text);
        if (t.empty()) {
            l.valid = true;
        } else {
            if (t[0] == '*') { l.disabled = true; t = ascii_trim(t.substr(1)); }
            if (!t.empty() && (t[0] == '[' || t[0] == '{')) {
                l.multi = (t[0] == '{');
                const char close = l.multi ? '}' : ']';
                size_t end = t.find(close);
                if (end != std::string::npos && end + 1 < t.size() && t[end + 1] == '>') {
                    l.pedal = ascii_lower(t.substr(1, end - 1));
                    l.body = t.substr(end + 2);
                    static const char *kPedals[] = {"lpedal", "mpedal", "rpedal", "jack1",
                                                    "jack2", "jack3", "jack4"};
                    for (size_t k = 0; k < 7; ++k) {
                        if (l.pedal == kPedals[k]) l.valid = true;
                    }
                }
            }
        }
        lines_.push_back(l);
    }
}

std::string Se2PedalsFile::serialize() const { return doc_.serialize(); }

Error Se2PedalsFile::set_pedal(const std::string &pedal_in, bool multi,
                               const std::string &body) {
    const std::string pedal = ascii_lower(pedal_in);
    static const char *kPedals[] = {"lpedal", "mpedal", "rpedal", "jack1",
                                    "jack2", "jack3", "jack4"};
    bool known = false;
    for (size_t k = 0; k < 7; ++k) if (pedal == kPedals[k]) known = true;
    if (!known) return make_error(ERR_INVALID_ARGUMENT, "unknown pedal", 0, pedal);
    const std::string text = std::string(multi ? "{" : "[") + pedal +
                             std::string(multi ? "}>" : "]>") + body;
    // LoadPedals keeps the last line for a pedal, so that is the one to replace.
    for (size_t i = lines_.size(); i-- > 0;) {
        if (lines_[i].valid && !lines_[i].disabled && lines_[i].pedal == pedal) {
            doc_.replace_line_text(i, text);
            rebuild();
            return Error();
        }
    }
    doc_.append_line(text);
    rebuild();
    return Error();
}

void Se2PedalsFile::validate(ValidationReport *report, const FamilyDef *family) const {
    for (size_t i = 0; i < lines_.size(); ++i) {
        const PedalLine &l = lines_[i];
        const int ln = static_cast<int>(i) + 1;
        if (!l.valid) {
            report->add(SEV_WARNING, "unparsed-line", ln, "line is not a recognized pedal directive");
            continue;
        }
        if (l.disabled || l.pedal.empty() || !family) continue;
        // body: "[action]" (single) or "{tok}{tok}..." (multi); empty = unassigned pedal
        const char open = l.multi ? '{' : '[';
        const char close = l.multi ? '}' : ']';
        size_t pos = 0;
        while (pos < l.body.size()) {
            if (l.body[pos] != open) {
                report->add(SEV_WARNING, "unparsed-line", ln, "pedal action is not bracketed");
                break;
            }
            size_t end = l.body.find(close, pos + 1);
            if (end == std::string::npos) {
                report->add(SEV_WARNING, "unparsed-line", ln, "pedal action is not closed");
                break;
            }
            check_token(family, l.body.substr(pos + 1, end - pos - 1), ln, report);
            pos = end + 1;
        }
    }
}

LegacySettings LegacySettings::parse(const std::string &bytes) {
    LegacySettings s;
    s.doc_ = LineDocument::parse(bytes);
    s.rebuild();
    return s;
}

void LegacySettings::rebuild() {
    values_.clear();
    for (size_t i = 0; i < doc_.line_count(); ++i) {
        const std::string &text = doc_.line(i).text;
        size_t eq = text.find('=');
        if (eq == std::string::npos) continue;
        std::string key = ascii_trim(text.substr(0, eq));
        if (key.empty()) continue;
        Kv kv;
        kv.key = ascii_lower(key);
        kv.value = ascii_trim(text.substr(eq + 1));
        kv.line = i;
        values_.push_back(kv);
    }
}

std::string LegacySettings::serialize() const { return doc_.serialize(); }

bool LegacySettings::get(const std::string &key, std::string *value) const {
    const std::string want = ascii_lower(key);
    bool found = false;
    std::string result;
    for (size_t i = 0; i < values_.size(); ++i) {
        if (values_[i].key == want) {
            result = values_[i].value;
            found = true;
        }
    }
    if (found && value) *value = result;
    return found;
}

Error LegacySettings::patch(const std::string &key, const std::string &value) {
    if (key.empty()) return make_error(ERR_INVALID_ARGUMENT, "empty setting key");
    const std::string k = ascii_lower(key);
    size_t found = doc_.line_count();
    bool found_any = false;
    for (size_t i = 0; i < values_.size(); ++i) {
        if (values_[i].key == k) {
            found = values_[i].line;
            found_any = true;
        }
    }
    if (found_any) doc_.replace_line_text(found, k + "=" + value);
    else doc_.append_line(k + "=" + value);
    rebuild();
    return Error();
}

} // namespace kinesis
