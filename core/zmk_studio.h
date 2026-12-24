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

// One parameter of a behavior, as the firmware describes it.
struct ZmkParam {
    enum Kind { NIL, CONSTANT, RANGE, HID_USAGE, LAYER };
    Kind kind;
    std::string name;
    uint32_t constant;
    int32_t min;
    int32_t max;
    ZmkParam() : kind(NIL), constant(0), min(0), max(0) {}
};

// Values allowed together. An empty list means that the parameter is not used.
struct ZmkParamSet {
    std::vector<ZmkParam> param1;
    std::vector<ZmkParam> param2;
};

struct ZmkBehavior {
    uint32_t id;
    std::string name;
    std::vector<ZmkParamSet> sets;
    ZmkBehavior() : id(0) {}
};

class ZmkRpc {
public:
    explicit ZmkRpc(ZmkTransport *transport);

    Error get_device_info(ZmkDeviceInfo *info);
    Error get_keymap(ZmkKeymap *keymap);
    Error set_layer_binding(uint32_t layer_id, int key_position, const ZmkBinding &binding,
                            int *response_status);
    Error get_behaviors(std::vector<ZmkBehavior> *behaviors);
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

Error zmk_parse_keymap(const std::string &message, ZmkKeymap *out);
Error zmk_parse_device_info(const std::string &message, ZmkDeviceInfo *out);

} // namespace kinesis

#endif
