// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_LEGACY_FORMAT_H
#define KINESIS_LEGACY_FORMAT_H

#include <string>
#include <vector>

#include "adv360_layout.h"
#include "adv360_validate.h"
#include "error.h"
#include "family_catalog.h"
#include "line_document.h"

namespace kinesis {

enum LegacyDialect {
    LEGACY_DIALECT_FS = 0,   // Freestyle Pro/Edge/Edge RGB/TKO: "fn " keypad prefix
    LEGACY_DIALECT_ADV2 = 1  // Advantage2: "kp-" prefix inside [position]/brace
};

struct LegacyLine {
    RawLine raw;
    Adv360Entry entry;
    std::vector<std::string> cotriggers; // macro co-triggers before the trigger (marker removed)
    LegacyLine() : entry_layer(0) {}
    int entry_layer; // 0 top/base, 1 keypad/fn
};

// Advantage2 / Freestyle / TKO layout file. With a family catalog (official app data) the
// layer of Advantage2 keypad-exception keys and the written form of new lines match the
// official SmartSet app; without one only syntax is checked.
class LegacyLayout {
public:
    LegacyLayout();

    static LegacyLayout parse(const std::string &bytes, LegacyDialect dialect,
                              const FamilyDef *family = 0, int layer_base = 0);
    LegacyDialect dialect() const { return dialect_; }
    const FamilyDef *family() const { return family_; }
    int layer_base() const { return layer_base_; }
    std::string serialize() const;

    size_t line_count() const { return lines_.size(); }
    const LegacyLine &line(size_t index) const { return lines_[index]; }
    bool find_effective_binding(int layer, const std::string &position,
                                size_t *line_index) const;
    bool find_effective_macro(int layer, const std::string &trigger, size_t *line_index) const;
    Error set_remap(int layer, const std::string &position, const std::string &action);
    Error set_taphold(int layer, const std::string &position, const std::string &tap, int ms,
                      const std::string &hold);
    Error set_macro(int layer, const std::vector<std::string> &cotriggers,
                    const std::string &trigger, const std::vector<std::string> &tokens);
    // Reset = remove the key's lines so it falls back to its default, as the official apps do
    // (they never write a line for a default key). Disable = set_remap(..., "null").
    Error reset_binding(int layer, const std::string &position);
    Error reset_macro(int layer, const std::vector<std::string> &cotriggers,
                      const std::string &trigger);

private:
    LegacyDialect dialect_;
    const FamilyDef *family_;
    int layer_base_;
    LineDocument doc_;
    std::vector<LegacyLine> lines_;
    void rebuild();
    LegacyLine parse_line(const std::string &text) const;
    std::string marked(int layer, const std::string &token, char open) const;
    std::string line_prefix(int layer) const;
    Error check_position(int layer, const std::string &position) const;
    Error check_action(const std::string &action) const;
    std::string canon_position(int layer, const std::string &position) const;
    bool find_macro_exact(int layer, const std::vector<std::string> &cotriggers,
                          const std::string &trigger, size_t *line_index) const;
    Error check_taphold_rules(int layer, const std::string &position) const;
    int count_tapholds() const;
};

// Per-layout limits from the official apps and manuals (0 = no documented hard limit).
struct LegacyLimits {
    int max_macros;          // error above this
    int soft_max_macros;     // warning above this (e.g. Freestyle firmware before 1.0.340: 24)
    int max_macro_keys;      // per macro (official: ~300)
    int max_total_macro_keys; // per layout (official: 7200)
    int max_tapholds;        // per layout (official: 10)
    int taphold_min;
    int taphold_max;
    LegacyLimits()
        : max_macros(0), soft_max_macros(0), max_macro_keys(0), max_total_macro_keys(0),
          max_tapholds(0), taphold_min(1), taphold_max(999) {}
};
LegacyLimits legacy_limits_for(const std::string &family_id);

// One key of a macro or pedal body ("-lctrl", "a", "d100", "dran"): an action the family's
// official app knows, with at most one press (-) or release (+) prefix. Speed/repeat tokens
// are not keys; LegacyLayout::set_macro accepts them only in front.
Error check_legacy_macro_key(const FamilyDef *family, const std::string &token);
bool legacy_is_delay_token(const std::string &token); // d001..d999, dran

// Unknown tokens in existing lines are warnings: the official app keeps such lines verbatim;
// edits through LegacyLayout refuse them.
void validate_legacy_layout(const LegacyLayout &layout, const LegacyLimits &limits,
                            ValidationReport *report);

struct LegacyLedLine {
    RawLine raw;
    bool valid;
    bool disabled;
    int layer;
    LegacyLedLine() : valid(false), disabled(false), layer(0) {}
};

class LegacyLedFile {
public:
    static LegacyLedFile parse(const std::string &bytes);
    std::string serialize() const;
    size_t line_count() const { return lines_.size(); }
    const LegacyLedLine &line(size_t index) const { return lines_[index]; }
    void validate(ValidationReport *report) const;

private:
    LineDocument doc_;
    std::vector<LegacyLedLine> lines_;
};

struct PedalLine {
    RawLine raw;
    bool valid;
    bool disabled;
    bool multi;
    std::string pedal;
    std::string body;
    PedalLine() : valid(false), disabled(false), multi(false) {}
};

class Se2PedalsFile {
public:
    static Se2PedalsFile parse(const std::string &bytes);
    std::string serialize() const;
    size_t line_count() const { return lines_.size(); }
    const PedalLine &line(size_t index) const { return lines_[index]; }
    Error set_pedal(const std::string &pedal, bool multi, const std::string &body);
    // With a family catalog, action tokens in pedal bodies are checked (warnings).
    void validate(ValidationReport *report, const FamilyDef *family = 0) const;

private:
    LineDocument doc_;
    std::vector<PedalLine> lines_;
    void rebuild();
};

class LegacySettings {
public:
    static LegacySettings parse(const std::string &bytes);
    std::string serialize() const;
    bool get(const std::string &key, std::string *value) const;
    Error patch(const std::string &key, const std::string &value);

private:
    LineDocument doc_;
    struct Kv {
        std::string key;
        std::string value;
        size_t line;
    };
    std::vector<Kv> values_;
    void rebuild();
};

} // namespace kinesis

#endif
