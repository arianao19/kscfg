// SPDX-License-Identifier: GPL-3.0-or-later
#include "posix_fs.h"

#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace kinesis {

Error posix_error_from_errno(int err, const std::string &what, const std::string &path) {
    ErrorCode code = ERR_IO;
    if (err == ENOENT || err == ENOTDIR) code = ERR_NOT_FOUND;
    else if (err == EACCES || err == EPERM || err == EROFS) code = ERR_PERMISSION;
    else if (err == EEXIST) code = ERR_BUSY;
    else if (err == ENOMEM) code = ERR_INTERNAL;
    Error e = make_error(code, what, 0, path + ": " + std::strerror(err));
    return e;
}

namespace {

Error make_parents(const std::string &path) {
    if (path.empty()) return make_error(ERR_INVALID_ARGUMENT, "empty path");
    if (path == "/") return Error();
    std::string cur;
    size_t i = 0;
    if (path[0] == '/') {
        cur = "/";
        i = 1;
    }
    while (i < path.size()) {
        size_t slash = path.find('/', i);
        std::string part = (slash == std::string::npos) ? path.substr(i)
                                                        : path.substr(i, slash - i);
        if (!part.empty()) {
            if (!cur.empty() && cur[cur.size() - 1] != '/') cur += "/";
            cur += part;
            struct stat st;
            if (::stat(cur.c_str(), &st) != 0) {
                if (errno == ENOENT) {
                    if (::mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST) {
                        return posix_error_from_errno(errno, "mkdir failed", cur);
                    }
                } else {
                    return posix_error_from_errno(errno, "stat failed", cur);
                }
            } else if (!S_ISDIR(st.st_mode)) {
                return make_error(ERR_INVALID_ARGUMENT, "path component is not a directory", 0, cur);
            }
        }
        if (slash == std::string::npos) break;
        i = slash + 1;
    }
    return Error();
}

Error open_for_read(const std::string &path, int *fd_out) {
    int fd = 0;
    do {
        fd = ::open(path.c_str(), O_RDONLY);
    } while (fd < 0 && errno == EINTR);
    if (fd < 0) return posix_error_from_errno(errno, "open failed", path);
    *fd_out = fd;
    return Error();
}

Error read_all(int fd, const std::string &path, std::string *bytes) {
    std::string out;
    char buf[8192];
    for (;;) {
        ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            return posix_error_from_errno(errno, "read failed", path);
        }
        if (n == 0) break;
        out.append(buf, static_cast<size_t>(n));
    }
    if (bytes) *bytes = out;
    return Error();
}

Error write_all(int fd, const std::string &path, const std::string &bytes) {
    size_t off = 0;
    while (off < bytes.size()) {
        ssize_t n = ::write(fd, bytes.data() + off, bytes.size() - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            return posix_error_from_errno(errno, "write failed", path);
        }
        if (n == 0) return make_error(ERR_IO, "short write", 0, path);
        off += static_cast<size_t>(n);
    }
    return Error();
}

Error sync_fd(int fd, const std::string &what, const std::string &path) {
#if defined(F_FULLFSYNC)
    // On macOS fsync() may leave data in the drive's own cache. Not every drive supports the
    // full flush, so any failure falls back to fsync().
    if (::fcntl(fd, F_FULLFSYNC) == 0) return Error();
#endif
    for (;;) {
        if (::fsync(fd) == 0) return Error();
        if (errno == EINTR) continue;
        return posix_error_from_errno(errno, what, path);
    }
}

} // namespace

Error PosixFileSystem::stat(const std::string &path, bool *exists, bool *is_dir) {
    if (path.empty()) return make_error(ERR_INVALID_ARGUMENT, "empty path");
    struct stat st;
    if (::stat(path.c_str(), &st) != 0) {
        if (errno == ENOENT || errno == ENOTDIR) {
            if (exists) *exists = false;
            if (is_dir) *is_dir = false;
            return Error();
        }
        return posix_error_from_errno(errno, "stat failed", path);
    }
    if (exists) *exists = true;
    if (is_dir) *is_dir = S_ISDIR(st.st_mode);
    return Error();
}

