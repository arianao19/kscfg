// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_TRANSACTION_H
#define KINESIS_TRANSACTION_H

#include <string>
#include <vector>

#include "error.h"

namespace kinesis {

// "a/b"; Windows accepts "/" too.
std::string join_path(const std::string &a, const std::string &b);

// Minimal filesystem interface so the write transaction can be fault-injected and tested
// deterministically; platform implementations provide the real OS behavior.
class FileSystem {
public:
    virtual ~FileSystem() {}

    virtual Error stat(const std::string &path, bool *exists, bool *is_dir) = 0;
    virtual Error make_dirs(const std::string &path) = 0;
    virtual Error list_dir(const std::string &path, std::vector<std::string> *names) = 0;
    virtual Error read_file(const std::string &path, std::string *bytes) = 0;
    virtual Error write_file(const std::string &path, const std::string &bytes) = 0;
    virtual Error fsync_file(const std::string &path) = 0;
    virtual Error fsync_dir(const std::string &path) = 0;
    // Create a new file atomically; returns ERR_BUSY when the path already exists.
    virtual Error create_exclusive(const std::string &path, const std::string &bytes) = 0;
    virtual Error remove_file(const std::string &path) = 0;
    // Absolute form of an existing path, with "." and ".." (and POSIX symlinks) resolved.
    virtual Error real_path(const std::string &path, std::string *out) = 0;
};

// Reads a file that may be missing: a missing file (or a folder in its place) is not an error,
// it leaves *bytes empty and *exists false. A failed stat or read is.
Error read_if_exists(FileSystem *fs, const std::string &path, std::string *bytes, bool *exists);

struct FileChange {
    std::string rel_path; // '/'-separated, relative to device root
    std::string new_bytes;
    bool has_base;          // refuse the write unless the file still holds base_bytes
    std::string base_bytes; // empty also matches a missing file

    FileChange() : has_base(false) {}
    FileChange(const std::string &rel, const std::string &bytes)
        : rel_path(rel), new_bytes(bytes), has_base(false) {}
    FileChange(const std::string &rel, const std::string &bytes, const std::string &base)
        : rel_path(rel), new_bytes(bytes), has_base(true), base_bytes(base) {}
};

struct TransactionRequest {
    std::string device_root;
    std::string app_data_dir;
    std::string profile;
    std::string timestamp; // already safe for a path component
    std::vector<FileChange> changes;
};

struct TransactionResult {
    std::string backup_dir;
    std::string journal_path;
    std::vector<std::string> written;

    TransactionResult() {}
};

struct JournalInfo {
    bool present;
    bool lock_present;
    std::string phase;
    std::string backup_dir;
    std::string detail;
    std::string lock_id;        // lock id recorded in the journal
    std::string lock_holder_id; // id inside write.lock (empty if no lock or an old lock format)

    JournalInfo() : present(false), lock_present(false) {}
    bool interrupted() const {
        return phase == "backing-up" || phase == "writing" || phase == "writing-temp" ||
               phase == "renaming" || phase == "verifying";
    }
    bool failed() const { return phase == "failed"; }
    bool written() const { return phase == "written"; }
};

// Read-only inspection for crash recovery / startup warnings. Never mutates the filesystem.
Error inspect_transaction_state(FileSystem *fs, const std::string &app_data_dir,
                                JournalInfo *info);

// Explicit owner action after an interrupted write: removes write.lock only.
Error clear_write_lock(FileSystem *fs, const std::string &app_data_dir);

// Cooperative progress/cancel hook for long operations. Cancellation is honored only before
// the first device write; once writing begins the transaction completes and verifies.
class ProgressObserver {
public:
    virtual ~ProgressObserver() {}
    virtual void on_phase(const std::string &phase, const std::string &detail) = 0;
    virtual bool cancelled() = 0;
};

class TransactionEngine {
public:
    explicit TransactionEngine(FileSystem *fs);

    Error execute(const TransactionRequest &request, TransactionResult *result,
                  ProgressObserver *observer = 0);

    static std::string checksum_hex(const std::string &bytes);
    static bool is_safe_relative_path(const std::string &rel);
    static bool is_safe_path_component(const std::string &component);

private:
    FileSystem *fs_;
};

} // namespace kinesis

#endif
