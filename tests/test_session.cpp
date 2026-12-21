// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include "session.h"

using namespace kinesis;

TEST(session_apply_undo_redo_and_dirty) {
    EditSession s;
    s.load("base\r\n");
    CHECK(!s.dirty());
    CHECK(!s.can_undo());
    CHECK(!s.can_redo());
    CHECK(s.apply("edit1\r\n").ok());
    CHECK(s.dirty());
    CHECK_EQ_INT(s.changed_line_count(), 2); // one delete + one insert
    CHECK(s.apply("edit2\r\n").ok());
    CHECK(s.can_undo());
    CHECK(s.undo().ok());
    CHECK_EQ_STR(s.current(), "edit1\r\n");
    CHECK(s.undo().ok());
    CHECK_EQ_STR(s.current(), "base\r\n");
    CHECK(!s.dirty());
    CHECK(!s.undo().ok());
    CHECK(s.can_redo());
    CHECK(s.redo().ok());
    CHECK_EQ_STR(s.current(), "edit1\r\n");
    CHECK(s.redo().ok());
    CHECK_EQ_STR(s.current(), "edit2\r\n");
    CHECK(!s.redo().ok());
}

TEST(session_noop_apply_does_not_push_history) {
    EditSession s;
    s.load("same");
    CHECK(s.apply("same").ok());
    CHECK(!s.can_undo());
    CHECK(!s.dirty());
}

TEST(session_conflict_detection) {
    EditSession s;
    s.load("base\n");
    CHECK(!s.has_conflict("base\n"));
    CHECK(!s.has_conflict("other\n"));
    CHECK(s.apply("mine\n").ok());
    CHECK(!s.has_conflict("base\n"));
    CHECK(s.has_conflict("other\n"));
    s.undo();
    CHECK(!s.has_conflict("other\n"));
}

TEST(session_new_edit_clears_redo) {
    EditSession s;
    s.load("a");
    s.apply("b");
    s.undo();
    CHECK(s.can_redo());
    s.apply("c");
    CHECK(!s.can_redo());
}
