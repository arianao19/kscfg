// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_BLE_H
#define KINESIS_BLE_H

#include <string>
#include <vector>

#include "zmk_studio.h"

namespace kinesis {

struct BleDevice {
    std::string id;
    std::string name;
};

#if defined(KSCFG_HAVE_BLE) || defined(_WIN32)

// Keyboards that are connected to this computer over Bluetooth and offer the ZMK Studio service.
// The service needs an encrypted link, so the keyboard has to be paired in the system settings.
Error platform_list_ble_devices(std::vector<BleDevice> *out);

// ZMK Studio over Bluetooth LE: the same framed bytes as USB, in small GATT chunks.
class BleTransport : public ZmkTransport {
public:
    BleTransport();
    virtual ~BleTransport();

    Error open(const std::string &id);
    void close();

    virtual std::string label() const { return "BLE " + id_; }
    virtual Error write(const std::string &bytes);
    virtual Error read(std::string *bytes);

private:
    BleTransport(const BleTransport &);
    BleTransport &operator=(const BleTransport &);
    void *link_;
    std::string id_;
};

#else // no backend for this system (BSD, or Linux built without libdbus)

inline Error ble_unsupported() {
    return make_error(ERR_UNSUPPORTED, "Bluetooth is not available in this build; connect the keyboard by USB");
}
inline Error platform_list_ble_devices(std::vector<BleDevice> *out) {
    out->clear();
    return ble_unsupported();
}
class BleTransport : public ZmkTransport {
public:
    Error open(const std::string &) { return ble_unsupported(); }
    virtual std::string label() const { return "BLE"; }
    virtual Error write(const std::string &) { return ble_unsupported(); }
    virtual Error read(std::string *) { return ble_unsupported(); }
};

#endif

} // namespace kinesis

#endif
