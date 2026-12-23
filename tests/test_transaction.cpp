// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include "fake_fs.h"

using namespace kinesis;
using testutil::FakeFileSystem;
using testutil::join;

static TransactionRequest make_request(FakeFileSystem &fs) {
    fs.add_dir("/dev");
    fs.add_dir("/dev/layouts");
    fs.add_dir("/dev/lighting");
    fs.add_dir("/app");
    fs.add_file("/dev/layouts/layout1.txt", "old-layout\r\n");
    TransactionRequest req;
    req.device_root = "/dev";
    req.app_data_dir = "/app";
    req.profile = "profile-1";
    req.timestamp = "2026-12-20T10-00-00";
    req.changes.push_back(FileChange("layouts/layout1.txt", "new-layout\r\n"));
    return req;
}

TEST(transaction_success_backup_rename_verify_journal) {
    FakeFileSystem fs;
    TransactionRequest req = make_request(fs);
    req.changes.push_back(FileChange("lighting/led1.txt", "led-new\n"));
    TransactionEngine engine(&fs);
    TransactionResult result;
    Error e = engine.execute(req, &result);
    CHECK(e.ok());
    CHECK_EQ_STR(fs.get_file("/dev/layouts/layout1.txt"), "new-layout\r\n");
    CHECK_EQ_STR(fs.get_file("/dev/lighting/led1.txt"), "led-new\n");
    CHECK(fs.has_file("/app/backups/2026-12-20T10-00-00/layouts/layout1.txt"));
    CHECK_EQ_STR(fs.get_file("/app/backups/2026-12-20T10-00-00/layouts/layout1.txt"),
                 "old-layout\r\n");
    CHECK(fs.has_file("/app/backups/2026-12-20T10-00-00/manifest.txt"));
    const std::string manifest =
        fs.get_file("/app/backups/2026-12-20T10-00-00/manifest.txt");
    CHECK(manifest.find("file=layouts/layout1.txt\tpresent\t") != std::string::npos);
    CHECK(manifest.find("file=lighting/led1.txt\tabsent") != std::string::npos);
    const std::string journal = fs.get_file("/app/write.journal");
    CHECK(journal.find("phase=written") != std::string::npos);
    CHECK(!fs.has_file("/app/write.lock"));
    CHECK(!fs.has_file("/dev/layouts/layout1.txt.kinesis.tmp"));
    CHECK(!fs.has_file("/dev/lighting/led1.txt.kinesis.tmp"));
    CHECK_EQ_INT(result.written.size(), 2);
    CHECK_EQ_STR(result.backup_dir, "/app/backups/2026-12-20T10-00-00");
}

TEST(transaction_busy_when_lock_held_mid_write) {
    FakeFileSystem fs;
    TransactionRequest req = make_request(fs);
    fs.add_file("/app/write.lock", "held");
    fs.add_file("/app/write.journal", "version=1\nphase=writing\nbackup=/app/backups/x\n");
    TransactionEngine engine(&fs);
    Error e = engine.execute(req, 0);
    CHECK(e.code == ERR_BUSY);
    CHECK(e.detail.find("backup=/app/backups/x") != std::string::npos);
    CHECK_EQ_STR(fs.get_file("/dev/layouts/layout1.txt"), "old-layout\r\n");
    CHECK_EQ_STR(fs.get_file("/app/write.lock"), "held");
    CHECK(clear_write_lock(&fs, "/app").ok());
    CHECK(!fs.has_file("/app/write.lock"));
}

TEST(transaction_recovers_stale_lock_only_from_its_own_finished_journal) {
    const char *journals[] = {"version=1\nlock=abc\nphase=written\n",
                              "version=1\nlock=abc\nphase=failed\n"};
    for (size_t i = 0; i < 2; ++i) {
        FakeFileSystem fs;
        TransactionRequest req = make_request(fs);
        fs.add_file("/app/write.lock", "profile=p\nid=abc\n");
        fs.add_file("/app/write.journal", journals[i]);
        TransactionEngine engine(&fs);
        CHECK(engine.execute(req, 0).ok());
        CHECK_EQ_STR(fs.get_file("/dev/layouts/layout1.txt"), "new-layout\r\n");
        CHECK(!fs.has_file("/app/write.lock"));
    }
}

