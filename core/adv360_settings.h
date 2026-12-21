// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_ADV360_SETTINGS_H
#define KINESIS_ADV360_SETTINGS_H

#include <cstddef>
#include <string>
#include <vector>

#include "error.h"
#include "line_document.h"

namespace kinesis {

// settings/settings.txt mixes firmware/model fields with a few user settings.
// Reading never mutates; patch_user_setting only touches documented user keys.
class Adv360Settings {
public:
    Adv360Settings();

    static Adv360Settings parse(const std::string &bytes);
    std::string serialize() const;

    // Case-insensitive key lookup; returns last matching value (trimmed).
    bool get(const std::string &key, std::string *value) const;

    int active_profile() const; // 1..9, or -1 when missing/invalid
    std::string firmware_right() const;
    std::string model() const;

    Error patch_user_setting(const std::string &key, const std::string &value);

private:
    LineDocument doc_;
    struct KeyValue {
        std::string key; // lower-case
        std::string value;
        size_t line;
    };
    std::vector<KeyValue> values_;
    void rebuild();
};

bool adv360_is_user_setting_key(const std::string &key);
Error adv360_validate_user_setting(const std::string &key, const std::string &value);

// Parses "key=value" (case-insensitive key, trims key and value). Returns false if not a pair.
bool adv360_parse_setting_line(const std::string &text, std::string *key,
                               std::string *value);

} // namespace kinesis

#endif
