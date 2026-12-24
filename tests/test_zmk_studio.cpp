// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include <string>
#include <vector>

#include "protobuf_wire.h"
#include "zmk_studio.h"

using namespace kinesis;

namespace {
class FakeZmkTransport : public ZmkTransport {
public:
    std::vector<std::string> pending_reads;
    std::vector<std::string> writes;
    Error read_error;
    virtual std::string label() const { return "fake-zmk"; }
    virtual Error write(const std::string &bytes) {
        writes.push_back(bytes);
        return Error();
    }
    virtual Error read(std::string *bytes) {
        if (!read_error.ok()) return read_error;
        if (pending_reads.empty()) return make_error(ERR_IO, "no fake response");
        *bytes = pending_reads.front();
        pending_reads.erase(pending_reads.begin());
        return Error();
    }
    void queue_response(uint32_t request_id, uint32_t subsystem, const std::string &payload) {
        std::string rr;
        pb_write_uint(&rr, 1, request_id);
        pb_write_message(&rr, subsystem, payload);
        std::string resp;
        pb_write_message(&resp, 1, rr);
        pending_reads.push_back(ZmkFraming::encode(resp));
    }
};

std::string core_device_info_payload(const std::string &name, const std::string &serial) {
    std::string info;
    pb_write_string(&info, 1, name);
    pb_write_bytes(&info, 2, serial);
    std::string core;
    pb_write_message(&core, 1, info);
    return core;
}

std::string keymap_payload() {
    std::string layer0;
    pb_write_uint(&layer0, 1, 7);
    pb_write_string(&layer0, 2, "base");
    std::string b0;
    pb_write_sint(&b0, 1, 3);
    pb_write_uint(&b0, 2, 4);
    pb_write_uint(&b0, 3, 0);
    pb_write_message(&layer0, 3, b0);
    std::string b1;
    pb_write_sint(&b1, 1, -2);
    pb_write_message(&layer0, 3, b1);
    std::string keymap;
    pb_write_message(&keymap, 1, layer0);
    pb_write_uint(&keymap, 2, 5);
    pb_write_uint(&keymap, 3, 16);
    std::string keymap_response;
    pb_write_message(&keymap_response, 1, keymap);
    return keymap_response;
}
} // namespace

TEST(zmk_framing_roundtrip_and_split_decode) {
    const std::string payload = std::string("a") + static_cast<char>(0xAB) +
                                static_cast<char>(0xAC) + "z" + static_cast<char>(0xAD);
    std::string encoded = ZmkFraming::encode(payload);
    CHECK(static_cast<unsigned char>(encoded[0]) == 0xAB);
    CHECK(static_cast<unsigned char>(encoded[encoded.size() - 1]) == 0xAD);
    ZmkFrameDecoder dec;
    std::vector<std::string> frames;
    for (size_t i = 0; i < encoded.size(); ++i) {
        CHECK(dec.feed(encoded.substr(i, 1), &frames).ok());
    }
    CHECK_EQ_INT(frames.size(), 1);
    if (!frames.empty()) CHECK_EQ_STR(frames[0], payload);

    ZmkFrameDecoder bad;
    CHECK(!bad.feed("x", &frames).ok());
    CHECK(!bad.feed(std::string(1, static_cast<char>(0xAB)) + std::string(1, static_cast<char>(0xAB)), &frames).ok());
}

TEST(zmk_rpc_get_device_info_and_request_encoding) {
    FakeZmkTransport t;
    t.queue_response(1, 3, core_device_info_payload("Adv360 Pro", std::string("SN123", 5)));
    ZmkRpc rpc(&t);
    ZmkDeviceInfo info;
    CHECK(rpc.get_device_info(&info).ok());
    CHECK_EQ_STR(info.name, "Adv360 Pro");
    CHECK_EQ_STR(info.serial, "SN123");
    CHECK_EQ_INT(t.writes.size(), 1);
    // Decode written frame and verify request_id=1 + core subsystem field 3.
    ZmkFrameDecoder dec;
    std::vector<std::string> frames;
    CHECK(dec.feed(t.writes[0], &frames).ok());
    CHECK_EQ_INT(frames.size(), 1);
    if (!frames.empty()) {
        size_t pos = 0;
        PbField f;
        bool saw_id = false, saw_core = false;
        while (pb_next_field(frames[0], &pos, &f)) {
            if (f.field == 1 && f.wire_type == 0 && f.uint_value == 1) saw_id = true;
            if (f.field == 3 && f.wire_type == 2) saw_core = true;
        }
        CHECK(saw_id);
        CHECK(saw_core);
    }
}

