// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include "app/tui_model.h"
#include "device_registry.h"
#include "fake_fs.h"
#include "legacy_workspace.h"
#include "workspace.h"

using namespace kinesis;
using testutil::FakeFileSystem;

namespace {

void setup_tui_fs(FakeFileSystem &fs) {
    fs.add_dir("/dev");
    fs.add_dir("/dev/layouts");
    fs.add_dir("/dev/lighting");
    fs.add_dir("/dev/settings");
    fs.add_dir("/app");
    fs.add_file("/dev/layouts/layout1.txt",
                "<base>\r\n[caps]>[esc]\r\n[a]>[a]\r\n<keypad>\r\n[u]>[kp7]\r\n");
    fs.add_file("/dev/layouts/layout2.txt", "<base>\r\n[caps]>[lctr]\r\n");
    fs.add_file("/dev/lighting/led1.txt", "[IND1]>[caps][1][2][3]\r\n");
    fs.add_file("/dev/lighting/led2.txt", "[IND1]>[caps][4][5][6]\r\n");
    fs.add_file("/dev/settings/settings.txt",
                "model=Advantage 360\r\nkbd_fw_r=1.0.69\r\nprofile=1\r\nstatus=2\r\nlock=OFF\r\n");
}

std::string g_ejected;
bool g_eject_fails = false;
Error fake_eject(const std::string &path) {
    if (g_eject_fails) return make_error(ERR_BUSY, "eject failed");
    g_ejected = path;
    return Error();
}

bool lines_contain(const std::vector<std::string> &lines, const std::string &needle) {
    for (size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].find(needle) != std::string::npos) return true;
    }
    return false;
}

} // namespace

