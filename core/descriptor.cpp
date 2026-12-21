// SPDX-License-Identifier: GPL-3.0-or-later
#include "descriptor.h"

#include "adv360_catalog.h"

namespace kinesis {

namespace {
std::string decimal(int value) {
    if (value < 0) return std::string();
    char digits[16];
    int n = 0;
    int v = value;
    do {
        digits[n++] = static_cast<char>('0' + (v % 10));
        v /= 10;
    } while (v > 0 && n < static_cast<int>(sizeof(digits)));
    std::string out;
    while (n > 0) out.push_back(digits[--n]);
    return out;
}
} // namespace

const DeviceDescriptor &adv360_smartset_descriptor() {
    static DeviceDescriptor d;
    static bool initialized = false;
    if (!initialized) {
        d.id = "adv360-smartset";
        d.display_name = "Advantage 360 SmartSet";
        d.dialect = "adv360";
        d.transport = "vdrive";
        d.volume_labels.push_back("ADV360");
        d.layout_folder = "layouts";
        d.layout_file_prefix = "layout";
        d.layout_file_suffix = ".txt";
        d.led_folder = "lighting";
        d.led_file_prefix = "led";
        d.led_file_suffix = ".txt";
        d.settings_folder = "settings";
        d.settings_file = "settings.txt";
        d.first_programmable_profile = 1;
        d.last_programmable_profile = 9;
        d.layer_count = ADV360_LAYER_COUNT;
        size_t pcount = 0;
        adv360_positions(&pcount);
        d.position_count = static_cast<int>(pcount);
        d.indicator_count = ADV360_INDICATOR_COUNT;
        d.max_macros = ADV360_MAX_MACROS;
        d.max_keystrokes_per_macro = ADV360_MAX_KEYSTROKES_PER_MACRO;
        d.taphold_ms_min = ADV360_TAPHOLD_MS_MIN;
        d.taphold_ms_max = ADV360_TAPHOLD_MS_MAX;
        d.macro_speed_min = ADV360_MACRO_SPEED_MIN;
        d.macro_speed_max = ADV360_MACRO_SPEED_MAX;
        d.has_lighting = true;
        d.has_taphold = true;
        d.has_macros = true;
        // Official 360 app never writes settings.txt and the DPG says "do not edit"; the
        // keyboard changes profile/lock/status itself (SmartSet + 1-9, + RCtrl + L).
        d.settings_writable_by_user = false;
        d.firmware_writable = false;
        d.has_documented_defaults = true; // partial; missing entries are uncertain
        d.open_vdrive_instruction =
            "Open the v-Drive: hold SmartSet and tap Hotkey 3 (KB360 manual).";
        d.reload_instruction =
            "Eject the v-Drive first, then close it with SmartSet + Hotkey 3 to apply "
            "(or SmartSet + Hotkey 4 to refresh and keep it open). Re-open to verify.";
        d.firmware_instruction =
            "Firmware is not modified by this app; use the official Kinesis firmware "
            "instructions (kinesis-ergo.com/support/kb360/#firmware-updates).";
        initialized = true;
    }
    return d;
}

std::string adv360_layout_file_name(int profile) {
    if (profile < 1 || profile > ADV360_PROFILE_COUNT) return std::string();
    return std::string("layout") + decimal(profile) + ".txt";
}

std::string adv360_led_file_name(int profile) {
    if (profile < 1 || profile > ADV360_PROFILE_COUNT) return std::string();
    return std::string("led") + decimal(profile) + ".txt";
}

} // namespace kinesis
