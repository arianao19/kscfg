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

TEST(settings_duplicate_key_last_wins) {
    Adv360Settings s = Adv360Settings::parse("profile=1\nprofile=4\n");
    CHECK_EQ_INT(s.active_profile(), 4);
}

TEST(settings_validation) {
    CHECK(adv360_validate_user_setting("profile", "1").ok());
    CHECK(adv360_validate_user_setting("status", "0").ok());
    CHECK(adv360_validate_user_setting("lock", "OFF").ok());
    CHECK(adv360_validate_user_setting("lock", "off").ok());
    CHECK(!adv360_validate_user_setting("profile", "0").ok());
    CHECK(!adv360_validate_user_setting("status", "9").ok());
    CHECK(!adv360_validate_user_setting("model", "x").ok());
}
