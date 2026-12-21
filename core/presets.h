// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_PRESETS_H
#define KINESIS_PRESETS_H

#include <cstddef>
#include <string>

#include "adv360_layout.h"
#include "error.h"

namespace kinesis {

struct Adv360PresetDef {
    const char *id;
    const char *label;
    const char *description;
};

const Adv360PresetDef *adv360_presets(size_t *count);
const Adv360PresetDef *adv360_find_preset(const std::string &id);

// Applies the preset's base-layer remaps to a draft layout as one change set. The caller
// owns the edit session and must still review/confirm/write.
Error adv360_apply_preset(Adv360Layout *layout, const std::string &id);

} // namespace kinesis

#endif
