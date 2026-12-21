// SPDX-License-Identifier: GPL-3.0-or-later
#include "diff.h"

#include "line_document.h"

namespace kinesis {

namespace {

struct Line {
    std::string raw;
    std::string text;
};

std::vector<Line> split(const std::string &bytes) {
    std::vector<Line> out;
    size_t i = 0;
    bool first = true;
    while (i < bytes.size()) {
        size_t nl = bytes.find('\n', i);
        std::string raw;
        if (nl == std::string::npos) {
            raw = bytes.substr(i);
            i = bytes.size();
        } else {
            raw = bytes.substr(i, nl + 1 - i);
            i = nl + 1;
        }
        Line l;
        l.raw = raw;
        size_t text_len = raw.size();
        if (text_len >= 2 && raw[text_len - 2] == '\r' && raw[text_len - 1] == '\n') {
            text_len -= 2;
        } else if (text_len >= 1 && raw[text_len - 1] == '\n') {
            text_len -= 1;
        }
        l.text = raw.substr(0, text_len);
        if (first && l.text.size() >= 3 &&
            static_cast<unsigned char>(l.text[0]) == 0xEF &&
            static_cast<unsigned char>(l.text[1]) == 0xBB &&
            static_cast<unsigned char>(l.text[2]) == 0xBF) {
            l.text = l.text.substr(3);
        }
        first = false;
        out.push_back(l);
    }
    return out;
}

void append_equal(std::vector<DiffLine> *out, const Line &l, size_t old_idx, size_t new_idx) {
    DiffLine d;
    d.kind = DiffLine::EQUAL;
    d.old_line = old_idx + 1;
    d.new_line = new_idx + 1;
    d.text = l.text;
    d.raw = l.raw;
    out->push_back(d);
}

void append_delete(std::vector<DiffLine> *out, const Line &l, size_t old_idx) {
    DiffLine d;
    d.kind = DiffLine::DELETE_LINE;
    d.old_line = old_idx + 1;
    d.new_line = 0;
    d.text = l.text;
    d.raw = l.raw;
    out->push_back(d);
}

void append_insert(std::vector<DiffLine> *out, const Line &l, size_t new_idx) {
    DiffLine d;
    d.kind = DiffLine::INSERT_LINE;
    d.old_line = 0;
    d.new_line = new_idx + 1;
    d.text = l.text;
    d.raw = l.raw;
    out->push_back(d);
}

void diff_by_lcs(const std::vector<Line> &a, const std::vector<Line> &b,
                 std::vector<DiffLine> *out) {
    const size_t n = a.size();
    const size_t m = b.size();
    const size_t cols = m + 1;
    std::vector<int> dp((n + 1) * cols, 0);
    for (size_t ii = n; ii > 0; --ii) {
        const size_t i = ii - 1;
        for (size_t jj = m; jj > 0; --jj) {
            const size_t j = jj - 1;
            if (a[i].raw == b[j].raw) {
                dp[i * cols + j] = dp[(i + 1) * cols + (j + 1)] + 1;
            } else {
                int down = dp[(i + 1) * cols + j];
                int right = dp[i * cols + (j + 1)];
                dp[i * cols + j] = (down >= right) ? down : right;
            }
        }
    }
    size_t i = 0;
    size_t j = 0;
    while (i < n && j < m) {
        if (a[i].raw == b[j].raw) {
            append_equal(out, a[i], i, j);
            ++i;
            ++j;
        } else if (dp[(i + 1) * cols + j] >= dp[i * cols + (j + 1)]) {
            append_delete(out, a[i], i);
            ++i;
        } else {
            append_insert(out, b[j], j);
            ++j;
        }
    }
    while (i < n) {
        append_delete(out, a[i], i);
        ++i;
    }
    while (j < m) {
        append_insert(out, b[j], j);
        ++j;
    }
}

void diff_prefix_suffix(const std::vector<Line> &a, const std::vector<Line> &b,
                        std::vector<DiffLine> *out) {
    size_t prefix = 0;
    while (prefix < a.size() && prefix < b.size() && a[prefix].raw == b[prefix].raw) ++prefix;
    size_t a_end = a.size();
    size_t b_end = b.size();
    while (a_end > prefix && b_end > prefix && a[a_end - 1].raw == b[b_end - 1].raw) {
        --a_end;
        --b_end;
    }
    for (size_t i = 0; i < prefix; ++i) append_equal(out, a[i], i, i);
    for (size_t i = prefix; i < a_end; ++i) append_delete(out, a[i], i);
    for (size_t j = prefix; j < b_end; ++j) append_insert(out, b[j], j);
    for (size_t i = a_end, j = b_end; i < a.size(); ++i, ++j) {
        append_equal(out, a[i], i, j);
    }
}

} // namespace

std::vector<DiffLine> diff_lines(const std::string &old_bytes, const std::string &new_bytes) {
    const std::vector<Line> a = split(old_bytes);
    const std::vector<Line> b = split(new_bytes);
    std::vector<DiffLine> out;
    if (a.empty() && b.empty()) return out;
    const size_t cells = (a.size() + 1) * (b.size() + 1);
    const size_t max_cells = 4000000;
    if (cells <= max_cells) {
        diff_by_lcs(a, b, &out);
    } else {
        diff_prefix_suffix(a, b, &out);
    }
    return out;
}

int changed_line_count(const std::string &old_bytes, const std::string &new_bytes) {
    const std::vector<DiffLine> d = diff_lines(old_bytes, new_bytes);
    int n = 0;
    for (size_t i = 0; i < d.size(); ++i) {
        if (d[i].kind != DiffLine::EQUAL) ++n;
    }
    return n;
}

} // namespace kinesis
