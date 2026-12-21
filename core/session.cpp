// SPDX-License-Identifier: GPL-3.0-or-later
#include "session.h"

#include "diff.h"

namespace kinesis {

EditSession::EditSession() {}

void EditSession::load(const std::string &base_bytes) {
    base_ = base_bytes;
    current_ = base_bytes;
    undo_.clear();
    redo_.clear();
}

Error EditSession::apply(const std::string &new_bytes) {
    if (new_bytes == current_) return Error();
    undo_.push_back(current_);
    current_ = new_bytes;
    redo_.clear();
    return Error();
}

Error EditSession::undo() {
    if (undo_.empty()) return make_error(ERR_NOT_FOUND, "nothing to undo");
    redo_.push_back(current_);
    current_ = undo_.back();
    undo_.pop_back();
    return Error();
}

Error EditSession::redo() {
    if (redo_.empty()) return make_error(ERR_NOT_FOUND, "nothing to redo");
    undo_.push_back(current_);
    current_ = redo_.back();
    redo_.pop_back();
    return Error();
}

bool EditSession::has_conflict(const std::string &disk_bytes) const {
    return dirty() && disk_bytes != base_;
}

int EditSession::changed_line_count() const {
    return kinesis::changed_line_count(base_, current_);
}

} // namespace kinesis
