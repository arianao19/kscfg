// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include <cstdlib>
#include <string>
#include <unistd.h>
#include <sys/stat.h>

#include "platform/platform.h"
#include "platform/posix/posix_env.h"
#include "platform/posix/posix_fs.h"

using namespace kinesis;

namespace {
std::string temp_dir() {
    char tmpl[] = "/tmp/kinesis-plat-XXXXXX";
    char *d = ::mkdtemp(tmpl);
    return d ? std::string(d) : std::string();
}
} // namespace

TEST(posix_fs_permission_failure_is_typed_and_non_destructive) {
    if (::geteuid() == 0) return; // root bypasses permission checks
    PosixFileSystem fs;
    const std::string root = temp_dir();
    CHECK(!root.empty());
    CHECK(fs.write_file(root + "/f.txt", "old\n").ok());
    CHECK(::chmod((root + "/f.txt").c_str(), 0444) == 0);
    Error e = fs.write_file(root + "/f.txt", "new\n");
    CHECK(!e.ok());
    CHECK(e.code == ERR_PERMISSION || e.code == ERR_IO);
    std::string bytes;
    CHECK(fs.read_file(root + "/f.txt", &bytes).ok());
    CHECK_EQ_STR(bytes, "old\n");
    CHECK(::chmod((root + "/f.txt").c_str(), 0644) == 0);

    CHECK(::chmod(root.c_str(), 0555) == 0);
    Error e2 = fs.write_file(root + "/new.txt", "x\n");
    CHECK(!e2.ok());
    CHECK(::chmod(root.c_str(), 0755) == 0);
    ::unlink((root + "/f.txt").c_str());
    ::rmdir(root.c_str());
}

TEST(posix_env_contract) {
    const std::string app = posix_app_data_dir("kinesis-test");
    CHECK(!app.empty());
    const std::string ts = posix_timestamp_now();
    CHECK(ts.size() >= 19);
    CHECK(ts.find(':') == std::string::npos);
    std::vector<VolumeInfo> volumes;
    CHECK(posix_list_volumes(&volumes).ok());
    CHECK(!volumes.empty());
    CHECK(!posix_eject_volume("/definitely-not-mounted-kinesis").ok());
#if defined(__APPLE__)
    // A folder on some disk must never eject that disk.
    CHECK_EQ_INT(posix_eject_volume("/usr/lib").code, ERR_INVALID_ARGUMENT);
#endif
}

TEST(posix_fs_directory_atomic_and_exclusive_contract) {
    PosixFileSystem fs;
    const std::string root = temp_dir();
    CHECK(!root.empty());
    const std::string nested = root + "/a/b";
    CHECK(fs.make_dirs(nested).ok());
    bool exists = false, is_dir = false;
    CHECK(fs.stat(nested, &exists, &is_dir).ok());
    CHECK(exists && is_dir);
    CHECK(fs.stat(root + "/missing", &exists, &is_dir).ok());
    CHECK(!exists);

    const std::string f1 = nested + "/one.txt";
    const std::string f2 = nested + "/two.txt";
    CHECK(fs.write_file(f1, "one\n").ok());
    CHECK(fs.write_file(f2, "old\n").ok());
    CHECK(fs.fsync_file(f1).ok());
    CHECK(fs.fsync_dir(nested).ok());
    Error ex = fs.create_exclusive(f1, "duplicate\n");
    CHECK(ex.code == ERR_BUSY);
    std::string bytes;
    CHECK(fs.read_file(f1, &bytes).ok());
    CHECK_EQ_STR(bytes, "one\n");
    std::string direct;
    std::string dotted;
    CHECK(fs.real_path(nested, &direct).ok());
    CHECK(fs.real_path(nested + "/../b/.", &dotted).ok());
    CHECK_EQ_STR(dotted, direct);
    CHECK(fs.remove_file(f2).ok());
    std::vector<std::string> names;
    CHECK(fs.list_dir(nested, &names).ok());
    CHECK(names.size() == 1);
    CHECK(names[0] == "one.txt");
    Error missing = fs.read_file(nested + "/nope.txt", &bytes);
    CHECK(missing.code == ERR_NOT_FOUND);
    CHECK(fs.remove_file(f1).ok());
    CHECK(fs.stat(f1, &exists, &is_dir).ok());
    CHECK(!exists);
    ::rmdir(nested.c_str());
    ::rmdir((root + "/a").c_str());
    ::rmdir(root.c_str());
}

TEST(platform_selected_backend_surface_contract) {
    PlatformFileSystem fs;
    const std::string root = temp_dir();
    CHECK(!root.empty());
    CHECK(fs.make_dirs(root).ok());
    CHECK(fs.write_file(root + "/p.txt", "platform\n").ok());
    std::string bytes;
    CHECK(fs.read_file(root + "/p.txt", &bytes).ok());
    CHECK_EQ_STR(bytes, "platform\n");
    CHECK(!platform_app_data_dir("kscfg-test").empty());
    CHECK(platform_timestamp_now().find(':') == std::string::npos);
    std::vector<VolumeInfo> volumes;
    CHECK(platform_list_volumes(&volumes).ok());
    CHECK(!platform_eject_volume(root + "/no-such-volume").ok());
    (void)platform_list_serial_ports();
    (void)platform_stdin_is_tty();
    CHECK(fs.remove_file(root + "/p.txt").ok());
    ::rmdir(root.c_str());
}
