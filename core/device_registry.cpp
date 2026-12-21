// SPDX-License-Identifier: GPL-3.0-or-later
#include "device_registry.h"

#include <vector>

#include "adv360_catalog.h"

namespace kinesis {

namespace {

DeviceDescriptor make_legacy(const char *id, const char *name, const char *dialect,
                             const char *label1, const char *label2, const char *layout_folder,
                             const char *layout_prefix, const char *led_folder,
                             const char *led_prefix, const char *settings_folder,
                             const char *settings_file, int profiles, int layers, int positions,
                             int indicators, int max_macros, int max_keystrokes,
                             bool lighting, bool taphold, bool macros, bool settings_write,
                             const char *open_instr, const char *reload_instr) {
    DeviceDescriptor d;
    d.id = id;
    d.display_name = name;
    d.dialect = dialect;
    d.transport = "vdrive";
    d.volume_labels.push_back(label1);
    if (label2 != 0) d.volume_labels.push_back(label2);
    d.layout_folder = layout_folder;
    d.layout_file_prefix = layout_prefix;
    d.layout_file_suffix = ".txt";
    d.led_folder = led_folder;
    d.led_file_prefix = led_prefix;
    d.led_file_suffix = ".txt";
    d.settings_folder = settings_folder;
    d.settings_file = settings_file;
    d.first_programmable_profile = 1;
    d.last_programmable_profile = profiles;
    d.layer_count = layers;
    d.position_count = positions;
    d.indicator_count = indicators;
    d.max_macros = max_macros;
    d.max_keystrokes_per_macro = max_keystrokes;
    d.taphold_ms_min = ADV360_TAPHOLD_MS_MIN;
    d.taphold_ms_max = ADV360_TAPHOLD_MS_MAX;
    d.macro_speed_min = 1;
    d.macro_speed_max = 9;
    d.has_lighting = lighting;
    d.has_taphold = taphold;
    d.has_macros = macros;
    d.settings_writable_by_user = settings_write;
    d.firmware_writable = false;
    d.has_documented_defaults = false;
    d.open_vdrive_instruction = open_instr;
    d.reload_instruction = reload_instr;
    d.firmware_instruction =
        "Firmware is not modified by this app; use official Kinesis firmware instructions.";
    return d;
}

std::vector<DeviceDescriptor> build_descriptors() {
    std::vector<DeviceDescriptor> out;
    out.push_back(adv360_smartset_descriptor());
    // Advantage2: active/qwerty.txt or active/dvorak.txt pointed to by active/state.txt;
    // no layer headers; keypad layer uses kp- prefix; settings are read-only in official app.
    out.push_back(make_legacy(
        "advantage2", "Advantage 2", "adv2", "ADVANTAGE2", "KINESIS KB", "active", "qwerty", "",
        "", "active", "state.txt", 1, 2, 87, 0, 0, 0, false, true, true, false,
        "Connect the v-Drive with the documented Program + F1 shortcut.",
        "After ejecting, press the documented v-Drive reload hotkey."));
    out[1].volume_labels.push_back("ADV2");
    out.push_back(make_legacy(
        "freestyle-pro", "Freestyle Pro", "fs", "FS PRO", 0, "layouts", "layout", "", "",
        "settings", "kbd_settings.txt", 9, 2, 95, 0, 100, 300, false, true, true, false,
        "Connect the v-Drive with the documented SmartSet v-Drive shortcut.",
        "After ejecting, press the documented layout reload shortcut."));
    out.push_back(make_legacy(
        "freestyle-edge", "Freestyle Edge", "fs", "FS EDGE", 0, "layouts", "layout", "", "",
        "settings", "kbd_settings.txt", 9, 2, 95, 0, 100, 300, false, true, true, false,
        "Connect the v-Drive with the documented SmartSet v-Drive shortcut.",
        "After ejecting, press the documented layout reload shortcut."));
    out.push_back(make_legacy(
        "freestyle-edge-rgb", "Freestyle Edge RGB", "rgb", "FS EDGE RGB", 0, "layouts",
        "layout", "lighting", "led", "settings", "kbd_settings.txt", 9, 2, 95, 0, 100, 300,
        true, true, true, false,
        "Connect the v-Drive with the documented SmartSet v-Drive shortcut.",
        "After ejecting, press the documented layout reload shortcut."));
    out.push_back(make_legacy(
        "tko", "TKO", "tko", "TKO", 0, "layouts", "layout", "lighting", "led", "settings",
        "kbd_settings.txt", 9, 2, 63, 0, 100, 300, true, true, true, false,
        "Connect the v-Drive with the documented SmartSet v-Drive shortcut.",
        "After ejecting, press the documented layout reload shortcut."));
    out.push_back(make_legacy(
        "savant-elite2", "Savant Elite2", "se2", "SE2", "KINESIS FP", "active", "pedals", "", "",
        "active", "version.txt", 1, 1, 7, 0, 0, 0, false, false, true, false,
        "Connect the pedal v-Drive by sliding the underside switch to Program Mode.",
        "After ejecting, slide the switch back to Play Mode."));
    return out;
}

} // namespace

const DeviceDescriptor *device_descriptors(size_t *count) {
    static std::vector<DeviceDescriptor> descriptors = build_descriptors();
    if (count) *count = descriptors.size();
    return &descriptors[0];
}

const DeviceDescriptor *find_descriptor_by_id(const std::string &id) {
    const std::string key = ascii_lower(id);
    size_t count = 0;
    const DeviceDescriptor *all = device_descriptors(&count);
    for (size_t i = 0; i < count; ++i) {
        if (ascii_lower(all[i].id) == key) return &all[i];
    }
    return 0;
}

const DeviceDescriptor *find_descriptor_by_label(const std::string &label) {
    std::string key = ascii_lower(ascii_trim(label));
    // macOS mounts a second volume with the same name as "/Volumes/ADV360 1".
    size_t sp = key.find_last_of(' ');
    if (sp != std::string::npos && sp + 1 < key.size() &&
        key.find_first_not_of("0123456789", sp + 1) == std::string::npos) {
        const std::string base = key.substr(0, sp);
        if (find_descriptor_by_label(base)) key = base;
    }
    size_t count = 0;
    const DeviceDescriptor *all = device_descriptors(&count);
    for (size_t i = 0; i < count; ++i) {
        for (size_t k = 0; k < all[i].volume_labels.size(); ++k) {
            if (ascii_lower(all[i].volume_labels[k]) == key) return &all[i];
        }
    }
    return 0;
}

} // namespace kinesis
