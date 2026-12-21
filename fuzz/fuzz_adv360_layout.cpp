// SPDX-License-Identifier: GPL-3.0-or-later
// Optional libFuzzer harness. Build example:
//   clang++ -std=c++03 -fsanitize=fuzzer,address,undefined -Icore \
//     fuzz/fuzz_adv360_layout.cpp core/*.cpp -o build/fuzz_layout
#include <stddef.h>
#include <stdint.h>
#include <string>

#include "adv360_layout.h"
#include "adv360_led.h"
#include "adv360_settings.h"
#include "adv360_validate.h"
#include "diff.h"
#include "family_catalog.h"
#include "legacy_format.h"
#include "line_document.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    const std::string input(reinterpret_cast<const char *>(data), size);
    kinesis::LineDocument doc = kinesis::LineDocument::parse(input);
    if (doc.serialize() != input) return 1;

    kinesis::Adv360Layout layout = kinesis::Adv360Layout::parse(input);
    if (layout.serialize() != input) return 1;
    kinesis::ValidationReport r;
    kinesis::validate_adv360_layout(layout, &r);

    kinesis::Adv360LedFile led = kinesis::Adv360LedFile::parse(input);
    if (led.serialize() != input) return 1;
    kinesis::ValidationReport lr;
    kinesis::validate_adv360_led(led, &lr);

    kinesis::Adv360Settings settings = kinesis::Adv360Settings::parse(input);
    if (settings.serialize() != input) return 1;
    kinesis::ValidationReport sr;
    kinesis::validate_adv360_settings(settings, &sr);

    // Other SmartSet models: byte-identical round trip, then edits that must keep the rest intact.
    static const char *kFamilies[] = {"advantage2", "freestyle-pro", "tko"};
    for (size_t f = 0; f < 3; ++f) {
        const kinesis::FamilyDef *fam = kinesis::find_family(kFamilies[f]);
        const kinesis::LegacyDialect dialect =
            f == 0 ? kinesis::LEGACY_DIALECT_ADV2 : kinesis::LEGACY_DIALECT_FS;
        kinesis::LegacyLayout legacy = kinesis::LegacyLayout::parse(input, dialect, fam, 0);
        if (legacy.serialize() != input) return 1;
        kinesis::ValidationReport vr;
        validate_legacy_layout(legacy, kinesis::legacy_limits_for(kFamilies[f]), &vr);
        for (size_t i = 0; i < legacy.line_count() && i < 4; ++i) {
            const kinesis::LegacyLine &l = legacy.line(i);
            const std::string pos = l.entry.position;
            const int layer = l.entry_layer;
            if (pos.empty()) continue;
            (void)legacy.reset_binding(layer, pos);
            (void)legacy.set_remap(layer, pos, "null");
            (void)legacy.reset_macro(layer, l.cotriggers, pos);
        }
        kinesis::LegacyLayout again =
            kinesis::LegacyLayout::parse(legacy.serialize(), dialect, fam, 0);
        if (again.serialize() != legacy.serialize()) return 1;
    }
    kinesis::Se2PedalsFile pedals = kinesis::Se2PedalsFile::parse(input);
    if (pedals.serialize() != input) return 1;
    kinesis::ValidationReport pr;
    pedals.validate(&pr, kinesis::find_family("savant-elite2"));
    (void)pedals.set_pedal("lpedal", false, "[a]");

    // Exercise diff on two derived slices without allocating unbounded work.
    const std::string half = input.size() > 512 ? input.substr(0, 512) : input;
    (void)kinesis::diff_lines(half, input.size() > 512 ? input.substr(0, 511) : input);
    return 0;
}
