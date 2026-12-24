// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_PLATFORM_H
#define KINESIS_PLATFORM_H

#include <string>
#include <vector>

#include "ble.h"
#include "volume.h"

#if defined(_WIN32)
#include "win32/win32_fs.h"
#include "win32/win32_env.h"
#include "win32/win32_serial.h"
#else
#include "posix/posix_env.h"
#include "posix/posix_fs.h"
#include "posix/posix_serial.h"
#endif

namespace kinesis {

#if defined(_WIN32)
typedef Win32FileSystem PlatformFileSystem;
typedef Win32SerialTransport PlatformSerialTransport;
inline std::vector<std::string> platform_list_serial_ports() { return win32_list_serial_ports(); }
inline std::string platform_app_data_dir(const std::string &app) { return win32_app_data_dir(app); }
inline std::string platform_timestamp_now() { return win32_timestamp_now(); }
inline Error platform_list_volumes(std::vector<VolumeInfo> *out) { return win32_list_volumes(out); }
inline Error platform_eject_volume(const std::string &path) { return win32_eject_volume(path); }
inline bool platform_stdin_is_tty() { return win32_stdin_is_tty(); }
#else
typedef PosixFileSystem PlatformFileSystem;
typedef PosixSerialTransport PlatformSerialTransport;
inline std::vector<std::string> platform_list_serial_ports() { return posix_list_serial_ports(); }
inline std::string platform_app_data_dir(const std::string &app) { return posix_app_data_dir(app); }
inline std::string platform_timestamp_now() { return posix_timestamp_now(); }
inline Error platform_list_volumes(std::vector<VolumeInfo> *out) { return posix_list_volumes(out); }
inline Error platform_eject_volume(const std::string &path) { return posix_eject_volume(path); }
inline bool platform_stdin_is_tty() { return posix_stdin_is_tty(); }
#endif

} // namespace kinesis

#endif
