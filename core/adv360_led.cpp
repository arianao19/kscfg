// SPDX-License-Identifier: GPL-3.0-or-later
#include "adv360_led.h"

#include "adv360_catalog.h"

namespace kinesis {

namespace {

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

int indicator_from_token(const std::string &tok) {
    std::string t = ascii_lower(tok);
    if (t.size() != 4 || t.substr(0, 3) != "ind") return -1;
    char c = t[3];
    if (c < '1' || c > '6') return -1;
    return c - '1';
}

} // namespace

Adv360LedFile::Adv360LedFile() {}

Adv360LedFile Adv360LedFile::parse(const std::string &bytes) {
    Adv360LedFile f;
    f.doc_ = LineDocument::parse(bytes);
    f.rebuild_from_doc();
    return f;
}

void Adv360LedFile::rebuild_from_doc() {
    lines_.clear();
    lines_.reserve(doc_.line_count());
    for (size_t i = 0; i < doc_.line_count(); ++i) {
        Adv360LedLine l;
        l.raw = doc_.line(i);
        l.entry = parse_entry(l.raw.text);
        lines_.push_back(l);
    }
}

std::string Adv360LedFile::serialize() const {
    return doc_.serialize();
}

Adv360LedEntry Adv360LedFile::parse_entry(const std::string &text) const {
    Adv360LedEntry e;
    std::string t = ascii_trim(text);
    if (t.empty()) {
        e.kind = Adv360LedEntry::BLANK;
        return e;
    }
    if (t[0] == '*') {
        e.disabled = true;
        const size_t body = t.find_first_not_of("* \t");
        if (body == std::string::npos) {
            e.kind = Adv360LedEntry::BLANK;
            return e;
        }
        t = t.substr(body);
    }
    Adv360LedEntry parsed;
    if (adv360_parse_led_text(t, &parsed)) {
        parsed.disabled = e.disabled;
        return parsed;
    }
    e.kind = Adv360LedEntry::UNPARSED;
    return e;
}

bool adv360_parse_led_text(const std::string &text, Adv360LedEntry *out) {
    const std::string t = ascii_trim(text);
    size_t pos = 0;
    std::string ind_tok;
    if (!parse_bracket(t, &pos, &ind_tok)) return false;
    if (pos >= t.size() || t[pos] != '>') return false;
    ++pos;
    Adv360LedEntry e;
    e.kind = Adv360LedEntry::LED;
    e.indicator = indicator_from_token(ind_tok);
    if (e.indicator < 0) return false;
    if (!parse_bracket(t, &pos, &e.func)) return false;

    if (pos == t.size()) {
        // [batt] and [null] have no color suffix in official output.
        e.has_rgb = false;
        if (out) *out = e;
        return true;
    }

    std::string rs;
    std::string gs;
    std::string bs;
    if (!parse_bracket(t, &pos, &rs)) return false;
    if (!parse_bracket(t, &pos, &gs)) return false;
    if (!parse_bracket(t, &pos, &bs)) return false;
    if (pos != t.size()) return false;
    int r = 0;
    int g = 0;
    int b = 0;
    if (!parse_uint(rs, &r) || !parse_uint(gs, &g) || !parse_uint(bs, &b)) return false;
    if (r > 255 || g > 255 || b > 255) return false;
    e.has_rgb = true;
    e.r = r;
    e.g = g;
    e.b = b;
    if (out) *out = e;
    return true;
}

bool adv360_is_led_func(const std::string &func) {
    const std::string f = ascii_lower(func);
    return f == "nkro" || f == "sclk" || f == "nmlk" || f == "caps" || f == "prof" ||
           f == "batt" || f == "null" || f == "layd" || f == "layk" || f == "lay1" ||
           f == "lay2" || f == "lay3" || f == "lay" || f == "game";
}

std::string adv360_format_led(int indicator, const std::string &func, bool has_rgb,
                              int r, int g, int b) {
    if (indicator < 0 || indicator >= ADV360_INDICATOR_COUNT) return std::string();
    std::string out = "[IND";
    out.push_back(static_cast<char>('1' + indicator));
    out += "]>[" + ascii_lower(func) + "]";
    if (has_rgb) {
        out += "[" + format_uint(r) + "][" + format_uint(g) + "][" + format_uint(b) + "]";
    }
    return out;
}

Error Adv360LedFile::upsert_line(int indicator, const std::string &func, bool has_rgb,
                                 int r, int g, int b) {
    if (indicator < 0 || indicator >= ADV360_INDICATOR_COUNT) {
        return make_error(ERR_INVALID_ARGUMENT, "invalid indicator");
    }
    if (!adv360_is_led_func(func)) {
        return make_error(ERR_INVALID_ARGUMENT, "unknown LED function", 0, func);
    }
    if (has_rgb && (r < 0 || r > 255 || g < 0 || g > 255 || b < 0 || b > 255)) {
        return make_error(ERR_INVALID_ARGUMENT, "RGB component out of range 0..255");
    }
    const std::string f = ascii_lower(func);
    if (!has_rgb && f != "batt" && f != "null" && f != "game") {
        return make_error(ERR_INVALID_ARGUMENT, "this LED function needs an RGB color", 0, func);
    }
    std::string rendered = adv360_format_led(indicator, f, has_rgb, r, g, b);
    // Factory files spell "[ind"; keep the file's own spelling so lines stay uniform.
    for (size_t i = 0; i < lines_.size(); ++i) {
        if (lines_[i].raw.text.compare(0, 4, "[ind") == 0) {
            rendered.replace(1, 3, "ind");
            break;
        }
    }
    // An indicator has one function and the last line decides it (u_key_service.pas
    // GetFunctionToken). Only the per-layer colours lay* share an indicator, so every other
    // line for it goes; a leftover would override this one or come back later.
    const bool layer_colour = f.compare(0, 3, "lay") == 0;
    size_t at = lines_.size();
    for (size_t i = lines_.size(); i-- > 0;) {
        const Adv360LedEntry &e = lines_[i].entry;
        if (e.disabled || e.kind != Adv360LedEntry::LED || e.indicator != indicator) continue;
        const std::string other = ascii_lower(e.func);
        if (other != f && layer_colour && other.compare(0, 3, "lay") == 0) continue;
        if (at < lines_.size()) doc_.remove_line(at);
        at = i;
    }
    if (at < lines_.size()) doc_.replace_line_text(at, rendered);
    else doc_.append_line(rendered);
    rebuild_from_doc();
    return Error();
}

} // namespace kinesis
