// SPDX-License-Identifier: GPL-3.0-or-later
#include "win32_env.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>
#include <io.h>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace kinesis {

namespace {

std::string from_wide(const std::wstring &w) {
    if (w.empty()) return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), 0, 0, 0, 0);
    if (n <= 0) return std::string();
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), &out[0], n, 0, 0);
    return out;
}

Error win32_error_simple(DWORD code, const std::string &what, const std::string &path) {
    ErrorCode ec = ERR_IO;
    if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND ||
        code == ERROR_INVALID_DRIVE) ec = ERR_NOT_FOUND;
    else if (code == ERROR_ACCESS_DENIED) ec = ERR_PERMISSION;
    return make_error(ec, what, 0, path);
}

} // namespace

std::string win32_app_data_dir(const std::string &app_name) {
    wchar_t buf[32768];
    const DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, sizeof(buf) / sizeof(buf[0]));
    std::wstring base;
    if (n > 0 && n < sizeof(buf) / sizeof(buf[0])) {
        base.assign(buf, n);
    } else {
        wchar_t exe[32768];
        const DWORD m = GetModuleFileNameW(0, exe, sizeof(exe) / sizeof(exe[0]));
        if (m > 0) {
            base.assign(exe, m);
            const size_t pos = base.find_last_of(L"\\/");
            if (pos != std::wstring::npos) base = base.substr(0, pos);
        }
    }
    if (base.empty()) return std::string(".\\") + app_name;
    std::wstring full = base + L"\\";
    for (size_t i = 0; i < app_name.size(); ++i) {
        full.push_back(static_cast<wchar_t>(app_name[i]));
    }
    return from_wide(full);
}

std::string win32_timestamp_now() {
    const std::time_t t = std::time(0);
    const std::tm *tmv = std::localtime(&t);
    if (!tmv) return "unknown-time";
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H-%M-%S", tmv);
    return std::string(buf);
}

Error win32_list_volumes(std::vector<VolumeInfo> *out) {
    if (out) out->clear();
    wchar_t drives[512];
    const DWORD n = GetLogicalDriveStringsW(sizeof(drives) / sizeof(drives[0]) - 1, drives);
    if (n == 0) return win32_error_simple(GetLastError(), "enumerate drives failed", "");
    const wchar_t *p = drives;
    while (*p) {
        const std::wstring root(p);
        p += root.size() + 1;
        const UINT type = GetDriveTypeW(root.c_str());
        if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE && type != DRIVE_REMOTE) continue;
        wchar_t label[256];
        label[0] = 0;
        wchar_t fs[64];
        fs[0] = 0;
        GetVolumeInformationW(root.c_str(), label, sizeof(label) / sizeof(label[0]), 0, 0, 0,
                              fs, sizeof(fs) / sizeof(fs[0]));
        std::string label_utf8 = from_wide(label);
        if (label_utf8.empty()) label_utf8 = from_wide(root.substr(0, 2));
        if (out) out->push_back(VolumeInfo(from_wide(root), label_utf8));
    }
    return Error();
}

Error win32_eject_volume(const std::string &mount_path) {
    // Only a drive root ("E:", "E:\\"), never the drive that merely holds this folder.
    if (mount_path.size() < 2 || mount_path[1] != ':' ||
        mount_path.find_first_not_of("/\\", 2) != std::string::npos) {
        return make_error(ERR_INVALID_ARGUMENT, "not a mounted volume", 0, mount_path);
    }
    const std::string drive = mount_path.substr(0, 2);
    const std::wstring device = L"\\\\.\\" + std::wstring(drive.begin(), drive.end());
    HANDLE h = CreateFileW(device.c_str(), GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
    if (h == INVALID_HANDLE_VALUE) {
        return win32_error_simple(GetLastError(), "open volume failed", mount_path);
    }
    // The lock fails while a program still has a file open; the dismount flushes the volume.
    DWORD returned = 0;
    const BOOL ok = DeviceIoControl(h, FSCTL_LOCK_VOLUME, 0, 0, 0, 0, &returned, 0) &&
                    DeviceIoControl(h, FSCTL_DISMOUNT_VOLUME, 0, 0, 0, 0, &returned, 0) &&
                    DeviceIoControl(h, IOCTL_STORAGE_EJECT_MEDIA, 0, 0, 0, 0, &returned, 0);
    const DWORD err = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (!ok) {
        return win32_error_simple(err, "eject failed; close programs using the drive", mount_path);
    }
    return Error();
}

bool win32_stdin_is_tty() {
    return _isatty(_fileno(stdin)) != 0;
}

} // namespace kinesis
