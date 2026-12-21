// SPDX-License-Identifier: GPL-3.0-or-later
#include "transaction.h"

#include <stdint.h>

namespace kinesis {

namespace {

std::string join_path(const std::string &a, const std::string &b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    if (a[a.size() - 1] == '/') return a + b;
    return a + "/" + b;
}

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

Error write_journal(FileSystem *fs, const std::string &journal_path,
                    const std::string &profile, const std::string &lock_id,
                    const std::string &backup_dir, const std::vector<FileChange> &changes,
                    const std::string &phase, const std::string &detail) {
    std::string text = "version=1\nprofile=" + profile + "\nlock=" + lock_id + "\nbackup=" +
                       backup_dir + "\nphase=" + phase + "\n";
    for (size_t i = 0; i < changes.size(); ++i) {
        text += "target=" + changes[i].rel_path + "\t" +
                TransactionEngine::checksum_hex(changes[i].new_bytes) + "\n";
    }
    if (!detail.empty()) text += "detail=" + detail + "\n";
    Error je = fs->write_file(journal_path, text);
    if (je.ok()) je = fs->fsync_file(journal_path);
    return je;
}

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

    const std::string journal_path = join_path(app, "write.journal");
    local.journal_path = journal_path;

    // Ensure our app-data directories exist and the backup directory is fresh.
    e = fs_->make_dirs(join_path(app, "backups"));
    if (!e.ok()) {
        fs_->remove_file(lock_path);
        return e;
    }
    std::string backup_dir = join_path(join_path(app, "backups"), request.timestamp);
    bool backup_exists = false;
    bool backup_is_dir = false;
    e = fs_->stat(backup_dir, &backup_exists, &backup_is_dir);
    if (!e.ok()) {
        fs_->remove_file(lock_path);
        return e;
    }
    int suffix = 0;
    while (backup_exists) {
        ++suffix;
        if (suffix > 999) {
            fs_->remove_file(lock_path);
            return make_error(ERR_BUSY, "backup directory collision");
        }
        char digits[8];
        int n = 0;
        int v = suffix;
        do {
            digits[n++] = static_cast<char>('0' + (v % 10));
            v /= 10;
        } while (v > 0 && n < static_cast<int>(sizeof(digits)));
        std::string suffix_str;
        while (n > 0) suffix_str.push_back(digits[--n]);
        backup_dir = join_path(join_path(app, "backups"), request.timestamp + "-" + suffix_str);
        e = fs_->stat(backup_dir, &backup_exists, &backup_is_dir);
        if (!e.ok()) {
            fs_->remove_file(lock_path);
            return e;
        }
    }
    e = fs_->make_dirs(backup_dir);
    if (!e.ok()) {
        fs_->remove_file(lock_path);
        return e;
    }
    local.backup_dir = backup_dir;
    e = write_journal(fs_, journal_path, request.profile, lock_id, backup_dir, request.changes,
                      "backing-up", "");
    if (!e.ok()) {
        fs_->remove_file(lock_path);
        return make_error(e.code, "journal write failed");
    }

    // Phase 1: backup.
    std::string manifest = "version=1\nprofile=" + request.profile + "\n";
    std::vector<std::string> backup_dirs;
    std::vector<bool> old_present(request.changes.size(), false);
    std::vector<std::string> old_bytes_all(request.changes.size());
    for (size_t i = 0; i < request.changes.size(); ++i) {
        if (observer) {
            observer->on_phase("backing-up", request.changes[i].rel_path);
            if (observer->cancelled()) {
                fs_->remove_file(lock_path);
                return make_error(ERR_CANCELLED, "cancelled before device write");
            }
        }
        const std::string rel = request.changes[i].rel_path;
        const std::string target = join_path(root, rel);
        bool exists = false;
        bool is_dir = false;
        e = fs_->stat(target, &exists, &is_dir);
        if (!e.ok()) {
            fs_->remove_file(lock_path);
            return e;
        }
        if (is_dir) {
            fs_->remove_file(lock_path);
            return make_error(ERR_INVALID_ARGUMENT, "target is a directory", 0, target);
        }
        if (!exists) {
            manifest += "file=" + rel + "\tabsent\n";
            continue;
        }
        std::string old_bytes;
        e = fs_->read_file(target, &old_bytes);
        if (!e.ok()) {
            fs_->remove_file(lock_path);
            return e;
        }
        const std::string bpath = join_path(backup_dir, rel);
        const std::string bparent = dirname_of(bpath);
        e = fs_->make_dirs(bparent);
        if (!e.ok()) {
            fs_->remove_file(lock_path);
            return e;
        }
        e = fs_->write_file(bpath, old_bytes);
        if (!e.ok()) {
            fs_->remove_file(lock_path);
            return make_error(e.code, "backup write failed", 0, rel);
        }
        e = fs_->fsync_file(bpath);
        if (!e.ok()) {
            fs_->remove_file(lock_path);
            return make_error(e.code, "backup flush failed", 0, rel);
        }
        backup_dirs.push_back(bparent);
        old_present[i] = true;
        old_bytes_all[i] = old_bytes;
        manifest += "file=" + rel + "\tpresent\t" + checksum_hex(old_bytes) + "\n";
    }
    const std::string manifest_path = join_path(backup_dir, "manifest.txt");
    e = fs_->write_file(manifest_path, manifest);
    if (!e.ok()) {
        fs_->remove_file(lock_path);
        return make_error(e.code, "backup manifest write failed");
    }
    e = fs_->fsync_file(manifest_path);
    if (!e.ok()) {
        fs_->remove_file(lock_path);
        return make_error(e.code, "backup manifest flush failed");
    }
    backup_dirs.push_back(backup_dir);
    for (size_t i = 0; i < backup_dirs.size(); ++i) {
        e = fs_->fsync_dir(backup_dirs[i]);
        if (!e.ok()) {
            fs_->remove_file(lock_path);
            return make_error(e.code, "backup directory flush failed", 0, backup_dirs[i]);
        }
    }