TEST(zmk_rpc_get_keymap_and_set_binding) {
    FakeZmkTransport t;
    t.queue_response(1, 5, keymap_payload());
    ZmkRpc rpc(&t);
    ZmkKeymap keymap;
    CHECK(rpc.get_keymap(&keymap).ok());
    CHECK_EQ_INT(keymap.available_layers, 5);
    CHECK_EQ_INT(keymap.max_layer_name_length, 16);
    CHECK_EQ_INT(keymap.layers.size(), 1);
    if (!keymap.layers.empty()) {
        CHECK_EQ_INT(keymap.layers[0].id, 7);
        CHECK_EQ_STR(keymap.layers[0].name, "base");
        CHECK_EQ_INT(keymap.layers[0].bindings.size(), 2);
        CHECK_EQ_INT(keymap.layers[0].bindings[0].behavior_id, 3);
        CHECK_EQ_INT(keymap.layers[0].bindings[0].param1, 4);
        CHECK_EQ_INT(keymap.layers[0].bindings[1].behavior_id, -2);
    }

    // Set binding response: keymap.Response field2 = enum 0 (omitted/0 -> OK)
    t.queue_response(2, 5, "");
    ZmkBinding b;
    b.behavior_id = -1;
    b.param1 = 9;
    int status = -1;
    CHECK(rpc.set_layer_binding(7, 42, b, &status).ok());
    CHECK_EQ_INT(status, 0);
    CHECK_EQ_INT(t.writes.size(), 2);

    // Rejected binding status=1
    std::string rejected;
    pb_write_uint(&rejected, 2, 1);
    t.queue_response(3, 5, rejected);
    Error e = rpc.set_layer_binding(7, 42, b, &status);
    CHECK(e.code == ERR_VALIDATION);
    CHECK_EQ_INT(status, 1);
}

TEST(zmk_rpc_unsaved_save_discard_and_errors) {
    FakeZmkTransport t;
    std::string unsaved;
    pb_write_bool(&unsaved, 3, true);
    t.queue_response(1, 5, unsaved);
    ZmkRpc rpc(&t);
    bool value = false;
    CHECK(rpc.check_unsaved_changes(&value).ok());
    CHECK(value);

    std::string save_ok;
    std::string save_resp;
    pb_write_bool(&save_resp, 1, true);
    pb_write_message(&save_ok, 4, save_resp);
    t.queue_response(2, 5, save_ok);
    bool ok = false;
    int err = -1;
    CHECK(rpc.save_changes(&ok, &err).ok());
    CHECK(ok);
    CHECK_EQ_INT(err, 0);

    std::string save_err;
    std::string save_err_inner;
    pb_write_uint(&save_err_inner, 2, 3); // no space
    pb_write_message(&save_err, 4, save_err_inner);
    t.queue_response(3, 5, save_err);
    CHECK(rpc.save_changes(&ok, &err).code == ERR_IO);
    CHECK_EQ_INT(err, 3);

    std::string discard;
    pb_write_bool(&discard, 5, true);
    t.queue_response(4, 5, discard);
    CHECK(rpc.discard_changes(&value).ok());
    CHECK(value);

    // transport failure / malformed frame
    FakeZmkTransport dead;
    dead.read_error = make_error(ERR_IO, "disconnected");
    ZmkRpc rpc2(&dead);
    CHECK(rpc2.get_device_info(0).code == ERR_IO);

    FakeZmkTransport malformed;
    malformed.pending_reads.push_back("not-a-frame");
    ZmkRpc rpc3(&malformed);
    CHECK(rpc3.get_device_info(0).code == ERR_PARSE);
}

TEST(zmk_rpc_reads_a_large_keymap_in_bluetooth_sized_chunks) {
    std::string layer;
    pb_write_string(&layer, 2, "layer");
    std::string binding;
    pb_write_sint(&binding, 1, 12);
    pb_write_uint(&binding, 2, 0x070004);
    for (int i = 0; i < 76; ++i) pb_write_message(&layer, 3, binding);
    std::string keymap;
    for (int i = 0; i < 20; ++i) pb_write_message(&keymap, 1, layer);
    std::string payload;
    pb_write_message(&payload, 1, keymap);
    FakeZmkTransport t;
    t.queue_response(1, 5, payload);
    const std::string all = t.pending_reads[0];
    t.pending_reads.clear();
    for (size_t at = 0; at < all.size(); at += 27) t.pending_reads.push_back(all.substr(at, 27));
    CHECK(t.pending_reads.size() > 256);
    ZmkRpc rpc(&t);
    ZmkKeymap out;
    CHECK(rpc.get_keymap(&out).ok());
    CHECK_EQ_INT(out.layers.size(), 20);
    if (!out.layers.empty()) CHECK_EQ_INT(out.layers.back().bindings.size(), 76);
}

TEST(zmk_rpc_says_when_the_keyboard_is_locked) {
    std::string meta;
    pb_write_uint(&meta, 2, 1); // UNLOCK_REQUIRED
    FakeZmkTransport t;
    t.queue_response(7, 2, meta); // answer to an older request: ignored
    t.queue_response(1, 2, meta);
    ZmkRpc rpc(&t);
    const Error e = rpc.get_keymap(0);
    CHECK_EQ_INT(e.code, ERR_PERMISSION);
    CHECK(e.message.find("unlock") != std::string::npos);
    CHECK_EQ_INT(t.pending_reads.size(), 0);
}
