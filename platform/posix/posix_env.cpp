// SPDX-License-Identifier: GPL-3.0-or-later
#include "posix_env.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#if defined(__APPLE__)
#include <climits>
#include <crt_externs.h>
#include <spawn.h>
#include <sys/wait.h>
#endif
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdio>

#include "posix_fs.h"

namespace kinesis {

namespace {

std::string env_or_empty(const char *name) {
    const char *v = std::getenv(name);
    return v ? std::string(v) : std::string();
}

std::string base_name(const std::string &path) {
    std::string p = path;
    while (p.size() > 1 && p[p.size() - 1] == '/') p.erase(p.size() - 1);
    size_t pos = p.find_last_of('/');
    if (pos == std::string::npos) return p;
    return p.substr(pos + 1);
}

#if defined(__linux__)
std::string unescape_mount_path(const std::string &s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 3 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '7' &&
            s[i + 2] >= '0' && s[i + 2] <= '7' && s[i + 3] >= '0' && s[i + 3] <= '7') {
            const int v = (s[i + 1] - '0') * 64 + (s[i + 2] - '0') * 8 + (s[i + 3] - '0');
            out.push_back(static_cast<char>(v));
            i += 3;
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}
#endif

} // namespace

std::string posix_app_data_dir(const std::string &app_name) {
    const std::string home = env_or_empty("HOME");
#if defined(__APPLE__)
    if (!home.empty()) return home + "/Library/Application Support/" + app_name;
#else
    const std::string xdg = env_or_empty("XDG_CONFIG_HOME");
    if (!xdg.empty()) return xdg + "/" + app_name;
    if (!home.empty()) return home + "/.config/" + app_name;
#endif
    return "." + app_name;
}

std::string posix_timestamp_now() {
    std::time_t t = std::time(0);
    struct tm tmv;
#if defined(_WIN32)
    tmv = *std::localtime(&t);
#else
    localtime_r(&t, &tmv);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H-%M-%S", &tmv);
    return std::string(buf);
}

Error posix_list_volumes(std::vector<VolumeInfo> *out) {
    if (out) out->clear();
#if defined(__APPLE__)
    int count = getfsstat(0, 0, MNT_NOWAIT);
    if (count < 0) return posix_error_from_errno(errno, "getfsstat failed", "/");
    std::vector<struct statfs> buf(static_cast<size_t>(count) + 8);
    count = getfsstat(&buf[0], static_cast<int>(buf.size() * sizeof(struct statfs)), MNT_NOWAIT);
    if (count < 0) return posix_error_from_errno(errno, "getfsstat failed", "/");
    for (int i = 0; i < count; ++i) {
        const std::string path(buf[static_cast<size_t>(i)].f_mntonname);
        const std::string label = base_name(path);
        if (out) out->push_back(VolumeInfo(path, label));
    }
    return Error();
#elif defined(__linux__)
    std::FILE *f = std::fopen("/proc/mounts", "r");
    if (!f) return posix_error_from_errno(errno, "open /proc/mounts failed", "/proc/mounts");
    char line[4096];
    while (std::fgets(line, sizeof(line), f)) {
        std::string s(line);
        size_t sp1 = s.find(' ');
        if (sp1 == std::string::npos) continue;
        size_t sp2 = s.find(' ', sp1 + 1);
        if (sp2 == std::string::npos) sp2 = s.size();
        const std::string mount = unescape_mount_path(s.substr(sp1 + 1, sp2 - sp1 - 1));
        if (mount.empty()) continue;
        if (out) out->push_back(VolumeInfo(mount, base_name(mount)));
    }
    std::fclose(f);
    return Error();
#else
    // BSD (FreeBSD/OpenBSD/NetBSD) getmntinfo.
    struct statfs *buf = 0;
    int count = getmntinfo(&buf, MNT_NOWAIT);
    if (count < 0) return posix_error_from_errno(errno, "getmntinfo failed", "/");
    for (int i = 0; i < count; ++i) {
        const std::string path(buf[i].f_mntonname);
        if (out) out->push_back(VolumeInfo(path, base_name(path)));
    }
    return Error();
#endif
}

bool posix_stdin_is_tty() {
    return ::isatty(STDIN_FILENO) != 0;
}

Error posix_eject_volume(const std::string &mount_path) {
    if (mount_path.empty()) return make_error(ERR_INVALID_ARGUMENT, "empty mount path");
#if defined(__linux__)
    if (umount2(mount_path.c_str(), 0) != 0) {
        return posix_error_from_errno(errno, "unmount failed", mount_path);
    }
#elif defined(__APPLE__)
    // unmount(2) is refused for volumes the system mounted, so ask diskutil. It ejects a whole
    // disk: insist on a mount point, never the disk that merely holds this folder.
    struct statfs fs;
    char resolved[PATH_MAX];
    if (!realpath(mount_path.c_str(), resolved) || statfs(resolved, &fs) != 0) {
        return posix_error_from_errno(errno, "eject failed", mount_path);
    }
    if (std::strcmp(resolved, fs.f_mntonname) != 0) {
        return make_error(ERR_INVALID_ARGUMENT, "not a mounted volume", 0, mount_path);
    }
    char tool[] = "/usr/sbin/diskutil";
    char verb[] = "eject";
    char *argv[] = {tool, verb, resolved, 0};
    pid_t pid = 0;
    const int spawn_error = posix_spawn(&pid, tool, 0, 0, argv, *_NSGetEnviron());
    if (spawn_error != 0) return posix_error_from_errno(spawn_error, "eject failed", mount_path);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return posix_error_from_errno(errno, "eject failed", mount_path);
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        return make_error(ERR_IO, "eject failed; close programs using the drive or eject it in Finder",
                          0, mount_path);
    }
#else
    if (unmount(mount_path.c_str(), 0) != 0) {
        return posix_error_from_errno(errno, "unmount failed", mount_path);
    }
#endif
    return Error();
}

} // namespace kinesis
