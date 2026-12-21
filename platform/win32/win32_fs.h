// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_PLATFORM_WIN32_FS_H
#define KINESIS_PLATFORM_WIN32_FS_H

#include <string>
#include <vector>

#include "transaction.h"

namespace kinesis {

// Win32 implementation of FileSystem (Windows XP SP3 i686 and later). Uses UTF-8 in the core
// interface and converts at the API boundary. No elevation; no shelling out.
class Win32FileSystem : public FileSystem {
public:
    virtual ~Win32FileSystem() {}

    virtual Error stat(const std::string &path, bool *exists, bool *is_dir);
    virtual Error make_dirs(const std::string &path);
    virtual Error list_dir(const std::string &path, std::vector<std::string> *names);
    virtual Error read_file(const std::string &path, std::string *bytes);
    virtual Error write_file(const std::string &path, const std::string &bytes);
    virtual Error fsync_file(const std::string &path);
    virtual Error fsync_dir(const std::string &path);
    virtual Error rename_replace(const std::string &from, const std::string &to);
    virtual Error create_exclusive(const std::string &path, const std::string &bytes);
    virtual Error remove_file(const std::string &path);
};

} // namespace kinesis

#endif
