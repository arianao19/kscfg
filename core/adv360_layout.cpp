// SPDX-License-Identifier: GPL-3.0-or-later
#include "adv360_layout.h"

#include <cstdlib>

#include "adv360_catalog.h"

namespace kinesis {

namespace {

bool parse_uint_bounded(const std::string &s, size_t begin, size_t end, int min_v, int max_v,
                        int *out) {
    if (begin >= end) return false;
    int v = 0;
    for (size_t i = begin; i < end; ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < '0' || c > '9') return false;
        if (v > 100000) return false;
        v = v * 10 + (c - '0');
    }
    if (v < min_v || v > max_v) return false;
    *out = v;
    return true;
}

bool is_nonempty_no_brackets(const std::string &s) {
    if (s.empty()) return false;
    return s.find_first_of("[]") == std::string::npos;
}

// Parse [a] at pos; returns contents and advances pos past ']'.
bool parse_bracket(const std::string &s, size_t *pos, std::string *out) {
    size_t p = *pos;
    if (p >= s.size() || s[p] != '[') return false;
    size_t end = s.find(']', p + 1);
    if (end == std::string::npos) return false;
    std::string inner = s.substr(p + 1, end - p - 1);
    if (inner.empty() || inner.find('[') != std::string::npos) return false;
    *out = inner;
    *pos = end + 1;
    return true;
}

bool parse_braced(const std::string &s, size_t *pos, std::string *out) {
    size_t p = *pos;
    if (p >= s.size() || s[p] != '{') return false;
    size_t end = s.find('}', p + 1);
    if (end == std::string::npos) return false;
    std::string inner = s.substr(p + 1, end - p - 1);
    if (inner.empty() || inner.find('{') != std::string::npos) return false;
    *out = inner;
    *pos = end + 1;
    return true;
}

} // namespace

Adv360Layout::Adv360Layout() {}

Adv360Layout Adv360Layout::parse(const std::string &bytes) {
    Adv360Layout layout;
    layout.source_bytes_ = bytes;
    layout.doc_ = LineDocument::parse(bytes);
    layout.rebuild_from_doc();
    return layout;
}

void Adv360Layout::rebuild_from_doc() {
    lines_.clear();
    lines_.reserve(doc_.line_count());
    for (size_t i = 0; i < doc_.line_count(); ++i) {
        Adv360LayoutLine l;
        l.raw = doc_.line(i);
        l.entry = parse_entry(l.raw.text);
        lines_.push_back(l);
    }
}

std::string Adv360Layout::serialize() const {
    return doc_.serialize();
}

Adv360Entry Adv360Layout::parse_entry(const std::string &text_in) const {
    Adv360Entry e;
    std::string t = ascii_trim(text_in);
    if (t.empty()) {
        e.kind = ADV360_ENTRY_BLANK;
        return e;
    }
    if (t[0] == '*') {
        e.disabled = true;
        std::string rest = ascii_trim(t.substr(1));
        Adv360Entry inner = parse_entry(rest);
        inner.disabled = true;
        return inner;
    }

    int layer = adv360_layer_from_header(t);
    if (layer >= 0) {
        e.kind = ADV360_ENTRY_HEADER;
        e.layer = layer;
        return e;
    }

    Adv360TapHold th;
    if (adv360_parse_taphold_text(t, &th)) {
        e.kind = ADV360_ENTRY_TAPHOLD;
        e.position = th.position;
        e.taphold = th;
        return e;
    }

    std::string pos;
    std::string action;
    if (adv360_parse_remap_text(t, &pos, &action)) {
        e.kind = ADV360_ENTRY_REMAP;
        e.position = pos;
        e.action = action;
        return e;
    }

    Adv360Macro macro;
    if (adv360_parse_macro_text(t, &macro)) {
        e.kind = ADV360_ENTRY_MACRO;
        e.macro = macro;
        return e;
    }

    e.kind = ADV360_ENTRY_UNPARSED;
    return e;
}

bool adv360_parse_remap_text(const std::string &text, std::string *position,
                             std::string *action) {
    std::string t = ascii_trim(text);
    size_t pos = 0;
    std::string p;
    std::string a;
    if (!parse_bracket(t, &pos, &p)) return false;
    if (pos + 1 >= t.size() || t[pos] != '>') return false;
    ++pos;
    if (!parse_bracket(t, &pos, &a)) return false;
    if (pos != t.size()) return false;
    if (!is_nonempty_no_brackets(p) || !is_nonempty_no_brackets(a)) return false;
    if (position) *position = p;
    if (action) *action = a;
    return true;
}

