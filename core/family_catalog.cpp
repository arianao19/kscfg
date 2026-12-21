// SPDX-License-Identifier: GPL-3.0-or-later
#include "family_catalog.h"

#include "adv360_catalog.h"

namespace kinesis {

namespace {
#include "family_catalog_data.inc"

bool is_delay_token(const std::string &t) {
    if (t.size() != 4 || (t[0] != 'd' && t[0] != 'D')) return false;
    for (size_t i = 1; i < 4; ++i) {
        if (t[i] < '0' || t[i] > '9') return false;
    }
    return t != "d000";
}
} // namespace

const FamilyDef *family_list(size_t *count) {
    if (count) *count = sizeof(kFamilies) / sizeof(kFamilies[0]);
    return kFamilies;
}

const FamilyDef *find_family(const std::string &id) {
    const std::string key = ascii_lower(id);
    size_t n = 0;
    const FamilyDef *all = family_list(&n);
    for (size_t i = 0; i < n; ++i) {
        if (key == all[i].id) return &all[i];
    }
    return 0;
}

const FamilyKeyDef *family_find_key(const FamilyDef &f, int layer, const std::string &token) {
    if (layer < 0 || layer >= f.layer_count || token.empty()) return 0;
    const std::string key = ascii_lower(token);
    for (int i = 0; i < f.key_count; ++i) {
        const char *p = f.keys[i].position[layer];
        if (p[0] != '\0' && ascii_lower(p) == key) return &f.keys[i];
    }
    return 0;
}

const FamilyActionDef *family_find_action(const FamilyDef &f, const std::string &token) {
    const std::string key = ascii_lower(token);
    for (int i = 0; i < f.action_count; ++i) {
        if (ascii_lower(f.actions[i].token) == key) return &f.actions[i];
    }
    return 0;
}

bool family_is_action(const FamilyDef &f, const std::string &token) {
    if (f.has_delays && is_delay_token(token)) return true;
    return family_find_action(f, token) != 0;
}

} // namespace kinesis
