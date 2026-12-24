// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_ZMK_EDIT_H
#define KINESIS_ZMK_EDIT_H

#include <string>
#include <vector>

#include "zmk_studio.h"

namespace kinesis {

// Text for people: "Key Press lshf+a", "Layer-Tap Fn spc". Unknown values show as numbers.
std::string zmk_describe_binding(const ZmkBinding &binding, const std::vector<ZmkBehavior> &behaviors,
                                 const ZmkKeymap &keymap);

// What the two parameters of a behavior may be, one line per allowed combination.
std::vector<std::string> zmk_describe_parameters(const ZmkBehavior &behavior);

// `behavior` is a name or an ID; a parameter is a key token (a, lshf+a, 0x70004), a layer name or
// ID, a named constant or a number, whichever the behavior takes. Empty means unused.
Error zmk_make_binding(const std::vector<ZmkBehavior> &behaviors, const ZmkKeymap &keymap,
                       const std::string &behavior, const std::string &param1, const std::string &param2,
                       ZmkBinding *out);

// Layer by name or ID.
Error zmk_find_layer(const ZmkKeymap &keymap, const std::string &text, size_t *index);

bool zmk_same_binding(const ZmkBinding &a, const ZmkBinding &b);

// Shown before the user confirms an edit while the keyboard reports unsaved changes.
const char *const kZmkUnsavedNote = "the keyboard reports unsaved changes; saving keeps those too "
                                    "(normal before the first save on new firmware)";

// Changes one key from `old` to `binding`, reads it back and saves it in the keyboard. On a failure
// the old key is put back. Saving also keeps other unsaved changes; ask with check_unsaved_changes.
Error zmk_write_binding(ZmkRpc *rpc, uint32_t layer_id, int position, const ZmkBinding &old,
                        const ZmkBinding &binding);

} // namespace kinesis

#endif
