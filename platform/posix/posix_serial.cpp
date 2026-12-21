// SPDX-License-Identifier: GPL-3.0-or-later
#include "posix_serial.h"

#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>

#include "posix_fs.h"

namespace kinesis {

PosixSerialTransport::PosixSerialTransport() : fd_(-1) {}

PosixSerialTransport::~PosixSerialTransport() { close(); }

void PosixSerialTransport::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

Error PosixSerialTransport::open(const std::string &path) {
    close();
    if (path.empty()) return make_error(ERR_INVALID_ARGUMENT, "empty serial device path");
    int fd = -1;
    do {
        fd = ::open(path.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK);
    } while (fd < 0 && errno == EINTR);
    if (fd < 0) return posix_error_from_errno(errno, "open serial failed", path);
    struct termios tio;
    if (tcgetattr(fd, &tio) != 0) {
        int e = errno;
        ::close(fd);
        return posix_error_from_errno(e, "tcgetattr failed", path);
    }
    ::cfmakeraw(&tio);
    tio.c_cflag |= CLOCAL | CREAD;
    tio.c_cflag &= static_cast<tcflag_t>(~CRTSCTS);
    tio.c_cc[VMIN] = 0;
    tio.c_cc[VTIME] = 0;
    cfsetispeed(&tio, B115200);
    cfsetospeed(&tio, B115200);
    if (tcsetattr(fd, TCSANOW, &tio) != 0) {
        int e = errno;
        ::close(fd);
        return posix_error_from_errno(e, "tcsetattr failed", path);
    }
    const int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) fcntl(fd, F_SETFL, flags & ~O_NONBLOCK);
    fd_ = fd;
    path_ = path;
    return Error();
}

Error PosixSerialTransport::write(const std::string &bytes) {
    if (fd_ < 0) return make_error(ERR_IO, "serial port is not open");
    size_t off = 0;
    while (off < bytes.size()) {
        ssize_t n = ::write(fd_, bytes.data() + off, bytes.size() - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            return posix_error_from_errno(errno, "serial write failed", path_);
        }
        if (n == 0) return make_error(ERR_IO, "serial short write", 0, path_);
        off += static_cast<size_t>(n);
    }
    return Error();
}

Error PosixSerialTransport::read(std::string *bytes) {
    if (fd_ < 0) return make_error(ERR_IO, "serial port is not open");
    for (;;) {
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(fd_, &fds);
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 500000;
        const int rc = ::select(fd_ + 1, &fds, 0, 0, &tv);
        if (rc < 0) {
            if (errno == EINTR) continue;
            return posix_error_from_errno(errno, "serial select failed", path_);
        }
        if (rc == 0) return make_error(ERR_IO, "serial read timeout", 0, path_);
        char buf[4096];
        ssize_t n = 0;
        do {
            n = ::read(fd_, buf, sizeof(buf));
        } while (n < 0 && errno == EINTR);
        if (n < 0) return posix_error_from_errno(errno, "serial read failed", path_);
        if (n == 0) return make_error(ERR_IO, "serial disconnected", 0, path_);
        if (bytes) bytes->assign(buf, static_cast<size_t>(n));
        return Error();
    }
}

std::vector<std::string> posix_list_serial_ports() {
    std::vector<std::string> out;
    DIR *dir = ::opendir("/dev");
    if (!dir) return out;
    struct dirent *ent;
    while ((ent = ::readdir(dir)) != 0) {
        const std::string name(ent->d_name);
        if (name.compare(0, 6, "ttyACM") == 0 ||
            name.compare(0, 11, "tty.usbmodem") == 0 ||
            name.compare(0, 10, "cu.usbmodem") == 0) {
            out.push_back("/dev/" + name);
        }
    }
    ::closedir(dir);
    return out;
}

} // namespace kinesis
