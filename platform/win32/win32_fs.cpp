// SPDX-License-Identifier: GPL-3.0-or-later
#include "win32_fs.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdio>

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

std::wstring normalize_wide(const std::string &utf8) {
    std::wstring w = to_wide(utf8);
    for (size_t i = 0; i < w.size(); ++i) {
        if (w[i] == L'/') w[i] = L'\\';
    }
    return w;
}

std::string from_wide(const std::wstring &w) {
    if (w.empty()) return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), 0, 0, 0, 0);
    if (n <= 0) return std::string();
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), &out[0], n, 0, 0);
    return out;
}

Error win32_error(DWORD code, const std::string &what, const std::string &path) {
    ErrorCode ec = ERR_IO;
    if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND ||
        code == ERROR_INVALID_NAME || code == ERROR_INVALID_DRIVE) {
        ec = ERR_NOT_FOUND;
    } else if (code == ERROR_ACCESS_DENIED || code == ERROR_WRITE_PROTECT) {
        ec = ERR_PERMISSION;
    } else if (code == ERROR_FILE_EXISTS || code == ERROR_ALREADY_EXISTS ||
               code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION) {
        ec = ERR_BUSY;
    } else if (code == ERROR_NOT_ENOUGH_MEMORY || code == ERROR_OUTOFMEMORY) {
        ec = ERR_INTERNAL;
    }
    char digits[32];
    int n = 0;
    unsigned long v = static_cast<unsigned long>(code);
    do {
        digits[n++] = static_cast<char>('0' + (v % 10));
        v /= 10;
    } while (v > 0 && n < static_cast<int>(sizeof(digits)));
    std::string num;
    while (n > 0) num.push_back(digits[--n]);
    return make_error(ec, what, 0, path + " (win32 " + num + ")");
}

Error write_all(HANDLE h, const std::string &path, const std::string &bytes) {
    size_t off = 0;
    while (off < bytes.size()) {
        const size_t remain = bytes.size() - off;
        DWORD chunk = remain > 1048576u ? 1048576u : static_cast<DWORD>(remain);
        DWORD written = 0;
        if (!WriteFile(h, bytes.data() + off, chunk, &written, 0) || written == 0) {
            return win32_error(GetLastError(), "write failed", path);
        }
        off += static_cast<size_t>(written);
    }
    return Error();
}

} // namespace

Error Win32FileSystem::stat(const std::string &path, bool *exists, bool *is_dir) {
    if (path.empty()) return make_error(ERR_INVALID_ARGUMENT, "empty path");
    const std::wstring w = normalize_wide(path);
    const DWORD attrs = GetFileAttributesW(w.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        const DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND ||
            err == ERROR_INVALID_NAME || err == ERROR_INVALID_DRIVE) {
            if (exists) *exists = false;
            if (is_dir) *is_dir = false;
            return Error();
        }
        return win32_error(err, "stat failed", path);
    }
    if (exists) *exists = true;
    if (is_dir) *is_dir = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    return Error();
}

Error Win32FileSystem::make_dirs(const std::string &path) {
    if (path.empty()) return make_error(ERR_INVALID_ARGUMENT, "empty path");
    std::wstring full = normalize_wide(path);
    if (full.empty()) return make_error(ERR_INVALID_ARGUMENT, "path conversion failed", 0, path);
    while (full.size() > 3 && (full[full.size() - 1] == L'\\' || full[full.size() - 1] == L'/')) {
        full.erase(full.size() - 1);
    }
    std::wstring cur;
    size_t i = 0;
    if (full.size() >= 2 && full[1] == L':') {
        cur = full.substr(0, 2);
        i = 2;
    } else if (full.compare(0, 2, L"\\\\") == 0) {
        // "\\\\server\\share" (redirected APPDATA) always exists and cannot be created.
        size_t share = full.find(L'\\', 2);
        if (share != std::wstring::npos) share = full.find(L'\\', share + 1);
        i = (share == std::wstring::npos) ? full.size() : share;
        cur = full.substr(0, i);
    }
    while (i < full.size()) {
        while (i < full.size() && (full[i] == L'\\' || full[i] == L'/')) ++i;
        size_t start = i;
        while (i < full.size() && full[i] != L'\\' && full[i] != L'/') ++i;
        if (i > start) {
            if (!cur.empty()) cur += L"\\";
            cur += full.substr(start, i - start);
            if (!CreateDirectoryW(cur.c_str(), 0)) {
                const DWORD err = GetLastError();
                if (err != ERROR_ALREADY_EXISTS) {
                    return win32_error(err, "mkdir failed", from_wide(cur));
                }
            }
        }
    }
    return Error();
}

