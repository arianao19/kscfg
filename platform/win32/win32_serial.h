// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_WIN32_SERIAL_H
#define KINESIS_WIN32_SERIAL_H

#include <string>
#include <vector>

#include "zmk_studio.h"

namespace kinesis {

class Win32SerialTransport : public ZmkTransport {
public:
    Win32SerialTransport();
    virtual ~Win32SerialTransport();

    Error open(const std::string &path);
    void close();
    bool is_open() const { return handle_ != 0; }

    virtual std::string label() const { return path_; }
    virtual Error write(const std::string &bytes);
    virtual Error read(std::string *bytes);

private:
    void *handle_;
    std::string path_;
};

std::vector<std::string> win32_list_serial_ports();

} // namespace kinesis

#endif
