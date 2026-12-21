// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include <cstdio>
#include <string>

#include "device_registry.h"
#include "legacy_format.h"

using namespace kinesis;

namespace {
bool read_fixture(const char *rel, std::string *out) {
    const std::string path = std::string("tests/fixtures/") + rel;
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::string bytes;
    char buf[512];
    size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) bytes.append(buf, n);
    std::fclose(f);
    *out = bytes;
    return true;
}
} // namespace

TEST(device_registry_contract) {
    size_t count = 0;
    const DeviceDescriptor *all = device_descriptors(&count);
    CHECK_EQ_INT(count, 7);
    for (size_t i = 0; i < count; ++i) {
        const DeviceDescriptor &d = all[i];
        CHECK(!d.id.empty());
        CHECK(!d.display_name.empty());
        CHECK(!d.dialect.empty());
        CHECK_EQ_STR(d.transport, "vdrive");
        CHECK(!d.volume_labels.empty());
        CHECK(!d.layout_folder.empty());
        CHECK(!d.layout_file_prefix.empty());
        CHECK(!d.settings_folder.empty());
        CHECK(!d.settings_file.empty());
        CHECK(d.first_programmable_profile >= 1);
        CHECK(d.last_programmable_profile >= d.first_programmable_profile);
        CHECK(d.layer_count >= 1);
        CHECK(d.position_count > 0);
        CHECK(!d.open_vdrive_instruction.empty());
        CHECK(!d.reload_instruction.empty());
        CHECK(!d.firmware_writable);
        CHECK(find_descriptor_by_id(d.id) == &all[i]);
        CHECK(find_descriptor_by_label(d.volume_labels[0]) == &all[i]);
    }
    CHECK(find_descriptor_by_id("nope") == 0);
    CHECK(find_descriptor_by_label("NOPE") == 0);
    CHECK_EQ_STR(find_descriptor_by_id("advantage2")->dialect, "adv2");
    CHECK_EQ_STR(find_descriptor_by_label("ADV360")->id, "adv360-smartset");
    CHECK(find_descriptor_by_label("FS EDGE RGB") != 0);
    CHECK(find_descriptor_by_label("KINESIS FP") != 0);
    CHECK(find_descriptor_by_id("freestyle-edge-rgb")->has_lighting);
    CHECK(!find_descriptor_by_id("freestyle-edge")->has_lighting);
    CHECK(!find_descriptor_by_id("savant-elite2")->has_taphold);
    CHECK(!find_descriptor_by_id("advantage2")->settings_writable_by_user);
}

TEST(device_contract_advantage2_fixture) {
    std::string layout_bytes;
    std::string state_bytes;
    CHECK(read_fixture("advantage2/active/qwerty.txt", &layout_bytes));
    CHECK(read_fixture("advantage2/active/state.txt", &state_bytes));
    LegacyLayout layout = LegacyLayout::parse(layout_bytes, LEGACY_DIALECT_ADV2);
    CHECK_EQ_STR(layout.serialize(), layout_bytes);
    size_t idx = 0;
    CHECK(layout.find_effective_binding(0, "a", &idx));
    CHECK_EQ_STR(layout.line(idx).entry.action, "b");
    CHECK(layout.find_effective_binding(1, "1", &idx));
    CHECK_EQ_STR(layout.line(idx).entry.action, "kp1");
    CHECK(layout.set_remap(1, "1", "kp2").ok());
    CHECK_EQ_STR(layout.line(1).entry.action, "kp2");
    CHECK(layout.serialize().find("[kp-1]>[kp2]") != std::string::npos);
    const size_t before = layout.line_count();
    CHECK(layout.reset_binding(0, "a").ok()); // official reset: the line goes away
    CHECK_EQ_INT(static_cast<int>(layout.line_count()), static_cast<int>(before) - 1);
    CHECK(!layout.find_effective_binding(0, "a", &idx));
    ValidationReport r;
    validate_legacy_layout(layout, legacy_limits_for("tko"), &r);
    CHECK(!r.has_errors());
    LegacySettings state = LegacySettings::parse(state_bytes);
    std::string v;
    CHECK(state.get("startup_file", &v));
    CHECK_EQ_STR(v, "qwerty.txt");
    CHECK(state.patch("macro_speed", "2").ok());
    CHECK_EQ_STR(state.serialize(), "startup_file=qwerty.txt\r\nmacro_speed=2\r\nstatus_play_speed=1\r\n");
}