Error Win32FileSystem::list_dir(const std::string &path, std::vector<std::string> *names) {
    std::wstring pattern = normalize_wide(path);
    if (!pattern.empty() && pattern[pattern.size() - 1] != L'\\') pattern += L"\\";
    pattern += L"*";
    WIN32_FIND_DATAW data;
    HANDLE h = FindFirstFileW(pattern.c_str(), &data);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND) {
            if (names) names->clear();
            return Error();
        }
        return win32_error(err, "find first failed", path);
    }
    std::vector<std::string> out;
    do {
        const std::wstring name(data.cFileName);
        if (name == L"." || name == L"..") continue;
        out.push_back(from_wide(name));
    } while (FindNextFileW(h, &data));
    const DWORD end = GetLastError();
    FindClose(h);
    if (end != ERROR_NO_MORE_FILES) return win32_error(end, "find next failed", path);
    if (names) *names = out;
    return Error();
}

Error Win32FileSystem::read_file(const std::string &path, std::string *bytes) {
    const std::wstring w = normalize_wide(path);
    HANDLE h = CreateFileW(w.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return win32_error(GetLastError(), "open failed", path);
    std::string out;
    char buf[8192];
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(h, buf, sizeof(buf), &got, 0)) {
            const DWORD err = GetLastError();
            CloseHandle(h);
            return win32_error(err, "read failed", path);
        }
        if (got == 0) break;
        out.append(buf, static_cast<size_t>(got));
    }
    CloseHandle(h);
    if (bytes) *bytes = out;
    return Error();
}

Error Win32FileSystem::write_file(const std::string &path, const std::string &bytes) {
    const std::wstring w = normalize_wide(path);
    HANDLE h = CreateFileW(w.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return win32_error(GetLastError(), "open failed", path);
    Error e = write_all(h, path, bytes);
    CloseHandle(h);
    return e;
}

Error Win32FileSystem::fsync_file(const std::string &path) {
    const std::wstring w = normalize_wide(path);
    HANDLE h = CreateFileW(w.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return win32_error(GetLastError(), "open flush failed", path);
    const BOOL ok = FlushFileBuffers(h);
    const DWORD err = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (!ok) return win32_error(err, "flush failed", path);
    return Error();
}

Error Win32FileSystem::fsync_dir(const std::string &path) {
    // Windows protects directory handles; FlushFileBuffers on a directory is best-effort.
    // File content is already flushed by fsync_file.
    const std::wstring w = normalize_wide(path);
    HANDLE h = CreateFileW(w.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           0, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, 0);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        if (err == ERROR_ACCESS_DENIED || err == ERROR_FILE_NOT_FOUND) {
            return err == ERROR_FILE_NOT_FOUND ? win32_error(err, "dir open failed", path) : Error();
        }
        return win32_error(err, "dir open failed", path);
    }
    const BOOL ok = FlushFileBuffers(h);
    const DWORD err = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (!ok && err != ERROR_ACCESS_DENIED && err != ERROR_INVALID_FUNCTION &&
        err != ERROR_NOT_SUPPORTED) {
        return win32_error(err, "dir flush failed", path);
    }
    return Error();
}

Error Win32FileSystem::create_exclusive(const std::string &path, const std::string &bytes) {
    const std::wstring w = normalize_wide(path);
    HANDLE h = CreateFileW(w.c_str(), GENERIC_WRITE, 0, 0, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        if (err == ERROR_FILE_EXISTS || err == ERROR_ALREADY_EXISTS) {
            return make_error(ERR_BUSY, "file already exists", 0, path);
        }
        return win32_error(err, "create exclusive failed", path);
    }
    Error e = write_all(h, path, bytes);
    CloseHandle(h);
    // Do not leave a half-written file behind: as a lock it would block every later write.
    if (!e.ok()) DeleteFileW(w.c_str());
    return e;
}

Error Win32FileSystem::remove_file(const std::string &path) {
    const std::wstring w = normalize_wide(path);
    if (!DeleteFileW(w.c_str())) {
        const DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) return Error();
        return win32_error(err, "delete failed", path);
    }
    return Error();
}

Error Win32FileSystem::real_path(const std::string &path, std::string *out) {
    const std::wstring w = normalize_wide(path);
    const DWORD need = GetFullPathNameW(w.c_str(), 0, 0, 0);
    if (need == 0) return win32_error(GetLastError(), "full path failed", path);
    std::vector<wchar_t> buf(need);
    const DWORD got = GetFullPathNameW(w.c_str(), need, &buf[0], 0);
    if (got == 0 || got >= need) return win32_error(GetLastError(), "full path failed", path);
    *out = from_wide(std::wstring(&buf[0], got));
    return Error();
}

} // namespace kinesis
