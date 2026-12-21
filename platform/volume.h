// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_PLATFORM_VOLUME_H
#define KINESIS_PLATFORM_VOLUME_H

#include <string>

namespace kinesis {

struct VolumeInfo {
    std::string path;  // mount point / drive root
    std::string label; // volume label or drive identifier
    VolumeInfo() {}
    VolumeInfo(const std::string &p, const std::string &l) : path(p), label(l) {}
};

} // namespace kinesis

#endif
