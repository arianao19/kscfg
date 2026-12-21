// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_POSIX_SERIAL_H
#define KINESIS_POSIX_SERIAL_H

#include <string>
#include <vector>

#include "zmk_studio.h"

namespace kinesis {

// POSIX USB CDC ACM serial transport for ZMK Studio (raw 8N1; OS ignores 12500 baud on CDC).
class PosixSerialTransport : public ZmkTransport {
public:
    PosixSerialTransport();
    virtual ~PosixSerialTransport();

    Error open(const std::string &path);
    void close();
    bool is_open() const { return fd_ >= 0; }

    virtual std::string label() const { return path_; }
    virtual Error write(const std::string &bytes);
    virtual Error read(std::string *bytes);

private:
    int fd_;
    std::string path_;
};

std::vector<std::string> posix_list_serial_ports();

} // namespace kinesis

#endif
