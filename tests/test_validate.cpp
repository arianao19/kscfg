// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include "adv360_validate.h"

using namespace kinesis;

TEST(validate_layout_clean_file) {
    Adv360Layout l = Adv360Layout::parse(
        "<base>\r\n[caps]>[esc]\r\n[q]>[w]\r\n<function1>\r\n[a]>[f1]\r\n");
    ValidationReport r;
    validate_adv360_layout(l, &r);
    CHECK(!r.has_errors());
    CHECK_EQ_INT(r.count(SEV_WARNING), 0);
}

TEST(validate_layout_errors_and_warnings) {
    Adv360Layout l = Adv360Layout::parse(
        "<base>\n"
        "[nope]>[esc]\n"
        "[ss]>[esc]\n"
        "[a]>[bogus]\n"
        "[a]>[a][t&h200][lctr]\n"
        "[a]>[a][t&h200][fn1s]\n"
        "[a]>[a][t&h200][fn1t]\n"
        "[a]>[fn1s][t&h200][a]\n"
        "garbage\n");
    ValidationReport r;
    validate_adv360_layout(l, &r);
    CHECK(r.has_errors());
    int unknown_pos = 0, non_prog = 0, unknown_act = 0, tap_actions = 0, unparsed = 0, unverified = 0;
    for (size_t i = 0; i < r.issues.size(); ++i) {
        const ValidationIssue &is = r.issues[i];
        if (is.code == "unknown-position") ++unknown_pos;
        if (is.code == "non-programmable-position") ++non_prog;
        if (is.code == "unknown-action") ++unknown_act;
        if (is.code == "taphold-invalid-action") ++tap_actions;
        if (is.code == "unparsed-line") ++unparsed;
        if (is.code == "taphold-unverified") ++unverified;
    }
    CHECK_EQ_INT(unknown_pos, 1);
    CHECK_EQ_INT(non_prog, 1);
    CHECK_EQ_INT(unknown_act, 1);
    CHECK_EQ_INT(tap_actions, 0); // no blocking rule: official app allows any tap/hold action
    CHECK_EQ_INT(unparsed, 1);
    CHECK_EQ_INT(unverified, 2);
}

TEST(validate_layout_disabled_lines_do_not_block) {
    Adv360Layout l = Adv360Layout::parse(
        "<base>\n*[nope]>[bogus]\n*{bad}>{nope}\n[a]>[b]\n");
    ValidationReport r;
    validate_adv360_layout(l, &r);
    CHECK(!r.has_errors());
}

TEST(validate_macro_limits_and_tokens) {
    std::string text = "<base>\n";
    for (int i = 0; i < 101; ++i) {
        text += "{a}>";
        char c = static_cast<char>('a' + (i % 26));
        text += "{";
        text.push_back(c);
        text += "}\n";
    }
    Adv360Layout over = Adv360Layout::parse(text);
    ValidationReport r;
    validate_adv360_layout(over, &r);
    CHECK(r.has_errors());
    int too_many = 0;
    for (size_t i = 0; i < r.issues.size(); ++i) {
        if (r.issues[i].code == "too-many-macros") ++too_many;
    }
    CHECK_EQ_INT(too_many, 1);

    // 500 keystrokes allowed, 501 rejected.
    std::string ok_line = "{a}>{b}";
    for (int i = 0; i < 499; ++i) ok_line += "{c}";
    Adv360Layout ok = Adv360Layout::parse("<base>\n" + ok_line + "\n");
    ValidationReport rok;
    validate_adv360_layout(ok, &rok);
    CHECK(!rok.has_errors());
    std::string bad_line = ok_line + "{d}";
    Adv360Layout bad = Adv360Layout::parse("<base>\n" + bad_line + "\n");
    ValidationReport rbad;
    validate_adv360_layout(bad, &rbad);
    CHECK(rbad.has_errors());
    // Speed/repeat/delay/press/release tokens do not count toward the 500.
    Adv360Layout ok_specials =
        Adv360Layout::parse("<base>\n" + ok_line + "{s5}{x2}{d100}{dran}{-lshf}{+lshf}\n");
    ValidationReport rokspec;
    validate_adv360_layout(ok_specials, &rokspec);
    CHECK(!rokspec.has_errors());

    Adv360Layout specials = Adv360Layout::parse(
        "<base>\n{a}>{b}{s5}{x9}{d100}{dran}{-a}{+b}\n");
    ValidationReport rs;
    validate_adv360_layout(specials, &rs);
    CHECK(!rs.has_errors());

    Adv360Layout neg = Adv360Layout::parse(
        "<base>\n{a}>{b}{s0}{x10}{d0}{-nope}\n");
    ValidationReport rn;
    validate_adv360_layout(neg, &rn);
    CHECK(rn.has_errors());
    CHECK_EQ_INT(rn.count(SEV_ERROR) >= 4, 1);
}

TEST(validate_led_and_settings) {
    Adv360LedFile led = Adv360LedFile::parse(
        "[IND1]>[caps]\n[IND2]>[weird][1][2][3]\n[IND3]>[null]\ngarbage\n");
    ValidationReport r;
    validate_adv360_led(led, &r);
    CHECK(r.has_errors()); // caps missing color
    int unknown_func = 0;
    for (size_t i = 0; i < r.issues.size(); ++i) {
        if (r.issues[i].code == "unknown-led-function") ++unknown_func;
    }
    CHECK_EQ_INT(unknown_func, 1);

    Adv360Settings s = Adv360Settings::parse("profile=5\nstatus=9\nlock=maybe\n");
    ValidationReport rs;
    validate_adv360_settings(s, &rs);
    CHECK(!rs.has_errors());
    CHECK_EQ_INT(rs.count(SEV_WARNING), 2);
}

TEST(validate_manual_aligned_limits_and_led_lay) {
    Adv360Layout delays = Adv360Layout::parse("<base>\n{a}>{d999}{dran}\n");
    ValidationReport rd;
    validate_adv360_layout(delays, &rd);
    CHECK(!rd.has_errors());
    Adv360Layout bad_delay = Adv360Layout::parse("<base>\n{a}>{d1000}\n");
    ValidationReport rbd;
    validate_adv360_layout(bad_delay, &rbd);
    CHECK(rbd.has_errors());

    // 7200 total tokens allowed, 7201 rejected.
    std::string ok_text = "<base>\n";
    std::string tok;
    for (int i = 0; i < 480; ++i) tok += "{a}";
    for (int m = 0; m < 15; ++m) ok_text += "{hk4}>" + tok + "\n";
    Adv360Layout ok = Adv360Layout::parse(ok_text);
    ValidationReport rok;
    validate_adv360_layout(ok, &rok);
    CHECK(!rok.has_errors());
    std::string too_much = ok_text + "{hk4}>{a}\n";
    Adv360Layout bad = Adv360Layout::parse(too_much);
    ValidationReport rbad;
    validate_adv360_layout(bad, &rbad);
    CHECK(rbad.has_errors());

    CHECK(adv360_is_led_func("lay"));
    CHECK(adv360_is_led_func("lay3"));
    Adv360LedFile led = Adv360LedFile::parse("[IND3]>[lay][0][255][0]\n");
    ValidationReport rl;
    validate_adv360_led(led, &rl);
    CHECK(!rl.has_errors());
}