bool adv360_parse_taphold_text(const std::string &text, Adv360TapHold *out) {
    std::string t = ascii_trim(text);
    size_t pos = 0;
    Adv360TapHold th;
    if (!parse_bracket(t, &pos, &th.position)) return false;
    if (pos + 1 >= t.size() || t[pos] != '>') return false;
    ++pos;
    if (!parse_bracket(t, &pos, &th.tap)) return false;
    if (pos >= t.size() || t[pos] != '[') return false;
    size_t th_end = t.find(']', pos + 1);
    if (th_end == std::string::npos) return false;
    std::string th_body = t.substr(pos + 1, th_end - pos - 1);
    if (th_body.size() < 4) return false;
    std::string prefix = ascii_lower(th_body.substr(0, 3));
    if (prefix != "t&h") return false;
    int ms = 0;
    if (!parse_uint_bounded(th_body, 3, th_body.size(), ADV360_TAPHOLD_MS_MIN,
                            ADV360_TAPHOLD_MS_MAX, &ms)) {
        return false;
    }
    th.ms = ms;
    pos = th_end + 1;
    if (!parse_bracket(t, &pos, &th.hold)) return false;
    if (pos != t.size()) return false;
    if (!is_nonempty_no_brackets(th.position) || !is_nonempty_no_brackets(th.tap) ||
        !is_nonempty_no_brackets(th.hold)) {
        return false;
    }
    if (out) *out = th;
    return true;
}

bool adv360_parse_macro_text(const std::string &text, Adv360Macro *out) {
    std::string t = ascii_trim(text);
    size_t pos = 0;
    std::string first;
    std::string second;
    if (!parse_braced(t, &pos, &first)) return false;
    if (!is_nonempty_no_brackets(first)) return false;

    Adv360Macro m;
    if (pos < t.size() && t[pos] == '{') {
        if (!parse_braced(t, &pos, &second)) return false;
        if (!is_nonempty_no_brackets(second)) return false;
        m.has_cotrigger = true;
        m.cotrigger = first;
        m.trigger = second;
    } else {
        m.has_cotrigger = false;
        m.trigger = first;
    }

    if (pos >= t.size() || t[pos] != '>') return false;
    ++pos;
    if (pos >= t.size()) return false;

    while (pos < t.size()) {
        std::string tok;
        if (!parse_braced(t, &pos, &tok)) return false;
        if (tok.find('[') != std::string::npos || tok.find(']') != std::string::npos) return false;
        m.tokens.push_back(tok);
    }
    if (m.tokens.empty()) return false;
    if (out) *out = m;
    return true;
}

bool adv360_is_macro_special_token(const std::string &token) {
    if (token.size() < 2) return false;
    char c = token[0];
    if (c == 's' || c == 'x' || c == 'd') {
        // "s5", "x2", "d100", "dran": first char plus digits (or "ran" for d).
        if (token == "dran") return true;
        for (size_t i = 1; i < token.size(); ++i) {
            if (token[i] < '0' || token[i] > '9') return false;
        }
        return true;
    }
    if (c == '-' || c == '+') {
        return token.size() >= 2;
    }
    return false;
}

std::string adv360_format_remap(const std::string &position, const std::string &action) {
    return "[" + position + "]>[" + action + "]";
}

std::string adv360_format_taphold(const std::string &position, const std::string &tap,
                                  int ms, const std::string &hold) {
    // Caller validates range; clamp is deliberately absent so a bad caller cannot silently
    // produce a different binding.
    std::string out = "[" + position + "]>[" + tap + "][t&h";
    // Avoid std::ostringstream/iostreams; format decimal manually.
    int v = ms;
    if (v < 0) v = 0;
    char digits[16];
    int n = 0;
    do {
        digits[n++] = static_cast<char>('0' + (v % 10));
        v /= 10;
    } while (v > 0 && n < static_cast<int>(sizeof(digits)));
    while (n > 0) out.push_back(digits[--n]);
    out += "][" + hold + "]";
    return out;
}

std::string adv360_format_macro(const std::string &trigger,
                                const std::string &cotrigger,
                                const std::vector<std::string> &tokens) {
    std::string out;
    if (!cotrigger.empty()) out += "{" + cotrigger + "}";
    out += "{" + trigger + "}>";
    for (size_t i = 0; i < tokens.size(); ++i) {
        out += "{" + tokens[i] + "}";
    }
    return out;
}

