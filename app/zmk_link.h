// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_ZMK_LINK_H
#define KINESIS_ZMK_LINK_H

#include <string>

#include "platform/platform.h"
#include "zmk_studio.h"

namespace kinesis {

// One open connection to a ZMK Studio keyboard: a serial port, or ble:ID for Bluetooth.
class ZmkLink {
public:
    ZmkLink() : rpc_(0) {}
    ~ZmkLink() { delete rpc_; }
    Error open(const std::string &device) {
        const bool use_ble = device.compare(0, 4, "ble:") == 0;
        const Error e = use_ble ? ble_.open(device.substr(4)) : serial_.open(device);
        if (!e.ok()) return e;
        delete rpc_;
        rpc_ = new ZmkRpc(use_ble ? static_cast<ZmkTransport *>(&ble_) : &serial_);
        return e;
    }
    ZmkRpc &rpc() { return *rpc_; } // only after open()

private:
    ZmkLink(const ZmkLink &);
    ZmkLink &operator=(const ZmkLink &);
    PlatformSerialTransport serial_;
    BleTransport ble_;
    ZmkRpc *rpc_;
};

} // namespace kinesis

#endif
