// SPDX-License-Identifier: GPL-3.0-or-later
#include "adv360_layout.h"

#include <cstdlib>

#include "adv360_catalog.h"

namespace kinesis {

namespace {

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
    e.kind = ADV360_ENTRY_UNPARSED;
    if (t[0] == '*') {
        e.disabled = true;
        const size_t body = t.find_first_not_of("* \t");
        if (body == std::string::npos) {
            e.kind = ADV360_ENTRY_BLANK;
            return e;
        }
        t = t.substr(body);
    }

    int layer = adv360_layer_from_header(t);
    if (layer >= 0) {
        // The official loader only accepts a header that starts with '<', so "*<base>" is text.
        if (e.disabled) return e;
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
    if (!parse_uint(th_body.substr(3), &ms) || ms < ADV360_TAPHOLD_MS_MIN ||
        ms > ADV360_TAPHOLD_MS_MAX) {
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
    out += format_uint(ms < 0 ? 0 : ms);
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

std::string adv360_entry_text(const Adv360Entry &e) {
    if (e.kind == ADV360_ENTRY_REMAP) return adv360_format_remap(e.position, e.action);
    if (e.kind == ADV360_ENTRY_TAPHOLD) {
        return adv360_format_taphold(e.taphold.position, e.taphold.tap, e.taphold.ms, e.taphold.hold);
    }
    if (e.kind == ADV360_ENTRY_MACRO) {
        return adv360_format_macro(e.macro.trigger, e.macro.cotrigger, e.macro.tokens);
    }
    return std::string();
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

std::vector<size_t> Adv360Layout::active_lines(int layer, bool macros, const std::string &key,
                                               const std::string &cotrigger) const {
    const std::string want = ascii_lower(key);
    const std::string want_co = ascii_lower(cotrigger);
    std::vector<size_t> out;
    int current = -1;
    for (size_t i = 0; i < lines_.size(); ++i) {
        const Adv360Entry &e = lines_[i].entry;
        if (e.kind == ADV360_ENTRY_HEADER) current = e.layer;
        if (current != layer || e.disabled) continue;
        if (macros) {
            if (e.kind == ADV360_ENTRY_MACRO && ascii_lower(e.macro.trigger) == want &&
                ascii_lower(e.macro.cotrigger) == want_co) {
                out.push_back(i);
            }
        } else if (e.kind == ADV360_ENTRY_REMAP || e.kind == ADV360_ENTRY_TAPHOLD) {
            if (ascii_lower(e.position) == want) out.push_back(i);
        }
    }
    return out;
}

bool Adv360Layout::find_effective_binding(int layer, const std::string &position,
                                          size_t *line_index) const {
    const std::vector<size_t> found = active_lines(layer, false, position, "");
    if (found.empty()) return false;
    if (line_index) *line_index = found.back();
    return true;
}

std::vector<Adv360Macro> Adv360Layout::macros_on(int layer, const std::string &trigger) const {
    const std::string want = ascii_lower(trigger);
    std::vector<Adv360Macro> out;
    int current = -1;
    for (size_t i = 0; i < lines_.size(); ++i) {
        const Adv360Entry &e = lines_[i].entry;
        if (e.kind == ADV360_ENTRY_HEADER) current = e.layer;
        if (current == layer && !e.disabled && e.kind == ADV360_ENTRY_MACRO &&
            ascii_lower(e.macro.trigger) == want) {
            out.push_back(e.macro);
        }
    }
    return out;
}

// Every active line, so an older duplicate cannot take over (the last line wins).
void Adv360Layout::comment_out(const std::vector<size_t> &indexes) {
    for (size_t i = 0; i < indexes.size(); ++i) doc_.prepend_to_line_text(indexes[i], "*");
    rebuild_from_doc();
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

    const std::vector<size_t> found = active_lines(layer, true, trigger, cotrigger);
    if (!found.empty()) {
        doc_.replace_line_text(found.back(), line_text);
        rebuild_from_doc();
        return Error();
    }
    return append_in_layer(layer, line_text);
}

Error Adv360Layout::reset_binding(int layer, const std::string &position) {
    if (layer < 0 || layer >= ADV360_LAYER_COUNT) {
        return make_error(ERR_INVALID_ARGUMENT, "invalid layer");
    }
    const std::vector<size_t> found = active_lines(layer, false, position, "");
    if (found.empty()) {
        return make_error(ERR_NOT_FOUND, "no remap or tap-and-hold for position", 0, position);
    }
    comment_out(found);
    return Error();
}

Error Adv360Layout::reset_macro(int layer, const std::string &trigger,
                                  const std::string &cotrigger) {
    if (layer < 0 || layer >= ADV360_LAYER_COUNT) {
        return make_error(ERR_INVALID_ARGUMENT, "invalid layer");
    }
    const std::vector<size_t> found = active_lines(layer, true, trigger, cotrigger);
    if (found.empty()) return make_error(ERR_NOT_FOUND, "no macro with these triggers", 0, trigger);
    comment_out(found);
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
