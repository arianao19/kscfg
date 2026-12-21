// SPDX-License-Identifier: GPL-3.0-or-later
#include "win32_serial.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdio>
#include <cstring>

namespace kinesis {

namespace {

std::wstring to_wide(const std::string &s) {
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), 0, 0);
    if (n <= 0) return std::wstring();
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

Error win_err(DWORD code, const std::string &what, const std::string &path) {
    return make_error(code == ERROR_ACCESS_DENIED ? ERR_PERMISSION : ERR_IO, what, 0, path);
}

} // namespace

Win32SerialTransport::Win32SerialTransport() : handle_(0) {}
Win32SerialTransport::~Win32SerialTransport() { close(); }

void Win32SerialTransport::close() {
    if (handle_) {
        CloseHandle(static_cast<HANDLE>(handle_));
        handle_ = 0;
    }
}

Error Win32SerialTransport::open(const std::string &path) {
    close();
    if (path.empty()) return make_error(ERR_INVALID_ARGUMENT, "empty serial device path");
    std::wstring w = to_wide(path);
    if (w.size() >= 3 && w.compare(0, 4, L"COM") != 0 && w.find(L"\\\\") == std::wstring::npos) {
        w = L"\\\\.\\" + w;
    }
    HANDLE h = CreateFileW(w.c_str(), GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return win_err(GetLastError(), "open serial failed", path);
    DCB dcb;
    std::memset(&dcb, 0, sizeof(dcb));
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(h, &dcb)) {
        const DWORD err = GetLastError();
        CloseHandle(h);
        return win_err(err, "GetCommState failed", path);
    }
    dcb.BaudRate = 115200;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fParity = FALSE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fDtrControl = DTR_CONTROL_ENABLE;
    dcb.fRtsControl = RTS_CONTROL_ENABLE;
    dcb.fOutX = FALSE;
    dcb.fInX = FALSE;
    if (!SetCommState(h, &dcb)) {
        const DWORD err = GetLastError();
        CloseHandle(h);
        return win_err(err, "SetCommState failed", path);
    }
    COMMTIMEOUTS to;
    std::memset(&to, 0, sizeof(to));
    to.ReadIntervalTimeout = 500;
    to.ReadTotalTimeoutConstant = 500;
    to.WriteTotalTimeoutConstant = 1000;
    SetCommTimeouts(h, &to);
    handle_ = h;
    path_ = path;
    return Error();
}

Error Win32SerialTransport::write(const std::string &bytes) {
    if (!handle_) return make_error(ERR_IO, "serial port is not open");
    size_t off = 0;
    while (off < bytes.size()) {
        DWORD chunk = static_cast<DWORD>(bytes.size() - off > 1048576u ? 1048576u : bytes.size() - off);
        DWORD written = 0;
        if (!WriteFile(static_cast<HANDLE>(handle_), bytes.data() + off, chunk, &written, 0) ||
            written == 0) {
            return win_err(GetLastError(), "serial write failed", path_);
        }
        off += static_cast<size_t>(written);
    }
    return Error();
}

Error Win32SerialTransport::read(std::string *bytes) {
    if (!handle_) return make_error(ERR_IO, "serial port is not open");
    char buf[4096];
    DWORD got = 0;
    if (!ReadFile(static_cast<HANDLE>(handle_), buf, sizeof(buf), &got, 0)) {
        return win_err(GetLastError(), "serial read failed", path_);
    }
    if (got == 0) return make_error(ERR_IO, "serial read timeout/disconnected", 0, path_);
    if (bytes) bytes->assign(buf, static_cast<size_t>(got));
    return Error();
}

std::vector<std::string> win32_list_serial_ports() {
    std::vector<std::string> out;
    for (int i = 1; i <= 32; ++i) {
        char name[16];
        std::sprintf(name, "COM%d", i);
        std::wstring w = L"\\\\.\\";
        for (size_t k = 0; name[k] != 0; ++k) w.push_back(static_cast<wchar_t>(name[k]));
        HANDLE h = CreateFileW(w.c_str(), GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, 0);
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
            out.push_back(name);
        }
    }
    return out;
}

} // namespace kinesis
