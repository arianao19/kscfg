// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include <cstdlib>
#include <string>
#include <unistd.h>

#include "platform/posix/posix_fs.h"

using namespace kinesis;

namespace {
std::string make_temp_dir() {
    char tmpl[] = "/tmp/kinesis-posix-XXXXXX";
    char *dir = ::mkdtemp(tmpl);
    if (!dir) return std::string();
    return std::string(dir);
}
} // namespace

TEST(posix_fs_roundtrip_and_errors) {
    PosixFileSystem fs;
    const std::string root = make_temp_dir();
    CHECK(!root.empty());
    Error e = fs.make_dirs(root + "/a/b");
    CHECK(e.ok());
    bool exists = false;
    bool is_dir = false;
    CHECK(fs.stat(root + "/a/b", &exists, &is_dir).ok());
    CHECK(exists && is_dir);
    CHECK(fs.write_file(root + "/a/b/f.txt", "hello\r\n").ok());
    std::string bytes;
    CHECK(fs.read_file(root + "/a/b/f.txt", &bytes).ok());
    CHECK_EQ_STR(bytes, "hello\r\n");
    CHECK(fs.fsync_file(root + "/a/b/f.txt").ok());
    CHECK(fs.fsync_dir(root + "/a/b").ok());
    std::vector<std::string> names;
    CHECK(fs.list_dir(root + "/a/b", &names).ok());
    CHECK_EQ_INT(names.size(), 1);
    CHECK_EQ_STR(names[0], "f.txt");

    CHECK(fs.create_exclusive(root + "/lock", "x").ok());
    Error busy = fs.create_exclusive(root + "/lock", "y");
    CHECK(busy.code == ERR_BUSY);
    CHECK(fs.rename_replace(root + "/a/b/f.txt", root + "/a/b/g.txt").ok());
    CHECK(!fs.stat(root + "/a/b/f.txt", &exists, &is_dir).ok() || !exists);
    CHECK(fs.read_file(root + "/a/b/g.txt", &bytes).ok());
    CHECK_EQ_STR(bytes, "hello\r\n");
    CHECK(fs.remove_file(root + "/a/b/g.txt").ok());
    CHECK(fs.remove_file(root + "/a/b/g.txt").ok()); // idempotent missing

    Error perm = fs.read_file(root + "/does-not-exist", &bytes);
    CHECK(perm.code == ERR_NOT_FOUND);

    ::unlink((root + "/lock").c_str());
    ::rmdir((root + "/a/b").c_str());
    ::rmdir((root + "/a").c_str());
    ::rmdir(root.c_str());
}
