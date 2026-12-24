// SPDX-License-Identifier: GPL-3.0-or-later
#include "zmk_studio.h"

#include "adv360_catalog.h"
#include "protobuf_wire.h"

namespace kinesis {

namespace {
const unsigned char kSof = 0xAB;
const unsigned char kEsc = 0xAC;
const unsigned char kEof = 0xAD;
// Far above any real keymap; only stops a device that talks without ever answering.
const size_t kMaxResponseBytes = 1024 * 1024;

Error meta_error(uint32_t code) {
    if (code == 1) {
        return make_error(ERR_PERMISSION, "keyboard is locked for ZMK Studio; press its Studio unlock key "
                                          "and try again");
    }
    if (code == 2) return make_error(ERR_UNSUPPORTED, "keyboard firmware does not support this request");
    return make_error(ERR_UNSUPPORTED, "ZMK Studio meta error", 0, "code=" + format_uint(static_cast<int>(code)));
}
} // namespace

std::string ZmkFraming::encode(const std::string &payload) {
    std::string out;
    out.push_back(static_cast<char>(kSof));
    for (size_t i = 0; i < payload.size(); ++i) {
        const unsigned char b = static_cast<unsigned char>(payload[i]);
        if (b == kSof || b == kEsc || b == kEof) out.push_back(static_cast<char>(kEsc));
        out.push_back(static_cast<char>(b));
    }
    out.push_back(static_cast<char>(kEof));
    return out;
}

ZmkFrameDecoder::ZmkFrameDecoder() : state_(0) {}

void ZmkFrameDecoder::reset() {
    state_ = 0;
    current_.clear();
}

Error ZmkFrameDecoder::feed(const std::string &bytes, std::vector<std::string> *frames) {
    for (size_t i = 0; i < bytes.size(); ++i) {
        const unsigned char b = static_cast<unsigned char>(bytes[i]);
        if (state_ == 0) {
            if (b != kSof) return make_error(ERR_PARSE, "expected SOF byte in ZMK frame");
            state_ = 1;
            current_.clear();
        } else if (state_ == 1) {
            if (b == kSof) return make_error(ERR_PARSE, "unexpected SOF inside ZMK frame");
            if (b == kEsc) {
                state_ = 2;
            } else if (b == kEof) {
                if (frames) frames->push_back(current_);
                current_.clear();
                state_ = 0;
            } else {
                current_.push_back(static_cast<char>(b));
            }
        } else if (state_ == 2) {
            current_.push_back(static_cast<char>(b));
            state_ = 1;
        }
    }
    return Error();
}

ZmkRpc::ZmkRpc(ZmkTransport *transport)
    : transport_(transport), next_request_id_(1), last_request_id_(0) {}

Error ZmkRpc::transact(uint32_t subsystem_field, const std::string &request_payload,
                       uint32_t response_subsystem_field, std::string *response_payload) {
    if (!transport_) return make_error(ERR_INTERNAL, "no ZMK transport");
    const uint32_t request_id = next_request_id_++;
    last_request_id_ = request_id;
    std::string request;
    pb_write_uint(&request, 1, request_id);
    pb_write_message(&request, subsystem_field, request_payload);
    Error e = transport_->write(ZmkFraming::encode(request));
    if (!e.ok()) return e;

    // Bluetooth delivers at most 27 bytes per read, so count bytes, not reads.
    for (size_t received = 0; received < kMaxResponseBytes;) {
        std::vector<std::string> frames;
        std::string chunk;
        e = transport_->read(&chunk);
        if (!e.ok()) return e;
        received += chunk.size() + 1;
        e = decoder_.feed(chunk, &frames);
        if (!e.ok()) return e;
        for (size_t f = 0; f < frames.size(); ++f) {
            size_t pos = 0;
            PbField field;
            std::string request_response;
            bool saw_rr = false;
            while (pb_next_field(frames[f], &pos, &field)) {
                if (field.field == 1 && field.wire_type == 2) {
                    request_response = field.bytes;
                    saw_rr = true;
                }
            }
            if (!saw_rr) continue; // notification or unknown envelope
            size_t rp = 0;
            PbField rfield;
            uint32_t rid = 0;
            std::string subsystem;
            bool have_subsystem = false;
            Error refused;
            while (pb_next_field(request_response, &rp, &rfield)) {
                if (rfield.field == 1 && rfield.wire_type == 0) rid = rfield.uint_value;
                else if (rfield.field == response_subsystem_field && rfield.wire_type == 2) {
                    subsystem = rfield.bytes;
                    have_subsystem = true;
                } else if (rfield.field == 2 && rfield.wire_type == 2) {
                    // zmk.meta.Response simple_error
                    size_t mp = 0;
                    PbField mf;
                    while (pb_next_field(rfield.bytes, &mp, &mf)) {
                        if (mf.field == 2 && mf.wire_type == 0) {
                            refused = meta_error(mf.uint_value);
                        }
                    }
                }
            }
            if (rid != request_id) continue; // stale response
            if (!refused.ok()) return refused;
            if (!have_subsystem) return make_error(ERR_PARSE, "ZMK response missing subsystem");
            if (response_payload) *response_payload = subsystem;
            return Error();
        }
    }
    return make_error(ERR_IO, "ZMK Studio response timeout");
}

Error zmk_parse_device_info(const std::string &message, ZmkDeviceInfo *out) {
    ZmkDeviceInfo info;
    size_t pos = 0;
    PbField f;
    while (pb_next_field(message, &pos, &f)) {
        if (f.field == 1 && f.wire_type == 2) info.name = f.bytes;
        else if (f.field == 2 && f.wire_type == 2) info.serial = f.bytes;
    }
    if (out) *out = info;
    return Error();
}

Error zmk_parse_keymap(const std::string &message, ZmkKeymap *out) {
    ZmkKeymap keymap;
    size_t pos = 0;
    PbField f;
    while (pb_next_field(message, &pos, &f)) {
        if (f.field == 1 && f.wire_type == 2) {
            ZmkLayer layer;
            size_t lp = 0;
            PbField lf;
            while (pb_next_field(f.bytes, &lp, &lf)) {
                if (lf.field == 1 && lf.wire_type == 0) layer.id = lf.uint_value;
                else if (lf.field == 2 && lf.wire_type == 2) layer.name = lf.bytes;
                else if (lf.field == 3 && lf.wire_type == 2) {
                    ZmkBinding b;
                    size_t bp = 0;
                    PbField bf;
                    while (pb_next_field(lf.bytes, &bp, &bf)) {
                        if (bf.field == 1 && bf.wire_type == 0) b.behavior_id = pb_zigzag_decode(bf.uint_value);
                        else if (bf.field == 2 && bf.wire_type == 0) b.param1 = bf.uint_value;
                        else if (bf.field == 3 && bf.wire_type == 0) b.param2 = bf.uint_value;
                    }
                    layer.bindings.push_back(b);
                }
            }
            keymap.layers.push_back(layer);
        } else if (f.field == 2 && f.wire_type == 0) {
            keymap.available_layers = f.uint_value;
        } else if (f.field == 3 && f.wire_type == 0) {
            keymap.max_layer_name_length = f.uint_value;
        }
    }
    if (out) *out = keymap;
    return Error();
}

namespace {
void parse_params(const std::string &message, std::vector<ZmkParam> *out) {
    ZmkParam p;
    size_t pos = 0;
    PbField f;
    while (pb_next_field(message, &pos, &f)) {
        if (f.field == 1 && f.wire_type == 2) p.name = f.bytes;
        else if (f.field == 2) p.kind = ZmkParam::NIL;
        else if (f.field == 3 && f.wire_type == 0) {
            p.kind = ZmkParam::CONSTANT;
            p.constant = f.uint_value;
        } else if (f.field == 4 && f.wire_type == 2) {
            p.kind = ZmkParam::RANGE;
            size_t rp = 0;
            PbField r;
            while (pb_next_field(f.bytes, &rp, &r)) {
                if (r.field == 1 && r.wire_type == 0) p.min = static_cast<int32_t>(r.uint_value);
                else if (r.field == 2 && r.wire_type == 0) p.max = static_cast<int32_t>(r.uint_value);
            }
        } else if (f.field == 5) p.kind = ZmkParam::HID_USAGE;
        else if (f.field == 6) p.kind = ZmkParam::LAYER;
    }
    out->push_back(p);
}

void parse_behavior(const std::string &message, ZmkBehavior *out) {
    size_t pos = 0;
    PbField f;
    while (pb_next_field(message, &pos, &f)) {
        if (f.field == 1 && f.wire_type == 0) out->id = f.uint_value;
        else if (f.field == 2 && f.wire_type == 2) out->name = f.bytes;
        else if (f.field == 3 && f.wire_type == 2) {
            ZmkParamSet set;
            size_t sp = 0;
            PbField sf;
            while (pb_next_field(f.bytes, &sp, &sf)) {
                if (sf.field == 1 && sf.wire_type == 2) parse_params(sf.bytes, &set.param1);
                else if (sf.field == 2 && sf.wire_type == 2) parse_params(sf.bytes, &set.param2);
            }
            out->sets.push_back(set);
        }
    }
}
} // namespace

Error ZmkRpc::get_behaviors(std::vector<ZmkBehavior> *behaviors) {
    behaviors->clear();
    std::string req;
    pb_write_bool(&req, 1, true);
    std::string resp;
    Error e = transact(4, req, 4, &resp);
    if (!e.ok()) return e;
    std::vector<uint32_t> ids;
    size_t pos = 0;
    PbField f;
    while (pb_next_field(resp, &pos, &f)) {
        if (f.field != 1 || f.wire_type != 2) continue;
        size_t lp = 0;
        PbField lf;
        while (pb_next_field(f.bytes, &lp, &lf)) {
            if (lf.field != 1) continue;
            uint32_t id = 0;
            size_t ip = 0;
            if (lf.wire_type == 0) ids.push_back(lf.uint_value);
            else if (lf.wire_type == 2) while (pb_read_varint(lf.bytes, &ip, &id)) ids.push_back(id);
        }
    }
    for (size_t i = 0; i < ids.size(); ++i) {
        std::string details;
        pb_write_uint(&details, 1, ids[i]);
        req.clear();
        pb_write_message(&req, 2, details);
        e = transact(4, req, 4, &resp);
        if (!e.ok()) return e;
        ZmkBehavior b;
        b.id = ids[i];
        pos = 0;
        while (pb_next_field(resp, &pos, &f)) {
            if (f.field == 2 && f.wire_type == 2) parse_behavior(f.bytes, &b);
        }
        behaviors->push_back(b);
    }
    if (ids.empty()) return make_error(ERR_PARSE, "ZMK behavior list missing");
    return Error();
}

Error ZmkRpc::get_device_info(ZmkDeviceInfo *info) {
    std::string core_request;
    pb_write_bool(&core_request, 1, true);
    std::string core_response;
    Error e = transact(3, core_request, 3, &core_response);
    if (!e.ok()) return e;
    size_t pos = 0;
    PbField f;
    bool found = false;
    while (pb_next_field(core_response, &pos, &f)) {
        if (f.field == 1 && f.wire_type == 2) {
            zmk_parse_device_info(f.bytes, info);
            found = true;
        }
    }
    if (!found) return make_error(ERR_PARSE, "ZMK device info response missing");
    return Error();
}

Error ZmkRpc::get_keymap(ZmkKeymap *keymap) {
    std::string req;
    pb_write_bool(&req, 1, true);
    std::string resp;
    Error e = transact(5, req, 5, &resp);
    if (!e.ok()) return e;
    size_t pos = 0;
    PbField f;
    bool found = false;
    while (pb_next_field(resp, &pos, &f)) {
        if (f.field == 1 && f.wire_type == 2) {
            e = zmk_parse_keymap(f.bytes, keymap);
            if (!e.ok()) return e;
            found = true;
        }
    }
    if (!found) return make_error(ERR_PARSE, "ZMK keymap response missing");
    return Error();
}

Error ZmkRpc::set_layer_binding(uint32_t layer_id, int key_position,
                                const ZmkBinding &binding, int *response_status) {
    std::string binding_msg;
    pb_write_sint(&binding_msg, 1, binding.behavior_id);
    if (binding.param1 != 0) pb_write_uint(&binding_msg, 2, binding.param1);
    if (binding.param2 != 0) pb_write_uint(&binding_msg, 3, binding.param2);
    std::string set_req;
    pb_write_uint(&set_req, 1, layer_id);
    pb_write_int(&set_req, 2, key_position);
    pb_write_message(&set_req, 3, binding_msg);
    std::string req;
    pb_write_message(&req, 2, set_req);
    std::string resp;
    Error e = transact(5, req, 5, &resp);
    if (!e.ok()) return e;
    int status = 0;
    size_t pos = 0;
    PbField f;
    while (pb_next_field(resp, &pos, &f)) {
        if (f.field == 2 && f.wire_type == 0) status = static_cast<int>(f.uint_value);
    }
    if (response_status) *response_status = status;
    if (status != 0) {
        return make_error(ERR_VALIDATION, "ZMK Studio rejected binding", 0,
                          "status=" + std::string(status == 1 ? "invalid-location" :
                                                   status == 2 ? "invalid-behavior" : "invalid-parameters"));
    }
    return Error();
}

Error ZmkRpc::check_unsaved_changes(bool *unsaved) {
    std::string req;
    pb_write_bool(&req, 3, true);
    std::string resp;
    Error e = transact(5, req, 5, &resp);
    if (!e.ok()) return e;
    bool value = false;
    size_t pos = 0;
    PbField f;
    while (pb_next_field(resp, &pos, &f)) {
        if (f.field == 3 && f.wire_type == 0) value = f.uint_value != 0;
    }
    if (unsaved) *unsaved = value;
    return Error();
}

Error ZmkRpc::save_changes(bool *ok, int *error_code) {
    std::string req;
    pb_write_bool(&req, 4, true);
    std::string resp;
    Error e = transact(5, req, 5, &resp);
    if (!e.ok()) return e;
    bool result_ok = false;
    int err = 0;
    size_t pos = 0;
    PbField f;
    while (pb_next_field(resp, &pos, &f)) {
        if (f.field == 4 && f.wire_type == 2) {
            size_t sp = 0;
            PbField sf;
            while (pb_next_field(f.bytes, &sp, &sf)) {
                if (sf.field == 1 && sf.wire_type == 0) result_ok = sf.uint_value != 0;
                else if (sf.field == 2 && sf.wire_type == 0) err = static_cast<int>(sf.uint_value);
            }
        }
    }
    if (ok) *ok = result_ok;
    if (error_code) *error_code = err;
    if (!result_ok) return make_error(ERR_IO, "ZMK Studio save failed", 0, "error=" + std::string(err == 3 ? "no-space" : err == 2 ? "not-supported" : "generic"));
    return Error();
}

Error ZmkRpc::discard_changes(bool *ok) {
    std::string req;
    pb_write_bool(&req, 5, true);
    std::string resp;
    Error e = transact(5, req, 5, &resp);
    if (!e.ok()) return e;
    bool value = false;
    size_t pos = 0;
    PbField f;
    while (pb_next_field(resp, &pos, &f)) {
        if (f.field == 5 && f.wire_type == 0) value = f.uint_value != 0;
    }
    if (ok) *ok = value;
    return Error();
}

} // namespace kinesis
