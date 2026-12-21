// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include "adv360_layout.h"
#include "presets.h"

using namespace kinesis;

TEST(presets_list_and_unknown) {
    size_t count = 0;
    const Adv360PresetDef *presets = adv360_presets(&count);
    CHECK_EQ_INT(count, 5);
    CHECK(adv360_find_preset("mac-thumbs") != 0);
    CHECK(adv360_find_preset("linux-thumbs") != 0);
    CHECK(adv360_find_preset("dvorak") != 0);
    CHECK(adv360_find_preset("colemak") != 0);
    CHECK(adv360_find_preset("workman") != 0);
    CHECK(adv360_find_preset("nope") == 0);
    CHECK_EQ_STR(presets[0].id, "dvorak");
}

TEST(presets_apply_base_layer_draft) {
    Adv360Layout layout = Adv360Layout::parse("<base>\r\n[a]>[a]\r\n");
    Error e = adv360_apply_preset(&layout, "dvorak");
    CHECK(e.ok());
    size_t idx = 0;
    CHECK(layout.find_effective_binding(0, "q", &idx));
    CHECK_EQ_STR(layout.line(idx).entry.action, "apos");
    CHECK(layout.find_effective_binding(0, "w", &idx));
    CHECK_EQ_STR(layout.line(idx).entry.action, "comm");
    CHECK(layout.find_effective_binding(0, "fsls", &idx));
    CHECK_EQ_STR(layout.line(idx).entry.action, "z");
    // Untouched original line remains (update/replace only for matching positions).
    CHECK(layout.serialize().find("[a]>[a]") != std::string::npos);

    Adv360Layout colemak = Adv360Layout::parse("<base>\r\n");
    CHECK(adv360_apply_preset(&colemak, "colemak").ok());
    CHECK(colemak.find_effective_binding(0, "e", &idx));
    CHECK_EQ_STR(colemak.line(idx).entry.action, "f");

    Adv360Layout workman = Adv360Layout::parse("<base>\r\n");
    CHECK(adv360_apply_preset(&workman, "workman").ok());
    CHECK(workman.find_effective_binding(0, "d", &idx));
    CHECK_EQ_STR(workman.line(idx).entry.action, "h");

    Adv360Layout bad = Adv360Layout::parse("<base>\r\n");
    CHECK(adv360_apply_preset(&bad, "nope").code == ERR_NOT_FOUND);
}

TEST(presets_thumb_keys_apply_on_all_layers_like_official_app) {
    const std::string fixture =
        "<base>\r\n\r\n<keypad>\r\n\r\n<function1>\r\n\r\n<function2>\r\n\r\n<function3>\r\n";
    Adv360Layout mac = Adv360Layout::parse(fixture);
    CHECK(adv360_apply_preset(&mac, "mac-thumbs").ok());
    size_t idx = 0;
    for (int layer = 0; layer < 5; ++layer) {
        CHECK(mac.find_effective_binding(layer, "lctr", &idx));
        CHECK_EQ_STR(mac.line(idx).entry.action, "lwin");
        CHECK(mac.find_effective_binding(layer, "rwin", &idx));
        CHECK_EQ_STR(mac.line(idx).entry.action, "rctr");
        CHECK(mac.find_effective_binding(layer, "rctr", &idx));
        CHECK_EQ_STR(mac.line(idx).entry.action, "rwin");
    }
    CHECK(adv360_apply_preset(&mac, "linux-thumbs").ok()); // switching back resets Ctrl keys
    CHECK(mac.find_effective_binding(2, "lctr", &idx));
    CHECK_EQ_STR(mac.line(idx).entry.action, "lctr");
    CHECK(mac.find_effective_binding(2, "rwin", &idx));
    CHECK_EQ_STR(mac.line(idx).entry.action, "ralt");
    CHECK(mac.serialize().find("\r\n") != std::string::npos);
    CHECK(mac.serialize().find("\n") == mac.serialize().find("\r\n") + 1);
}
