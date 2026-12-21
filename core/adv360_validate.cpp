// SPDX-License-Identifier: GPL-3.0-or-later
#include "adv360_validate.h"

#include "adv360_catalog.h"

namespace kinesis {

bool ValidationReport::has_errors() const {
    for (size_t i = 0; i < issues.size(); ++i) {
        if (issues[i].severity == SEV_ERROR) return true;
    }
    return false;
}

bool ValidationReport::has_warnings() const {
    for (size_t i = 0; i < issues.size(); ++i) {
        if (issues[i].severity == SEV_WARNING) return true;
    }
    return false;
}

int ValidationReport::count(ValidationSeverity severity) const {
    int n = 0;
    for (size_t i = 0; i < issues.size(); ++i) {
        if (issues[i].severity == severity) ++n;
    }
    return n;
}

void ValidationReport::add(ValidationSeverity severity, const std::string &code, int line,
                           const std::string &message) {
    ValidationIssue issue;
    issue.severity = severity;
    issue.code = code;
    issue.line = line;
    issue.message = message;
    issues.push_back(issue);
}

namespace {

bool digits_value(const std::string &s, int min_v, int max_v, int *out) {
    if (s.empty()) return false;
    int v = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        if (v > 100000) return false;
        v = v * 10 + (s[i] - '0');
    }
    if (v < min_v || v > max_v) return false;
    if (out) *out = v;
    return true;
}

bool is_known_trigger(const std::string &tok) {
    return adv360_is_action(tok) || adv360_is_position(tok);
}

bool action_is_layer_or_profile(const std::string &tok) {
    const Adv360ActionDef *a = adv360_find_action(tok);
    if (!a) return false;
    const std::string g = ascii_lower(a->group);
    return g == "layer" || g == "profile";
}

// Layer tokens end in 's' (shift: Defs, keys, fn1s..fn3s) or 't' (toggle).
bool action_is_layer_shift(const std::string &tok) {
    const Adv360ActionDef *a = adv360_find_action(tok);
    if (!a || ascii_lower(a->group) != "layer") return false;
    const std::string t = ascii_lower(a->token);
    return !t.empty() && t[t.size() - 1] == 's';
}

bool validate_macro_token(const std::string &tok, ValidationReport *report, int line) {
    const std::string t = ascii_lower(tok);
    if (t.size() >= 2 && t[0] == 's' && t[1] >= '0' && t[1] <= '9') {
        int v = 0;
        if (!digits_value(t.substr(1), ADV360_MACRO_SPEED_MIN, ADV360_MACRO_SPEED_MAX, &v)) {
            report->add(SEV_ERROR, "invalid-macro-speed", line,
                        "macro speed must be 1..9: {" + tok + "}");
            return false;
        }
        return true; // special, not a keystroke
    }
    if (t.size() >= 2 && t[0] == 'x' && t[1] >= '0' && t[1] <= '9') {
        int v = 0;
        if (!digits_value(t.substr(1), ADV360_MACRO_REPEAT_MIN, ADV360_MACRO_REPEAT_MAX, &v)) {
            report->add(SEV_ERROR, "invalid-macro-repeat", line,
                        "macro repeat must be 1..9: {" + tok + "}");
            return false;
        }
        return true;
    }
    if (t == "dran") return true;
    if (t.size() >= 2 && t[0] == 'd' && t[1] >= '0' && t[1] <= '9') {
        int v = 0;
        if (!digits_value(t.substr(1), 1, 999, &v)) {
            report->add(SEV_ERROR, "invalid-macro-delay", line,
                        "macro delay must be 1..999 ms: {" + tok + "}");
            return false;
        }
        return true;
    }
    if (t.size() >= 2 && (t[0] == '-' || t[0] == '+')) {
        const std::string target = t.substr(1);
        if (!adv360_is_action(target)) {
            report->add(SEV_ERROR, "unknown-action", line,
                        "unknown action in macro stroke: {" + tok + "}");
        }
        return true;
    }
    if (!adv360_is_action(tok)) {
        report->add(SEV_ERROR, "unknown-action", line,
                    "unknown action token in macro: {" + tok + "}");
        return false;
    }
    return false; // counts as a keystroke
}

} // namespace

