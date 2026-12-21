// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_TEST_FAKE_FS_H
#define KINESIS_TEST_FAKE_FS_H

#include <map>
#include <set>
#include <string>
#include <vector>

#include "transaction.h"

namespace testutil {

std::string parent_dir(const std::string &path);
std::string join(const std::string &a, const std::string &b);

class FakeFileSystem : public kinesis::FileSystem {
public:
    enum Op {
        OP_NONE = 0,
        OP_STAT,
        OP_MAKE_DIRS,
        OP_LIST_DIR,
        OP_READ,
        OP_WRITE,
        OP_FSYNC_FILE,
        OP_FSYNC_DIR,
        OP_RENAME,
        OP_CREATE_EXCLUSIVE,
        OP_REMOVE
    };

    struct Failure {
        Op op;
        std::string path_contains;
        int skip; // fail after N matching calls
        kinesis::ErrorCode code;
        Failure() : op(OP_NONE), skip(0), code(kinesis::ERR_IO) {}
    };

    std::map<std::string, std::string> files;
    std::set<std::string> dirs;
    std::vector<Failure> failures;
    std::string corrupt_read_once_path;
    std::string corrupt_read_once_bytes;
    int corrupt_read_once_skip;
    std::vector<std::string> ops_log;

    FakeFileSystem() : corrupt_read_once_skip(0) { dirs.insert("/"); }

    void add_dir(const std::string &path) { make_dirs(path); }
    void add_file(const std::string &path, const std::string &bytes) {
        const std::string p = parent_dir(path);
        if (p.empty()) make_dirs("/");
        else make_dirs(p);
        files[path] = bytes;
    }
    bool has_file(const std::string &path) const { return files.find(path) != files.end(); }
    std::string get_file(const std::string &path) const {
        std::map<std::string, std::string>::const_iterator it = files.find(path);
        return it == files.end() ? std::string() : it->second;
    }

    void fail_next(Op op, const std::string &path_contains = std::string(),
                   kinesis::ErrorCode code = kinesis::ERR_IO) {
        Failure f;
        f.op = op;
        f.path_contains = path_contains;
        f.skip = 0;
        f.code = code;
        failures.push_back(f);
    }

    kinesis::Error stat(const std::string &path, bool *exists, bool *is_dir) {
        ops_log.push_back("stat " + path);
        kinesis::Error inj = inject(OP_STAT, path);
        if (!inj.ok()) return inj;
        if (dirs.find(path) != dirs.end()) {
            if (exists) *exists = true;
            if (is_dir) *is_dir = true;
            return kinesis::Error();
        }
        if (files.find(path) != files.end()) {
            if (exists) *exists = true;
            if (is_dir) *is_dir = false;
            return kinesis::Error();
        }
        if (exists) *exists = false;
        if (is_dir) *is_dir = false;
        return kinesis::Error();
    }

    kinesis::Error make_dirs(const std::string &path) {
        ops_log.push_back("mkdir " + path);
        kinesis::Error inj = inject(OP_MAKE_DIRS, path);
        if (!inj.ok()) return inj;
        if (path.empty() || path[0] != '/') {
            return kinesis::make_error(kinesis::ERR_INVALID_ARGUMENT, "fake fs requires absolute path");
        }
        std::string cur;
        size_t i = 0;
        while (i < path.size()) {
            while (i < path.size() && path[i] == '/') {
                if (cur.empty()) cur = "/";
                ++i;
            }
            size_t start = i;
            while (i < path.size() && path[i] != '/') ++i;
            if (i > start) {
                const std::string part = path.substr(start, i - start);
                if (cur == "/") cur += part;
                else cur += "/" + part;
                dirs.insert(cur);
            }
        }
        return kinesis::Error();
    }

    kinesis::Error list_dir(const std::string &path, std::vector<std::string> *names) {
        ops_log.push_back("list " + path);
        kinesis::Error inj = inject(OP_LIST_DIR, path);
        if (!inj.ok()) return inj;
        if (dirs.find(path) == dirs.end()) {
            return kinesis::make_error(kinesis::ERR_NOT_FOUND, "not a directory", 0, path);
        }
        if (names) {
            names->clear();
            const std::string prefix = (path == "/") ? std::string("/") : path + "/";
            std::set<std::string> seen;
            for (std::map<std::string, std::string>::const_iterator it = files.begin();
                 it != files.end(); ++it) {
                if (it->first.compare(0, prefix.size(), prefix) == 0) {
                    const std::string rest = it->first.substr(prefix.size());
                    if (rest.find('/') == std::string::npos) seen.insert(rest);
                }
            }
            for (std::set<std::string>::const_iterator it = dirs.begin(); it != dirs.end(); ++it) {
                if (it->compare(0, prefix.size(), prefix) == 0) {
                    const std::string rest = it->substr(prefix.size());
                    if (!rest.empty() && rest.find('/') == std::string::npos) seen.insert(rest);
                }
            }
            for (std::set<std::string>::const_iterator it = seen.begin(); it != seen.end(); ++it) {
                names->push_back(*it);
            }
        }
        return kinesis::Error();
    }

