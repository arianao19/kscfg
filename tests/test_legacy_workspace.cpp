// SPDX-License-Identifier: GPL-3.0-or-later
// Advantage2 / Freestyle / TKO / Savant Elite2 editing against the official app data.
#include "test_framework.h"

#include "fake_fs.h"
#include "family_catalog.h"
#include "legacy_format.h"
#include "legacy_workspace.h"

using namespace kinesis;
using testutil::FakeFileSystem;

namespace {

int count_code(const ValidationReport &r, const char *code) {
    int n = 0;
    for (size_t i = 0; i < r.issues.size(); ++i) {
        if (r.issues[i].code == code) ++n;
    }
    return n;
}

void setup_fs(FakeFileSystem &fs) {
    fs.add_dir("/dev");
    fs.add_dir("/dev/layouts");
    fs.add_dir("/dev/settings");
    fs.add_dir("/dev/lighting");
    fs.add_dir("/app");
    fs.add_file("/dev/settings/kbd_settings.txt", "startup_file=layout2.txt\r\nled_mode=led1.txt\r\n");
    fs.add_file("/dev/layouts/layout2.txt", "[caps]>[lctrl]\r\nfn [q]>[F1]\r\n");
    fs.add_file("/dev/lighting/led1.txt", "[caps]>[255][0][0]\r\n");
}

} // namespace

TEST(family_catalog_has_every_official_model) {
    const char *ids[] = {"adv360", "advantage2", "freestyle-pro", "freestyle-edge",
                         "freestyle-edge-rgb", "tko", "savant-elite2"};
    const int keys[] = {77, 89, 95, 95, 95, 63, 7};
    for (size_t i = 0; i < 7; ++i) {
        const FamilyDef *f = find_family(ids[i]);
        CHECK(f != 0);
        if (!f) continue;
        CHECK_EQ_INT(f->key_count, keys[i]);
        CHECK(f->action_count > 200);
        CHECK(family_is_action(*f, "d100"));
        CHECK(!family_is_action(*f, "d000"));
        for (int k = 0; k < f->key_count; ++k) {
            CHECK(f->keys[k].w > 0 && f->keys[k].h > 0);
        }
    }
    const FamilyDef *fs = find_family("freestyle-edge");
    CHECK(family_find_key(*fs, 0, "ESC") != 0); // case-insensitive like the official loader
    CHECK(family_find_key(*fs, 1, "mute") != 0); // fn layer key identity (F1 position)
    CHECK(family_is_action(*fs, "lctrl"));
    CHECK(!family_is_action(*fs, "nope"));
    // backslash tokens are one character, as the official app writes them (TSV unescaped)
    CHECK(family_find_key(*fs, 0, "\\") != 0);
    CHECK(family_find_key(*fs, 0, "\\\\") == 0);
    CHECK(family_find_key(*find_family("advantage2"), 0, "intl-\\") != 0);
    CHECK(family_is_action(*fs, "\\"));
    const FamilyDef *a360 = find_family("adv360");
    CHECK(family_find_key(*a360, 0, "pedl") != 0);
}

TEST(advantage2_keypad_exception_keys_follow_official_app) {
    const FamilyDef *f = find_family("advantage2");
    CHECK(f != 0);
    // [menu] has no kp- prefix but is a keypad-layer key (KeyPadException).
    LegacyLayout l = LegacyLayout::parse("[menu]>[a]\r\n[kp-F9]>[b]\r\n[F9]>[c]\r\n",
                                         LEGACY_DIALECT_ADV2, f, 0);
    CHECK_EQ_INT(l.line(0).entry_layer, 1);
    CHECK_EQ_INT(l.line(1).entry_layer, 1);
    CHECK_EQ_INT(l.line(2).entry_layer, 0);
    CHECK(l.set_remap(1, "play", "mute").ok());
    CHECK(l.serialize().find("[play]>[mute]") != std::string::npos);
    CHECK(l.set_remap(1, "escape", "F1").ok());
    CHECK(l.serialize().find("[kp-escape]>[F1]") != std::string::npos);
    std::vector<std::string> tokens;
    tokens.push_back("h");
    tokens.push_back("i");
    CHECK(l.set_macro(1, std::vector<std::string>(), "escape", tokens).ok());
    CHECK(l.serialize().find("{kp-escape}>{h}{i}") != std::string::npos);
    CHECK(!l.set_remap(0, "nope", "a").ok());
    CHECK(!l.set_remap(0, "a", "nope").ok());
    ValidationReport r;
    validate_legacy_layout(l, legacy_limits_for("advantage2"), &r);
    CHECK(!r.has_errors());
    CHECK_EQ_INT(static_cast<int>(r.issues.size()), 0);
}

