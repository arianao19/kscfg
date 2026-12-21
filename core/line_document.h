// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_LINE_DOCUMENT_H
#define KINESIS_LINE_DOCUMENT_H

#include <cstddef>
#include <string>
#include <vector>

namespace kinesis {

enum Eol {
    EOL_None = 0,
    EOL_LF,
    EOL_CRLF
};

struct RawLine {
    std::string raw;  // exact bytes, including EOL if present
    std::string text; // bytes without EOL
    Eol eol;

    RawLine() : eol(EOL_None) {}
};

// Byte-preserving line model: parse() followed by serialize() is the identity for any input.
class LineDocument {
public:
    LineDocument();

    static LineDocument parse(const std::string &bytes);

    bool empty() const { return lines_.empty() && bom_.empty(); }
    size_t line_count() const { return lines_.size(); }
    const RawLine &line(size_t index) const { return lines_[index]; }
    const std::vector<RawLine> &lines() const { return lines_; }
    const std::string &bom() const { return bom_; }

    std::string serialize() const;
    Eol dominant_eol() const;
    static std::string eol_bytes(Eol eol);

    // Text edits never add or remove line breaks; they preserve the line's original EOL.
    void replace_line_text(size_t index, const std::string &new_text);
    void prepend_to_line_text(size_t index, const std::string &prefix);
    // Insert a line using dominant_eol(); if inserting at end of a file whose last line has no
    // EOL, that last line gains dominant_eol() so the new line does not merge into it.
    void insert_line(size_t index, const std::string &text);
    void append_line(const std::string &text);
    // Removes one line with its EOL; neighbouring lines keep their bytes.
    void remove_line(size_t index);

    // Replace the entire bytes, preserving nothing. Used by explicit file-level restores/tests.
    void assign_bytes(const std::string &bytes);

    bool bytes_equal(const LineDocument &other) const;

private:
    std::string bom_;
    std::vector<RawLine> lines_;
};

} // namespace kinesis

#endif
