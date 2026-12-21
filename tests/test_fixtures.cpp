// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include <cstdio>
#include <string>

#include "adv360_layout.h"
#include "adv360_led.h"
#include "adv360_settings.h"
#include "adv360_validate.h"

using namespace kinesis;

namespace {

bool read_fixture(const char *rel, std::string *out) {
    const std::string path = std::string("tests/fixtures/adv360/") + rel;
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::string bytes;
    char buf[512];
    size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) bytes.append(buf, n);
    std::fclose(f);
    *out = bytes;
    return true;
}

} // namespace

TEST(fixtures_roundtrip_and_validate) {
    std::string layout_bytes;
    std::string led_bytes;
    std::string settings_bytes;
    CHECK(read_fixture("layout1.txt", &layout_bytes));
    CHECK(read_fixture("led1.txt", &led_bytes));
    CHECK(read_fixture("settings.txt", &settings_bytes));

    Adv360Layout layout = Adv360Layout::parse(layout_bytes);
    CHECK_EQ_STR(layout.serialize(), layout_bytes);
    ValidationReport lr;
    validate_adv360_layout(layout, &lr);
    CHECK(!lr.has_errors());

    Adv360LedFile led = Adv360LedFile::parse(led_bytes);
    CHECK_EQ_STR(led.serialize(), led_bytes);
    ValidationReport ledr;
    validate_adv360_led(led, &ledr);
    CHECK(!ledr.has_errors());

    Adv360Settings settings = Adv360Settings::parse(settings_bytes);
    CHECK_EQ_STR(settings.serialize(), settings_bytes);
    CHECK_EQ_INT(settings.active_profile(), 1);
    CHECK_EQ_STR(settings.firmware_right(), "1.0.69");
    ValidationReport sr;
    validate_adv360_settings(settings, &sr);
    CHECK(!sr.has_errors());
}

// Owner's Adv360 v-Drive (firmware 1.0.80), macro text redacted to {x}; CRLF kept.
TEST(real_device_fw1080_snapshot_roundtrips_without_errors) {
    const char *layouts[] = {"real-fw1.0.80/layout1.txt", "real-fw1.0.80/layout3.txt"};
    for (size_t i = 0; i < 2; ++i) {
        std::string bytes;
        CHECK(read_fixture(layouts[i], &bytes));
        Adv360Layout layout = Adv360Layout::parse(bytes);
        CHECK_EQ_STR(layout.serialize(), bytes);
        ValidationReport r;
        validate_adv360_layout(layout, &r);
        CHECK(!r.has_errors());
    }
    std::string led_bytes, settings_bytes;
    CHECK(read_fixture("real-fw1.0.80/led1.txt", &led_bytes));
    CHECK(read_fixture("real-fw1.0.80/settings.txt", &settings_bytes));
    Adv360LedFile led = Adv360LedFile::parse(led_bytes);
    CHECK_EQ_STR(led.serialize(), led_bytes);
    ValidationReport ledr;
    validate_adv360_led(led, &ledr);
    CHECK(!ledr.has_errors());
    Adv360Settings s = Adv360Settings::parse(settings_bytes);
    CHECK_EQ_STR(s.serialize(), settings_bytes);
    std::string lock;
    CHECK(s.get("lock", &lock));
    CHECK(adv360_validate_user_setting("lock", lock).ok());
}