TEST(device_contract_freestyle_fixtures) {
    const char *files[] = {
        "freestyle-pro/layouts/layout1.txt", "freestyle-edge/layouts/layout1.txt",
        "freestyle-edge-rgb/layouts/layout1.txt", "tko/layouts/layout1.txt"
    };
    for (size_t i = 0; i < 4; ++i) {
        std::string bytes;
        CHECK(read_fixture(files[i], &bytes));
        LegacyLayout layout = LegacyLayout::parse(bytes, LEGACY_DIALECT_FS);
        CHECK_EQ_STR(layout.serialize(), bytes);
        size_t idx = 0;
        CHECK(layout.find_effective_binding(0, "a", &idx));
        CHECK_EQ_STR(layout.line(idx).entry.action, "b");
        CHECK(layout.find_effective_binding(1, "q", &idx));
        CHECK(layout.set_remap(1, "w", "f2").ok());
        CHECK(layout.serialize().find("fn [w]>[f2]") != std::string::npos);
        ValidationReport r;
        validate_legacy_layout(layout, legacy_limits_for("tko"), &r);
        CHECK(!r.has_errors());
    }
    std::string led;
    CHECK(read_fixture("freestyle-edge-rgb/lighting/led1.txt", &led));
    LegacyLedFile ledf = LegacyLedFile::parse(led);
    CHECK_EQ_STR(ledf.serialize(), led);
    ValidationReport lr;
    ledf.validate(&lr);
    CHECK(!lr.has_errors());
    CHECK_EQ_INT(ledf.line_count(), 2);
    std::string settings;
    CHECK(read_fixture("freestyle-edge-rgb/settings/kbd_settings.txt", &settings));
    LegacySettings ks = LegacySettings::parse(settings);
    std::string v;
    CHECK(ks.get("led_mode", &v));
    CHECK_EQ_STR(v, "led1.txt");
    CHECK(ks.patch("status_play_speed", "3").ok());
    CHECK(ks.serialize().find("status_play_speed=3") != std::string::npos);
}

TEST(device_contract_savant_elite2_fixture) {
    std::string pedals;
    CHECK(read_fixture("savant-elite2/active/pedals.txt", &pedals));
    Se2PedalsFile f = Se2PedalsFile::parse(pedals);
    CHECK_EQ_STR(f.serialize(), pedals);
    CHECK_EQ_INT(f.line_count(), 3);
    CHECK(f.line(0).valid);
    CHECK_EQ_STR(f.line(0).pedal, "lpedal");
    CHECK(f.line(1).multi);
    CHECK_EQ_STR(f.line(1).pedal, "mpedal");
    Error e = f.set_pedal("jack2", true, "{h}{i}");
    CHECK(e.ok());
    CHECK(f.serialize().find("{jack2}>{h}{i}") != std::string::npos);
    CHECK(f.set_pedal("bogus", false, "x").code == ERR_INVALID_ARGUMENT);
    ValidationReport r;
    f.validate(&r);
    CHECK(!r.has_errors());
}

TEST(all_descriptors_pass_full_contract_suite) {
    size_t count = 0;
    const DeviceDescriptor *all = device_descriptors(&count);
    CHECK(count >= 7);
    for (size_t i = 0; i < count; ++i) {
        const DeviceDescriptor &d = all[i];
        CHECK(!d.firmware_writable);
        CHECK(!d.firmware_instruction.empty());
        CHECK(d.taphold_ms_min > 0);
        CHECK(d.taphold_ms_max >= d.taphold_ms_min);
        CHECK(d.macro_speed_min > 0);
        CHECK(d.macro_speed_max >= d.macro_speed_min);
        CHECK(d.indicator_count >= 0);
        CHECK(d.max_macros >= 0);
        CHECK(d.max_keystrokes_per_macro >= 0);
        CHECK(d.has_taphold || d.taphold_ms_min == d.taphold_ms_max || d.taphold_ms_min > 0);
        bool known_dialect = d.dialect == "adv360" || d.dialect == "adv2" ||
                             d.dialect == "fs" || d.dialect == "rgb" ||
                             d.dialect == "tko" || d.dialect == "se2";
        CHECK(known_dialect);
        for (size_t l = 0; l < d.volume_labels.size(); ++l) {
            CHECK(find_descriptor_by_label(d.volume_labels[l]) == &all[i]);
        }
        for (size_t j = i + 1; j < count; ++j) {
            CHECK(d.id != all[j].id);
            CHECK(d.dialect != all[j].dialect || d.id == "freestyle-pro" ||
                  d.id == "freestyle-edge" || d.id == "freestyle-edge-rgb" ||
                  d.id == "tko");
        }
    }
}

TEST(device_label_accepts_macos_duplicate_mount_suffix) {
    CHECK(find_descriptor_by_label("ADV360 1") != 0);
    CHECK_EQ_STR(find_descriptor_by_label("adv360 12")->id, "adv360-smartset");
    CHECK(find_descriptor_by_label("ADV360 x") == 0);
    CHECK(find_descriptor_by_label("RANDOM 1") == 0);
    CHECK_EQ_STR(find_descriptor_by_label("FS EDGE RGB")->id, "freestyle-edge-rgb");
}