bool Adv360Layout::find_layer_header(int layer, size_t *header_index) const {
    for (size_t i = 0; i < lines_.size(); ++i) {
        if (lines_[i].entry.kind == ADV360_ENTRY_HEADER && lines_[i].entry.layer == layer) {
            if (header_index) *header_index = i;
            return true;
        }
    }
    return false;
}

bool Adv360Layout::find_effective_binding(int layer, const std::string &position,
                                          size_t *line_index) const {
    const std::string want = ascii_lower(position);
    int current = -1;
    bool found = false;
    size_t found_idx = 0;
    for (size_t i = 0; i < lines_.size(); ++i) {
        const Adv360Entry &e = lines_[i].entry;
        if (e.kind == ADV360_ENTRY_HEADER) {
            current = e.layer;
            continue;
        }
        if (current != layer) continue;
        if (e.disabled) continue;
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

Error Adv360Layout::append_in_layer(int layer, const std::string &text) {
    size_t header = 0;
    if (!find_layer_header(layer, &header)) {
        doc_.append_line(adv360_layer_header(layer));
        doc_.append_line(text);
        rebuild_from_doc();
        return Error();
    }
    size_t end = lines_.size();
    for (size_t i = header + 1; i < lines_.size(); ++i) {
        if (lines_[i].entry.kind == ADV360_ENTRY_HEADER) {
            end = i;
            break;
        }
    }
    size_t insert_at = header + 1;
    for (size_t i = header + 1; i < end; ++i) {
        if (lines_[i].entry.kind != ADV360_ENTRY_BLANK) insert_at = i + 1;
    }
    doc_.insert_line(insert_at, text);
    rebuild_from_doc();
    return Error();
}

Error Adv360Layout::set_remap(int layer, const std::string &position,
                              const std::string &action) {
    if (layer < 0 || layer >= ADV360_LAYER_COUNT) {
        return make_error(ERR_INVALID_ARGUMENT, "invalid layer");
    }
    if (!adv360_is_position(position)) {
        return make_error(ERR_INVALID_ARGUMENT, "unknown position", 0, position);
    }
    if (!adv360_is_programmable_position(position)) {
        return make_error(ERR_INVALID_ARGUMENT, "position is not programmable", 0, position);
    }
    if (!adv360_is_action(action)) {
        return make_error(ERR_INVALID_ARGUMENT, "unknown action token", 0, action);
    }
    const std::string line_text = adv360_format_remap(ascii_lower(position), ascii_lower(action));
    size_t idx = 0;
    if (find_effective_binding(layer, position, &idx)) {
        doc_.replace_line_text(idx, line_text);
        rebuild_from_doc();
        return Error();
    }
    return append_in_layer(layer, line_text);
}

Error Adv360Layout::set_taphold(int layer, const std::string &position, const std::string &tap,
                                int ms, const std::string &hold) {
    if (layer < 0 || layer >= ADV360_LAYER_COUNT) {
        return make_error(ERR_INVALID_ARGUMENT, "invalid layer");
    }
    if (!adv360_is_position(position) || !adv360_is_programmable_position(position)) {
        return make_error(ERR_INVALID_ARGUMENT, "invalid or non-programmable position", 0,
                          position);
    }
    if (!adv360_is_action(tap) || !adv360_is_action(hold)) {
        return make_error(ERR_INVALID_ARGUMENT, "unknown action token in tap-and-hold");
    }
    if (ms < ADV360_TAPHOLD_MS_MIN || ms > ADV360_TAPHOLD_MS_MAX) {
        return make_error(ERR_INVALID_ARGUMENT, "tap-and-hold threshold out of range 1..999");
    }
    const std::string line_text =
        adv360_format_taphold(ascii_lower(position), ascii_lower(tap), ms, ascii_lower(hold));
    size_t idx = 0;
    if (find_effective_binding(layer, position, &idx)) {
        doc_.replace_line_text(idx, line_text);
        rebuild_from_doc();
        return Error();
    }
    return append_in_layer(layer, line_text);
}

Error Adv360Layout::set_macro(int layer, const std::string &trigger,
                              const std::string &cotrigger,
                              const std::vector<std::string> &tokens) {
    if (layer < 0 || layer >= ADV360_LAYER_COUNT) {
        return make_error(ERR_INVALID_ARGUMENT, "invalid layer");
    }
    if (trigger.empty() || trigger.find_first_of("{}[]") != std::string::npos) {
        return make_error(ERR_INVALID_ARGUMENT, "invalid macro trigger");
    }
    if (!cotrigger.empty() && cotrigger.find_first_of("{}[]") != std::string::npos) {
        return make_error(ERR_INVALID_ARGUMENT, "invalid macro co-trigger");
    }
    if (tokens.empty()) {
        return make_error(ERR_INVALID_ARGUMENT, "macro needs at least one token");
    }
    for (size_t i = 0; i < tokens.size(); ++i) {
        if (tokens[i].empty() || tokens[i].find_first_of("{}[]") != std::string::npos) {
            return make_error(ERR_INVALID_ARGUMENT, "invalid macro token", 0, tokens[i]);
        }
    }
    const std::string line_text = adv360_format_macro(
        ascii_lower(trigger), ascii_lower(cotrigger), tokens);

    const std::string want_trigger = ascii_lower(trigger);
    const std::string want_co = ascii_lower(cotrigger);
    int current = -1;
    size_t found = lines_.size();
    bool exists = false;
    for (size_t i = 0; i < lines_.size(); ++i) {
        const Adv360Entry &e = lines_[i].entry;
        if (e.kind == ADV360_ENTRY_HEADER) {
            current = e.layer;
            continue;
        }
        if (current != layer || e.disabled || e.kind != ADV360_ENTRY_MACRO) continue;
        std::string co = e.macro.has_cotrigger ? ascii_lower(e.macro.cotrigger) : std::string();
        if (ascii_lower(e.macro.trigger) == want_trigger && co == want_co) {
            exists = true;
            found = i;
        }
    }
    if (exists) {
        doc_.replace_line_text(found, line_text);
        rebuild_from_doc();
        return Error();
    }
    return append_in_layer(layer, line_text);
}

Error Adv360Layout::disable_binding(int layer, const std::string &position) {
    if (layer < 0 || layer >= ADV360_LAYER_COUNT) {
        return make_error(ERR_INVALID_ARGUMENT, "invalid layer");
    }
    size_t idx = 0;
    if (!find_effective_binding(layer, position, &idx)) {
        return make_error(ERR_NOT_FOUND, "no enabled binding for position", 0, position);
    }
    doc_.prepend_to_line_text(idx, "*");
    rebuild_from_doc();
    return Error();
}

Error Adv360Layout::disable_macro(int layer, const std::string &trigger,
                                  const std::string &cotrigger) {
    if (layer < 0 || layer >= ADV360_LAYER_COUNT) {
        return make_error(ERR_INVALID_ARGUMENT, "invalid layer");
    }
    const std::string want_trigger = ascii_lower(trigger);
    const std::string want_co = ascii_lower(cotrigger);
    int current = -1;
    size_t found = lines_.size();
    bool exists = false;
    for (size_t i = 0; i < lines_.size(); ++i) {
        const Adv360Entry &e = lines_[i].entry;
        if (e.kind == ADV360_ENTRY_HEADER) {
            current = e.layer;
            continue;
        }
        if (current != layer || e.disabled || e.kind != ADV360_ENTRY_MACRO) continue;
        std::string co = e.macro.has_cotrigger ? ascii_lower(e.macro.cotrigger) : std::string();
        if (ascii_lower(e.macro.trigger) == want_trigger && co == want_co) {
            exists = true;
            found = i;
        }
    }
    if (!exists) return make_error(ERR_NOT_FOUND, "no enabled macro for trigger", 0, trigger);
    doc_.prepend_to_line_text(found, "*");
    rebuild_from_doc();
    return Error();
}

int Adv360Layout::enabled_macro_count(int layer) const {
    int current = -1;
    int count = 0;
    for (size_t i = 0; i < lines_.size(); ++i) {
        const Adv360Entry &e = lines_[i].entry;
        if (e.kind == ADV360_ENTRY_HEADER) {
            current = e.layer;
            continue;
        }
        if (current == layer && !e.disabled && e.kind == ADV360_ENTRY_MACRO) ++count;
    }
    return count;
}

int Adv360Layout::enabled_macro_count_all() const {
    int count = 0;
    for (int layer = 0; layer < ADV360_LAYER_COUNT; ++layer) {
        count += enabled_macro_count(layer);
    }
    return count;
}

} // namespace kinesis
