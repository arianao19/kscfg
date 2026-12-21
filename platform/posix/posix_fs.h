// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_POSIX_FS_H
#define KINESIS_POSIX_FS_H

#include <string>
#include <vector>

#include "transaction.h"

namespace kinesis {

// POSIX implementation of the core FileSystem interface (macOS, Linux, FreeBSD, OpenBSD).
// No shelling out; no privilege escalation; errors are mapped to typed core errors.
class PosixFileSystem : public FileSystem {
public:
    virtual ~PosixFileSystem() {}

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

Error posix_error_from_errno(int err, const std::string &what, const std::string &path);

} // namespace kinesis

#endif