TEST(transaction_keeps_lock_that_may_belong_to_another_running_write) {
    // No journal yet, or the journal of an earlier write: another process (GUI vs CLI) may have
    // just taken the lock. Never steal it; the device stays untouched.
    const char *journals[] = {"", "version=1\nlock=old\nphase=written\n",
                              "version=1\nphase=written\n"};
    for (size_t i = 0; i < 3; ++i) {
        FakeFileSystem fs;
        TransactionRequest req = make_request(fs);
        fs.add_file("/app/write.lock", "profile=p\nid=new\n");
        if (journals[i][0]) fs.add_file("/app/write.journal", journals[i]);
        TransactionEngine engine(&fs);
        CHECK_EQ_INT(engine.execute(req, 0).code, ERR_BUSY);
        CHECK_EQ_STR(fs.get_file("/dev/layouts/layout1.txt"), "old-layout\r\n");
        CHECK_EQ_STR(fs.get_file("/app/write.lock"), "profile=p\nid=new\n");
    }
}

TEST(transaction_backup_failure_leaves_target_untouched) {
    FakeFileSystem fs;
    TransactionRequest req = make_request(fs);
    fs.fail_next(FakeFileSystem::OP_WRITE, "/app/backups");
    TransactionEngine engine(&fs);
    Error e = engine.execute(req, 0);
    CHECK(!e.ok());
    CHECK_EQ_STR(fs.get_file("/dev/layouts/layout1.txt"), "old-layout\r\n");
    CHECK(!fs.has_file("/app/write.lock"));
    CHECK(!fs.has_file("/dev/layouts/layout1.txt.kinesis.tmp"));
}

TEST(transaction_device_write_failure_restores_original) {
    FakeFileSystem fs;
    TransactionRequest req = make_request(fs);
    fs.fail_next(FakeFileSystem::OP_WRITE, "/dev/layouts/layout1.txt");
    TransactionEngine engine(&fs);
    Error e = engine.execute(req, 0);
    CHECK(!e.ok());
    CHECK_EQ_STR(fs.get_file("/dev/layouts/layout1.txt"), "old-layout\r\n");
    CHECK(fs.has_file("/app/backups/2026-12-20T10-00-00/layouts/layout1.txt"));
    CHECK(!fs.has_file("/app/write.lock"));
    const std::string journal = fs.get_file("/app/write.journal");
    CHECK(journal.find("phase=failed") != std::string::npos);
    CHECK(journal.find("detail=write") != std::string::npos);
}

TEST(transaction_second_file_failure_rolls_back_first_and_new_file) {
    FakeFileSystem fs;
    TransactionRequest req = make_request(fs);
    req.changes.push_back(FileChange("lighting/led1.txt", "led-new\n"));
    fs.fail_next(FakeFileSystem::OP_FSYNC_FILE, "/dev/lighting/led1.txt");
    TransactionEngine engine(&fs);
    Error e = engine.execute(req, 0);
    CHECK(!e.ok());
    CHECK_EQ_STR(fs.get_file("/dev/layouts/layout1.txt"), "old-layout\r\n");
    CHECK(!fs.has_file("/dev/lighting/led1.txt"));
    CHECK(!fs.has_file("/app/write.lock"));
}

TEST(transaction_writes_in_place_without_temp_files) {
    FakeFileSystem fs;
    TransactionRequest req = make_request(fs);
    TransactionEngine engine(&fs);
    CHECK(engine.execute(req, 0).ok());
    for (std::map<std::string, std::string>::const_iterator it = fs.files.begin();
         it != fs.files.end(); ++it) {
        CHECK(it->first.find(".tmp") == std::string::npos);
    }
}

TEST(transaction_readback_mismatch_restores_original) {
    FakeFileSystem fs;
    TransactionRequest req = make_request(fs);
    fs.corrupt_read_once_path = "/dev/layouts/layout1.txt";
    fs.corrupt_read_once_bytes = "corrupted";
    fs.corrupt_read_once_skip = 1; // first read is backup capture; second is read-back
    TransactionEngine engine(&fs);
    Error e = engine.execute(req, 0);
    CHECK(!e.ok());
    CHECK(e.message.find("put back") != std::string::npos);
    CHECK_EQ_STR(fs.get_file("/dev/layouts/layout1.txt"), "old-layout\r\n");
    CHECK(fs.has_file("/app/backups/2026-12-20T10-00-00/layouts/layout1.txt"));
    CHECK(!fs.has_file("/app/write.lock"));
    const std::string journal = fs.get_file("/app/write.journal");
    CHECK(journal.find("phase=failed") != std::string::npos);
    CHECK(journal.find("detail=readback") != std::string::npos);
}

