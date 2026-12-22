// SPDX-License-Identifier: GPL-3.0-or-later
#include "adv360_led.h"

#include "adv360_catalog.h"

namespace kinesis {

namespace {

std::string format_uint(int value) {
    if (value < 0) return std::string();
    char digits[16];
    int n = 0;
    int v = value;
    do {
        digits[n++] = static_cast<char>('0' + (v % 10));
        v /= 10;
    } while (v > 0 && n < static_cast<int>(sizeof(digits)));
    std::string out;
    while (n > 0) out.push_back(digits[--n]);
    return out;
}

bool parse_int_bounded(const std::string &s, int min_v, int max_v, int *out) {
    if (s.empty()) return false;
    int v = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < '0' || c > '9') return false;
        if (v > 100000) return false;
        v = v * 10 + (c - '0');
    }
    if (v < min_v || v > max_v) return false;
    *out = v;
    return true;
}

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
        std::string rest = ascii_trim(t.substr(1));
        Adv360LedEntry inner = parse_entry(rest);
        inner.disabled = true;
        return inner;
    }
    Adv360LedEntry parsed;
    if (adv360_parse_led_text(t, &parsed)) return parsed;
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
    if (!parse_int_bounded(rs, 0, 255, &r)) return false;
    if (!parse_int_bounded(gs, 0, 255, &g)) return false;
    if (!parse_int_bounded(bs, 0, 255, &b)) return false;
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
    std::string rendered = adv360_format_led(indicator, f, has_rgb, r, g, b);
    // Factory files spell "[ind"; keep the file's own spelling so lines stay uniform.
    for (size_t i = 0; i < lines_.size(); ++i) {
        if (lines_[i].raw.text.compare(0, 4, "[ind") == 0) {
            rendered.replace(1, 3, "ind");
            break;
        }
    }
    for (size_t i = 0; i < lines_.size(); ++i) {
        const Adv360LedEntry &e = lines_[i].entry;
        if (!e.disabled && e.kind == Adv360LedEntry::LED && e.indicator == indicator &&
            ascii_lower(e.func) == f) {
            doc_.replace_line_text(i, rendered);
            rebuild_from_doc();
            return Error();
        }
    }
    doc_.append_line(rendered);
    rebuild_from_doc();
    return Error();
}

Error Adv360LedFile::disable_line(int indicator, const std::string &func) {
    const std::string f = ascii_lower(func);
    for (size_t i = lines_.size(); i > 0; --i) {
        const Adv360LedEntry &e = lines_[i - 1].entry;
        if (!e.disabled && e.kind == Adv360LedEntry::LED && e.indicator == indicator &&
            ascii_lower(e.func) == f) {
            doc_.prepend_to_line_text(i - 1, "*");
            rebuild_from_doc();
            return Error();
        }
    }
    return make_error(ERR_NOT_FOUND, "LED line not found");
}

} // namespace kinesis
