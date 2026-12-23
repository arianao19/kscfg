// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include "adv360_layout.h"

using namespace kinesis;

static const char *kMixedLayout =
    "noise line\r\n"
    "<base>\r\n"
    "[caps]>[esc]\r\n"
    "  [a]>[b]  \n"
    "*[z]>[x]\r\n"
    "\r\n"
    "[q]>[w]\r\n"
    "[q]>[e]\r\n"
    "<function1>\n"
    "[a]>[a][t&h200][lctr]\n"
    "{lctr}{hk4}>{a}{b}{s5}{x2}{d100}{dran}{-a}{+b}\n";

TEST(layout_roundtrip_is_identity) {
    Adv360Layout layout = Adv360Layout::parse(kMixedLayout);
    CHECK_EQ_STR(layout.serialize(), kMixedLayout);
    CHECK_EQ_INT(layout.line_count(), 11);
}

TEST(layout_parses_entries) {
    Adv360Layout layout = Adv360Layout::parse(kMixedLayout);
    CHECK(layout.line(0).entry.kind == ADV360_ENTRY_UNPARSED);
    CHECK(layout.line(1).entry.kind == ADV360_ENTRY_HEADER);
    CHECK_EQ_INT(layout.line(1).entry.layer, 0);
    CHECK(layout.line(2).entry.kind == ADV360_ENTRY_REMAP);
    CHECK_EQ_STR(layout.line(2).entry.position, "caps");
    CHECK_EQ_STR(layout.line(2).entry.action, "esc");
    CHECK(layout.line(3).entry.kind == ADV360_ENTRY_REMAP);
    CHECK_EQ_STR(layout.line(3).entry.position, "a");
    CHECK_EQ_STR(layout.line(3).entry.action, "b");
    CHECK(layout.line(4).entry.disabled);
    CHECK(layout.line(4).entry.kind == ADV360_ENTRY_REMAP);
    CHECK(layout.line(5).entry.kind == ADV360_ENTRY_BLANK);
    CHECK(layout.line(8).entry.kind == ADV360_ENTRY_HEADER);
    CHECK_EQ_INT(layout.line(8).entry.layer, 2);
    CHECK(layout.line(9).entry.kind == ADV360_ENTRY_TAPHOLD);
    CHECK_EQ_INT(layout.line(9).entry.taphold.ms, 200);
    CHECK_EQ_STR(layout.line(9).entry.taphold.tap, "a");
    CHECK_EQ_STR(layout.line(9).entry.taphold.hold, "lctr");
    CHECK(layout.line(10).entry.kind == ADV360_ENTRY_MACRO);
    CHECK(layout.line(10).entry.macro.has_cotrigger);
    CHECK_EQ_STR(layout.line(10).entry.macro.cotrigger, "lctr");
    CHECK_EQ_STR(layout.line(10).entry.macro.trigger, "hk4");
    CHECK_EQ_INT(layout.line(10).entry.macro.tokens.size(), 8);
}

TEST(layout_effective_binding_last_enabled_wins) {
    Adv360Layout layout = Adv360Layout::parse(kMixedLayout);
    size_t idx = 99;
    CHECK(layout.find_effective_binding(0, "q", &idx));
    CHECK_EQ_INT(idx, 7); // second [q] line wins (line 8, 1-based 8 => index 7)
    CHECK(!layout.find_effective_binding(0, "z", &idx)); // only disabled line
    CHECK(layout.find_effective_binding(2, "a", &idx));
    CHECK_EQ_INT(idx, 9);
    CHECK(!layout.find_effective_binding(1, "q", &idx));
}

TEST(layout_set_remap_replaces_last_effective_and_preserves_other_bytes) {
    const std::string input = "junk\r\n<base>\n[q]>[w]\r\n[q]>[e]\nother\n";
    Adv360Layout layout = Adv360Layout::parse(input);
    Error e = layout.set_remap(0, "Q", "A");
    CHECK(e.ok());
    CHECK_EQ_STR(layout.serialize(), "junk\r\n<base>\n[q]>[w]\r\n[q]>[a]\nother\n");
    size_t idx = 0;
    CHECK(layout.find_effective_binding(0, "q", &idx));
    CHECK_EQ_INT(idx, 3);
}

