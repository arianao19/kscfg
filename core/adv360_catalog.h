// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_ADV360_CATALOG_H
#define KINESIS_ADV360_CATALOG_H

#include <cstddef>
#include <string>
#include <vector>

namespace kinesis {

enum Adv360Half {
    Half_Left = 0,
    Half_Right,
    Half_Pedal
};

enum Adv360Block {
    Block_Main = 0,
    Block_Thumb,
    Block_Pedal
};

struct Adv360PositionDef {
    const char *token;
    const char *map_label;
    const char *keycap;
    Adv360Half half;
    Adv360Block block;
    int x;
    int y;
    int w;
    int h;
    bool programmable;
};

struct Adv360ActionDef {
    const char *token;
    const char *hid_usage;
    const char *page;
    const char *group;
    const char *description;
};

struct Adv360DefaultDef {
    int layer;
    const char *position;
    const char *action;
};

const Adv360PositionDef *adv360_positions(size_t *count);
const Adv360ActionDef *adv360_actions(size_t *count);

// Returns true only when a documented default exists for (layer, position); absent entries are
// uncertain by construction (for example the FS360 foot pedal defaults).
bool adv360_default_action(int layer, const std::string &position, std::string *action);

// Case-insensitive lookup; returns NULL when absent.
const Adv360PositionDef *adv360_find_position(const std::string &token);
const Adv360ActionDef *adv360_find_action(const std::string &token);

bool adv360_is_position(const std::string &token);
bool adv360_is_action(const std::string &token);
bool adv360_is_programmable_position(const std::string &token);

// Layer identifiers as written in layout headers.
const char *adv360_layer_token(int layer);           // "base", "keypad", ...
const char *adv360_layer_header(int layer);          // "<base>", ...
int adv360_layer_from_name(const std::string &name); // accepts guide aliases; -1 if unknown
int adv360_layer_from_header(const std::string &text); // "<base>" etc; -1 if unknown

const int ADV360_LAYER_COUNT = 5;
const int ADV360_PROFILE_COUNT = 9;
const int ADV360_INDICATOR_COUNT = 6;
const int ADV360_MAX_MACROS = 100;
const int ADV360_MAX_KEYSTROKES_PER_MACRO = 500;
const int ADV360_MAX_TOTAL_MACRO_TOKENS = 7200;
const int ADV360_TAPHOLD_MS_MIN = 1;
const int ADV360_TAPHOLD_MS_MAX = 999;
const int ADV360_MACRO_SPEED_MIN = 1;
const int ADV360_MACRO_SPEED_MAX = 9;
const int ADV360_MACRO_REPEAT_MIN = 1;
const int ADV360_MACRO_REPEAT_MAX = 9;

std::string ascii_lower(const std::string &s);
std::string ascii_trim(const std::string &s);
// File text made safe for a terminal: control bytes (escape sequences) become '?'.
std::string printable(const std::string &s);
// Decimal text of a non-negative value.
std::string format_uint(int value);
// Digits only, at most 6 of them.
bool parse_uint(const std::string &s, int *out);
// "R,G,B", each 0..255.
bool parse_rgb(const std::string &s, int *r, int *g, int *b);
// Macro/pedal token list split on commas or blanks; "{x}" and "x" are the same token.
bool split_tokens(const std::string &spec, std::vector<std::string> *out);

} // namespace kinesis

#endif
