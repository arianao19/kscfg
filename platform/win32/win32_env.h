// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_PLATFORM_WIN32_ENV_H
#define KINESIS_PLATFORM_WIN32_ENV_H

#include <string>
#include <vector>

#include "error.h"
#include "../volume.h"

namespace kinesis {

std::string win32_app_data_dir(const std::string &app_name);
std::string win32_timestamp_now();
Error win32_list_volumes(std::vector<VolumeInfo> *out);
Error win32_eject_volume(const std::string &mount_path);
bool win32_stdin_is_tty();

} // namespace kinesis

#endif
