// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include "adv360_catalog.h"

using namespace kinesis;

TEST(catalog_counts_and_lookups) {
    size_t pcount = 0;
    size_t acount = 0;
    const Adv360PositionDef *positions = adv360_positions(&pcount);
    const Adv360ActionDef *actions = adv360_actions(&acount);
    CHECK(positions != 0);
    CHECK(actions != 0);
    CHECK_EQ_INT(pcount, 77);
    CHECK_EQ_INT(acount, 282);
    int programmable = 0;
    for (size_t i = 0; i < pcount; ++i) {
        if (positions[i].programmable) ++programmable;
    }
    CHECK_EQ_INT(programmable, 76); // 75 keys + pedl (official); SmartSet key is not programmable
    CHECK(adv360_is_position("caps"));
    CHECK(adv360_is_position("CAPS"));
    CHECK(!adv360_is_position("nope"));
    CHECK(adv360_is_position("apos"));
    CHECK(!adv360_is_programmable_position("ss"));
    CHECK(adv360_is_programmable_position("pedl"));
    CHECK(adv360_is_action("f6"));
    CHECK(adv360_is_action("LCTR"));
    CHECK(adv360_is_action("deft")); // real v-Drive spelling of catalog "Deft"
    CHECK(adv360_is_action("Defs"));
    CHECK(!adv360_is_action("not-a-token"));
}

TEST(catalog_layers_and_aliases) {
    CHECK_EQ_INT(adv360_layer_from_header("<base>"), 0);
    CHECK_EQ_INT(adv360_layer_from_header(" <keypad> "), 1);
    CHECK_EQ_INT(adv360_layer_from_header("<function1>"), 2);
    CHECK_EQ_INT(adv360_layer_from_header("<function2>"), 3);
    CHECK_EQ_INT(adv360_layer_from_header("<function3>"), 4);
    CHECK_EQ_INT(adv360_layer_from_header("<bogus>"), -1);
    CHECK_EQ_INT(adv360_layer_from_name("kp"), 1);
    CHECK_EQ_INT(adv360_layer_from_name("fn1"), 2);
    CHECK_EQ_INT(adv360_layer_from_name("nope"), -1);
    CHECK_EQ_STR(adv360_layer_header(0), "<base>");
    CHECK_EQ_STR(adv360_layer_header(4), "<function3>");
}

TEST(catalog_case_insensitive_helpers) {
    CHECK_EQ_STR(ascii_lower("AbC-Z"), "abc-z");
    CHECK_EQ_STR(ascii_trim(" \t x \r\n"), "x");
    CHECK_EQ_STR(ascii_trim("   "), "");
}
