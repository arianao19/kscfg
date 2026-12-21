// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include "adv360_catalog.h"
#include "descriptor.h"

using namespace kinesis;

TEST(adv360_descriptor_invariants) {
    const DeviceDescriptor &d = adv360_smartset_descriptor();
    CHECK_EQ_STR(d.id, "adv360-smartset");
    CHECK_EQ_STR(d.transport, "vdrive");
    CHECK_EQ_INT(d.volume_labels.size(), 1);
    CHECK_EQ_STR(d.volume_labels[0], "ADV360");
    CHECK_EQ_STR(d.layout_folder, "layouts");
    CHECK_EQ_STR(d.led_folder, "lighting");
    CHECK_EQ_STR(d.settings_folder, "settings");
    CHECK_EQ_STR(d.settings_file, "settings.txt");
    CHECK_EQ_INT(d.first_programmable_profile, 1);
    CHECK_EQ_INT(d.last_programmable_profile, 9);
    CHECK_EQ_INT(d.layer_count, 5);
    CHECK_EQ_INT(d.position_count, 77);
    CHECK_EQ_INT(d.indicator_count, 6);
    CHECK_EQ_INT(d.max_macros, 100);
    CHECK_EQ_INT(d.max_keystrokes_per_macro, 500);
    CHECK_EQ_INT(d.taphold_ms_min, 1);
    CHECK_EQ_INT(d.taphold_ms_max, 999);
    CHECK(d.has_lighting);
    CHECK(d.has_taphold);
    CHECK(d.has_macros);
    CHECK(!d.settings_writable_by_user); // mirrors official 360 app
    CHECK(!d.firmware_writable);
    CHECK_EQ_STR(adv360_layout_file_name(1), "layout1.txt");
    CHECK_EQ_STR(adv360_layout_file_name(9), "layout9.txt");
    CHECK_EQ_STR(adv360_layout_file_name(0), "");
    CHECK_EQ_STR(adv360_layout_file_name(10), "");
    CHECK_EQ_STR(adv360_led_file_name(4), "led4.txt");
}

TEST(adv360_defaults_known_and_uncertain) {
    std::string action;
    CHECK(adv360_default_action(0, "a", &action));
    CHECK_EQ_STR(action, "a");
    CHECK(!adv360_default_action(0, "pedl", &action)); // foot pedal defaults are uncertain
    CHECK(!adv360_default_action(9, "a", &action));
}
