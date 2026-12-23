// SPDX-License-Identifier: GPL-3.0-or-later
#include "transaction.h"

#include <stdint.h>

#include "adv360_catalog.h"

namespace kinesis {

std::string join_path(const std::string &a, const std::string &b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    if (a[a.size() - 1] == '/') return a + b;
    return a + "/" + b;
}

Error read_if_exists(FileSystem *fs, const std::string &path, std::string *bytes, bool *exists) {
    bytes->clear();
    bool is_dir = false;
    Error e = fs->stat(path, exists, &is_dir);
    if (!e.ok()) return e;
    if (is_dir) *exists = false;
    return *exists ? fs->read_file(path, bytes) : e;
}

namespace {

std::string dirname_of(const std::string &path) {
    size_t pos = path.find_last_of('/');
    if (pos == std::string::npos) return std::string();
    if (pos == 0) return "/";
    return path.substr(0, pos);
}

std::string strip_trailing_slash(const std::string &path) {
    std::string out = path;
    while (out.size() > 1 && out[out.size() - 1] == '/') out.erase(out.size() - 1);
    return out;
}

// Holds write.lock for one attempt; every return path releases it.
class WriteLock {
public:
    WriteLock(FileSystem *fs, const std::string &path) : fs_(fs), path_(path) {}
    ~WriteLock() { fs_->remove_file(path_); }

private:
    WriteLock(const WriteLock &);
    WriteLock &operator=(const WriteLock &);
    FileSystem *fs_;
    std::string path_;
};

Error cancelled_error() { return make_error(ERR_CANCELLED, "cancelled before device write"); }

// One locked write: backup, in-place write, read-back. `step` names the running step and
// `touched` counts the device files that may no longer hold their old bytes.
class Attempt {
public:
    Attempt(FileSystem *fs, const TransactionRequest &req, const std::string &root,
            const std::string &app, const std::string &lock_id, ProgressObserver *observer)
        : step("backup"), touched(0), fs_(fs), req_(req), root_(root), app_(app),
          lock_id_(lock_id), observer_(observer), old_(req.changes.size()) {}

    Error run() {
        Error e = make_backup_dir();
        if (e.ok()) e = journal("backing-up", "");
        if (e.ok()) e = backup();
        if (e.ok()) e = write();
        if (e.ok()) e = verify();
        if (!e.ok()) return e;
        step = "journal";
        phase("written", req_.profile);
        return journal("written", "");
    }

    // Puts back the old bytes of every touched file. False when any of them could not be restored.
    bool rollback() {
        bool ok = true;
        for (size_t i = 0; i < touched; ++i) {
            const std::string t = target(i);
            Error e;
            if (old_[i].present) {
                e = fs_->write_file(t, old_[i].bytes);
                if (e.ok()) e = fs_->fsync_file(t);
            } else {
                e = fs_->remove_file(t);
            }
            if (!e.ok()) ok = false;
        }
        return ok;
    }

    Error journal(const std::string &phase_name, const std::string &detail) {
        std::string text = "version=1\nprofile=" + req_.profile + "\nlock=" + lock_id_ +
                           "\nbackup=" + backup_dir + "\nphase=" + phase_name + "\n";
        for (size_t i = 0; i < req_.changes.size(); ++i) {
            text += "target=" + rel(i) + "\t" +
                    TransactionEngine::checksum_hex(req_.changes[i].new_bytes) + "\n";
        }
        if (!detail.empty()) text += "detail=" + detail + "\n";
        const std::string path = join_path(app_, "write.journal");
        Error e = fs_->write_file(path, text);
        if (e.ok()) e = fs_->fsync_file(path);
        if (!e.ok()) return make_error(e.code, "journal write failed", 0, e.detail);
        return e;
    }

    std::string backup_dir;
    std::string step;
    size_t touched;

private:
    struct OldFile {
        bool present;
        std::string bytes;
        OldFile() : present(false) {}
    };

    const std::string &rel(size_t i) const { return req_.changes[i].rel_path; }
    std::string target(size_t i) const { return join_path(root_, rel(i)); }
    void phase(const std::string &name, const std::string &detail) {
        if (observer_) observer_->on_phase(name, detail);
    }
    bool cancelled() { return observer_ && observer_->cancelled(); }