TEST(layout_set_remap_appends_inside_layer_section) {
    const std::string input = "<base>\r\n[a]>[b]\r\n\r\n\r\n<keypad>\r\n[1]>[kp1]\r\n";
    Adv360Layout layout = Adv360Layout::parse(input);
    Error e = layout.set_remap(0, "c", "d");
    CHECK(e.ok());
    // Inserted after last non-blank line of the base layer, before the trailing blanks.
    CHECK_EQ_STR(layout.serialize(),
                 "<base>\r\n[a]>[b]\r\n[c]>[d]\r\n\r\n\r\n<keypad>\r\n[1]>[kp1]\r\n");
}

TEST(layout_set_remap_creates_missing_layer_header) {
    Adv360Layout layout = Adv360Layout::parse("<base>\n[a]>[b]");
    Error e = layout.set_remap(2, "caps", "f1");
    CHECK(e.ok());
    CHECK_EQ_STR(layout.serialize(),
                 "<base>\n[a]>[b]\n<function1>\n[caps]>[f1]\n");
}

TEST(layout_set_remap_rejects_invalid_inputs) {
    Adv360Layout layout = Adv360Layout::parse("<base>\n");
    CHECK(!layout.set_remap(-1, "a", "b").ok());
    CHECK(!layout.set_remap(0, "nope", "b").ok());
    CHECK(!layout.set_remap(0, "a", "nope").ok());
    CHECK(!layout.set_remap(0, "ss", "b").ok());
    CHECK_EQ_STR(layout.serialize(), "<base>\n");
}

TEST(layout_disable_binding_preserves_original_text) {
    Adv360Layout layout = Adv360Layout::parse("<base>\r\n  [a]>[b]  \r\n");
    Error e = layout.disable_binding(0, "A");
    CHECK(e.ok());
    CHECK_EQ_STR(layout.serialize(), "<base>\r\n*  [a]>[b]  \r\n");
    CHECK(layout.line(1).entry.disabled);
    Error again = layout.disable_binding(0, "a");
    CHECK(again.code == ERR_NOT_FOUND);
}

TEST(layout_set_taphold_replaces_and_validates) {
    Adv360Layout layout = Adv360Layout::parse("<base>\r\n[a]>[b]\r\n");
    Error e = layout.set_taphold(0, "a", "a", 250, "lctr");
    CHECK(e.ok());
    CHECK_EQ_STR(layout.serialize(), "<base>\r\n[a]>[a][t&h250][lctr]\r\n");
    CHECK(layout.line(1).entry.kind == ADV360_ENTRY_TAPHOLD);
    CHECK(!layout.set_taphold(0, "a", "a", 0, "lctr").ok());
    CHECK(!layout.set_taphold(0, "a", "a", 1000, "lctr").ok());
    CHECK(!layout.set_taphold(0, "a", "nope", 100, "lctr").ok());
    CHECK(!layout.set_taphold(0, "ss", "a", 100, "lctr").ok());
}

TEST(layout_taphold_parse_bounds) {
    Adv360TapHold th;
    CHECK(adv360_parse_taphold_text("[a]>[b][t&h1][c]", &th));
    CHECK_EQ_INT(th.ms, 1);
    CHECK(adv360_parse_taphold_text("[a]>[b][T&H999][c]", &th));
    CHECK_EQ_INT(th.ms, 999);
    CHECK(!adv360_parse_taphold_text("[a]>[b][t&h0][c]", &th));
    CHECK(!adv360_parse_taphold_text("[a]>[b][t&h1000][c]", &th));
    CHECK(!adv360_parse_taphold_text("[a]>[b][t&h99][c]extra", &th));
}