Error PosixFileSystem::make_dirs(const std::string &path) {
    return make_parents(path);
}

Error PosixFileSystem::list_dir(const std::string &path, std::vector<std::string> *names) {
    DIR *dir = ::opendir(path.c_str());
    if (!dir) return posix_error_from_errno(errno, "opendir failed", path);
    std::vector<std::string> out;
    errno = 0;
    for (;;) {
        struct dirent *ent = ::readdir(dir);
        if (!ent) {
            if (errno != 0) {
                int e = errno;
                ::closedir(dir);
                return posix_error_from_errno(e, "readdir failed", path);
            }
            break;
        }
        const std::string name(ent->d_name);
        if (name == "." || name == "..") continue;
        out.push_back(name);
    }
    ::closedir(dir);
    if (names) *names = out;
    return Error();
}

Error PosixFileSystem::read_file(const std::string &path, std::string *bytes) {
    int fd = -1;
    Error e = open_for_read(path, &fd);
    if (!e.ok()) return e;
    e = read_all(fd, path, bytes);
    int close_rc = ::close(fd);
    if (e.ok() && close_rc != 0 && errno != EINTR) {
        return posix_error_from_errno(errno, "close failed", path);
    }
    return e;
}

Error PosixFileSystem::write_file(const std::string &path, const std::string &bytes) {
    int fd = -1;
    do {
        fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    } while (fd < 0 && errno == EINTR);
    if (fd < 0) return posix_error_from_errno(errno, "open failed", path);
    Error e = write_all(fd, path, bytes);
    int close_rc = ::close(fd);
    if (e.ok() && close_rc != 0 && errno != EINTR) {
        return posix_error_from_errno(errno, "close failed", path);
    }
    return e;
}

Error PosixFileSystem::fsync_file(const std::string &path) {
    int fd = -1;
    Error e = open_for_read(path, &fd);
    if (!e.ok()) return e;
    e = sync_fd(fd, "fsync failed", path);
    ::close(fd);
    return e;
}

Error PosixFileSystem::fsync_dir(const std::string &path) {
    int fd = 0;
    do {
        fd = ::open(path.c_str(), O_RDONLY);
    } while (fd < 0 && errno == EINTR);
    if (fd < 0) return posix_error_from_errno(errno, "open dir failed", path);
    Error e = sync_fd(fd, "fsync dir failed", path);
    ::close(fd);
    return e;
}

Error PosixFileSystem::create_exclusive(const std::string &path, const std::string &bytes) {
    int fd = -1;
    do {
        fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
    } while (fd < 0 && errno == EINTR);
    if (fd < 0) {
        if (errno == EEXIST) return make_error(ERR_BUSY, "file already exists", 0, path);
        return posix_error_from_errno(errno, "create exclusive failed", path);
    }
    Error e = write_all(fd, path, bytes);
    int close_rc = ::close(fd);
    if (e.ok() && close_rc != 0 && errno != EINTR) {
        e = posix_error_from_errno(errno, "close failed", path);
    }
    // Do not leave a half-written file behind: as a lock it would block every later write.
    if (!e.ok()) ::unlink(path.c_str());
    return e;
}

Error PosixFileSystem::remove_file(const std::string &path) {
    if (::unlink(path.c_str()) != 0) {
        if (errno == ENOENT) return Error();
        return posix_error_from_errno(errno, "unlink failed", path);
    }
    return Error();
}

Error PosixFileSystem::real_path(const std::string &path, std::string *out) {
    char buf[PATH_MAX];
    if (!::realpath(path.c_str(), buf)) return posix_error_from_errno(errno, "realpath failed", path);
    *out = buf;
    return Error();
}

} // namespace kinesis
