// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_POSIX_ENV_H
#define KINESIS_POSIX_ENV_H

#include <string>
#include <vector>

#include "error.h"
#include "../volume.h"

namespace kinesis {

// Per-user config dir: macOS ~/Library/Application Support/<app>, else $XDG_CONFIG_HOME/<app>
// or ~/.config/<app>.
std::string posix_app_data_dir(const std::string &app_name);

// Safe path component timestamp in local time, e.g. 2026-12-20T18-30-05.
std::string posix_timestamp_now();

// Enumerate mounted volumes; does not mount or format anything.
Error posix_list_volumes(std::vector<VolumeInfo> *out);

// Unmount/eject an already-mounted volume using the OS API; never elevates privileges.
Error posix_eject_volume(const std::string &mount_path);
bool posix_stdin_is_tty();

} // namespace kinesis

#endif
