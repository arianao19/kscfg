// SPDX-License-Identifier: GPL-3.0-or-later
#include "zmk_edit.h"

#include <cstdlib>

#include "adv360_catalog.h"

namespace kinesis {

namespace {

const uint32_t kKeyboardPage = 0x07;
const uint32_t kConsumerPage = 0x0C;

std::string number(uint32_t value, uint32_t base) {
    std::string text;
    do {
        text.insert(text.begin(), "0123456789ABCDEF"[value % base]);
        value /= base;
    } while (value != 0);
    return base == 16 ? "0x" + text : text;
}

bool parse_number(const std::string &text, uint32_t *out) {
    const bool hex = text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
    const std::string digits = hex ? text.substr(2) : text;
    if (digits.empty() || digits.size() > (hex ? 8u : 9u) ||
        digits.find_first_not_of(hex ? "0123456789abcdefABCDEF" : "0123456789") != std::string::npos) {
        return false;
    }
    *out = static_cast<uint32_t>(std::strtoul(digits.c_str(), 0, hex ? 16 : 10));
    return true;
}

// ZMK packs a key as modifiers << 24 | HID page << 16 | HID usage.
bool action_usage(const Adv360ActionDef &action, uint32_t *out) {
    const std::string page = action.page;
    if (page != "Keyboard" && page != "Consumer") return false;
    uint32_t usage = 0;
    if (!parse_number(std::string("0x") + action.hid_usage, &usage) || usage == 0) return false;
    *out = (page == "Keyboard" ? kKeyboardPage : kConsumerPage) << 16 | usage;
    return true;
}

bool parse_key(const std::string &text, uint32_t *out) {
    const Adv360ActionDef *action = adv360_find_action(text);
    if (action) return action_usage(*action, out);
    const size_t plus = text.find('+');
    if (plus == std::string::npos) {
        return text.compare(0, 2, "0x") == 0 && parse_number(text, out) && (*out & 0xFFFF) != 0;
    }
    uint32_t modifier = 0;
    uint32_t key = 0;
    if (!parse_key(text.substr(0, plus), &modifier) || !parse_key(text.substr(plus + 1), &key)) return false;
    if (modifier < 0x700E0 || modifier > 0x700E7) return false;
    *out = key | 1u << (24 + (modifier - 0x700E0));
    return true;
}

std::string key_text(uint32_t key) {
    size_t count = 0;
    const Adv360ActionDef *actions = adv360_actions(&count);
    std::string modifiers;
    std::string token;
    for (uint32_t bit = 0; bit < 8; ++bit) {
        if (key >> (24 + bit) & 1) modifiers += key_text(0x700E0 + bit) + "+";
    }
    for (size_t i = 0; i < count && token.empty(); ++i) {
        uint32_t usage = 0;
        if (action_usage(actions[i], &usage) && usage == (key & 0xFFFFFF)) token = actions[i].token;
    }
    return token.empty() ? number(key, 16) : modifiers + token;
}

const ZmkLayer *layer_by_id(const ZmkKeymap &keymap, uint32_t id) {
    for (size_t i = 0; i < keymap.layers.size(); ++i) {
        if (keymap.layers[i].id == id) return &keymap.layers[i];
    }
    return 0;
}

std::string layer_text(const ZmkLayer &layer) {
    return layer.name.empty() ? number(layer.id, 10) : printable(layer.name);
}

bool in_range(const ZmkParam &p, uint32_t value) {
    const int32_t v = static_cast<int32_t>(value);
    return v >= p.min && v <= p.max;
}

bool show_value(const std::vector<ZmkParam> &allowed, uint32_t value, const ZmkKeymap &keymap, std::string *out) {
    out->clear();
    if (allowed.empty()) return value == 0;
    for (size_t i = 0; i < allowed.size(); ++i) {
        const ZmkParam &p = allowed[i];
        const ZmkLayer *layer = p.kind == ZmkParam::LAYER ? layer_by_id(keymap, value) : 0;
        if (p.kind == ZmkParam::NIL && value == 0) return true;
        if (p.kind == ZmkParam::CONSTANT && value == p.constant) *out = printable(p.name);
        else if (p.kind == ZmkParam::RANGE && in_range(p, value)) *out = number(value, 10);
        else if (p.kind == ZmkParam::HID_USAGE && value != 0) *out = key_text(value);
        else if (layer) *out = layer_text(*layer);
        if (!out->empty()) return true;
    }
    return false;
}

bool read_value(const std::vector<ZmkParam> &allowed, const std::string &text, const ZmkKeymap &keymap,
                uint32_t *out) {
    *out = 0;
    if (allowed.empty()) return text.empty();
    for (size_t i = 0; i < allowed.size(); ++i) {
        const ZmkParam &p = allowed[i];
        uint32_t value = 0;
        const bool is_number = parse_number(text, &value);
        size_t index = 0;
        if (p.kind == ZmkParam::NIL) {
            if (text.empty()) return true;
        } else if (p.kind == ZmkParam::CONSTANT) {
            if ((is_number && value == p.constant) || (!text.empty() && ascii_lower(text) == ascii_lower(p.name))) {
                *out = p.constant;
                return true;
            }
        } else if (p.kind == ZmkParam::RANGE) {
            if (is_number && in_range(p, value)) {
                *out = value;
                return true;
            }
        } else if (p.kind == ZmkParam::HID_USAGE) {
            if (parse_key(text, out)) return true;
        } else if (zmk_find_layer(keymap, text, &index).ok()) {
            *out = keymap.layers[index].id;
            return true;
        }
    }
    return false;
}

std::string describe_allowed(const std::vector<ZmkParam> &allowed) {
    std::string out;
    for (size_t i = 0; i < allowed.size(); ++i) {
        const ZmkParam &p = allowed[i];
        if (p.kind == ZmkParam::NIL) continue;
        if (!out.empty()) out += " | ";
        if (p.kind == ZmkParam::CONSTANT) out += "\"" + printable(p.name) + "\"";
        else if (p.kind == ZmkParam::HID_USAGE) out += "KEY";
        else if (p.kind == ZmkParam::LAYER) out += "LAYER";
        else out += format_uint(p.min) + ".." + format_uint(p.max);
    }
    return out;
}

} // namespace

std::string zmk_describe_binding(const ZmkBinding &binding, const std::vector<ZmkBehavior> &behaviors,
                                 const ZmkKeymap &keymap) {
    std::string name = "behavior " + number(static_cast<uint32_t>(binding.behavior_id), 10);
    for (size_t b = 0; b < behaviors.size(); ++b) {
        if (behaviors[b].id != static_cast<uint32_t>(binding.behavior_id)) continue;
        if (!behaviors[b].name.empty()) name = printable(behaviors[b].name);
        const std::vector<ZmkParamSet> &sets = behaviors[b].sets;
        for (size_t s = 0; s < sets.size(); ++s) {
            std::string first;
            std::string second;
            if (!show_value(sets[s].param1, binding.param1, keymap, &first) ||
                !show_value(sets[s].param2, binding.param2, keymap, &second)) {
                continue;
            }
            return name + (first.empty() ? "" : " " + first) + (second.empty() ? "" : " " + second);
        }
    }
    if (binding.param1 != 0 || binding.param2 != 0) name += " " + number(binding.param1, 16);
    if (binding.param2 != 0) name += " " + number(binding.param2, 16);
    return name;
}

std::vector<std::string> zmk_describe_parameters(const ZmkBehavior &behavior) {
    std::vector<std::string> out;
    for (size_t s = 0; s < behavior.sets.size(); ++s) {
        const std::string first = describe_allowed(behavior.sets[s].param1);
        const std::string second = describe_allowed(behavior.sets[s].param2);
        if (!first.empty()) out.push_back("param1: " + first + (second.empty() ? "" : "; param2: " + second));
    }
    return out;
}

Error zmk_make_binding(const std::vector<ZmkBehavior> &behaviors, const ZmkKeymap &keymap,
                       const std::string &behavior, const std::string &param1, const std::string &param2,
                       ZmkBinding *out) {
    const ZmkBehavior *found = 0;
    uint32_t id = 0;
    const bool by_id = parse_number(behavior, &id);
    for (size_t i = 0; i < behaviors.size(); ++i) {
        if (by_id ? behaviors[i].id != id : ascii_lower(behaviors[i].name) != ascii_lower(behavior)) continue;
        if (found) return make_error(ERR_VALIDATION, "several behaviors have this name; use the ID", 0, behavior);
        found = &behaviors[i];
    }
    if (!found) return make_error(ERR_NOT_FOUND, "keyboard has no such behavior", 0, behavior);
    ZmkBinding b;
    b.behavior_id = static_cast<int32_t>(found->id);
    bool fits = found->sets.empty() && param1.empty() && param2.empty();
    for (size_t s = 0; !fits && s < found->sets.size(); ++s) {
        fits = read_value(found->sets[s].param1, param1, keymap, &b.param1) &&
               read_value(found->sets[s].param2, param2, keymap, &b.param2);
    }
    if (!fits) {
        const std::vector<std::string> allowed = zmk_describe_parameters(*found);
        std::string detail;
        for (size_t i = 0; i < allowed.size(); ++i) detail += (i ? ", or " : "") + allowed[i];
        return make_error(ERR_VALIDATION, "parameters do not fit " + printable(found->name), 0,
                          detail.empty() ? "it takes none" : detail);
    }
    *out = b;
    return Error();
}

Error zmk_find_layer(const ZmkKeymap &keymap, const std::string &text, size_t *index) {
    uint32_t id = 0;
    const bool by_id = parse_number(text, &id);
    size_t matches = 0;
    // A name wins over an ID: a layer may be called "1".
    for (size_t i = 0; i < keymap.layers.size(); ++i) {
        if (text.empty() || ascii_lower(keymap.layers[i].name) != ascii_lower(text)) continue;
        *index = i;
        ++matches;
    }
    for (size_t i = 0; matches == 0 && by_id && i < keymap.layers.size(); ++i) {
        if (keymap.layers[i].id != id) continue;
        *index = i;
        ++matches;
    }
    if (matches == 1) return Error();
    return make_error(ERR_NOT_FOUND, matches ? "several layers have this name; use the ID" : "keyboard has no such layer",
                      0, text);
}

bool zmk_same_binding(const ZmkBinding &a, const ZmkBinding &b) {
    return a.behavior_id == b.behavior_id && a.param1 == b.param1 && a.param2 == b.param2;
}

namespace {
Error expect_binding(ZmkRpc *rpc, uint32_t layer_id, int position, const ZmkBinding &want, const Error &otherwise) {
    ZmkKeymap now;
    const Error e = rpc->get_keymap(&now);
    if (!e.ok()) return e;
    const ZmkLayer *layer = layer_by_id(now, layer_id);
    const size_t at = static_cast<size_t>(position);
    if (!layer || at >= layer->bindings.size() || !zmk_same_binding(layer->bindings[at], want)) return otherwise;
    return Error();
}
} // namespace

Error zmk_write_binding(ZmkRpc *rpc, uint32_t layer_id, int position, const ZmkBinding &old,
                        const ZmkBinding &binding) {
    // Not a reason to refuse: ZMK firmware with reserved layers reports this until its first save.
    bool unsaved = false;
    Error e = rpc->check_unsaved_changes(&unsaved);
    if (e.ok()) {
        e = expect_binding(rpc, layer_id, position, old,
                           make_error(ERR_CONFLICT, "the key was changed by another program; look again"));
    }
    if (!e.ok()) return e;
    e = rpc->set_layer_binding(layer_id, position, binding, 0);
    if (e.ok()) {
        e = expect_binding(rpc, layer_id, position, binding, make_error(ERR_IO, "keyboard did not take the change"));
    }
    if (e.ok()) e = rpc->save_changes(0, 0);
    if (e.ok()) return e;
    // Discarding would also drop unsaved work that is not ours, so then only this key goes back.
    bool discarded = false;
    const Error undo = unsaved ? rpc->set_layer_binding(layer_id, position, old, 0) : rpc->discard_changes(&discarded);
    if (!undo.ok() || (!unsaved && !discarded)) {
        e.message += "; the old key could not be put back, restart the keyboard to get it";
    }
    return e;
}

} // namespace kinesis
