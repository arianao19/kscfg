// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_SESSION_H
#define KINESIS_SESSION_H

#include <string>
#include <vector>

#include "error.h"

namespace kinesis {

// Snapshot-based edit session for one configuration file. Files are small; snapshots keep
// undo/redo exactly reversible and make all state transitions trivial to test.
class EditSession {
public:
    EditSession();

    void load(const std::string &base_bytes);
    const std::string &base() const { return base_; }
    const std::string &current() const { return current_; }

    bool dirty() const { return current_ != base_; }
    Error apply(const std::string &new_bytes);
    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }
    Error undo();
    Error redo();

    // True when pending edits exist and the on-disk bytes no longer match the loaded base.
    bool has_conflict(const std::string &disk_bytes) const;
    int changed_line_count() const;

private:
    std::string base_;
    std::string current_;
    std::vector<std::string> undo_;
    std::vector<std::string> redo_;
};

} // namespace kinesis

#endif