    Error make_backup_dir() {
        const std::string base = join_path(join_path(app_, "backups"), req_.timestamp);
        for (int suffix = 0; suffix <= 999; ++suffix) {
            const std::string dir = suffix ? base + "-" + format_uint(suffix) : base;
            bool exists = false;
            Error e = fs_->stat(dir, &exists, 0);
            if (!e.ok()) return e;
            if (exists) continue;
            backup_dir = dir;
            return fs_->make_dirs(dir);
        }
        return make_error(ERR_BUSY, "backup directory collision");
    }

    Error write_backup_file(const std::string &name, const std::string &bytes) {
        const std::string path = join_path(backup_dir, name);
        Error e = fs_->make_dirs(dirname_of(path));
        if (e.ok()) e = fs_->write_file(path, bytes);
        if (e.ok()) e = fs_->fsync_file(path);
        if (e.ok()) e = fs_->fsync_dir(dirname_of(path));
        if (!e.ok()) return make_error(e.code, "backup write failed", 0, name + ": " + e.detail);
        return e;
    }

    Error backup() {
        std::string manifest = "version=1\nprofile=" + req_.profile + "\n";
        for (size_t i = 0; i < req_.changes.size(); ++i) {
            phase("backing-up", rel(i));
            if (cancelled()) return cancelled_error();
            bool is_dir = false;
            Error e = fs_->stat(target(i), &old_[i].present, &is_dir);
            if (!e.ok()) return e;
            if (is_dir) return make_error(ERR_INVALID_ARGUMENT, "target is a directory", 0, target(i));
            if (old_[i].present) {
                e = fs_->read_file(target(i), &old_[i].bytes);
                if (!e.ok()) return e;
            }
            // Checked again under the lock: another kscfg may have written since the edit began.
            if (req_.changes[i].has_base && old_[i].bytes != req_.changes[i].base_bytes) {
                return make_error(ERR_CONFLICT, "file changed on disk", 0, rel(i));
            }
            if (!old_[i].present) {
                manifest += "file=" + rel(i) + "\tabsent\n";
                continue;
            }
            e = write_backup_file(rel(i), old_[i].bytes);
            if (!e.ok()) return e;
            manifest += "file=" + rel(i) + "\tpresent\t" +
                        TransactionEngine::checksum_hex(old_[i].bytes) + "\n";
        }
        return write_backup_file("manifest.txt", manifest);
    }

    // Overwrites each target in place, like the official SmartSet app. The keyboard firmware is
    // only known to accept in-place writes; the backup covers recovery.
    Error write() {
        phase("writing", "");
        if (cancelled()) return cancelled_error();
        Error e = journal("writing", "");
        if (!e.ok()) return e;
        step = "write";
        for (size_t i = 0; i < req_.changes.size(); ++i) {
            phase("writing", rel(i));
            touched = i + 1;
            e = fs_->write_file(target(i), req_.changes[i].new_bytes);
            if (e.ok()) e = fs_->fsync_file(target(i));
            if (!e.ok()) return make_error(e.code, "device write failed", 0, rel(i));
        }
        step = "dir-fsync";
        for (size_t i = 0; i < req_.changes.size(); ++i) {
            e = fs_->fsync_dir(dirname_of(target(i)));
            if (!e.ok()) return make_error(e.code, "directory flush failed", 0, rel(i));
        }
        return Error();
    }

    Error verify() {
        step = "readback";
        phase("verifying", "");
        Error e = journal("verifying", "");
        if (!e.ok()) return e;
        for (size_t i = 0; i < req_.changes.size(); ++i) {
            std::string actual;
            e = fs_->read_file(target(i), &actual);
            if (!e.ok() || actual != req_.changes[i].new_bytes) {
                return make_error(ERR_IO, "read-back verification failed", 0, rel(i));
            }
        }
        return Error();
    }

