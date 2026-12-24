// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_ADV360_LAYOUT_H
#define KINESIS_ADV360_LAYOUT_H

#include <cstddef>
#include <string>
#include <vector>

#include "error.h"
#include "line_document.h"

namespace kinesis {

struct Adv360TapHold {
    std::string position;
    std::string tap;
    std::string hold;
    int ms;

    Adv360TapHold() : ms(0) {}
};

struct Adv360Macro {
    std::string trigger;
    std::string cotrigger;
    bool has_cotrigger;
    std::vector<std::string> tokens;

    Adv360Macro() : has_cotrigger(false) {}
};

enum Adv360EntryKind {
    ADV360_ENTRY_BLANK = 0,
    ADV360_ENTRY_HEADER,
    ADV360_ENTRY_REMAP,
    ADV360_ENTRY_TAPHOLD,
    ADV360_ENTRY_MACRO,
    ADV360_ENTRY_UNPARSED
};

struct Adv360Entry {
    Adv360EntryKind kind;
    bool disabled;

    // header
    int layer;

    // remap / tap-hold
    std::string position;
    std::string action;

    // tap-hold
    Adv360TapHold taphold;

    // macro
    Adv360Macro macro;

    Adv360Entry() : kind(ADV360_ENTRY_BLANK), disabled(false), layer(-1) {}
};

struct Adv360LayoutLine {
    RawLine raw;
    Adv360Entry entry;
};

// Parsed layout file. All edits preserve untouched lines byte-for-byte.
class Adv360Layout {
public:
    Adv360Layout();

    static Adv360Layout parse(const std::string &bytes);
    std::string serialize() const;

    size_t line_count() const { return lines_.size(); }
    const Adv360LayoutLine &line(size_t index) const { return lines_[index]; }
    const std::vector<Adv360LayoutLine> &lines() const { return lines_; }

    // Effective (last enabled) remap/tap-hold binding for a position within a layer.
    bool find_effective_binding(int layer, const std::string &position,
                                size_t *line_index) const;
    std::vector<Adv360Macro> macros_on(int layer, const std::string &trigger) const; // enabled ones

    // Editing operations. On success the in-memory document is updated; untouched lines keep
    // their exact bytes and EOL.
    Error set_remap(int layer, const std::string &position, const std::string &action);
    Error set_taphold(int layer, const std::string &position, const std::string &tap,
                      int ms, const std::string &hold);
    Error set_macro(int layer, const std::string &trigger, const std::string &cotrigger,
                    const std::vector<std::string> &tokens);
    // Back to the default: every line for the key becomes a '*' comment, so its text survives.
    Error reset_binding(int layer, const std::string &position);
    Error reset_macro(int layer, const std::string &trigger, const std::string &cotrigger);

    // Diagnostics helpers.
    int enabled_macro_count(int layer) const;
    int enabled_macro_count_all() const;

private:
    LineDocument doc_;
    std::vector<Adv360LayoutLine> lines_;

    void rebuild_from_doc();
    Adv360Entry parse_entry(const std::string &text) const;
    Error append_in_layer(int layer, const std::string &text);
    // Enabled bindings (or macros) for a key in a layer, in file order; the last one is in effect.
    std::vector<size_t> active_lines(int layer, bool macros, const std::string &key,
                                     const std::string &cotrigger) const;
    void comment_out(const std::vector<size_t> &indexes);
    bool find_layer_header(int layer, size_t *header_index) const;
};

// Grammar helpers exposed for validation/tests.
bool adv360_parse_remap_text(const std::string &text, std::string *position,
                             std::string *action);
bool adv360_parse_taphold_text(const std::string &text, Adv360TapHold *out);
bool adv360_parse_macro_text(const std::string &text, Adv360Macro *out);
// Speed {sN}, repeat {xN}, delay {dN}/{dran} and press/release {-x}/{+x} are not keystrokes:
// the Programming Guide's 500-keystrokes-per-macro limit counts only plain keys.
bool adv360_is_macro_special_token(const std::string &token);
std::string adv360_format_remap(const std::string &position, const std::string &action);
std::string adv360_format_taphold(const std::string &position, const std::string &tap,
                                  int ms, const std::string &hold);
std::string adv360_entry_text(const Adv360Entry &e); // the line as written, "" for other kinds
std::string adv360_format_macro(const std::string &trigger,
                                const std::string &cotrigger,
                                const std::vector<std::string> &tokens);

} // namespace kinesis

#endif
