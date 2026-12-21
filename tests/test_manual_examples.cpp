// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include "adv360_layout.h"
#include "adv360_led.h"
#include "adv360_validate.h"

using namespace kinesis;

TEST(manual_examples_parse_validate_and_roundtrip) {
    // Examples transcribed from Direct Programming Guide v8-8-25 §4.5–5.4.
    const std::string layout_text =
        "<base>\r\n"
        "[hk1]>[q]\r\n"
        "[esc]>[caps]\r\n"
        "{tab}>{-lshf}{h}{+lshf}{i}\r\n"
        "{lctr}{hk4}>{s9}{q}{w}{e}{r}{t}{y}\r\n"
        "{hk1}>{x3}{vol+}\r\n"
        "[caps]>[caps][t&h500][esc]\r\n";
    Adv360Layout layout = Adv360Layout::parse(layout_text);
    CHECK_EQ_STR(layout.serialize(), layout_text);
    size_t idx = 0;
    CHECK(layout.find_effective_binding(0, "hk1", &idx));
    CHECK_EQ_STR(layout.line(idx).entry.action, "q");
    CHECK(layout.find_effective_binding(0, "esc", &idx));
    CHECK_EQ_STR(layout.line(idx).entry.action, "caps");
    CHECK(layout.find_effective_binding(0, "caps", &idx));
    CHECK(layout.line(idx).entry.kind == ADV360_ENTRY_TAPHOLD);
    CHECK_EQ_INT(layout.line(idx).entry.taphold.ms, 500);

    ValidationReport r;
    validate_adv360_layout(layout, &r);
    CHECK(!r.has_errors());
    // Plain tap-and-hold is documented and verified on fw 1.0.80: no warning.
    CHECK_EQ_INT(r.count(SEV_WARNING), 0);

    const std::string led_text =
        "[IND1]>[caps][255][0][0]\r\n"
        "[IND2]>[layd][0][255][0]\r\n"
        "[IND3]>[lay][0][0][255]\r\n"
        "[IND4]>[null]\r\n";
    Adv360LedFile led = Adv360LedFile::parse(led_text);
    CHECK_EQ_STR(led.serialize(), led_text);
    ValidationReport lr;
    validate_adv360_led(led, &lr);
    CHECK(!lr.has_errors());
    CHECK_EQ_INT(lr.count(SEV_WARNING), 0);
}