    if (observer) {
        observer->on_phase("writing", "");
        if (observer->cancelled()) {
            fs_->remove_file(lock_path);
            return make_error(ERR_CANCELLED, "cancelled before device write");
        }
    }
    e = write_journal(fs_, journal_path, request.profile, lock_id, backup_dir, request.changes,
                      "writing", "");
    if (!e.ok()) {
        fs_->remove_file(lock_path);
        return make_error(e.code, "journal write failed");
    }

    // Phase 2: overwrite each target in place, like the official SmartSet app. The keyboard
    // firmware is only known to accept in-place writes; the backup above covers recovery.
    for (size_t i = 0; i < request.changes.size(); ++i) {
        const std::string rel = request.changes[i].rel_path;
        const std::string target = join_path(root, rel);
        if (observer) observer->on_phase("writing", rel);
        e = fs_->write_file(target, request.changes[i].new_bytes);
        if (e.ok()) e = fs_->fsync_file(target);
        if (!e.ok()) {
            // Best effort: put back what this transaction already touched (0..i).
            for (size_t k = 0; k <= i; ++k) {
                const std::string t = join_path(root, request.changes[k].rel_path);
                if (old_present[k]) {
                    if (fs_->write_file(t, old_bytes_all[k]).ok()) fs_->fsync_file(t);
                } else {
                    fs_->remove_file(t);
                }
            }
            write_journal(fs_, journal_path, request.profile, lock_id, backup_dir, request.changes,
                          "failed", "write");
            fs_->remove_file(lock_path);
            return make_error(e.code, "device write failed", 0, rel + " backup=" + backup_dir);
        }
        local.written.push_back(rel);
    }
    for (size_t i = 0; i < request.changes.size(); ++i) {
        const std::string parent = dirname_of(join_path(root, request.changes[i].rel_path));
        e = fs_->fsync_dir(parent);
        if (!e.ok()) {
            write_journal(fs_, journal_path, request.profile, lock_id, backup_dir, request.changes,
                          "failed", "dir-fsync");
            fs_->remove_file(lock_path);
            return make_error(e.code, "directory flush failed", 0, parent);
        }
    }

    // Phase 4: read-back verification.
    if (observer) observer->on_phase("verifying", "");
    e = write_journal(fs_, journal_path, request.profile, lock_id, backup_dir, request.changes,
                      "verifying", "");
    if (!e.ok()) {
        fs_->remove_file(lock_path);
        return make_error(e.code, "journal write failed");
    }
    for (size_t i = 0; i < request.changes.size(); ++i) {
        const std::string target = join_path(root, request.changes[i].rel_path);
        std::string actual;
        e = fs_->read_file(target, &actual);
        if (!e.ok() || actual != request.changes[i].new_bytes) {
            write_journal(fs_, journal_path, request.profile, lock_id, backup_dir, request.changes,
                          "failed", "readback");
            fs_->remove_file(lock_path);
            if (result) *result = local;
            return make_error(ERR_IO, "read-back verification failed", 0,
                              request.changes[i].rel_path + " backup=" + backup_dir);
        }
    }

    if (observer) observer->on_phase("written", request.profile);
    e = write_journal(fs_, journal_path, request.profile, lock_id, backup_dir, request.changes,
                      "written", "");
    if (!e.ok()) {
        fs_->remove_file(lock_path);
        return make_error(e.code, "journal finalization failed");
    }
    fs_->remove_file(lock_path);
    if (result) *result = local;
    return Error();
}

} // namespace kinesis
