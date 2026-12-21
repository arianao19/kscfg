// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include "fake_fs.h"

using namespace kinesis;
using testutil::FakeFileSystem;

TEST(transaction_inspect_no_state) {
    FakeFileSystem fs;
    fs.add_dir("/app");
    JournalInfo info;
    CHECK(inspect_transaction_state(&fs, "/app", &info).ok());
    CHECK(!info.present);
    CHECK(!info.lock_present);
    CHECK(!info.interrupted());
}

TEST(transaction_inspect_detects_interrupted_and_failed_phases) {
    FakeFileSystem fs;
    fs.add_dir("/app");
    fs.add_file("/app/write.journal",
                "version=1\nbackup=/app/backups/t1\nphase=renaming\n");
    fs.add_file("/app/write.lock", "x");
    JournalInfo info;
    CHECK(inspect_transaction_state(&fs, "/app", &info).ok());
    CHECK(info.present);
    CHECK(info.lock_present);
    CHECK(info.interrupted());
    CHECK_EQ_STR(info.backup_dir, "/app/backups/t1");

    fs.add_file("/app/write.journal",
                "version=1\nbackup=/app/backups/t2\nphase=failed\ndetail=readback\n");
    CHECK(inspect_transaction_state(&fs, "/app", &info).ok());
    CHECK(info.failed());
    CHECK_EQ_STR(info.detail, "readback");
    CHECK(!info.interrupted());
}
