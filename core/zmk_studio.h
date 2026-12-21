// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_ZMK_STUDIO_H
#define KINESIS_ZMK_STUDIO_H

#include <string>
#include <stdint.h>
#include <vector>

#include "error.h"

namespace kinesis {

// ZMK Studio wire framing (zmk-studio-ts-client/src/framing.ts):
// SOF=0xAB, ESC=0xAC, EOF=0xAD; payload bytes equal to SOF/ESC/EOF are escaped with ESC.
class ZmkFraming {
public:
    static std::string encode(const std::string &payload);
};

class ZmkFrameDecoder {
public:
    ZmkFrameDecoder();
    Error feed(const std::string &bytes, std::vector<std::string> *frames);
    void reset();

private:
    int state_;
    std::string current_;
};

class ZmkTransport {
public:
    virtual ~ZmkTransport() {}
    virtual std::string label() const = 0;
    virtual Error write(const std::string &bytes) = 0;
    virtual Error read(std::string *bytes) = 0;
};

struct ZmkDeviceInfo {
    std::string name;
    std::string serial;
};

struct ZmkBinding {
    int32_t behavior_id;
    uint32_t param1;
    uint32_t param2;
    ZmkBinding() : behavior_id(0), param1(0), param2(0) {}
};

struct ZmkLayer {
    uint32_t id;
    std::string name;
    std::vector<ZmkBinding> bindings;
    ZmkLayer() : id(0) {}
};

struct ZmkKeymap {
    std::vector<ZmkLayer> layers;
    uint32_t available_layers;
    uint32_t max_layer_name_length;
    ZmkKeymap() : available_layers(0), max_layer_name_length(0) {}
};

class ZmkRpc {
public:
    explicit ZmkRpc(ZmkTransport *transport);

    Error get_device_info(ZmkDeviceInfo *info);
    Error get_keymap(ZmkKeymap *keymap);
    Error set_layer_binding(uint32_t layer_id, int key_position, const ZmkBinding &binding,
                            int *response_status);
    Error check_unsaved_changes(bool *unsaved);
    Error save_changes(bool *ok, int *error_code);
    Error discard_changes(bool *ok);
    uint32_t last_request_id() const { return last_request_id_; }

private:
    ZmkTransport *transport_;
    uint32_t next_request_id_;
    uint32_t last_request_id_;
    ZmkFrameDecoder decoder_;

    Error transact(uint32_t subsystem_field, const std::string &request_payload,
                   uint32_t response_subsystem_field, std::string *response_payload);
};

// Serial transport (ZMK Studio via USB CDC ACM at 12500 baud 8N1).
Error zmk_parse_keymap(const std::string &message, ZmkKeymap *out);
Error zmk_parse_device_info(const std::string &message, ZmkDeviceInfo *out);
bool zmk_ble_available_platform();
std::string zmk_ble_unavailable_reason();

// Native BLE GATT transport is compiled only on targets with an OS BLE API and explicit
// opt-in (KINESIS_HAVE_NATIVE_BLE); otherwise availability reports false and operations
// fail closed with ERR_UNSUPPORTED instead of spawning third-party tools or networking.
class ZmkBleTransport : public ZmkTransport {
public:
    explicit ZmkBleTransport(const std::string &device_id);
    virtual std::string label() const;
    virtual Error write(const std::string &bytes);
    virtual Error read(std::string *bytes);
    static bool available();
    static std::string reason();

private:
    std::string device_id_;
};

} // namespace kinesis

#endif