    kinesis::Error read_file(const std::string &path, std::string *bytes) {
        ops_log.push_back("read " + path);
        kinesis::Error inj = inject(OP_READ, path);
        if (!inj.ok()) return inj;
        if (!corrupt_read_once_path.empty() && path == corrupt_read_once_path) {
            if (corrupt_read_once_skip > 0) {
                --corrupt_read_once_skip;
            } else {
                if (bytes) *bytes = corrupt_read_once_bytes;
                corrupt_read_once_path.clear();
                corrupt_read_once_bytes.clear();
                return kinesis::Error();
            }
        }
        std::map<std::string, std::string>::const_iterator it = files.find(path);
        if (it == files.end()) {
            return kinesis::make_error(kinesis::ERR_NOT_FOUND, "file not found", 0, path);
        }
        if (bytes) *bytes = it->second;
        return kinesis::Error();
    }

    kinesis::Error write_file(const std::string &path, const std::string &bytes) {
        ops_log.push_back("write " + path);
        kinesis::Error inj = inject(OP_WRITE, path);
        if (!inj.ok()) return inj;
        const std::string p = parent_dir(path);
        if (!p.empty() && dirs.find(p) == dirs.end()) {
            return kinesis::make_error(kinesis::ERR_NOT_FOUND, "parent missing", 0, p);
        }
        files[path] = bytes;
        return kinesis::Error();
    }

    kinesis::Error fsync_file(const std::string &path) {
        ops_log.push_back("fsync " + path);
        kinesis::Error inj = inject(OP_FSYNC_FILE, path);
        if (!inj.ok()) return inj;
        if (files.find(path) == files.end()) {
            return kinesis::make_error(kinesis::ERR_NOT_FOUND, "file not found", 0, path);
        }
        return kinesis::Error();
    }

    kinesis::Error fsync_dir(const std::string &path) {
        ops_log.push_back("fsyncdir " + path);
        kinesis::Error inj = inject(OP_FSYNC_DIR, path);
        if (!inj.ok()) return inj;
        if (dirs.find(path) == dirs.end()) {
            return kinesis::make_error(kinesis::ERR_NOT_FOUND, "dir not found", 0, path);
        }
        return kinesis::Error();
    }

    kinesis::Error rename_replace(const std::string &from, const std::string &to) {
        ops_log.push_back("rename " + from + " -> " + to);
        kinesis::Error inj = inject(OP_RENAME, to);
        if (!inj.ok()) return inj;
        std::map<std::string, std::string>::iterator it = files.find(from);
        if (it == files.end()) {
            return kinesis::make_error(kinesis::ERR_NOT_FOUND, "source missing", 0, from);
        }
        const std::string p = parent_dir(to);
        if (!p.empty() && dirs.find(p) == dirs.end()) {
            return kinesis::make_error(kinesis::ERR_NOT_FOUND, "target parent missing", 0, p);
        }
        const std::string bytes = it->second;
        files.erase(it);
        files[to] = bytes;
        return kinesis::Error();
    }

    kinesis::Error create_exclusive(const std::string &path, const std::string &bytes) {
        ops_log.push_back("createx " + path);
        kinesis::Error inj = inject(OP_CREATE_EXCLUSIVE, path);
        if (!inj.ok()) return inj;
        if (files.find(path) != files.end() || dirs.find(path) != dirs.end()) {
            return kinesis::make_error(kinesis::ERR_BUSY, "already exists", 0, path);
        }
        const std::string p = parent_dir(path);
        if (!p.empty() && dirs.find(p) == dirs.end()) {
            return kinesis::make_error(kinesis::ERR_NOT_FOUND, "parent missing", 0, p);
        }
        files[path] = bytes;
        return kinesis::Error();
    }

    kinesis::Error remove_file(const std::string &path) {
        ops_log.push_back("remove " + path);
        kinesis::Error inj = inject(OP_REMOVE, path);
        if (!inj.ok()) return inj;
        std::map<std::string, std::string>::iterator it = files.find(path);
        if (it != files.end()) files.erase(it);
        return kinesis::Error();
    }

private:
    kinesis::Error inject(Op op, const std::string &path) {
        for (size_t i = 0; i < failures.size(); ++i) {
            Failure &f = failures[i];
            if (f.op != op) continue;
            if (!f.path_contains.empty() && path.find(f.path_contains) == std::string::npos) continue;
            if (f.skip > 0) {
                --f.skip;
                continue;
            }
            const kinesis::ErrorCode code = f.code;
            failures.erase(failures.begin() + static_cast<std::ptrdiff_t>(i));
            return kinesis::make_error(code, "injected failure");
        }
        return kinesis::Error();
    }
};

} // namespace testutil

#endif