    FileSystem *fs_;
    const TransactionRequest &req_;
    std::string root_;
    std::string app_;
    std::string lock_id_;
    ProgressObserver *observer_;
    std::vector<OldFile> old_;
};

} // namespace

Error inspect_transaction_state(FileSystem *fs, const std::string &app_data_dir,
                                JournalInfo *info) {
    if (!fs) return make_error(ERR_INTERNAL, "no filesystem");
    JournalInfo local;
    const std::string app = strip_trailing_slash(app_data_dir);
    bool lock_exists = false;
    Error e = fs->stat(join_path(app, "write.lock"), &lock_exists, 0);
    if (!e.ok()) return e;
    local.lock_present = lock_exists;
    if (lock_exists) {
        std::string lock_bytes;
        if (fs->read_file(join_path(app, "write.lock"), &lock_bytes).ok()) {
            const size_t at = lock_bytes.find("id=");
            if (at != std::string::npos) {
                const size_t end = lock_bytes.find('\n', at);
                local.lock_holder_id =
                    lock_bytes.substr(at + 3, end == std::string::npos ? std::string::npos : end - at - 3);
            }
        }
    }

    const std::string journal_path = join_path(app, "write.journal");
    bool journal_exists = false;
    e = fs->stat(journal_path, &journal_exists, 0);
    if (!e.ok()) return e;
    if (journal_exists) {
        std::string bytes;
        e = fs->read_file(journal_path, &bytes);
        if (!e.ok()) return e;
        local.present = true;
        size_t start = 0;
        while (start <= bytes.size()) {
            size_t nl = bytes.find('\n', start);
            std::string line = (nl == std::string::npos) ? bytes.substr(start)
                                                          : bytes.substr(start, nl - start);
            size_t eq = line.find('=');
            if (eq != std::string::npos) {
                const std::string key = line.substr(0, eq);
                const std::string value = line.substr(eq + 1);
                if (key == "phase") local.phase = value;
                else if (key == "backup") local.backup_dir = value;
                else if (key == "detail") local.detail = value;
                else if (key == "lock") local.lock_id = value;
            }
            if (nl == std::string::npos) break;
            start = nl + 1;
        }
    }
    if (info) *info = local;
    return Error();
}

Error clear_write_lock(FileSystem *fs, const std::string &app_data_dir) {
    if (!fs) return make_error(ERR_INTERNAL, "no filesystem");
    const std::string lock = join_path(strip_trailing_slash(app_data_dir), "write.lock");
    bool exists = false;
    Error e = fs->stat(lock, &exists, 0);
    if (!e.ok() || !exists) return e;
    return fs->remove_file(lock);
}

TransactionEngine::TransactionEngine(FileSystem *fs) : fs_(fs) {}

std::string TransactionEngine::checksum_hex(const std::string &bytes) {
    // FNV-1a 32-bit: a stable manifest checksum; verification uses exact byte comparison.
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < bytes.size(); ++i) {
        h ^= static_cast<unsigned char>(bytes[i]);
        h *= 16777619u;
    }
    static const char hex[] = "0123456789abcdef";
    std::string out(8, '0');
    for (int i = 7; i >= 0; --i) {
        out[static_cast<size_t>(i)] = hex[h & 0xF];
        h >>= 4;
    }
    return out;
}

bool TransactionEngine::is_safe_path_component(const std::string &component) {
    if (component.empty()) return false;
    if (component == "." || component == "..") return false;
    for (size_t i = 0; i < component.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(component[i]);
        if (c == '/' || c == '\\' || c == 0 || c < 0x20) return false;
        if (c == ':' && i == 1) return false; // drive-letter-like component
    }
    return true;
}