TEST(legacy_validation_uses_official_limits_and_keeps_unknown_lines) {
    const FamilyDef *f = find_family("tko");
    std::string text = "[a]>[zzz]\r\n";
    for (int i = 0; i < 11; ++i) text += "[b]>[a][t&h200][lctrl]\r\n";
    LegacyLayout l = LegacyLayout::parse(text, LEGACY_DIALECT_FS, f, 0);
    ValidationReport r;
    validate_legacy_layout(l, legacy_limits_for("tko"), &r);
    CHECK_EQ_INT(count_code(r, "unknown-action"), 1); // warning, line kept as the app does
    CHECK_EQ_INT(count_code(r, "too-many-tapholds"), 1);
    CHECK(r.has_errors());

    std::string macros;
    for (int i = 0; i < 25; ++i) macros += "{a}>{b}\r\n";
    const FamilyDef *pro = find_family("freestyle-pro");
    LegacyLayout m = LegacyLayout::parse(macros, LEGACY_DIALECT_FS, pro, 0);
    ValidationReport mr;
    validate_legacy_layout(m, legacy_limits_for("freestyle-pro"), &mr);
    CHECK(!mr.has_errors());
    CHECK_EQ_INT(count_code(mr, "macros-need-firmware"), 1);
}

TEST(legacy_workspace_edit_write_backup_and_conflict) {
    FakeFileSystem fs;
    setup_fs(fs);
    LegacyWorkspace ws;
    CHECK(LegacyWorkspace::open(&fs, "/dev", "/app", "freestyle-edge", &ws).ok());
    CHECK_EQ_INT(ws.active_profile(), 2);
    CHECK_EQ_INT(ws.last_profile(), 9);
    CHECK_EQ_STR(ws.layout_rel_path(2), "layouts/layout2.txt");
    CHECK(ws.load_profile(2).ok());
    CHECK(ws.validation(2).issues.empty());
    CHECK(ws.set_remap(2, 1, "w", "F2").ok());
    CHECK(ws.set_remap(2, 0, "caps", "esc").ok());
    CHECK(!ws.set_remap(2, 0, "caps", "bogus").ok());
    CHECK(ws.profile_dirty(2));
    CHECK_EQ_INT(ws.changed_line_count(2), 3); // replaced line = -1 +1, appended = +1
    CHECK(ws.undo(2).ok());
    CHECK(ws.redo(2).ok());
    TransactionResult tr;
    CHECK(ws.apply(2, "20261222T000000Z", &tr).ok());
    std::string bytes;
    CHECK(fs.read_file("/dev/layouts/layout2.txt", &bytes).ok());
    CHECK_EQ_STR(bytes, "[caps]>[esc]\r\nfn [q]>[F1]\r\nfn [w]>[F2]\r\n");
    CHECK(fs.has_file(tr.backup_dir + "/layouts/layout2.txt"));
    // settings and lighting are never written (official-app parity)
    CHECK(fs.read_file("/dev/settings/kbd_settings.txt", &bytes).ok());
    CHECK_EQ_STR(bytes, "startup_file=layout2.txt\r\nled_mode=led1.txt\r\n");
    CHECK(!ws.profile_dirty(2));

    // external change -> conflict, no write
    CHECK(ws.set_remap(2, 0, "a", "b").ok());
    fs.add_file("/dev/layouts/layout2.txt", "[x]>[y]\r\n");
    CHECK_EQ_INT(ws.apply(2, "20261222T000001Z", &tr).code, ERR_CONFLICT);
    CHECK(fs.read_file("/dev/layouts/layout2.txt", &bytes).ok());
    CHECK_EQ_STR(bytes, "[x]>[y]\r\n");

    // a missing profile file is an empty layout; writing creates it
    CHECK(ws.load_profile(5).ok());
    CHECK(!ws.layout_exists(5));
    CHECK(ws.set_remap(5, 0, "a", "b").ok());
    CHECK(ws.apply(5, "20261222T000002Z", &tr).ok());
    CHECK(fs.read_file("/dev/layouts/layout5.txt", &bytes).ok());
    CHECK_EQ_STR(bytes, "[a]>[b]\r\n");
}

