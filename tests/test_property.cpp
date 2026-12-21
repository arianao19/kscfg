// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include "adv360_layout.h"
#include "adv360_led.h"
#include "adv360_settings.h"
#include "adv360_validate.h"
#include "diff.h"
#include "line_document.h"

using namespace kinesis;

namespace {

struct Rng {
    unsigned long state;
    explicit Rng(unsigned long seed) : state(seed ? seed : 1) {}
    unsigned long next() {
        state = state * 1103515245UL + 12345UL;
        return state;
    }
    int range(int n) { return static_cast<int>((next() >> 8) % static_cast<unsigned long>(n)); }
};

std::string random_bytes(Rng &rng, int max_len) {
    static const char alphabet[] = "abcABC0123<>[]{}=>*+ -_\r\n\t";
    const int alphabet_len = static_cast<int>(sizeof(alphabet)) - 1;
    const int len = rng.range(max_len + 1);
    std::string out;
    for (int i = 0; i < len; ++i) {
        const int which = rng.range(64);
        if (which < 48) {
            const int idx = rng.range(alphabet_len);
            out.push_back(alphabet[idx]);
        } else if (which == 48) {
            out += "\r\n";
        } else if (which == 49) {
            out += "\xEF\xBB\xBF";
        } else {
            out.push_back(static_cast<char>(rng.range(256)));
        }
    }
    return out;
}

std::string apply_diff_rows(const std::vector<DiffLine> &d, const std::string &new_bytes) {
    (void)new_bytes;
    std::string out;
    for (size_t i = 0; i < d.size(); ++i) {
        if (d[i].kind == DiffLine::INSERT_LINE || d[i].kind == DiffLine::EQUAL) {
            out += d[i].raw;
        }
    }
    return out;
}

} // namespace

TEST(property_line_document_roundtrip_random) {
    Rng rng(12345);
    for (int i = 0; i < 400; ++i) {
        const std::string bytes = random_bytes(rng, 120);
        LineDocument doc = LineDocument::parse(bytes);
        CHECK(doc.serialize() == bytes);
    }
}

TEST(property_parsers_roundtrip_and_validate_do_not_crash) {
    Rng rng(98765);
    for (int i = 0; i < 400; ++i) {
        const std::string bytes = random_bytes(rng, 200);
        Adv360Layout layout = Adv360Layout::parse(bytes);
        CHECK(layout.serialize() == bytes);
        ValidationReport r;
        validate_adv360_layout(layout, &r);

        Adv360LedFile led = Adv360LedFile::parse(bytes);
        CHECK(led.serialize() == bytes);
        ValidationReport lr;
        validate_adv360_led(led, &lr);

        Adv360Settings settings = Adv360Settings::parse(bytes);
        CHECK(settings.serialize() == bytes);
    }
}

TEST(property_diff_reconstructs_new_for_random_inputs) {
    Rng rng(555);
    for (int i = 0; i < 120; ++i) {
        const std::string a = random_bytes(rng, 80);
        const std::string b = random_bytes(rng, 80);
        const std::vector<DiffLine> d = diff_lines(a, b);
        CHECK_EQ_STR(apply_diff_rows(d, b), b);
    }
}

TEST(property_layout_edit_preserves_unedited_lines) {
    Rng rng(777);
    const std::string base = "<base>\r\n[a]>[b]\r\n[c]>[d]\r\n<keypad>\n[1]>[kp1]\n";
    for (int i = 0; i < 60; ++i) {
        Adv360Layout layout = Adv360Layout::parse(base);
        const std::string pos = (i % 2 == 0) ? "a" : "1";
        const int layer = (i % 2 == 0) ? 0 : 1;
        const int target_idx = (i % 2 == 0) ? 1 : 4;
        const std::string before = layout.line(static_cast<size_t>(target_idx)).raw.raw;
        Error e = layout.set_remap(layer, pos, "esc");
        CHECK(e.ok());
        CHECK(layout.line(static_cast<size_t>(target_idx)).raw.raw != before);
        CHECK_EQ_STR(layout.line(static_cast<size_t>(i % 2 == 0 ? 4 : 2)).raw.raw,
                     (i % 2 == 0) ? "[1]>[kp1]\n" : "[c]>[d]\r\n");
        (void)rng;
    }
}
