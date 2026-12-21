// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include "adv360_settings.h"

using namespace kinesis;

TEST(settings_parse_readonly_fields) {
    const std::string input =
        "model=Advantage 360\r\n"
        "kbd_fw_r = 1.0.69\r\n"
        "profile=2\n"
        "status=3\n"
        "lock=OFF\n"
        "unknown key=value\n";
    Adv360Settings s = Adv360Settings::parse(input);
    CHECK_EQ_STR(s.serialize(), input);
    CHECK_EQ_STR(s.model(), "Advantage 360");
    CHECK_EQ_STR(s.firmware_right(), "1.0.69");
    CHECK_EQ_INT(s.active_profile(), 2);
    std::string v;
    CHECK(s.get("STATUS", &v));
    CHECK_EQ_STR(v, "3");
    CHECK(s.get("missing", &v) == false);
}

TEST(settings_patch_user_keys_preserves_other_bytes) {
    const std::string input =
        "model=Advantage 360\r\n"
        "profile=2\r\n"
        "status=3\r\n"
        "lock=OFF\r\n"
        "kbd_fw_r=1.0.69\r\n";
    Adv360Settings s = Adv360Settings::parse(input);
    CHECK(s.patch_user_setting("profile", "7").ok());
    CHECK(s.patch_user_setting("status", "0").ok());
    CHECK(s.patch_user_setting("lock", "ON").ok());
    CHECK_EQ_STR(s.serialize(),
                 "model=Advantage 360\r\nprofile=7\r\nstatus=0\r\nlock=ON\r\nkbd_fw_r=1.0.69\r\n");
    CHECK_EQ_INT(s.active_profile(), 7);
}

TEST(settings_patch_rejects_readonly_and_bad_values) {
    Adv360Settings s = Adv360Settings::parse("model=x\nprofile=1\n");
    CHECK(!s.patch_user_setting("model", "y").ok());
    CHECK(!s.patch_user_setting("kbd_fw_r", "9.9.9").ok());
    CHECK(!s.patch_user_setting("profile", "0").ok());
    CHECK(!s.patch_user_setting("profile", "10").ok());
    CHECK(!s.patch_user_setting("status", "5").ok());
    CHECK(!s.patch_user_setting("lock", "maybe").ok());
    CHECK_EQ_STR(s.serialize(), "model=x\nprofile=1\n");
}

TEST(settings_patch_inserts_new_keys_in_official_positions) {
    Adv360Settings s = Adv360Settings::parse("model=x\r\nkbd_fw_r=1.0.69\r\n");
    CHECK(s.patch_user_setting("profile", "3").ok());
    CHECK(s.patch_user_setting("lock", "ON").ok());
    CHECK_EQ_STR(s.serialize(),
                 "profile=3\r\nmodel=x\r\nkbd_fw_r=1.0.69\r\nlock=ON\r\n");
}

TEST(settings_duplicate_key_last_wins_and_patch_updates_last) {
    Adv360Settings s = Adv360Settings::parse("profile=1\nprofile=4\n");
    CHECK_EQ_INT(s.active_profile(), 4);
    CHECK(s.patch_user_setting("profile", "9").ok());
    CHECK_EQ_STR(s.serialize(), "profile=1\nprofile=9\n");
}

TEST(settings_validation) {
    Adv360Settings good = Adv360Settings::parse("profile=9\nstatus=4\nlock=ON\n");
    CHECK(adv360_validate_user_setting("profile", "1").ok());
    CHECK(adv360_validate_user_setting("status", "0").ok());
    CHECK(adv360_validate_user_setting("lock", "OFF").ok());
    CHECK(adv360_validate_user_setting("lock", "off").ok());
    Adv360Settings fw = Adv360Settings::parse("profile=1\r\nlock=off\r\n");
    CHECK(fw.patch_user_setting("lock", "on").ok());
    CHECK_EQ_STR(fw.serialize(), "profile=1\r\nlock=ON\r\n");
    CHECK(!adv360_validate_user_setting("profile", "0").ok());
    CHECK(!adv360_validate_user_setting("status", "9").ok());
    CHECK(!adv360_validate_user_setting("model", "x").ok());
}
