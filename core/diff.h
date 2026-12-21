// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_DIFF_H
#define KINESIS_DIFF_H

#include <cstddef>
#include <string>
#include <vector>

namespace kinesis {

struct DiffLine {
    enum Kind {
        EQUAL = 0,
        DELETE_LINE,
        INSERT_LINE
    };

    Kind kind;
    size_t old_line; // 1-based, 0 for insertions
    size_t new_line; // 1-based, 0 for deletions
    std::string text; // text without EOL (BOM stripped on the first line)
    std::string raw;  // exact bytes of the line, including EOL and any BOM

    DiffLine() : kind(EQUAL), old_line(0), new_line(0) {}
};

// Line diff over raw lines (including EOL for equality). Aligns lines with an LCS; falls back
// to prefix/suffix replacement for pathological file sizes (still a valid diff).
std::vector<DiffLine> diff_lines(const std::string &old_bytes, const std::string &new_bytes);

// Insertions + deletions count (diffstat-style).
int changed_line_count(const std::string &old_bytes, const std::string &new_bytes);

} // namespace kinesis

#endif
