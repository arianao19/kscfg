// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_ADV360_LED_H
#define KINESIS_ADV360_LED_H

#include <cstddef>
#include <string>
#include <vector>

#include "error.h"
#include "line_document.h"

namespace kinesis {

struct Adv360LedEntry {
    enum Kind {
        BLANK = 0,
        LED,
        UNPARSED
    };

    Kind kind;
    bool disabled;
    int indicator; // 0..5 for IND1..IND6, -1 if unknown
    std::string func;
    bool has_rgb;
    int r;
    int g;
    int b;

    Adv360LedEntry() : kind(BLANK), disabled(false), indicator(-1), has_rgb(false),
                       r(0), g(0), b(0) {}
};

struct Adv360LedLine {
    RawLine raw;
    Adv360LedEntry entry;
};

class Adv360LedFile {
public:
    Adv360LedFile();

    static Adv360LedFile parse(const std::string &bytes);
    std::string serialize() const;

    size_t line_count() const { return lines_.size(); }
    const Adv360LedLine &line(size_t index) const { return lines_[index]; }
    const std::vector<Adv360LedLine> &lines() const { return lines_; }

    // Add or replace the line for (indicator, func). For layer functions call once per lay*.
    Error upsert_line(int indicator, const std::string &func, bool has_rgb, int r, int g, int b);
    Error disable_line(int indicator, const std::string &func);

private:
    LineDocument doc_;
    std::vector<Adv360LedLine> lines_;

    void rebuild_from_doc();
    Adv360LedEntry parse_entry(const std::string &text) const;
};

bool adv360_parse_led_text(const std::string &text, Adv360LedEntry *out);
bool adv360_is_led_func(const std::string &func);
std::string adv360_format_led(int indicator, const std::string &func, bool has_rgb,
                              int r, int g, int b);

} // namespace kinesis

#endif