TEST(layout_set_macro_formats_cotrigger_first_and_replaces) {
    Adv360Layout layout = Adv360Layout::parse("<base>\r\n{a}>{b}\r\n");
    std::vector<std::string> tokens;
    tokens.push_back("h");
    tokens.push_back("i");
    tokens.push_back("s5");
    Error e = layout.set_macro(0, "hk4", "lctr", tokens);
    CHECK(e.ok());
    CHECK_EQ_STR(layout.serialize(),
                 "<base>\r\n{a}>{b}\r\n{lctr}{hk4}>{h}{i}{s5}\r\n");
    Adv360Macro m;
    CHECK(adv360_parse_macro_text("{lctr}{hk4}>{h}{i}{s5}", &m));
    CHECK(m.has_cotrigger);
    CHECK_EQ_STR(m.cotrigger, "lctr");
    CHECK_EQ_STR(m.trigger, "hk4");
    CHECK_EQ_INT(m.tokens.size(), 3);

    std::vector<std::string> t2;
    t2.push_back("x");
    e = layout.set_macro(0, "hk4", "lctr", t2);
    CHECK(e.ok());
    CHECK_EQ_STR(layout.serialize(), "<base>\r\n{a}>{b}\r\n{lctr}{hk4}>{x}\r\n");
    CHECK_EQ_INT(layout.enabled_macro_count(0), 2);
}

TEST(layout_macro_validation_and_unparsed) {
    Adv360Macro m;
    CHECK(!adv360_parse_macro_text("{a}>", &m));
    CHECK(!adv360_parse_macro_text("{a}>{}{b}", &m));
    CHECK(!adv360_parse_macro_text("{a}>{b", &m));
    CHECK(adv360_parse_macro_text("{a}>{b}{c}", &m));
    CHECK(!m.has_cotrigger);
    CHECK_EQ_STR(m.trigger, "a");
    CHECK_EQ_INT(m.tokens.size(), 2);
    CHECK(adv360_is_macro_special_token("s5"));
    CHECK(adv360_is_macro_special_token("d100"));
    CHECK(adv360_is_macro_special_token("dran"));
    CHECK(adv360_is_macro_special_token("-a"));
    CHECK(!adv360_is_macro_special_token("s"));
    CHECK(!adv360_is_macro_special_token("a"));
}

TEST(layout_disabled_macro_not_counted) {
    Adv360Layout layout = Adv360Layout::parse("<base>\n*{a}>{b}\n{c}>{d}\n");
    CHECK_EQ_INT(layout.enabled_macro_count(0), 1);
    CHECK_EQ_INT(layout.enabled_macro_count_all(), 1);
}

TEST(layout_disable_covers_older_duplicates) {
    Adv360Layout l = Adv360Layout::parse("<base>\n[a]>[b]\n[a]>[c]\n{q}>{x}\n{q}>{y}\n");
    CHECK(l.disable_binding(0, "a").ok());
    CHECK(!l.find_effective_binding(0, "a", 0));
    CHECK(l.disable_macro(0, "q", "").ok());
    CHECK_EQ_STR(l.serialize(), "<base>\n*[a]>[b]\n*[a]>[c]\n*{q}>{x}\n*{q}>{y}\n");
}

TEST(layout_commented_header_does_not_start_a_layer) {
    // Official loader: only a line that starts with '<' is a header.
    Adv360Layout l = Adv360Layout::parse("<base>\n[a]>[b]\n*<fn1>\n[c]>[d]\n");
    CHECK(l.find_effective_binding(0, "c", 0));
    CHECK(l.line(2).entry.kind == ADV360_ENTRY_UNPARSED);
}

TEST(layout_survives_a_line_of_only_stars) {
    const std::string stars(2000000, '*');
    Adv360Layout l = Adv360Layout::parse(stars + "[a]>[b]\n" + stars);
    CHECK_EQ_INT(l.line_count(), 2);
    CHECK(l.line(0).entry.disabled);
}