TEST(transaction_dir_fsync_failure_restores_original_and_keeps_backup) {
    FakeFileSystem fs;
    TransactionRequest req = make_request(fs);
    fs.fail_next(FakeFileSystem::OP_FSYNC_DIR, "/dev/layouts");
    TransactionEngine engine(&fs);
    Error e = engine.execute(req, 0);
    CHECK(!e.ok());
    CHECK_EQ_STR(fs.get_file("/dev/layouts/layout1.txt"), "old-layout\r\n");
    CHECK(fs.has_file("/app/backups/2026-12-20T10-00-00/layouts/layout1.txt"));
    CHECK(!fs.has_file("/app/write.lock"));
    const std::string journal = fs.get_file("/app/write.journal");
    CHECK(journal.find("detail=dir-fsync") != std::string::npos);
}

TEST(transaction_says_so_when_the_original_cannot_be_put_back) {
    FakeFileSystem fs;
    TransactionRequest req = make_request(fs);
    // Drive pulled out mid-write: the write fails, and so does putting the old bytes back.
    fs.fail_next(FakeFileSystem::OP_WRITE, "/dev/layouts/layout1.txt");
    fs.fail_next(FakeFileSystem::OP_WRITE, "/dev/layouts/layout1.txt");
    TransactionEngine engine(&fs);
    Error e = engine.execute(req, 0);
    CHECK(e.message.find("could NOT be put back") != std::string::npos);
    CHECK(e.detail.find("backup=/app/backups/2026-12-20T10-00-00") != std::string::npos);
    CHECK(fs.get_file("/app/write.journal").find("detail=write rollback-failed") != std::string::npos);
}

TEST(transaction_checks_the_base_again_under_the_lock) {
    FakeFileSystem fs;
    TransactionRequest req = make_request(fs);
    req.changes[0] = FileChange("layouts/layout1.txt", "new\n", "what the editor loaded\n");
    TransactionEngine engine(&fs);
    CHECK_EQ_INT(engine.execute(req, 0).code, ERR_CONFLICT);
    CHECK_EQ_STR(fs.get_file("/dev/layouts/layout1.txt"), "old-layout\r\n");
    CHECK(!fs.has_file("/app/write.lock"));
}

TEST(transaction_failure_before_writing_is_not_an_interrupted_write) {
    FakeFileSystem fs;
    TransactionRequest req = make_request(fs);
    fs.fail_next(FakeFileSystem::OP_WRITE, "/app/backups");
    TransactionEngine engine(&fs);
    CHECK(!engine.execute(req, 0).ok());
    JournalInfo info;
    CHECK(inspect_transaction_state(&fs, "/app", &info).ok());
    CHECK(info.failed());
    CHECK(!info.interrupted());
}

TEST(transaction_rejects_unsafe_and_duplicate_paths_before_lock) {
    FakeFileSystem fs;
    TransactionRequest req = make_request(fs);
    const char *bad[] = {"../x", "/abs", "a/../b", "a\\b", "", "a/"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        TransactionRequest r = req;
        r.changes.clear();
        r.changes.push_back(FileChange(bad[i], "x"));
        TransactionEngine engine(&fs);
        CHECK(!engine.execute(r, 0).ok());
        CHECK(!fs.has_file("/app/write.lock"));
    }
    TransactionRequest dup = req;
    dup.changes.push_back(FileChange("layouts/layout1.txt", "again"));
    TransactionEngine engine(&fs);
    CHECK(!engine.execute(dup, 0).ok());
    CHECK_EQ_STR(fs.get_file("/dev/layouts/layout1.txt"), "old-layout\r\n");
    CHECK(!fs.has_file("/app/write.lock"));
}