TEST(legacy_workspace_validation_error_blocks_write) {
    FakeFileSystem fs;
    setup_fs(fs);
    // A hand-edited file with 11 tap-and-hold keys (official limit 10) blocks any write.
    std::string text;
    const char *keys[] = {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11"};
    for (int i = 0; i < 11; ++i) text += std::string("[") + keys[i] + "]>[a][t&h200][lctrl]\r\n";
    fs.add_file("/dev/layouts/layout2.txt", text);
    LegacyWorkspace ws;
    CHECK(LegacyWorkspace::open(&fs, "/dev", "/app", "tko", &ws).ok());
    CHECK(ws.set_remap(2, 0, "caps", "esc").ok());
    TransactionResult tr;
    CHECK_EQ_INT(ws.apply(2, "20261222T000000Z", &tr).code, ERR_VALIDATION);
    std::string bytes;
    CHECK(fs.read_file("/dev/layouts/layout2.txt", &bytes).ok());
    CHECK_EQ_STR(bytes, text);
    // and a new tap-and-hold is refused up front
    CHECK(!ws.set_taphold(2, 0, "F12", "a", 200, "lctrl").ok());
}

TEST(legacy_workspace_advantage2_and_savant_elite2) {
    FakeFileSystem fs;
    fs.add_dir("/a2");
    fs.add_dir("/a2/active");
    fs.add_dir("/app");
    fs.add_file("/a2/active/state.txt", "startup_file=dvorak.txt\r\nmacro_speed=1\r\n");
    fs.add_file("/a2/active/dvorak.txt", "");
    LegacyWorkspace a2;
    CHECK(LegacyWorkspace::open(&fs, "/a2", "/app", "advantage2", &a2).ok());
    CHECK_EQ_INT(a2.last_profile(), 1);
    CHECK_EQ_STR(a2.layout_rel_path(1), "active/dvorak.txt");
    CHECK_EQ_STR(a2.layer_label(0), "Top (Dvorak)");
    CHECK(a2.set_remap(1, 0, "'", "escape").ok()); // Dvorak Q position token
    TransactionResult tr;
    CHECK(a2.apply(1, "20261222T000000Z", &tr).ok());
    std::string bytes;
    CHECK(fs.read_file("/a2/active/dvorak.txt", &bytes).ok());
    CHECK_EQ_STR(bytes, "[']>[escape]\r\n");

    fs.add_file("/a2/active/state.txt", "startup_file=../evil.txt\r\n");
    LegacyWorkspace bad;
    CHECK_EQ_INT(LegacyWorkspace::open(&fs, "/a2", "/app", "advantage2", &bad).code, ERR_VALIDATION);

    fs.add_dir("/se2");
    fs.add_dir("/se2/active");
    fs.add_file("/se2/active/version.txt", "firmware version=1.0\r\n");
    fs.add_file("/se2/active/pedals.txt", "[lpedal]>[a]\r\n");
    LegacyWorkspace se;
    CHECK(LegacyWorkspace::open(&fs, "/se2", "/app", "savant-elite2", &se).ok());
    CHECK(se.is_pedal_device());
    std::vector<std::string> t;
    t.push_back("-lctrl");
    t.push_back("c");
    t.push_back("+lctrl");
    CHECK(se.set_pedal("mpedal", t).ok());
    std::vector<std::string> one(1, "b");
    CHECK(se.set_pedal("lpedal", one).ok());
    CHECK(!se.set_pedal("nope", one).ok());
    CHECK(!se.set_pedal("rpedal", std::vector<std::string>(1, "bogus")).ok());
    CHECK(se.validation(1).issues.empty());
    CHECK(se.apply(1, "20261222T000001Z", &tr).ok());
    CHECK(fs.read_file("/se2/active/pedals.txt", &bytes).ok());
    CHECK_EQ_STR(bytes, "[lpedal]>[b]\r\n{mpedal}>{-lctrl}{c}{+lctrl}\r\n");
    CHECK(!LegacyWorkspace::open(&fs, "/se2", "/app", "adv360", &se).ok());
    CHECK(!LegacyWorkspace::open(&fs, "/se2", "/app", "adv360-smartset", &se).ok());
}

namespace {
std::vector<std::string> toks(const char *a, const char *b = 0, const char *c = 0) {
    std::vector<std::string> v(1, a);
    if (b) v.push_back(b);
    if (c) v.push_back(c);
    return v;
}
} // namespace

// Regressions from the independent review; each rule cites the official app.
TEST(legacy_advantage2_startup_file_follows_official_loader) {
    FakeFileSystem fs;
    fs.add_dir("/a2");
    fs.add_dir("/a2/active");
    fs.add_dir("/app");
    LegacyWorkspace ws;
    // not a qwerty/dvorak file (would have written state.txt itself)
    fs.add_file("/a2/active/state.txt", "startup_file=state.txt\r\n");
    CHECK_EQ_INT(LegacyWorkspace::open(&fs, "/a2", "/app", "advantage2", &ws).code, ERR_VALIDATION);
    // qwerty is checked first, and the name is lowercased
    fs.add_file("/a2/active/state.txt", "startup_file=My_QWERTY_not_dvorak.txt\r\n");
    CHECK(LegacyWorkspace::open(&fs, "/a2", "/app", "advantage2", &ws).ok());
    CHECK_EQ_STR(ws.layer_label(0), "Top (QWERTY)");
    CHECK_EQ_STR(ws.layout_rel_path(1), "active/my_qwerty_not_dvorak.txt");
}

TEST(legacy_model_must_match_folder_and_backup) {
    FakeFileSystem fs;
    fs.add_dir("/a360");
    fs.add_dir("/a360/settings");
    fs.add_dir("/a360/layouts");
    fs.add_dir("/app");
    fs.add_file("/a360/settings/settings.txt", "startup_file=layout1.txt\r\n");
    fs.add_file("/a360/layouts/layout1.txt", "[a]>[b]\r\n");
    LegacyWorkspace ws;
    CHECK_EQ_INT(LegacyWorkspace::open(&fs, "/a360", "/app", "freestyle-pro", &ws).code, ERR_NOT_FOUND);

    setup_fs(fs);
    LegacyWorkspace edge;
    CHECK(LegacyWorkspace::open(&fs, "/dev", "/app", "freestyle-edge", &edge).ok());
    CHECK(edge.set_remap(2, 0, "a", "b").ok());
    TransactionResult tr;
    CHECK(edge.apply(2, "20261222T000000Z", &tr).ok());
    const std::string name = tr.backup_dir.substr(tr.backup_dir.rfind('/') + 1);
    LegacyWorkspace tko;
    CHECK(LegacyWorkspace::open(&fs, "/dev", "/app", "tko", &tko).ok());
    CHECK_EQ_INT(tko.restore_backup(2, name).code, ERR_VALIDATION);
    CHECK_EQ_INT(edge.restore_backup(3, name).code, ERR_VALIDATION);
    CHECK(edge.restore_backup(2, name).ok());
}

TEST(legacy_macro_tokens_follow_official_save_code) {
    const FamilyDef *pro = find_family("freestyle-pro");
    LegacyLayout l = LegacyLayout::parse("", LEGACY_DIALECT_FS, pro, 0);
    const std::vector<std::string> none;
    // speed {sN} then repeat {xN} first (ConvertToTextFileFmtFS), N 1..9
    CHECK(l.set_macro(0, none, "a", toks("S5", "x3", "h")).ok());
    CHECK(l.serialize().find("{a}>{s5}{x3}{h}") != std::string::npos);
    CHECK(!l.set_macro(0, none, "b", toks("h", "s5")).ok());
    CHECK(!l.set_macro(0, none, "b", toks("s0", "h")).ok());
    CHECK(!l.set_macro(0, none, "b", toks("s5")).ok());
    CHECK(!l.set_macro(0, none, "b", toks("--bogus")).ok());
    CHECK(!l.set_macro(0, none, "b", toks("+-zzz")).ok());
    CHECK(!l.set_macro(0, none, "b", toks("x0", "h")).ok());
    CHECK(!l.set_macro(0, none, "b", toks("speed3", "h")).ok());
    CHECK(l.set_macro(0, none, "b", toks("-lctrl", "d100", "+lctrl")).ok());
    CHECK(l.set_macro(0, none, "c", toks("dran", "up")).ok());
    // Advantage2 writes {speedN}
    const FamilyDef *a2 = find_family("advantage2");
    LegacyLayout m = LegacyLayout::parse("", LEGACY_DIALECT_ADV2, a2, 0);
    CHECK(m.set_macro(0, none, "a", toks("speed3", "h")).ok());
    CHECK(m.serialize().find("{a}>{speed3}{h}") != std::string::npos);
    CHECK(!m.set_macro(0, none, "b", toks("s3", "h")).ok());
    // CanAssignMacro: no macro on a modifier; a modifier co-trigger is fine
    CHECK(!m.set_macro(0, none, "lalt", toks("h")).ok());
    CHECK(m.set_macro(0, std::vector<std::string>(1, "lalt"), "b", toks("h")).ok());
    // macro-only tokens are not key actions
    const char *bad[] = {" ", "dran", "d100", "speed5", "s5", "x2"};
    for (size_t i = 0; i < 6; ++i) {
        CHECK(!l.set_remap(0, "q", bad[i]).ok());
        CHECK(!l.set_taphold(0, "q", bad[i], 200, "lctrl").ok());
    }
    CHECK(l.set_remap(0, "q", "null").ok()); // official disable
}

TEST(legacy_reset_removes_lines_like_official_app) {
    const FamilyDef *pro = find_family("freestyle-pro");
    LegacyLayout l = LegacyLayout::parse("[a]>[b]\r\n[z]>[y]\r\n[a]>[c]\r\n{lctrl}{a}>{x}\r\n{a}>{y}\r\n",
                                         LEGACY_DIALECT_FS, pro, 0);
    CHECK(l.reset_binding(0, "a").ok()); // both duplicates, so the older one cannot take over
    CHECK(l.reset_macro(0, std::vector<std::string>(), "a").ok()); // plain macro only
    CHECK_EQ_STR(l.serialize(), "[z]>[y]\r\n{lctrl}{a}>{x}\r\n");
    CHECK_EQ_INT(l.reset_binding(0, "a").code, ERR_NOT_FOUND);
    // Advantage2: only KeyPadException keys live on the keypad layer without kp-
    LegacyLayout a2 = LegacyLayout::parse("[insert]>[a]\r\n[menu]>[b]\r\n", LEGACY_DIALECT_ADV2,
                                          find_family("advantage2"), 0);
    CHECK_EQ_INT(a2.line(0).entry_layer, 0);
    CHECK_EQ_INT(a2.line(1).entry_layer, 1);
}

TEST(legacy_savant_elite2_last_pedal_line_wins) {
    FakeFileSystem fs;
    fs.add_dir("/se2");
    fs.add_dir("/se2/active");
    fs.add_dir("/app");
    fs.add_file("/se2/active/pedals.txt", "[lpedal]>[a]\r\n[lpedal]>[b]\r\n");
    LegacyWorkspace se;
    CHECK(LegacyWorkspace::open(&fs, "/se2", "/app", "savant-elite2", &se).ok());
    CHECK(se.load_profile(1).ok());
    bool custom = false;
    CHECK_EQ_STR(se.describe_key(1, 0, *family_find_key(se.family(), 0, "lpedal"), &custom), "[b]");
    CHECK(se.set_pedal("lpedal", toks("c")).ok());
    CHECK_EQ_STR(se.pedals().serialize(), "[lpedal]>[a]\r\n[lpedal]>[c]\r\n");
    CHECK(!se.set_pedal("lpedal", toks("--nonsense")).ok());
    CHECK(se.set_pedal("lpedal", toks("d100", "down")).ok());
    CHECK_EQ_STR(se.pedals().serialize(), "[lpedal]>[a]\r\n{lpedal}>{d100}{down}\r\n");
}

// GUI and CLI open the same keyboard: the second writer must not overwrite the first one's
// change, and both see each other's backups only for their own model.
TEST(legacy_two_sessions_on_one_device_do_not_collide) {
    FakeFileSystem fs;
    setup_fs(fs);
    LegacyWorkspace gui;
    LegacyWorkspace cli;
    CHECK(LegacyWorkspace::open(&fs, "/dev", "/app", "freestyle-edge", &gui).ok());
    CHECK(LegacyWorkspace::open(&fs, "/dev", "/app", "freestyle-edge", &cli).ok());
    CHECK(gui.set_remap(2, 0, "a", "b").ok());
    CHECK(cli.set_remap(2, 0, "z", "y").ok());
    TransactionResult tr;
    CHECK(cli.apply(2, "20261222T000000Z", &tr).ok());
    CHECK_EQ_INT(gui.apply(2, "20261222T000000Z", &tr).code, ERR_CONFLICT);
    std::string bytes;
    CHECK(fs.read_file("/dev/layouts/layout2.txt", &bytes).ok());
    CHECK_EQ_STR(bytes, "[caps]>[lctrl]\r\nfn [q]>[F1]\r\n[z]>[y]\r\n");
    // after reloading, the GUI edit applies on top of the CLI change
    CHECK(gui.reload_profile(2).ok());
    CHECK(gui.set_remap(2, 0, "a", "b").ok());
    CHECK(gui.apply(2, "20261222T000000Z", &tr).ok()); // same second: backup dir gets a suffix
    CHECK(fs.read_file("/dev/layouts/layout2.txt", &bytes).ok());
    CHECK_EQ_STR(bytes, "[caps]>[lctrl]\r\nfn [q]>[F1]\r\n[z]>[y]\r\n[a]>[b]\r\n");
    // a write in progress elsewhere (lock without its finished journal) blocks this one
    fs.add_file("/app/write.lock", "profile=x\nid=other\n");
    CHECK(gui.set_remap(2, 0, "s", "d").ok());
    CHECK_EQ_INT(gui.apply(2, "20261222T000001Z", &tr).code, ERR_BUSY);
    CHECK(fs.read_file("/dev/layouts/layout2.txt", &bytes).ok());
    CHECK_EQ_STR(bytes, "[caps]>[lctrl]\r\nfn [q]>[F1]\r\n[z]>[y]\r\n[a]>[b]\r\n");
}

TEST(legacy_taphold_and_macro_rules_follow_official_app) {
    const FamilyDef *tko = find_family("tko");
    const std::vector<std::string> none;
    LegacyLayout l = LegacyLayout::parse("", LEGACY_DIALECT_FS, tko, 0);
    // u_form_main_tko.pas: no tap-and-hold on A-Z / 0-9 in the top layer
    CHECK(!l.set_taphold(0, "a", "b", 200, "lctrl").ok());
    CHECK(!l.set_taphold(0, "1", "b", 200, "lctrl").ok());
    CHECK(l.set_taphold(1, "rmous", "b", 200, "lctrl").ok()); // A key on the fn layer is fine
    // not on the same key in both layers
    CHECK(l.set_taphold(0, "caps", "esc", 200, "lctrl").ok());
    CHECK(!l.set_taphold(1, "caps", "esc", 200, "lctrl").ok());
    CHECK(l.set_taphold(0, "caps", "tab", 250, "lctrl").ok()); // editing it again is fine
    // TKO/RGB: a tap-and-hold key cannot trigger a macro, and a macro key cannot get tap-and-hold
    CHECK(!l.set_macro(0, none, "caps", toks("h")).ok());
    CHECK(l.set_macro(0, none, "tab", toks("h")).ok());
    CHECK(!l.set_taphold(0, "tab", "esc", 200, "lctrl").ok());
    // canonical spelling as the official SaveValue, whatever the user typed
    CHECK(l.set_remap(0, "ESC", "Null").ok());
    CHECK(l.set_macro(0, none, "ENT", toks("-LSHFT", "H", "+lshft")).ok());
    const std::string out = l.serialize();
    CHECK(out.find("[esc]>[null]") != std::string::npos);
    CHECK(out.find("{ent}>{-lshft}{h}{+lshft}") != std::string::npos);
    CHECK(out.find("[caps]>[tab][t&h250][lctrl]") != std::string::npos);
    // press/release marker and delays: "{ }" allowed, prefixed delays are not
    CHECK(l.set_macro(0, none, "bspc", toks("-lshft", " ", "+lshft")).ok());
    CHECK(l.serialize().find("{bspc}>{-lshft}{ }{+lshft}") != std::string::npos);
    CHECK(!l.set_macro(0, none, "bspc", toks("+d100", "h")).ok());
    CHECK(!l.set_macro(0, none, "bspc", toks("-dran", "h")).ok());
    // replacing a plain macro does not touch the co-trigger one, nor leave a duplicate
    LegacyLayout m = LegacyLayout::parse("{caps}>{a}\r\n{lshft}{caps}>{b}\r\n", LEGACY_DIALECT_FS, tko, 0);
    CHECK(m.set_macro(0, none, "caps", toks("c")).ok());
    CHECK_EQ_STR(m.serialize(), "{caps}>{c}\r\n{lshft}{caps}>{b}\r\n");
    // Advantage2 keypad exception keys keep the official spelling (no kp-)
    LegacyLayout a2 = LegacyLayout::parse("", LEGACY_DIALECT_ADV2, find_family("advantage2"), 0);
    CHECK(a2.set_remap(1, "MENU", "Mute").ok());
    CHECK_EQ_STR(a2.serialize(), "[menu]>[mute]\r\n");
}
