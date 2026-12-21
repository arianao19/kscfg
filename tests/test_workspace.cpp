// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include "fake_fs.h"
#include "workspace.h"

using namespace kinesis;
using testutil::FakeFileSystem;

namespace {

void setup_workspace_fs(FakeFileSystem &fs) {
    fs.add_dir("/dev");
    fs.add_dir("/dev/layouts");
    fs.add_dir("/dev/lighting");
    fs.add_dir("/dev/settings");
    fs.add_dir("/app");
    fs.add_file("/dev/layouts/layout1.txt",
                "<base>\r\n[caps]>[esc]\r\n[q]>[w]\r\n<function1>\r\n[a]>[f1]\r\n");
    fs.add_file("/dev/lighting/led1.txt",
                "[IND1]>[caps][255][0][0]\r\n[IND2]>[null]\r\n");
    fs.add_file("/dev/settings/settings.txt",
                "model=Advantage 360\r\nkbd_fw_r=1.0.69\r\nprofile=1\r\nstatus=2\r\nlock=OFF\r\n");
}

} // namespace

TEST(workspace_open_and_inspect) {
    FakeFileSystem fs;
    setup_workspace_fs(fs);
    Adv360Workspace ws;
    Error e = Adv360Workspace::open(&fs, "/dev", "/app", &ws);
    CHECK(e.ok());
    CHECK_EQ_INT(ws.active_profile(), 1);
    CHECK_EQ_STR(ws.firmware_right(), "1.0.69");
    CHECK_EQ_STR(ws.model(), "Advantage 360");
    CHECK(!ws.profile_loaded(1));
    CHECK(ws.load_profile(1).ok());
    CHECK(ws.profile_loaded(1));
    CHECK(ws.layout_exists(1));
    CHECK(ws.led_exists(1));
    CHECK(!ws.profile_dirty(1));
    CHECK(!ws.any_dirty(1));
    ValidationReport r = ws.validation(1);
    CHECK(!r.has_errors());
    CHECK(!ws.load_profile(0).ok());
    CHECK(!ws.load_profile(10).ok());
}

TEST(workspace_open_requires_settings) {
    FakeFileSystem fs;
    fs.add_dir("/dev");
    fs.add_dir("/app");
    Adv360Workspace ws;
    Error e = Adv360Workspace::open(&fs, "/dev", "/app", &ws);
    CHECK(e.code == ERR_NOT_FOUND);
    fs.add_dir("/dev/settings");
    CHECK(!Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
}

TEST(workspace_edit_plan_apply_transaction) {
    FakeFileSystem fs;
    setup_workspace_fs(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    CHECK(ws.set_remap(1, 0, "a", "b").ok());
    CHECK(ws.profile_dirty(1));
    CHECK(ws.changed_line_count(1) > 0);
    std::vector<FileChange> plan = ws.plan(1);
    CHECK_EQ_INT(plan.size(), 1);
    CHECK_EQ_STR(plan[0].rel_path, "layouts/layout1.txt");
    CHECK(plan[0].new_bytes.find("[a]>[b]") != std::string::npos);

    TransactionResult res;
    Error e = ws.apply(1, "2026-12-20T18-00-00", &res);
    CHECK(e.ok());
    CHECK(!ws.profile_dirty(1));
    CHECK(!ws.any_dirty(1));
    const std::string written = fs.get_file("/dev/layouts/layout1.txt");
    CHECK(written.find("[a]>[b]") != std::string::npos);
    CHECK_EQ_STR(fs.get_file("/app/backups/2026-12-20T18-00-00/layouts/layout1.txt"),
                 "<base>\r\n[caps]>[esc]\r\n[q]>[w]\r\n<function1>\r\n[a]>[f1]\r\n");
    CHECK(!fs.has_file("/app/write.lock"));
    CHECK(fs.get_file("/app/write.journal").find("phase=written") != std::string::npos);
    CHECK_EQ_INT(ws.changed_line_count(1), 0);
}

TEST(workspace_settings_read_only_led_edit_writes_only_led) {
    FakeFileSystem fs;
    setup_workspace_fs(fs);
    const std::string settings_before = fs.get_file("/dev/settings/settings.txt");
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    CHECK(ws.load_profile(1).ok());
    CHECK(ws.patch_setting("profile", "3").code == ERR_UNSUPPORTED); // official app parity
    CHECK(ws.patch_setting("lock", "ON").code == ERR_UNSUPPORTED);
    CHECK(ws.set_led(1, 0, "caps", true, 10, 20, 30).ok());
    std::vector<FileChange> plan = ws.plan(1);
    CHECK_EQ_INT(plan.size(), 1);
    CHECK_EQ_STR(plan[0].rel_path, "lighting/led1.txt");

    TransactionResult res;
    CHECK(ws.apply(1, "t-settings-led", &res).ok());
    CHECK_EQ_STR(fs.get_file("/dev/settings/settings.txt"), settings_before);
    CHECK_EQ_STR(fs.get_file("/dev/lighting/led1.txt"),
                 "[IND1]>[caps][10][20][30]\r\n[IND2]>[null]\r\n");
    CHECK(!ws.any_dirty(1));
}

TEST(workspace_conflict_blocks_write) {
    FakeFileSystem fs;
    setup_workspace_fs(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    CHECK(ws.set_remap(1, 0, "a", "b").ok());
    fs.add_file("/dev/layouts/layout1.txt", "external\n");
    Error e = ws.check_conflicts(1);
    CHECK(e.code == ERR_CONFLICT);
    TransactionResult res;
    e = ws.apply(1, "t-conflict", &res);
    CHECK(e.code == ERR_CONFLICT);
    CHECK_EQ_STR(fs.get_file("/dev/layouts/layout1.txt"), "external\n");
    CHECK(!fs.has_file("/app/write.lock"));
}

TEST(workspace_validation_errors_block_write) {
    FakeFileSystem fs;
    setup_workspace_fs(fs);
    fs.add_file("/dev/layouts/layout1.txt", "<base>\r\n[a]>[bogus]\r\n");
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    CHECK(ws.load_profile(1).ok());
    ValidationReport r = ws.validation(1);
    CHECK(r.has_errors());
    CHECK(ws.set_remap(1, 0, "q", "w").ok()); // core still allows other valid edits
    TransactionResult res;
    Error e = ws.apply(1, "t-invalid", &res);
    CHECK(e.code == ERR_VALIDATION);
    CHECK_EQ_STR(fs.get_file("/dev/layouts/layout1.txt"), "<base>\r\n[a]>[bogus]\r\n");
    CHECK(!fs.has_file("/app/write.lock"));
}

TEST(workspace_no_change_apply_rejected) {
    FakeFileSystem fs;
    setup_workspace_fs(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    Error e = ws.apply(1, "t-none", 0);
    CHECK(!e.ok());
    CHECK(e.code == ERR_INVALID_ARGUMENT);
}

TEST(workspace_missing_layout_profile) {
    FakeFileSystem fs;
    setup_workspace_fs(fs);
    Adv360Workspace ws;
    CHECK(Adv360Workspace::open(&fs, "/dev", "/app", &ws).ok());
    Error e = ws.load_profile(2);
    CHECK(e.code == ERR_NOT_FOUND);
    CHECK(!ws.profile_loaded(2));
}