TEST(transaction_rejects_missing_parent_dir) {
    FakeFileSystem fs;
    TransactionRequest req = make_request(fs);
    // layout dir exists; lighting does not.
    req.changes.push_back(FileChange("lighting/led1.txt", "x"));
    fs.files.erase("/dev/lighting/led1.txt");
    // remove dir to force missing parent (FakeFileSystem has no remove_dir; use fresh FS)
    FakeFileSystem fs2;
    fs2.add_dir("/dev");
    fs2.add_dir("/app");
    TransactionRequest r2 = req;
    TransactionEngine engine(&fs2);
    Error e = engine.execute(r2, 0);
    CHECK(!e.ok());
    CHECK(!fs2.has_file("/app/write.lock"));
}

TEST(transaction_backup_collision_uses_unique_directory) {
    FakeFileSystem fs;
    fs.add_dir("/dev");
    fs.add_dir("/dev/layouts");
    fs.add_dir("/app");
    fs.add_file("/dev/layouts/layout1.txt", "old\n");
    fs.add_file("/app/backups/2026-12-20T20-00-00/manifest.txt", "old-backup");
    TransactionRequest req;
    req.device_root = "/dev";
    req.app_data_dir = "/app";
    req.profile = "profile-1";
    req.timestamp = "2026-12-20T20-00-00";
    req.changes.push_back(FileChange("layouts/layout1.txt", "new\n"));
    TransactionEngine engine(&fs);
    TransactionResult result;
    Error e = engine.execute(req, &result);
    CHECK(e.ok());
    CHECK_EQ_STR(result.backup_dir, "/app/backups/2026-12-20T20-00-00-1");
    CHECK_EQ_STR(fs.get_file("/app/backups/2026-12-20T20-00-00/manifest.txt"), "old-backup");
    CHECK_EQ_STR(fs.get_file("/app/backups/2026-12-20T20-00-00-1/layouts/layout1.txt"), "old\n");
}

namespace {
class CancellingObserver : public ProgressObserver {
public:
    bool cancel_after_backup;
    std::vector<std::string> phases;
    CancellingObserver() : cancel_after_backup(false) {}
    virtual void on_phase(const std::string &phase, const std::string &) {
        phases.push_back(phase);
        if (cancel_after_backup && phase == "writing") cancel_after_backup = false; // allow first, cancel next
    }
    virtual bool cancelled() {
        return false;
    }
};
class CancelNow : public ProgressObserver {
public:
    bool cancel;
    int phases;
    CancelNow() : cancel(false), phases(0) {}
    virtual void on_phase(const std::string &phase, const std::string &) {
        ++phases;
        if (phase == "backing-up") cancel = true;
    }
    virtual bool cancelled() { return cancel; }
};
} // namespace

TEST(transaction_progress_observer_and_cancel_before_write) {
    FakeFileSystem fs;
    TransactionRequest req = make_request(fs);
    TransactionEngine engine(&fs);
    TransactionResult result;
    CancelNow obs;
    Error e = engine.execute(req, &result, &obs);
    CHECK(e.code == ERR_CANCELLED);
    CHECK(obs.cancel);
    CHECK_EQ_STR(fs.get_file("/dev/layouts/layout1.txt"), "old-layout\r\n");
    CHECK(!fs.has_file("/app/write.lock"));
    CHECK(!fs.has_file("/dev/layouts/layout1.txt.kinesis.tmp"));

    FakeFileSystem fs2;
    TransactionRequest req2 = make_request(fs2);
    TransactionEngine engine2(&fs2);
    CancellingObserver obs2;
    CHECK(engine2.execute(req2, &result, &obs2).ok());
    CHECK(!obs2.phases.empty());
    CHECK_EQ_STR(obs2.phases[0], "planning");
    bool saw_written = false;
    for (size_t i = 0; i < obs2.phases.size(); ++i) if (obs2.phases[i] == "written") saw_written = true;
    CHECK(saw_written);
}

TEST(transaction_busy_file_is_not_reported_as_a_held_lock) {
    FakeFileSystem fs;
    TransactionRequest req = make_request(fs);
    fs.fail_next(FakeFileSystem::OP_WRITE, "/dev/layouts/layout1.txt", ERR_BUSY);
    TransactionEngine engine(&fs);
    CHECK_EQ_INT(engine.execute(req, 0).code, ERR_IO);
    CHECK_EQ_STR(fs.get_file("/dev/layouts/layout1.txt"), "old-layout\r\n");
}
