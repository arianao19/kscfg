// SPDX-License-Identifier: GPL-3.0-or-later
#include "line_document.h"

namespace kinesis {

LineDocument::LineDocument() {}

LineDocument LineDocument::parse(const std::string &bytes) {
    LineDocument doc;
    size_t start = 0;
    if (bytes.size() >= 3 &&
        static_cast<unsigned char>(bytes[0]) == 0xEF &&
        static_cast<unsigned char>(bytes[1]) == 0xBB &&
        static_cast<unsigned char>(bytes[2]) == 0xBF) {
        doc.bom_ = bytes.substr(0, 3);
        start = 3;
    }
    size_t i = start;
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
        RawLine line;
        line.raw = raw;
        if (raw.size() >= 2 && raw[raw.size() - 2] == '\r' && raw[raw.size() - 1] == '\n') {
            line.eol = EOL_CRLF;
            line.text = raw.substr(0, raw.size() - 2);
        } else if (raw.size() >= 1 && raw[raw.size() - 1] == '\n') {
            line.eol = EOL_LF;
            line.text = raw.substr(0, raw.size() - 1);
        } else {
            line.eol = EOL_None;
            line.text = raw;
        }
        doc.lines_.push_back(line);
    }
    return doc;
}

std::string LineDocument::serialize() const {
    std::string out = bom_;
    out.reserve(bom_.size() + 256);
    for (size_t i = 0; i < lines_.size(); ++i) {
        out += lines_[i].raw;
    }
    return out;
}

std::string LineDocument::eol_bytes(Eol eol) {
    if (eol == EOL_CRLF) return "\r\n";
    if (eol == EOL_LF) return "\n";
    return std::string();
}

Eol LineDocument::dominant_eol() const {
    size_t crlf = 0;
    size_t lf = 0;
    for (size_t i = 0; i < lines_.size(); ++i) {
        if (lines_[i].eol == EOL_CRLF) ++crlf;
        else if (lines_[i].eol == EOL_LF) ++lf;
    }
    // The keyboard writes CRLF; a file with no line breaks also uses CRLF when extending.
    return (lf > crlf) ? EOL_LF : EOL_CRLF;
}

void LineDocument::replace_line_text(size_t index, const std::string &new_text) {
    if (index >= lines_.size()) return;
    RawLine &target = lines_[index];
    target.text = new_text;
    target.raw = new_text + eol_bytes(target.eol);
}

void LineDocument::prepend_to_line_text(size_t index, const std::string &prefix) {
    if (index >= lines_.size()) return;
    replace_line_text(index, prefix + lines_[index].text);
}

void LineDocument::insert_line(size_t index, const std::string &text) {
    if (index > lines_.size()) index = lines_.size();
    Eol eol = dominant_eol();
    if (index == lines_.size() && !lines_.empty()) {
        RawLine &last = lines_[lines_.size() - 1];
        if (last.eol == EOL_None) {
            last.eol = eol;
            last.raw = last.text + eol_bytes(eol);
        }
    }
    RawLine inserted;
    inserted.text = text;
    inserted.eol = eol;
    inserted.raw = text + eol_bytes(eol);
    lines_.insert(lines_.begin() + static_cast<std::ptrdiff_t>(index), inserted);
}

void LineDocument::append_line(const std::string &text) {
    insert_line(lines_.size(), text);
}

void LineDocument::remove_line(size_t index) {
    if (index < lines_.size()) lines_.erase(lines_.begin() + static_cast<std::ptrdiff_t>(index));
}

void LineDocument::assign_bytes(const std::string &bytes) {
    *this = parse(bytes);
}

bool LineDocument::bytes_equal(const LineDocument &other) const {
    return serialize() == other.serialize();
}

} // namespace kinesis
