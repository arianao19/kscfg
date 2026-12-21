// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_DESCRIPTOR_H
#define KINESIS_DESCRIPTOR_H

#include <string>
#include <vector>

namespace kinesis {

struct DeviceDescriptor {
    std::string id;
    std::string display_name;
    std::string dialect;   // "adv360", "adv2", "fs", "rgb", "tko", "se2"
    std::string transport; // "vdrive" for file-based SmartSet devices
    std::vector<std::string> volume_labels;
    std::string layout_folder;
    std::string layout_file_prefix;
    std::string layout_file_suffix;
    std::string led_folder;
    std::string led_file_prefix;
    std::string led_file_suffix;
    std::string settings_folder;
    std::string settings_file;

    int first_programmable_profile;
    int last_programmable_profile;
    int layer_count;
    int position_count;
    int indicator_count;
    int max_macros;
    int max_keystrokes_per_macro;
    int taphold_ms_min;
    int taphold_ms_max;
    int macro_speed_min;
    int macro_speed_max;

    bool has_lighting;
    bool has_taphold;
    bool has_macros;
    bool settings_writable_by_user;
    bool firmware_writable; // always false in v1 by policy
    bool has_documented_defaults; // absent entries are uncertain

    std::string open_vdrive_instruction;
    std::string reload_instruction;
    std::string firmware_instruction;
};

const DeviceDescriptor &adv360_smartset_descriptor();
std::string adv360_layout_file_name(int profile);
std::string adv360_led_file_name(int profile);

} // namespace kinesis

#endif
