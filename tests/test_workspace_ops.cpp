// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include "fake_fs.h"
#include "workspace.h"

using namespace kinesis;
using testutil::FakeFileSystem;

namespace {
void ws_setup(FakeFileSystem &fs) {
    fs.add_dir("/dev");
    fs.add_dir("/dev/layouts");
    fs.add_dir("/dev/lighting");
    fs.add_dir("/dev/settings");
    fs.add_dir("/app");
    fs.add_file("/dev/layouts/layout1.txt",
                "<base>\r\n[caps]>[esc]\r\n[a]>[a]\r\n{q}>{h}{i}\r\n");
    fs.add_file("/dev/lighting/led1.txt", "[IND1]>[caps][1][2][3]\r\n");
    fs.add_file("/dev/settings/settings.txt",
                "model=Advantage 360\r\nkbd_fw_r=1.0.69\r\nprofile=1\r\nstatus=2\r\nlock=OFF\r\n");
}
} // namespace

TEST(workspace_disable_macro_and_reload) {
    FakeFileSystem fs;
    ws_setup(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    CHECK(ws.disable_macro(1, 0, "q", "").ok());
    CHECK(ws.layout(1).serialize().find("*{q}>{h}{i}") != std::string::npos);
    CHECK(ws.profile_dirty(1));
    CHECK(ws.reload_profile(1).ok());
    CHECK(!ws.profile_dirty(1));
    CHECK(ws.layout(1).serialize().find("{q}>{h}{i}") != std::string::npos);
    CHECK(ws.disable_macro(1, 0, "q", "").code == ERR_OK);
    CHECK(ws.disable_macro(1, 0, "q", "lctr").code == ERR_NOT_FOUND);
}

TEST(workspace_preset_is_single_draft) {
    FakeFileSystem fs;
    ws_setup(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    CHECK(ws.apply_preset(1, "dvorak").ok());
    CHECK(ws.profile_dirty(1));
    CHECK(ws.layout(1).serialize().find("[q]>[apos]") != std::string::npos);
    CHECK(ws.undo(1).ok());
    CHECK(!ws.profile_dirty(1));
    CHECK(ws.apply_preset(1, "nope").code == ERR_NOT_FOUND);
}

TEST(workspace_backup_restore_export_import) {
    FakeFileSystem fs;
    ws_setup(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    CHECK(ws.set_remap(1, 0, "a", "b").ok());
    TransactionResult res;
    CHECK(ws.apply(1, "2026-12-20T20-00-00", &res).ok());
    std::vector<std::string> backups = ws.list_backups();
    CHECK_EQ_INT(backups.size(), 1);
    if (!backups.empty()) CHECK_EQ_STR(backups[0], "2026-12-20T20-00-00");
    CHECK(ws.list_backups().size() == 1);
    CHECK(ws.set_remap(1, 0, "caps", "f1").ok());
    // Restore backup as a pending draft, not an automatic write.
    CHECK(ws.restore_backup(1, "2026-12-20T20-00-00").ok());
    CHECK(ws.profile_dirty(1));
    CHECK_EQ_STR(ws.layout(1).line(1).entry.action, "esc");
    CHECK_EQ_STR(ws.layout(1).line(2).entry.action, "a"); // backup is pre-write content
    CHECK(ws.restore_backup(1, "../bad").code == ERR_INVALID_ARGUMENT);
    CHECK(ws.restore_backup(1, "missing").code == ERR_NOT_FOUND);

    // Export current snapshot to a fresh folder, mutate workspace, then import it.
    CHECK(ws.export_snapshot(1, "/export").ok());
    CHECK(fs.has_file("/export/manifest.txt"));
    CHECK(fs.has_file("/export/layouts/layout1.txt"));
    CHECK(fs.has_file("/export/lighting/led1.txt"));
    CHECK(fs.has_file("/export/settings/settings.txt"));
    CHECK(ws.export_snapshot(1, "/export").code == ERR_BUSY);
    CHECK(ws.set_remap(1, 0, "a", "c").ok());
    CHECK(ws.import_snapshot(1, "/export").ok());
    CHECK_EQ_STR(ws.layout(1).line(2).entry.action, "a");

    FakeFileSystem fs2;
    ws_setup(fs2);
    fs2.add_file("/src/manifest.txt", "version=1\nprofile=1\n");
    fs2.add_file("/src/layouts/layout1.txt", "<base>\r\n[x]\r\n");
    fs2.add_file("/src/settings/settings.txt", "profile=1\n");
    Adv360Workspace ws2;
    CHECK(Adv360Workspace::open(&fs2, "/dev", "/app", &ws2).ok());
    CHECK(ws2.import_snapshot(1, "/src").ok());
    CHECK(ws2.profile_dirty(1));
    CHECK(ws2.import_snapshot(1, "/missing").code == ERR_NOT_FOUND);
    fs2.add_file("/src/empty/manifest.txt", "version=1\n");
    CHECK(ws2.import_snapshot(1, "/src/empty").code == ERR_NOT_FOUND);
}

TEST(workspace_import_and_restore_never_touch_settings_txt) {
    FakeFileSystem fs;
    ws_setup(fs);
    const std::string before = fs.get_file("/dev/settings/settings.txt");
    fs.add_file("/src/manifest.txt", "version=1\nprofile=1\n");
    fs.add_file("/src/layouts/layout1.txt", "<base>\r\n[a]>[b]\r\n");
    fs.add_file("/src/settings/settings.txt", "profile=9\r\nstatus=0\r\nlock=ON\r\n");
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    CHECK(ws.import_snapshot(1, "/src").ok());
    CHECK(!ws.settings_dirty());
    TransactionResult res;
    CHECK(ws.apply(1, "2026-12-22T00-00-00", &res).ok());
    CHECK_EQ_STR(fs.get_file("/dev/settings/settings.txt"), before);
    // A backup holding different settings must not bring them back either.
    fs.add_file("/app/backups/2026-12-22T00-00-00/settings/settings.txt", "profile=9\r\n");
    CHECK(ws.restore_backup(1, "2026-12-22T00-00-00").ok());
    CHECK(!ws.settings_dirty());
    CHECK(ws.apply(1, "2026-12-22T00-00-01", &res).ok());
    CHECK_EQ_STR(fs.get_file("/dev/settings/settings.txt"), before);
}

TEST(workspace_restore_rejects_a_backup_of_another_model) {
    // A TKO backup uses the same layouts/layout1.txt name.
    FakeFileSystem fs;
    ws_setup(fs);
    fs.add_file("/app/backups/t/manifest.txt", "version=1\nprofile=tko-profile-1\n");
    fs.add_file("/app/backups/t/layouts/layout1.txt", "[a]>[b]\r\nfn [a]>[c]\r\n");
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    CHECK_EQ_INT(ws.restore_backup(1, "t").code, ERR_VALIDATION);
    CHECK(!ws.profile_dirty(1));
}

TEST(workspace_restore_brings_back_a_deleted_lighting_file) {
    FakeFileSystem fs;
    ws_setup(fs);
    const std::string led = fs.get_file("/dev/lighting/led1.txt");
    fs.add_file("/app/backups/t/manifest.txt", "version=1\nprofile=profile-1\n");
    fs.add_file("/app/backups/t/lighting/led1.txt", led);
    fs.files.erase("/dev/lighting/led1.txt");
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    CHECK(ws.restore_backup(1, "t").ok());
    TransactionResult res;
    CHECK(ws.apply(1, "2026-12-23T00-00-00", &res).ok());
    CHECK_EQ_STR(fs.get_file("/dev/lighting/led1.txt"), led);
}

TEST(workspace_failed_import_leaves_the_draft_alone) {
    FakeFileSystem fs;
    ws_setup(fs);
    fs.add_file("/src/manifest.txt", "version=1\nprofile=1\n");
    fs.add_file("/src/layouts/layout1.txt", "<base>\r\n[a]>[b]\r\n");
    fs.add_file("/src/lighting/led1.txt", "[IND1]>[null]\r\n");
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    fs.fail_next(FakeFileSystem::OP_READ, "/src/lighting");
    CHECK(!ws.import_snapshot(1, "/src").ok());
    CHECK(!ws.profile_dirty(1));
    fs.add_file("/src/manifest.txt", "version=10\n");
    CHECK_EQ_INT(ws.import_snapshot(1, "/src").code, ERR_UNSUPPORTED);
}

TEST(workspace_export_stays_off_the_device_however_it_is_spelled) {
    FakeFileSystem fs;
    ws_setup(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    CHECK(ws.load_profile(1).ok());
    const char *bad[] = {"/dev", "/dev/", "/dev/out", "/DEV/out", "/dev\\out", "/dev/a/b"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        CHECK_EQ_INT(ws.export_snapshot(1, bad[i]).code, ERR_INVALID_ARGUMENT);
    }
    CHECK(ws.export_snapshot(1, "/device-export").ok());
}

TEST(workspace_undo_follows_the_order_of_edits_across_files) {
    FakeFileSystem fs;
    ws_setup(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    CHECK(ws.set_remap(1, 0, "a", "b").ok());
    CHECK(ws.set_led(1, 0, "caps", true, 9, 9, 9).ok());
    CHECK(ws.undo(1).ok()); // the LED edit came last
    CHECK(!ws.led_session(1).dirty());
    CHECK(ws.layout_session(1).dirty());
    CHECK(ws.undo(1).ok());
    CHECK(!ws.profile_dirty(1));
    CHECK_EQ_INT(ws.undo(1).code, ERR_NOT_FOUND);
    CHECK(ws.redo(1).ok());
    CHECK(ws.redo(1).ok());
    CHECK(ws.led_session(1).dirty() && ws.layout_session(1).dirty());
    CHECK(!ws.set_led(1, 0, "prof", false, 0, 0, 0).ok()); // needs a colour
}

TEST(workspace_failed_reload_keeps_the_draft) {
    FakeFileSystem fs;
    ws_setup(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    CHECK(ws.set_remap(1, 0, "a", "b").ok());
    fs.files.erase("/dev/layouts/layout1.txt");
    CHECK(!ws.reload_profile(1).ok());
    CHECK(ws.profile_dirty(1));
}

TEST(workspace_undone_import_leaves_no_lighting_file_behind) {
    FakeFileSystem fs;
    ws_setup(fs);
    fs.files.erase("/dev/lighting/led1.txt");
    fs.add_file("/src/manifest.txt", "version=1\nprofile=1\n");
    fs.add_file("/src/lighting/led1.txt", "[IND1]>[null]\r\n");
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    CHECK(ws.import_snapshot(1, "/src").ok());
    CHECK(ws.led_exists(1));
    CHECK(ws.undo(1).ok());
    CHECK(!ws.led_exists(1));
    CHECK(ws.export_snapshot(1, "/out").ok());
    CHECK(!fs.has_file("/out/lighting/led1.txt"));
    // Unresolvable destinations are refused, not guessed at.
    CHECK_EQ_INT(ws.export_snapshot(1, "/missing/../dev/snap").code, ERR_INVALID_ARGUMENT);
    CHECK_EQ_INT(ws.export_snapshot(1, "snap").code, ERR_INVALID_ARGUMENT);
}
