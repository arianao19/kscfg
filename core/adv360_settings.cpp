// SPDX-License-Identifier: GPL-3.0-or-later
#include "adv360_settings.h"

#include "adv360_catalog.h"

namespace kinesis {

Adv360Settings::Adv360Settings() {}

Adv360Settings Adv360Settings::parse(const std::string &bytes) {
    Adv360Settings s;
    s.doc_ = LineDocument::parse(bytes);
    s.rebuild();
    return s;
}

void Adv360Settings::rebuild() {
    values_.clear();
    for (size_t i = 0; i < doc_.line_count(); ++i) {
        std::string key;
        std::string value;
        if (adv360_parse_setting_line(doc_.line(i).text, &key, &value)) {
            KeyValue kv;
            kv.key = ascii_lower(ascii_trim(key));
            kv.value = ascii_trim(value);
            kv.line = i;
            values_.push_back(kv);
        }
    }
}

std::string Adv360Settings::serialize() const {
    return doc_.serialize();
}

bool Adv360Settings::get(const std::string &key, std::string *value) const {
    const std::string want = ascii_lower(key);
    bool found = false;
    std::string result;
    for (size_t i = 0; i < values_.size(); ++i) {
        if (values_[i].key == want) {
            result = values_[i].value;
            found = true;
        }
    }
    if (found && value) *value = result;
    return found;
}

int Adv360Settings::active_profile() const {
    std::string v;
    if (!get("profile", &v)) return -1;
    if (v.size() != 1 || v[0] < '0' || v[0] > '9') return -1;
    return v[0] - '0';
}

std::string Adv360Settings::firmware_right() const {
    std::string v;
    get("kbd_fw_r", &v);
    return v;
}

std::string Adv360Settings::model() const {
    std::string v;
    get("model", &v);
    return v;
}

bool adv360_is_user_setting_key(const std::string &key) {
    const std::string k = ascii_lower(key);
    return k == "profile" || k == "status" || k == "lock";
}

Error adv360_validate_user_setting(const std::string &key, const std::string &value) {
    const std::string k = ascii_lower(key);
    if (!adv360_is_user_setting_key(k)) {
        return make_error(ERR_INVALID_ARGUMENT, "setting key is not user-writable", 0, key);
    }
    if (k == "profile") {
        if (value.size() != 1 || value[0] < '1' || value[0] > '9') {
            return make_error(ERR_INVALID_ARGUMENT, "profile must be 1..9");
        }
        return Error();
    }
    if (k == "status") {
        if (value.size() != 1 || value[0] < '0' || value[0] > '4') {
            return make_error(ERR_INVALID_ARGUMENT, "status must be 0..4 (0 disables)");
        }
        return Error();
    }
    if (k == "lock") {
        const std::string v = ascii_lower(value); // firmware 1.0.80 writes lowercase "off"
        if (v != "on" && v != "off") {
            return make_error(ERR_INVALID_ARGUMENT, "lock must be ON or OFF");
        }
        return Error();
    }
    return Error();
}

Error Adv360Settings::patch_user_setting(const std::string &key, const std::string &value) {
    const std::string k = ascii_lower(key);
    Error v = adv360_validate_user_setting(k, value);
    if (!v.ok()) return v;

    // Official SmartSet app reads case-insensitively but always saves lock as ON/OFF.
    std::string saved = value;
    if (k == "lock") saved = (ascii_lower(value) == "on") ? "ON" : "OFF";
    const std::string line_text = k + "=" + saved;
    size_t found_line = doc_.line_count();
    bool found = false;
    for (size_t i = 0; i < values_.size(); ++i) {
        if (values_[i].key == k) {
            found_line = values_[i].line;
            found = true;
        }
    }
    if (found) {
        // If duplicate keys exist, update the last one (same precedence as reading).
        doc_.replace_line_text(found_line, line_text);
    } else if (k == "lock") {
        doc_.append_line(line_text);
    } else {
        doc_.insert_line(0, line_text);
    }
    rebuild();
    return Error();
}

bool adv360_parse_setting_line(const std::string &text, std::string *key,
                               std::string *value) {
    const std::string &s = text;
    size_t eq = s.find('=');
    if (eq == std::string::npos) return false;
    std::string k = ascii_trim(s.substr(0, eq));
    if (k.empty()) return false;
    if (key) *key = k;
    if (value) *value = ascii_trim(s.substr(eq + 1));
    return true;
}

} // namespace kinesis
