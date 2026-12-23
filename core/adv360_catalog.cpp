// SPDX-License-Identifier: GPL-3.0-or-later
#include "adv360_catalog.h"

#include <cctype>

namespace kinesis {

#include "adv360_catalog_data.inc"

std::string ascii_lower(const std::string &s) {
    std::string out(s);
    for (size_t i = 0; i < out.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(out[i]);
        if (c >= 'A' && c <= 'Z') out[i] = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

std::string ascii_trim(const std::string &s) {
    size_t begin = 0;
    size_t end = s.size();
    while (begin < end) {
        unsigned char c = static_cast<unsigned char>(s[begin]);
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
        ++begin;
    }
    while (end > begin) {
        unsigned char c = static_cast<unsigned char>(s[end - 1]);
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
        --end;
    }
    return s.substr(begin, end - begin);
}

std::string printable(const std::string &s) {
    std::string out = s;
    for (size_t i = 0; i < out.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(out[i]);
        if (c < 32 || c == 127) out[i] = '?';
    }
    return out;
}

std::string format_uint(int value) {
    std::string out;
    do {
        out.insert(out.begin(), static_cast<char>('0' + value % 10));
        value /= 10;
    } while (value > 0);
    return out;
}

bool parse_uint(const std::string &s, int *out) {
    if (s.empty()) return false;
    int v = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        if (v > 100000) return false;
        v = v * 10 + (s[i] - '0');
    }
    *out = v;
    return true;
}

bool parse_rgb(const std::string &s, int *r, int *g, int *b) {
    size_t p1 = s.find(',');
    if (p1 == std::string::npos) return false;
    size_t p2 = s.find(',', p1 + 1);
    if (p2 == std::string::npos || s.find(',', p2 + 1) != std::string::npos) return false;
    int rv = 0, gv = 0, bv = 0;
    if (!parse_uint(ascii_trim(s.substr(0, p1)), &rv)) return false;
    if (!parse_uint(ascii_trim(s.substr(p1 + 1, p2 - p1 - 1)), &gv)) return false;
    if (!parse_uint(ascii_trim(s.substr(p2 + 1)), &bv)) return false;
    if (rv > 255 || gv > 255 || bv > 255) return false;
    *r = rv;
    *g = gv;
    *b = bv;
    return true;
}

bool split_tokens(const std::string &spec, std::vector<std::string> *out) {
    out->clear();
    size_t i = 0;
    while (i < spec.size()) {
        while (i < spec.size() && (spec[i] == ',' || spec[i] == ' ' || spec[i] == '\t')) ++i;
        if (spec.compare(i, 3, "{ }") == 0) { // official press/release marker
            out->push_back(" ");
            i += 3;
            continue;
        }
        size_t start = i;
        while (i < spec.size() && spec[i] != ',' && spec[i] != ' ' && spec[i] != '\t') ++i;
        if (i > start) {
            std::string tok = spec.substr(start, i - start);
            if (tok.size() >= 2 && tok[0] == '{' && tok[tok.size() - 1] == '}') {
                tok = tok.substr(1, tok.size() - 2);
            }
            if (tok.empty()) return false;
            out->push_back(tok);
        }
    }
    return !out->empty();
}

const Adv360PositionDef *adv360_positions(size_t *count) {
    if (count) *count = kAdv360PositionCount;
    return kAdv360Positions;
}

const Adv360ActionDef *adv360_actions(size_t *count) {
    if (count) *count = kAdv360ActionCount;
    return kAdv360Actions;
}

const Adv360PositionDef *adv360_find_position(const std::string &token) {
    const std::string key = ascii_lower(token);
    for (size_t i = 0; i < kAdv360PositionCount; ++i) {
        if (key == kAdv360Positions[i].token) return &kAdv360Positions[i];
    }
    return 0;
}

const Adv360ActionDef *adv360_find_action(const std::string &token) {
    const std::string key = ascii_lower(token);
    for (size_t i = 0; i < kAdv360ActionCount; ++i) {
        // Catalog keeps official mixed case (Defs/Deft); tokens match case-insensitively.
        if (key == ascii_lower(kAdv360Actions[i].token)) return &kAdv360Actions[i];
    }
    return 0;
}

bool adv360_is_position(const std::string &token) {
    return adv360_find_position(token) != 0;
}

bool adv360_is_action(const std::string &token) {
    return adv360_find_action(token) != 0;
}

bool adv360_is_programmable_position(const std::string &token) {
    const Adv360PositionDef *p = adv360_find_position(token);
    return p != 0 && p->programmable;
}

bool adv360_default_action(int layer, const std::string &position, std::string *action) {
    if (layer < 0 || layer >= ADV360_LAYER_COUNT) return false;
    const std::string key = ascii_lower(position);
    for (size_t i = 0; i < kAdv360DefaultCount; ++i) {
        if (kAdv360Defaults[i].layer == layer &&
            key == kAdv360Defaults[i].position) {
            if (action) *action = kAdv360Defaults[i].action;
            return true;
        }
    }
    return false;
}

const char *adv360_layer_token(int layer) {
    switch (layer) {
    case 0: return "base";
    case 1: return "keypad";
    case 2: return "function1";
    case 3: return "function2";
    case 4: return "function3";
    default: return "";
    }
}

const char *adv360_layer_header(int layer) {
    switch (layer) {
    case 0: return "<base>";
    case 1: return "<keypad>";
    case 2: return "<function1>";
    case 3: return "<function2>";
    case 4: return "<function3>";
    default: return "";
    }
}

int adv360_layer_from_name(const std::string &name) {
    const std::string key = ascii_lower(ascii_trim(name));
    if (key == "base") return 0;
    if (key == "kp" || key == "keypad") return 1;
    if (key == "fn1" || key == "function1") return 2;
    if (key == "fn2" || key == "function2") return 3;
    if (key == "fn3" || key == "function3") return 4;
    return -1;
}

int adv360_layer_from_header(const std::string &text) {
    const std::string t = ascii_trim(text);
    if (t.size() < 3 || t[0] != '<' || t[t.size() - 1] != '>') return -1;
    return adv360_layer_from_name(t.substr(1, t.size() - 2));
}

} // namespace kinesis