bool TransactionEngine::is_safe_relative_path(const std::string &rel) {
    if (rel.empty()) return false;
    if (rel[0] == '/') return false;
    if (rel[rel.size() - 1] == '/') return false;
    size_t start = 0;
    while (start <= rel.size()) {
        size_t slash = rel.find('/', start);
        std::string part = (slash == std::string::npos) ? rel.substr(start)
                                                        : rel.substr(start, slash - start);
        if (!is_safe_path_component(part)) return false;
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    return true;
}

Error TransactionEngine::execute(const TransactionRequest &request, TransactionResult *result,
                                 ProgressObserver *observer) {
    if (!fs_) return make_error(ERR_INTERNAL, "no filesystem");
    TransactionResult local;
    if (result) *result = local;

    if (request.device_root.empty() || request.app_data_dir.empty()) {
        return make_error(ERR_INVALID_ARGUMENT, "device root and app data dir are required");
    }
    if (request.changes.empty()) {
        return make_error(ERR_INVALID_ARGUMENT, "no changes to write");
    }
    if (!is_safe_path_component(request.timestamp)) {
        return make_error(ERR_INVALID_ARGUMENT, "unsafe backup timestamp");
    }
    const std::string root = strip_trailing_slash(request.device_root);
    const std::string app = strip_trailing_slash(request.app_data_dir);

    bool root_exists = false;
    bool root_is_dir = false;
    Error e = fs_->stat(root, &root_exists, &root_is_dir);
    if (!e.ok()) return e;
    if (!root_exists || !root_is_dir) {
        return make_error(ERR_NOT_FOUND, "device root is not a directory", 0, root);
    }

    // Validate all change paths and detect duplicates before touching anything.
    for (size_t i = 0; i < request.changes.size(); ++i) {
        if (!is_safe_relative_path(request.changes[i].rel_path)) {
            return make_error(ERR_INVALID_ARGUMENT, "unsafe relative path", 0,
                              request.changes[i].rel_path);
        }
        for (size_t j = 0; j < i; ++j) {
            if (request.changes[j].rel_path == request.changes[i].rel_path) {
                return make_error(ERR_INVALID_ARGUMENT, "duplicate change path", 0,
                                  request.changes[i].rel_path);
            }
        }
        const std::string parent = dirname_of(join_path(root, request.changes[i].rel_path));
        bool pexists = false;
        bool pdir = false;
        e = fs_->stat(parent, &pexists, &pdir);
        if (!e.ok()) return e;
        if (!pexists || !pdir) {
            return make_error(ERR_NOT_FOUND, "target directory does not exist", 0, parent);
        }
    }

    if (observer) {
        observer->on_phase("planning", request.profile);
        if (observer->cancelled()) return make_error(ERR_CANCELLED, "cancelled before write");
    }
    const std::string lock_path = join_path(app, "write.lock");
    // Unique per attempt, so another process (GUI and CLI at once) can tell whose lock it is.
    std::string seed = request.timestamp + "\n" + request.profile + "\n";
    for (size_t a = reinterpret_cast<size_t>(this) ^ reinterpret_cast<size_t>(&seed); a; a >>= 4) {
        seed.push_back(static_cast<char>('a' + (a & 0xF)));
    }
    for (size_t i = 0; i < request.changes.size(); ++i) seed += checksum_hex(request.changes[i].new_bytes);
    const std::string lock_id = checksum_hex(seed) + checksum_hex(seed + "#");
    const std::string lock_text = "profile=" + request.profile + "\nid=" + lock_id + "\n";
    e = fs_->create_exclusive(lock_path, lock_text);
    if (!e.ok() && e.code == ERR_BUSY) {
        // Only clear a lock whose own journal says its write finished (written/failed): the
        // holder crashed before removing it. A lock without a matching journal may belong to a
        // write that is starting right now, so it stays until the user clears it.
        JournalInfo prev;
        if (inspect_transaction_state(fs_, app, &prev).ok() && prev.present && !prev.interrupted() &&
            !prev.lock_id.empty() && prev.lock_id == prev.lock_holder_id) {
            fs_->remove_file(lock_path);
            e = fs_->create_exclusive(lock_path, lock_text);
        }
        if (!e.ok() && e.code == ERR_BUSY) {
            return make_error(ERR_BUSY,
                              "write lock held: another write is running or a previous write "
                              "was interrupted; check the device, restore the backup if needed, "
                              "then clear the lock",
                              0, "phase=" + prev.phase + " backup=" + prev.backup_dir);
        }
    }
    if (!e.ok()) return e;

    const WriteLock lock(fs_, lock_path);
    Attempt attempt(fs_, request, root, app, lock_id, observer);
    e = attempt.run();
    // Callers read ERR_BUSY as "write lock held". We hold it here, so this is a busy file.
    if (e.code == ERR_BUSY) e.code = ERR_IO;
    local.backup_dir = attempt.backup_dir;
    local.journal_path = join_path(app, "write.journal");
    if (!e.ok()) {
        const bool restored = attempt.rollback();
        attempt.journal("failed", attempt.step + (restored ? "" : " rollback-failed"));
        if (attempt.touched > 0) {
            e.message += restored ? "; the original files were put back"
                                  : "; the original files could NOT be put back, restore the backup";
            e.detail += " backup=" + attempt.backup_dir;
        }
    } else {
        for (size_t i = 0; i < request.changes.size(); ++i) {
            local.written.push_back(request.changes[i].rel_path);
        }
    }
    if (result) *result = local;
    return e;
}

} // namespace kinesis
