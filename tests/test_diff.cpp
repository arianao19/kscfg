// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include <sstream>

#include "diff.h"
#include "line_document.h"

using namespace kinesis;

static std::string apply_diff(const std::vector<DiffLine> &d, const std::string &new_bytes) {
    (void)new_bytes;
    std::string out;
    for (size_t i = 0; i < d.size(); ++i) {
        if (d[i].kind == DiffLine::INSERT_LINE || d[i].kind == DiffLine::EQUAL) {
            out += d[i].raw;
        }
    }
    return out;
}

TEST(diff_equal_has_only_equal_rows) {
    const std::string s = "a\r\nb\nc";
    std::vector<DiffLine> d = diff_lines(s, s);
    CHECK_EQ_INT(d.size(), 3);
    for (size_t i = 0; i < d.size(); ++i) CHECK(d[i].kind == DiffLine::EQUAL);
    CHECK_EQ_INT(changed_line_count(s, s), 0);
}

TEST(diff_replace_insert_delete_and_apply) {
    const std::string a = "one\r\ntwo\r\nthree\r\nfour\r\n";
    const std::string b = "one\r\nTWO\r\ninserted\r\nthree\r\n";
    std::vector<DiffLine> d = diff_lines(a, b);
    CHECK_EQ_STR(apply_diff(d, b), b);
    CHECK(changed_line_count(a, b) > 0);
    int ins = 0, del = 0, eq = 0;
    for (size_t i = 0; i < d.size(); ++i) {
        if (d[i].kind == DiffLine::INSERT_LINE) ++ins;
        else if (d[i].kind == DiffLine::DELETE_LINE) ++del;
        else ++eq;
    }
    CHECK_EQ_INT(eq, 2); // one, three
    CHECK_EQ_INT(ins, 2); // TWO, inserted
    CHECK_EQ_INT(del, 2); // two, four
    CHECK_EQ_INT(changed_line_count(a, b), 4);
}

TEST(diff_apply_matches_new_for_various_edits) {
    const std::string a = "a\nb\nc\nd\ne\n";
    const std::string bs[] = {
        "",
        "a\n",
        "x\na\nb\nc\nd\ne\n",
        "a\nb\nc\nd\ne\nf\n",
        "a\nb\nc\nd\ne\n", // EOL identity included; same bytes
        "a\nB\nc\nd\ne\n",
        "a\nb\nc\n",
        "a\nc\ne\n"
    };
    for (size_t i = 0; i < sizeof(bs) / sizeof(bs[0]); ++i) {
        std::vector<DiffLine> d = diff_lines(a, bs[i]);
        CHECK_EQ_STR(apply_diff(d, bs[i]), bs[i]);
    }
}

TEST(diff_fallback_path_still_valid) {
    // > 4M cells triggers the prefix/suffix fallback.
    std::string a;
    std::string b;
    for (int i = 0; i < 2100; ++i) {
        std::ostringstream oss;
        oss << i << "\r\n";
        a += oss.str();
        b += oss.str();
    }
    b += "tail\r\n";
    std::vector<DiffLine> d = diff_lines(a, b);
    CHECK_EQ_STR(apply_diff(d, b), b);
    CHECK_EQ_INT(changed_line_count(a, b), 1);
}
