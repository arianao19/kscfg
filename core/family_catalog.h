// SPDX-License-Identifier: GPL-3.0-or-later
// Per-model key geometry, position tokens and action tokens taken from the official SmartSet
// apps (data/ui, generated into family_catalog_data.inc). Geometry is in background-image pixels.
#ifndef KINESIS_FAMILY_CATALOG_H
#define KINESIS_FAMILY_CATALOG_H

#include <cstddef>
#include <string>

namespace kinesis {

enum { FAMILY_MAX_LAYERS = 5 };

struct FamilyKeyDef {
    int index;
    int x, y, w, h;
    const char *position[FAMILY_MAX_LAYERS]; // token written left of '>' ("" = none)
    const char *default_action[FAMILY_MAX_LAYERS]; // "" = not documented
    unsigned editable_mask; // bit per layer
    unsigned marker_mask; // bit per layer: line carries the layer marker ("kp-" / "fn ")
    unsigned macro_mask;  // bit per layer: official CanAssignMacro (modifiers cannot trigger macros)
};

enum { FAMILY_ACTION_WRITABLE = 1, FAMILY_ACTION_HIDDEN = 2 };

struct FamilyActionDef {
    const char *token;
    const char *label;
    const char *group;
    unsigned flags;
};

struct FamilyDef {
    const char *id; // matches DeviceDescriptor::id
    const char *image; // file under data/ui/<id>/ ("" = no artwork)
    int image_w, image_h;
    int view_w, view_h; // visible area in the official form (image may be clipped)
    int layer_count;
    const char *layer_ids[FAMILY_MAX_LAYERS];
    const char *layer_labels[FAMILY_MAX_LAYERS];
    const FamilyKeyDef *keys;
    int key_count;
    const FamilyActionDef *actions;
    int action_count;
    bool has_delays; // d001..d999
};

const FamilyDef *find_family(const std::string &id);
const FamilyDef *family_list(size_t *count);
// Key whose position token on `layer` equals `token` (case-insensitive), or 0.
const FamilyKeyDef *family_find_key(const FamilyDef &f, int layer, const std::string &token);
const FamilyActionDef *family_find_action(const FamilyDef &f, const std::string &token);
bool family_is_action(const FamilyDef &f, const std::string &token);

} // namespace kinesis

#endif
