// SPDX-License-Identifier: GPL-3.0-or-later
#include "presets.h"

#include "adv360_catalog.h"

namespace kinesis {

namespace {

struct Mapping {
    const char *position;
    const char *action;
};

// Standard alternative layouts on the physical US-QWERTY Advantage 360 positions.
// Presets are drafts; users review the line diff before writing.
const Mapping kDvorak[] = {
    {"q", "apos"}, {"w", "comm"}, {"e", "perd"}, {"r", "p"}, {"t", "y"},
    {"y", "f"}, {"u", "g"}, {"i", "c"}, {"o", "r"}, {"p", "l"},
    {"obrk", "fsls"}, {"cbrk", "eql"},
    {"a", "a"}, {"s", "o"}, {"d", "e"}, {"f", "u"}, {"g", "i"},
    {"h", "d"}, {"j", "h"}, {"k", "t"}, {"l", "n"}, {"scol", "s"}, {"apos", "hyph"},
    {"z", "scol"}, {"x", "q"}, {"c", "j"}, {"v", "k"}, {"b", "x"},
    {"n", "b"}, {"m", "m"}, {"comm", "w"}, {"perd", "v"}, {"fsls", "z"},
    {0, 0}
};

const Mapping kColemak[] = {
    {"q", "q"}, {"w", "w"}, {"e", "f"}, {"r", "p"}, {"t", "g"},
    {"y", "j"}, {"u", "l"}, {"i", "u"}, {"o", "y"}, {"p", "scol"},
    {"obrk", "obrk"}, {"cbrk", "cbrk"},
    {"a", "a"}, {"s", "r"}, {"d", "s"}, {"f", "t"}, {"g", "d"},
    {"h", "h"}, {"j", "n"}, {"k", "e"}, {"l", "i"}, {"scol", "o"}, {"apos", "apos"},
    {"z", "z"}, {"x", "x"}, {"c", "c"}, {"v", "v"}, {"b", "b"},
    {"n", "k"}, {"m", "m"}, {"comm", "comm"}, {"perd", "perd"}, {"fsls", "fsls"},
    {0, 0}
};

const Mapping kWorkman[] = {
    {"q", "q"}, {"w", "d"}, {"e", "r"}, {"r", "w"}, {"t", "b"},
    {"y", "j"}, {"u", "f"}, {"i", "u"}, {"o", "p"}, {"p", "scol"},
    {"obrk", "obrk"}, {"cbrk", "cbrk"},
    {"a", "a"}, {"s", "s"}, {"d", "h"}, {"f", "t"}, {"g", "g"},
    {"h", "y"}, {"j", "n"}, {"k", "e"}, {"l", "o"}, {"scol", "i"}, {"apos", "apos"},
    {"z", "z"}, {"x", "x"}, {"c", "m"}, {"v", "c"}, {"b", "v"},
    {"n", "k"}, {"m", "l"}, {"comm", "comm"}, {"perd", "perd"}, {"fsls", "fsls"},
    {0, 0}
};

// Official SmartSet app "Quick Thumb Keys" (SetMacMode/SetLinuxMode): reset the three
// thumb modifiers, then remap them on every layer.
const Mapping kMacThumbs[] = {
    {"lctr", "lwin"}, {"rwin", "rctr"}, {"rctr", "rwin"}, {0, 0}
};
const Mapping kLinuxThumbs[] = {
    {"lctr", "lctr"}, {"rwin", "ralt"}, {"rctr", "rctr"}, {0, 0}
};

const Adv360PresetDef kPresets[] = {
    {"dvorak", "Dvorak", "US Dvorak layout on the base layer (draft)"},
    {"colemak", "Colemak", "US Colemak layout on the base layer (draft)"},
    {"workman", "Workman", "US Workman layout on the base layer (draft)"},
    {"mac-thumbs", "Mac thumb keys",
     "Quick Thumb Keys Mac Mode, all layers: left Ctrl->Cmd, right Win->Ctrl, right Ctrl->Cmd"},
    {"linux-thumbs", "Linux thumb keys",
     "Quick Thumb Keys Linux Mode, all layers: right Win->right Alt, Ctrl keys default"}
};

const Mapping *mapping_for(const std::string &id) {
    if (id == "dvorak") return kDvorak;
    if (id == "colemak") return kColemak;
    if (id == "workman") return kWorkman;
    return 0;
}

} // namespace

const Adv360PresetDef *adv360_presets(size_t *count) {
    if (count) *count = sizeof(kPresets) / sizeof(kPresets[0]);
    return kPresets;
}

const Adv360PresetDef *adv360_find_preset(const std::string &id) {
    for (size_t i = 0; i < sizeof(kPresets) / sizeof(kPresets[0]); ++i) {
        if (id == kPresets[i].id) return &kPresets[i];
    }
    return 0;
}

Error adv360_apply_preset(Adv360Layout *layout, const std::string &id) {
    if (!layout) return make_error(ERR_INTERNAL, "null layout");
    const bool thumbs = (id == "mac-thumbs" || id == "linux-thumbs");
    const Mapping *m = (id == "mac-thumbs") ? kMacThumbs
                       : (id == "linux-thumbs") ? kLinuxThumbs : mapping_for(id);
    if (!m) return make_error(ERR_NOT_FOUND, "unknown preset", 0, id);
    const int layers = thumbs ? ADV360_LAYER_COUNT : 1;
    for (int layer = 0; layer < layers; ++layer) {
        for (size_t i = 0; m[i].position != 0; ++i) {
            Error e = layout->set_remap(layer, m[i].position, m[i].action);
            if (!e.ok()) return e;
        }
    }
    return Error();
}

} // namespace kinesis