void validate_adv360_layout(const Adv360Layout &layout, ValidationReport *report) {
    int current_layer = -1;
    int macro_count = 0;
    int total_macro_tokens = 0;
    bool saw_header = false;

    for (size_t i = 0; i < layout.line_count(); ++i) {
        const Adv360Entry &e = layout.line(i).entry;
        const int ln = static_cast<int>(i) + 1;

        if (e.kind == ADV360_ENTRY_BLANK) continue;

        if (e.kind == ADV360_ENTRY_HEADER) {
            saw_header = true;
            if (e.layer < 0 || e.layer >= ADV360_LAYER_COUNT) {
                report->add(SEV_WARNING, "unknown-layer-header", ln, "unknown layer header");
            } else {
                current_layer = e.layer;
            }
            continue;
        }

        if (e.kind == ADV360_ENTRY_UNPARSED) {
            report->add(SEV_WARNING, "unparsed-line", ln, "line is not a recognized directive");
            continue;
        }

        if (e.disabled) continue; // preserved text, not active firmware behavior

        if (current_layer < 0) {
            report->add(SEV_WARNING, "binding-without-layer", ln,
                        "binding appears before any layer header");
        }

        if (e.kind == ADV360_ENTRY_REMAP) {
            if (!adv360_is_position(e.position)) {
                report->add(SEV_ERROR, "unknown-position", ln,
                            "unknown position: " + e.position);
            } else if (!adv360_is_programmable_position(e.position)) {
                report->add(SEV_ERROR, "non-programmable-position", ln,
                            "position is not programmable: " + e.position);
            }
            if (!adv360_is_action(e.action)) {
                report->add(SEV_ERROR, "unknown-action", ln, "unknown action: " + e.action);
            }
            continue;
        }

        if (e.kind == ADV360_ENTRY_TAPHOLD) {
            if (!adv360_is_position(e.taphold.position)) {
                report->add(SEV_ERROR, "unknown-position", ln,
                            "unknown position: " + e.taphold.position);
            } else if (!adv360_is_programmable_position(e.taphold.position)) {
                report->add(SEV_ERROR, "non-programmable-position", ln,
                            "position is not programmable: " + e.taphold.position);
            }
            if (!adv360_is_action(e.taphold.tap)) {
                report->add(SEV_ERROR, "unknown-action", ln,
                            "unknown tap action: " + e.taphold.tap);
            } else if (action_is_layer_or_profile(e.taphold.tap)) {
                // Official app and docs allow it; not yet seen working on hardware.
                report->add(SEV_WARNING, "taphold-unverified", ln,
                            "layer/profile tap action not verified on hardware");
            }
            if (!adv360_is_action(e.taphold.hold)) {
                report->add(SEV_ERROR, "unknown-action", ln,
                            "unknown hold action: " + e.taphold.hold);
            } else if (action_is_layer_or_profile(e.taphold.hold) &&
                       !action_is_layer_shift(e.taphold.hold)) {
                // Layer-shift holds ([fn1s]/[fn2s]) verified on owner's fw 1.0.80; others not.
                report->add(SEV_WARNING, "taphold-unverified", ln,
                            "layer toggle/profile hold action not verified on hardware");
            }
            continue;
        }

        if (e.kind == ADV360_ENTRY_MACRO) {
            ++macro_count;
            if (macro_count > ADV360_MAX_MACROS) {
                report->add(SEV_ERROR, "too-many-macros", ln,
                            "more than 100 macros in layout file");
            }
            if (!is_known_trigger(e.macro.trigger)) {
                report->add(SEV_ERROR, "unknown-macro-trigger", ln,
                            "unknown macro trigger: " + e.macro.trigger);
            }
            if (e.macro.has_cotrigger && !is_known_trigger(e.macro.cotrigger)) {
                report->add(SEV_ERROR, "unknown-macro-cotrigger", ln,
                            "unknown macro co-trigger: " + e.macro.cotrigger);
            }
            int keystrokes = 0;
            total_macro_tokens += static_cast<int>(e.macro.tokens.size());
            for (size_t t = 0; t < e.macro.tokens.size(); ++t) {
                if (!validate_macro_token(e.macro.tokens[t], report, ln)) {
                    ++keystrokes;
                }
            }
            if (keystrokes > ADV360_MAX_KEYSTROKES_PER_MACRO) {
                report->add(SEV_ERROR, "macro-too-many-keystrokes", ln,
                            "macro exceeds 500 keystrokes");
            }
            if (total_macro_tokens > ADV360_MAX_TOTAL_MACRO_TOKENS) {
                report->add(SEV_ERROR, "too-many-macro-tokens", ln,
                            "layout exceeds 7200 total macro tokens");
            }
        }
    }

    if (!saw_header && layout.line_count() > 0) {
        report->add(SEV_WARNING, "no-layer-headers", 0,
                    "layout file contains no layer header");
    }
}

void validate_adv360_led(const Adv360LedFile &led, ValidationReport *report) {
    for (size_t i = 0; i < led.line_count(); ++i) {
        const Adv360LedEntry &e = led.line(i).entry;
        const int ln = static_cast<int>(i) + 1;
        if (e.kind == Adv360LedEntry::BLANK) continue;
        if (e.kind == Adv360LedEntry::UNPARSED) {
            report->add(SEV_WARNING, "unparsed-line", ln, "line is not a recognized LED directive");
            continue;
        }
        if (e.disabled) continue;
        if (!adv360_is_led_func(e.func)) {
            report->add(SEV_WARNING, "unknown-led-function", ln,
                        "unknown LED function: " + e.func);
            continue;
        }
        const std::string f = ascii_lower(e.func);
        if ((f == "batt" || f == "null") && e.has_rgb) {
            report->add(SEV_WARNING, "led-unexpected-color", ln,
                        "batt/null LED lines do not use colors");
        }
        if (f != "batt" && f != "null" && f != "game" && !e.has_rgb) {
            report->add(SEV_ERROR, "led-missing-color", ln,
                        "LED function requires RGB color: " + e.func);
        }
    }
}

void validate_adv360_settings(const Adv360Settings &settings, ValidationReport *report) {
    const char *user_keys[] = {"profile", "status", "lock"};
    for (size_t k = 0; k < 3; ++k) {
        std::string value;
        if (!settings.get(user_keys[k], &value)) continue;
        Error e = adv360_validate_user_setting(user_keys[k], value);
        if (!e.ok()) {
            report->add(SEV_WARNING, "invalid-setting", 0, e.message);
        }
    }
}

} // namespace kinesis