TEST(tui_render_and_navigation) {
    FakeFileSystem fs;
    setup_tui_fs(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    TuiModel m(&ws, &ws, fake_eject, 1);
    CHECK(m.init().ok());
    CHECK_EQ_INT(m.profile(), 1);
    CHECK_EQ_INT(m.layer(), 0);
    CHECK_EQ_STR(m.selected_position(), "caps");
    std::vector<std::string> lines = m.render_lines(24, 80);
    CHECK(lines_contain(lines, "profile 1/9"));
    CHECK(lines_contain(lines, "layer base"));
    CHECK(lines_contain(lines, "custom  [caps]>[esc]"));
    m.handle_key(TuiKey::special(TuiKey::DOWN), "t");
    CHECK_EQ_STR(m.selected_position(), "left"); // next programmable position after caps
    m.handle_key(TuiKey::special(TuiKey::TAB), "t");
    CHECK_EQ_INT(m.layer(), 1);
    m.handle_key(TuiKey::character('1'), "t");
    CHECK_EQ_INT(m.layer(), 0);
    m.handle_key(TuiKey::special(TuiKey::RIGHT), "t");
    CHECK_EQ_INT(m.profile(), 2);
    CHECK(lines_contain(m.render_lines(24, 80), "custom  [caps]>[lctr]"));
    m.handle_key(TuiKey::special(TuiKey::LEFT), "t");
    CHECK_EQ_INT(m.profile(), 1);
    m.handle_key(TuiKey::character('?'), "t");
    CHECK(m.mode() == TUI_HELP);
    CHECK(lines_contain(m.render_lines(24, 80), "TUI help"));
    m.handle_key(TuiKey::special(TuiKey::ESC), "t");
    CHECK(m.mode() == TUI_BROWSE);
}

TEST(tui_assign_undo_and_write_flow) {
    FakeFileSystem fs;
    setup_tui_fs(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    TuiModel m(&ws, &ws, fake_eject, 1);
    CHECK(m.init().ok());
    m.handle_key(TuiKey::special(TuiKey::ENTER), "t");
    CHECK(m.mode() == TUI_PICKER);
    m.handle_key(TuiKey::character('f'), "t");
    m.handle_key(TuiKey::character('6'), "t");
    CHECK(lines_contain(m.render_lines(24, 80), "f6"));
    m.handle_key(TuiKey::special(TuiKey::ENTER), "t");
    CHECK(m.mode() == TUI_BROWSE);
    CHECK(ws.profile_dirty(1));
    CHECK_EQ_STR(ws.layout(1).line(1).entry.action, "f6");

    m.handle_key(TuiKey::character('u'), "t");
    CHECK(!ws.profile_dirty(1));
    CHECK_EQ_STR(ws.layout(1).line(1).entry.action, "esc");
    m.handle_key(TuiKey::character('r'), "t");
    CHECK(ws.profile_dirty(1));
    CHECK_EQ_STR(ws.layout(1).line(1).entry.action, "f6");

    m.handle_key(TuiKey::character('w'), "t");
    CHECK(m.mode() == TUI_CONFIRM_WRITE);
    std::vector<std::string> confirm = m.render_lines(24, 80);
    CHECK(lines_contain(confirm, "Review write plan"));
    CHECK(lines_contain(confirm, "[caps]>[f6]"));
    m.handle_key(TuiKey::character('n'), "t");
    CHECK(m.mode() == TUI_BROWSE);
    CHECK(ws.profile_dirty(1));

    m.handle_key(TuiKey::character('w'), "t");
    m.handle_key(TuiKey::character('y'), "t-tui");
    CHECK(m.mode() == TUI_BROWSE);
    CHECK(!ws.profile_dirty(1));
    CHECK(fs.get_file("/dev/layouts/layout1.txt").find("[caps]>[f6]") != std::string::npos);
    CHECK(fs.has_file("/app/backups/t-tui/layouts/layout1.txt"));
    CHECK(m.status().find("written") != std::string::npos);
}

TEST(tui_disable_and_profile_unavailable_and_validation_block) {
    FakeFileSystem fs;
    setup_tui_fs(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    TuiModel m(&ws, &ws, fake_eject, 1);
    CHECK(m.init().ok());
    m.handle_key(TuiKey::character('x'), "t");
    CHECK_EQ_STR(ws.layout(1).line(1).entry.action, "null");
    m.handle_key(TuiKey::character('d'), "t");
    CHECK(ws.layout(1).line(1).entry.disabled);
    CHECK(lines_contain(m.render_lines(24, 80), "> caps   default caps"));

    // Profile 3 does not exist: stay on 2 after switching right twice? Start at 1 -> 2 -> fails 3.
    m.handle_key(TuiKey::special(TuiKey::RIGHT), "t");
    CHECK_EQ_INT(m.profile(), 2);
    m.handle_key(TuiKey::special(TuiKey::RIGHT), "t");
    CHECK_EQ_INT(m.profile(), 2);
    CHECK(m.status().find("unavailable") != std::string::npos);

    FakeFileSystem fs2;
    setup_tui_fs(fs2);
    fs2.add_file("/dev/layouts/layout1.txt",
                 "<base>\r\n[caps]>[esc]\r\n[a]>[bogus]\r\n");
    Adv360Workspace ws2;
    CHECK(Adv360Workspace::open(&fs2, "/dev", "/app", &ws2).ok());
    TuiModel m2(&ws2, &ws2, fake_eject, 1);
    CHECK(m2.init().ok());
    m2.handle_key(TuiKey::character('x'), "t"); // valid edit; invalid [a] line still present
    m2.handle_key(TuiKey::character('w'), "t");
    CHECK(m2.mode() == TUI_ISSUES);
    CHECK(lines_contain(m2.render_lines(24, 80), "ERROR"));
}

namespace {
void send_text(TuiModel &m, const char *s) {
    for (size_t i = 0; s[i] != 0; ++i) m.handle_key(TuiKey::character(s[i]), "t");
}
} // namespace

TEST(tui_prompt_editors_and_reload) {
    FakeFileSystem fs;
    setup_tui_fs(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    TuiModel m(&ws, &ws, fake_eject, 1);
    CHECK(m.init().ok());

    m.handle_key(TuiKey::character('t'), "t");
    CHECK(m.mode() == TUI_PROMPT);
    send_text(m, "a lctr 200");
    m.handle_key(TuiKey::special(TuiKey::ENTER), "t");
    CHECK(m.mode() == TUI_BROWSE);
    CHECK(ws.layout(1).serialize().find("[caps]>[lctr][t&h200]") != std::string::npos ||
          ws.layout(1).serialize().find("[caps]>[a]") != std::string::npos);
    // The selected position is caps; tap action 'a', hold lctr.
    CHECK(ws.layout(1).line(1).entry.kind == ADV360_ENTRY_TAPHOLD);
    CHECK_EQ_INT(ws.layout(1).line(1).entry.taphold.ms, 200);

    m.handle_key(TuiKey::character('u'), "t");
    CHECK(!ws.profile_dirty(1));

    m.handle_key(TuiKey::character('m'), "t");
    send_text(m, "hk4 - h i s5");
    m.handle_key(TuiKey::special(TuiKey::ENTER), "t");
    CHECK(ws.layout(1).serialize().find("{hk4}>{h}{i}{s5}") != std::string::npos);

    m.handle_key(TuiKey::character('i'), "t");
    send_text(m, "1 caps 10,20,30");
    m.handle_key(TuiKey::special(TuiKey::ENTER), "t");
    CHECK(ws.led(1).serialize().find("[IND1]>[caps][10][20][30]") != std::string::npos);

    m.handle_key(TuiKey::character('g'), "t");
    CHECK(m.mode() == TUI_BROWSE); // settings.txt is read-only (official app parity)
    CHECK(m.status().find("read-only") != std::string::npos);

    m.handle_key(TuiKey::character('f'), "t");
    CHECK(m.mode() == TUI_CONFIRM_RELOAD);
    m.handle_key(TuiKey::character('n'), "t");
    CHECK(m.mode() == TUI_BROWSE);
    CHECK(ws.profile_dirty(1));
    m.handle_key(TuiKey::character('f'), "t");
    m.handle_key(TuiKey::character('y'), "t");
    CHECK(!ws.profile_dirty(1));
    CHECK_EQ_INT(ws.active_profile(), 1);
}

TEST(tui_profile_zero_readonly_and_jump) {
    FakeFileSystem fs;
    setup_tui_fs(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    TuiModel m(&ws, &ws, fake_eject, 1);
    CHECK(m.init().ok());
    m.handle_key(TuiKey::special(TuiKey::LEFT), "t");
    CHECK_EQ_INT(m.profile(), 0);
    CHECK(m.profile_readonly());
    CHECK(lines_contain(m.render_lines(24, 80), "factory read-only"));
    m.handle_key(TuiKey::character('x'), "t");
    CHECK(m.status().find("read-only") != std::string::npos);
    m.handle_key(TuiKey::special(TuiKey::RIGHT), "t");
    CHECK_EQ_INT(m.profile(), 1);
    m.handle_key(TuiKey::character('/'), "t");
    send_text(m, "q");
    m.handle_key(TuiKey::special(TuiKey::ENTER), "t");
    CHECK_EQ_STR(m.selected_position(), "q");
}

TEST(tui_preset_backup_export_import) {
    FakeFileSystem fs;
    setup_tui_fs(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    TuiModel m(&ws, &ws, fake_eject, 1);
    CHECK(m.init().ok());
    m.handle_key(TuiKey::character('c'), "t");
    CHECK(m.mode() == TUI_PRESET);
    CHECK(lines_contain(m.render_lines(24, 80), "dvorak"));
    m.handle_key(TuiKey::special(TuiKey::ENTER), "t");
    CHECK(m.mode() == TUI_BROWSE);
    CHECK(ws.layout(1).serialize().find("[q]>[apos]") != std::string::npos);
    m.handle_key(TuiKey::character('w'), "t");
    m.handle_key(TuiKey::character('y'), "t-tui-preset");
    CHECK(fs.has_file("/app/backups/t-tui-preset/layouts/layout1.txt"));

    m.handle_key(TuiKey::character('b'), "t");
    CHECK(m.mode() == TUI_BACKUP);
    CHECK(lines_contain(m.render_lines(24, 80), "t-tui-preset"));
    m.handle_key(TuiKey::special(TuiKey::ENTER), "t");
    CHECK(m.mode() == TUI_BROWSE);
    CHECK(ws.profile_dirty(1));

    m.handle_key(TuiKey::character('E'), "t");
    CHECK(m.mode() == TUI_PROMPT);
    send_text(m, "/expo");
    m.handle_key(TuiKey::special(TuiKey::ENTER), "t");
    CHECK(fs.has_file("/expo/manifest.txt"));

    m.handle_key(TuiKey::character('I'), "t");
    send_text(m, "/expo");
    m.handle_key(TuiKey::special(TuiKey::ENTER), "t");
    CHECK(m.mode() == TUI_BROWSE);
}

TEST(tui_settings_write_refused_with_keyboard_hint) {
    FakeFileSystem fs;
    setup_tui_fs(fs);
    const std::string before = fs.get_file("/dev/settings/settings.txt");
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    TuiModel m(&ws, &ws, fake_eject, 1);
    CHECK(m.init().ok());
    m.handle_key(TuiKey::special(TuiKey::LEFT), "t");
    CHECK(m.profile_readonly());
    m.handle_key(TuiKey::character('g'), "t");
    CHECK(m.mode() == TUI_BROWSE);
    CHECK(m.status().find("SmartSet") != std::string::npos);
    CHECK_EQ_STR(fs.get_file("/dev/settings/settings.txt"), before);
}

TEST(tui_quit_asks_when_any_profile_has_unwritten_edits) {
    FakeFileSystem fs;
    setup_tui_fs(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    TuiModel m(&ws, &ws, fake_eject, 1);
    CHECK(m.init().ok());
    CHECK(ws.set_remap(2, 0, "a", "b").ok()); // not the profile on screen
    m.handle_key(TuiKey::character('q'), "t");
    CHECK(!m.quit());
    CHECK(m.mode() == TUI_CONFIRM_QUIT);
    m.handle_key(TuiKey::character('n'), "t");
    CHECK(m.mode() == TUI_BROWSE);
    m.handle_key(TuiKey::character('q'), "t");
    m.handle_key(TuiKey::character('y'), "t");
    CHECK(m.quit());
}

TEST(tui_unlock_shows_the_lock_and_asks) {
    FakeFileSystem fs;
    setup_tui_fs(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    TuiModel m(&ws, &ws, fake_eject, 1);
    CHECK(m.init().ok());
    m.handle_key(TuiKey::character('L'), "t");
    CHECK_EQ_STR(m.status(), "no write lock");
    fs.add_file("/app/write.lock", "id=x\n");
    fs.add_file("/app/write.journal", "phase=writing\nbackup=/app/backups/b1\n");
    m.handle_key(TuiKey::character('L'), "t");
    CHECK(fs.has_file("/app/write.lock"));
    CHECK(lines_contain(m.render_lines(24, 80), "/app/backups/b1"));
    m.handle_key(TuiKey::special(TuiKey::ESC), "t");
    CHECK(fs.has_file("/app/write.lock"));
    m.handle_key(TuiKey::character('L'), "t");
    m.handle_key(TuiKey::character('y'), "t");
    CHECK(!fs.has_file("/app/write.lock"));
}

TEST(tui_review_can_reach_every_diff_line_and_always_shows_the_question) {
    FakeFileSystem fs;
    setup_tui_fs(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    CHECK(ws.apply_preset(1, "dvorak").ok());
    TuiModel m(&ws, &ws, fake_eject, 1);
    CHECK(m.init().ok());
    m.handle_key(TuiKey::character('w'), "t");
    const std::vector<FileDiffPreview> all = ws.preview(1);
    std::vector<std::string> seen;
    for (int i = 0; i < 60; ++i) {
        const std::vector<std::string> lines = m.render_lines(24, 80);
        CHECK_EQ_INT(lines.size(), 24);
        CHECK(lines_contain(lines, "Apply? [y/N]"));
        seen.insert(seen.end(), lines.begin(), lines.end());
        m.handle_key(TuiKey::character('j'), "t");
    }
    CHECK(lines_contain(m.render_lines(24, 80), "0 more below"));
    for (size_t r = 0; r < all[0].rows.size(); ++r) {
        if (all[0].rows[r].kind == DiffLine::INSERT_LINE) {
            CHECK(lines_contain(seen, "+ " + all[0].rows[r].text));
        }
    }
}

TEST(tui_backup_list_scrolls_with_newest_first) {
    FakeFileSystem fs;
    setup_tui_fs(fs);
    for (char a = '1'; a <= '3'; ++a) {
        for (char b = '0'; b <= '9'; ++b) {
            fs.add_file(std::string("/app/backups/2026-") + a + b + "/manifest.txt", "x");
        }
    }
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    TuiModel m(&ws, &ws, fake_eject, 1);
    CHECK(m.init().ok());
    m.handle_key(TuiKey::character('b'), "t");
    CHECK(lines_contain(m.render_lines(24, 80), "> 2026-39"));
    for (int i = 0; i < 40; ++i) m.handle_key(TuiKey::special(TuiKey::DOWN), "t");
    CHECK(lines_contain(m.render_lines(24, 80), "> 2026-10"));
}

TEST(tui_macro_tokens_follow_the_cli_rules_and_file_text_cannot_drive_the_terminal) {
    FakeFileSystem fs;
    setup_tui_fs(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    TuiModel m(&ws, &ws, fake_eject, 1);
    CHECK(m.init().ok());
    m.handle_key(TuiKey::character('m'), "t");
    const std::string text = "q - h,i {s5}";
    for (size_t i = 0; i < text.size(); ++i) m.handle_key(TuiKey::character(text[i]), "t");
    m.handle_key(TuiKey::special(TuiKey::ENTER), "t");
    CHECK(ws.layout(1).serialize().find("{q}>{h}{i}{s5}") != std::string::npos);
    CHECK_EQ_STR(printable("a\x1b[2Kb"), "a?[2Kb");
}

TEST(tui_review_fits_short_terminals) {
    FakeFileSystem fs;
    setup_tui_fs(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    CHECK(ws.apply_preset(1, "dvorak").ok());
    TuiModel m(&ws, &ws, fake_eject, 1);
    CHECK(m.init().ok());
    m.handle_key(TuiKey::character('w'), "t");
    for (int rows = 5; rows <= 12; ++rows) {
        const std::vector<std::string> lines = m.render_lines(rows, 80);
        CHECK_EQ_INT(lines.size(), rows);
        CHECK(lines_contain(lines, "Apply? [y/N]"));
    }
}

TEST(tui_eject_asks_first_and_leaves_only_when_it_worked) {
    FakeFileSystem fs;
    setup_tui_fs(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    TuiModel m(&ws, &ws, fake_eject, 1);
    CHECK(m.init().ok());
    CHECK(ws.set_remap(2, 0, "a", "b").ok());
    g_ejected.clear();
    m.handle_key(TuiKey::character('e'), "t");
    CHECK(lines_contain(m.render_lines(24, 200), "not written yet are lost"));
    m.handle_key(TuiKey::character('n'), "t");
    CHECK_EQ_STR(g_ejected, "");
    m.handle_key(TuiKey::character('e'), "t");
    g_eject_fails = true;
    m.handle_key(TuiKey::character('y'), "t");
    g_eject_fails = false;
    CHECK(!m.quit());
    CHECK(m.status().find("eject failed") != std::string::npos);
    CHECK(ws.has_unsaved());
    m.handle_key(TuiKey::character('e'), "t");
    m.handle_key(TuiKey::character('y'), "t");
    CHECK(m.quit());
    CHECK_EQ_STR(g_ejected, "/dev");
    CHECK(m.farewell().find("SmartSet") != std::string::npos);
}

TEST(tui_shows_and_removes_a_macro_with_its_cotrigger) {
    FakeFileSystem fs;
    setup_tui_fs(fs);
    fs.add_file("/dev/layouts/layout1.txt", "<base>\r\n{lctr}{caps}>{h}{i}\r\n<keypad>\r\n{caps}>{x}\r\n");
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    TuiModel m(&ws, &ws, fake_eject, 1);
    CHECK(m.init().ok());
    CHECK(lines_contain(m.render_lines(24, 80), "> caps   custom  {lctr}{caps}>{h}{i}"));
    m.handle_key(TuiKey::character('M'), "t");
    CHECK_EQ_STR(m.prompt_input(), "caps lctr");
    m.handle_key(TuiKey::special(TuiKey::ENTER), "t");
    CHECK_EQ_STR(ws.layout(1).serialize(), "<base>\r\n*{lctr}{caps}>{h}{i}\r\n<keypad>\r\n{caps}>{x}\r\n");
}

TEST(tui_edits_the_other_models_with_the_same_keys) {
    FakeFileSystem fs;
    fs.add_dir("/tko");
    fs.add_dir("/tko/layouts");
    fs.add_dir("/tko/settings");
    fs.add_dir("/app");
    fs.add_file("/tko/settings/kbd_settings.txt", "startup_file=layout2.txt\r\n");
    fs.add_file("/tko/layouts/layout2.txt", "[caps]>[esc]\r\n");
    LegacyWorkspace ws;
    CHECK(LegacyWorkspace::open(&fs, "/tko", "/app", "tko", &ws).ok());
    TuiModel m(&ws, 0, fake_eject, 0);
    CHECK(m.init().ok());
    CHECK_EQ_INT(m.profile(), 2);
    CHECK(lines_contain(m.render_lines(24, 80), "> caps   custom  esc"));
    m.handle_key(TuiKey::character('x'), "t");
    CHECK_EQ_STR(ws.layout(2).serialize(), "[caps]>[null]\r\n");
    m.handle_key(TuiKey::character('d'), "t");
    CHECK_EQ_STR(ws.layout(2).serialize(), "");
    m.handle_key(TuiKey::character('i'), "t"); // lighting stays read-only
    CHECK(m.mode() == TUI_BROWSE);
    m.handle_key(TuiKey::special(TuiKey::ENTER), "t");
    send_text(m, "f6");
    m.handle_key(TuiKey::special(TuiKey::ENTER), "t");
    m.handle_key(TuiKey::character('w'), "t");
    CHECK(lines_contain(m.render_lines(24, 200), "not yet tested on a real TKO"));
    m.handle_key(TuiKey::character('y'), "t-tko");
    CHECK(m.status().find("written") == 0);
    CHECK(fs.get_file("/tko/layouts/layout2.txt").find("[caps]>[F6]") == 0);
    m.handle_key(TuiKey::special(TuiKey::TAB), "t");
    CHECK_EQ_INT(m.layer(), 1);
    m.handle_key(TuiKey::character('5'), "t"); // no such layer here
    CHECK_EQ_INT(m.layer(), 1);
    for (int i = 0; i < 9; ++i) m.handle_key(TuiKey::special(TuiKey::LEFT), "t");
    CHECK_EQ_INT(m.profile(), 1); // the factory profile 0 is Advantage 360 only
}

TEST(tui_edits_pedals) {
    FakeFileSystem fs;
    fs.add_dir("/se2");
    fs.add_dir("/se2/active");
    fs.add_dir("/app");
    fs.add_file("/se2/active/pedals.txt", "[lpedal]>[a]\r\n");
    LegacyWorkspace ws;
    CHECK(LegacyWorkspace::open(&fs, "/se2", "/app", "savant-elite2", &ws).ok());
    TuiModel m(&ws, 0, fake_eject, 0);
    CHECK(m.init().ok());
    m.handle_key(TuiKey::character('/'), "t");
    send_text(m, "lpedal");
    m.handle_key(TuiKey::special(TuiKey::ENTER), "t");
    m.handle_key(TuiKey::character('m'), "t");
    send_text(m, "lpedal - -lctrl c +lctrl");
    m.handle_key(TuiKey::special(TuiKey::ENTER), "t");
    CHECK_EQ_STR(ws.pedals().serialize(), "{lpedal}>{-lctrl}{c}{+lctrl}\r\n");
    m.handle_key(TuiKey::character('d'), "t");
    CHECK_EQ_STR(ws.describe(1, 0, "lpedal", 0), "(none)");
}

TEST(smartset_model_is_found_by_label_or_files) {
    FakeFileSystem fs;
    setup_tui_fs(fs);
    fs.add_dir("/v");
    fs.add_dir("/v/kb");
    fs.add_dir("/v/kb/settings");
    fs.add_file("/v/kb/settings/kbd_settings.txt", "startup_file=layout1.txt\r\n");
    const DeviceDescriptor *d = 0;
    CHECK(identify_smartset(&fs, "/dev/", &d).ok());
    CHECK_EQ_STR(d->id, "adv360-smartset");
    CHECK_EQ_INT(identify_smartset(&fs, "/v/kb", &d).code, ERR_INVALID_ARGUMENT); // Freestyle or TKO?
    CHECK_EQ_INT(identify_smartset(&fs, "/app", &d).code, ERR_NOT_FOUND);
    std::vector<VolumeInfo> volumes;
    volumes.push_back(VolumeInfo("/app", "Backup"));
    volumes.push_back(VolumeInfo("/dev", "stick")); // unlabelled copy: only when nothing better
    std::string path;
    CHECK(find_smartset_volume(&fs, volumes, &path, &d));
    CHECK_EQ_STR(path, "/dev/");
    volumes.push_back(VolumeInfo("/v/kb", find_descriptor_by_id("tko")->volume_labels[0]));
    CHECK(find_smartset_volume(&fs, volumes, &path, &d));
    CHECK_EQ_STR(path, "/v/kb/");
    CHECK_EQ_STR(d->id, "tko");
}
