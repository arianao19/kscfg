// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include "adv360_led.h"

using namespace kinesis;

TEST(led_roundtrip_and_parse) {
    const std::string input =
        "[IND1]>[caps][255][0][0]\r\n"
        "[IND2]>[batt]\n"
        "*[IND3]>[null]\r\n"
        "junk\n"
        "[IND4]>[layd][1][2][3]\n";
    Adv360LedFile f = Adv360LedFile::parse(input);
    CHECK_EQ_STR(f.serialize(), input);
    CHECK_EQ_INT(f.line_count(), 5);
    CHECK(f.line(0).entry.kind == Adv360LedEntry::LED);
    CHECK_EQ_INT(f.line(0).entry.indicator, 0);
    CHECK_EQ_STR(f.line(0).entry.func, "caps");
    CHECK(f.line(0).entry.has_rgb);
    CHECK_EQ_INT(f.line(0).entry.r, 255);
    CHECK(f.line(1).entry.kind == Adv360LedEntry::LED);
    CHECK(!f.line(1).entry.has_rgb);
    CHECK(f.line(2).entry.disabled);
    CHECK_EQ_INT(f.line(2).entry.indicator, 2);
    CHECK(f.line(3).entry.kind == Adv360LedEntry::UNPARSED);
    CHECK(f.line(4).entry.kind == Adv360LedEntry::LED);
    CHECK_EQ_INT(f.line(4).entry.b, 3);
}

TEST(led_parse_rejects_bad_shapes) {
    Adv360LedEntry e;
    CHECK(!adv360_parse_led_text("[IND7]>[caps][1][2][3]", &e));
    CHECK(!adv360_parse_led_text("[IND1]>[caps][1][2]", &e));
    CHECK(!adv360_parse_led_text("[IND1]>[caps][1][2][3]extra", &e));
    CHECK(!adv360_parse_led_text("[IND1]>[caps][256][0][0]", &e));
    CHECK(adv360_parse_led_text("[IND6]>[null]", &e));
    CHECK_EQ_INT(e.indicator, 5);
    CHECK(adv360_is_led_func("lay3"));
    CHECK(!adv360_is_led_func("bogus"));
}

TEST(led_upsert_replaces_matching_line_and_preserves_others) {
    const std::string input = "keep\r\n[IND1]>[caps][1][2][3]\r\n[IND2]>[null]\n";
    Adv360LedFile f = Adv360LedFile::parse(input);
    Error e = f.upsert_line(0, "CAPS", true, 10, 20, 30);
    CHECK(e.ok());
    CHECK_EQ_STR(f.serialize(), "keep\r\n[IND1]>[caps][10][20][30]\r\n[IND2]>[null]\n");
    e = f.upsert_line(1, "prof", true, 4, 5, 6);
    CHECK(e.ok());
    CHECK_EQ_STR(f.serialize(), "keep\r\n[IND1]>[caps][10][20][30]\r\n[IND2]>[prof][4][5][6]\n");
    CHECK(!f.upsert_line(6, "caps", true, 0, 0, 0).ok());
    CHECK(!f.upsert_line(0, "bogus", true, 0, 0, 0).ok());
    CHECK(!f.upsert_line(0, "caps", true, 300, 0, 0).ok());
}

TEST(led_upsert_keeps_factory_lowercase_spelling) {
    Adv360LedFile f = Adv360LedFile::parse("[ind1]>[caps][255][255][255]\r\n[ind3]>[lay1][0][0][255]\r\n");
    CHECK(f.upsert_line(2, "lay1", true, 255, 255, 0).ok());
    CHECK(f.upsert_line(4, "nmlk", true, 1, 2, 3).ok());
    CHECK_EQ_STR(f.serialize(),
                 "[ind1]>[caps][255][255][255]\r\n[ind3]>[lay1][255][255][0]\r\n[ind5]>[nmlk][1][2][3]\r\n");
}


TEST(led_upsert_leaves_one_function_per_indicator) {
    // The last line for an indicator wins, so switching back to caps must drop the prof line.
    Adv360LedFile f = Adv360LedFile::parse("[IND1]>[caps][1][1][1]\n[IND2]>[batt]\n[IND1]>[prof][2][2][2]\n");
    CHECK(f.upsert_line(0, "caps", true, 3, 3, 3).ok());
    CHECK_EQ_STR(f.serialize(), "[IND1]>[caps][3][3][3]\n[IND2]>[batt]\n");
    // Layer colours live side by side.
    CHECK(f.upsert_line(0, "layd", true, 4, 4, 4).ok());
    CHECK(f.upsert_line(0, "lay1", true, 5, 5, 5).ok());
    CHECK_EQ_STR(f.serialize(),
                 "[IND1]>[layd][4][4][4]\n[IND2]>[batt]\n[IND1]>[lay1][5][5][5]\n");
}
