// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include "app/tui_model.h"
#include "fake_fs.h"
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
    TuiModel m(&ws, 1);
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
    TuiModel m(&ws, 1);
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
    TuiModel m(&ws, 1);
    CHECK(m.init().ok());
    m.handle_key(TuiKey::character('x'), "t");
    CHECK(ws.profile_dirty(1));
    CHECK(ws.layout(1).line(1).entry.disabled);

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
    TuiModel m2(&ws2, 1);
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
    TuiModel m(&ws, 1);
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
    CHECK(!ws.settings_dirty());
    CHECK_EQ_INT(ws.active_profile(), 1);
}

TEST(tui_profile_zero_readonly_and_jump) {
    FakeFileSystem fs;
    setup_tui_fs(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    TuiModel m(&ws, 1);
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
    TuiModel m(&ws, 1);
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
    TuiModel m(&ws, 1);
    CHECK(m.init().ok());
    m.handle_key(TuiKey::special(TuiKey::LEFT), "t");
    CHECK(m.profile_readonly());
    m.handle_key(TuiKey::character('g'), "t");
    CHECK(m.mode() == TUI_BROWSE);
    CHECK(m.status().find("SmartSet") != std::string::npos);
    CHECK(!ws.settings_dirty());
    CHECK_EQ_STR(fs.get_file("/dev/settings/settings.txt"), before);
}
