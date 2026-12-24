// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include <string>
#include <vector>

#include "app/tui_zmk.h"
#include "protobuf_wire.h"
#include "zmk_edit.h"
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

namespace {
ZmkParam param(ZmkParam::Kind kind, const std::string &name = "", uint32_t constant = 0, int32_t max = 0) {
    ZmkParam p;
    p.kind = kind;
    p.name = name;
    p.constant = constant;
    p.max = max;
    return p;
}

// The shapes real firmware reports: a key, a layer plus a key, named commands, nothing.
std::vector<ZmkBehavior> sample_behaviors() {
    std::vector<ZmkBehavior> all(5);
    const char *names[] = {"Key Press", "Layer-Tap", "Bluetooth", "Transparent", "transparent"};
    for (size_t i = 0; i < all.size(); ++i) {
        all[i].id = static_cast<uint32_t>(i + 1);
        all[i].name = names[i];
    }
    ZmkParamSet set;
    set.param1.push_back(param(ZmkParam::HID_USAGE));
    all[0].sets.push_back(set);
    set.param2 = set.param1;
    set.param1[0] = param(ZmkParam::LAYER);
    all[1].sets.push_back(set);
    set = ZmkParamSet();
    set.param1.push_back(param(ZmkParam::CONSTANT, "Next Profile", 1));
    all[2].sets.push_back(set);
    set.param1[0] = param(ZmkParam::CONSTANT, "Select Profile", 3);
    set.param2.push_back(param(ZmkParam::RANGE, "", 0, 4));
    all[2].sets.push_back(set);
    return all;
}

ZmkKeymap sample_keymap() {
    ZmkKeymap keymap;
    keymap.layers.resize(2);
    keymap.layers[0].name = "Base";
    keymap.layers[1].id = 7;
    keymap.layers[1].name = "Fn";
    keymap.layers[0].bindings.resize(2);
    keymap.layers[1].bindings.resize(2);
    return keymap;
}

std::string made(const std::string &behavior, const std::string &p1, const std::string &p2) {
    ZmkBinding b;
    const Error e = zmk_make_binding(sample_behaviors(), sample_keymap(), behavior, p1, p2, &b);
    return e.ok() ? zmk_describe_binding(b, sample_behaviors(), sample_keymap()) : "refused";
}

std::string binding_message(const ZmkBinding &b) {
    std::string out;
    pb_write_sint(&out, 1, b.behavior_id);
    pb_write_uint(&out, 2, b.param1);
    pb_write_uint(&out, 3, b.param2);
    return out;
}

std::string one_key_keymap(const ZmkBinding &b) {
    std::string layer;
    std::string keymap;
    std::string response;
    pb_write_uint(&layer, 1, 7);
    pb_write_message(&layer, 3, binding_message(b));
    pb_write_message(&keymap, 1, layer);
    pb_write_message(&response, 1, keymap);
    return response;
}

std::string flag_response(uint32_t field, bool value) {
    std::string out;
    pb_write_bool(&out, field, value);
    return out;
}
} // namespace

TEST(zmk_edit_reads_and_shows_what_a_key_does) {
    ZmkBinding b;
    CHECK(zmk_make_binding(sample_behaviors(), sample_keymap(), "key press", "a", "", &b).ok());
    CHECK(b.param1 == 0x70004u);
    CHECK(zmk_make_binding(sample_behaviors(), sample_keymap(), "1", "lshf+a", "", &b).ok());
    CHECK(b.param1 == 0x2070004u);
    CHECK(made("Key Press", "lshf+a", "") == std::string("Key Press lshf+a"));
    CHECK(made("Key Press", "vol+", "") == std::string("Key Press vol+"));
    CHECK(made("Key Press", "0x700FF", "") == std::string("Key Press 0x700FF"));
    CHECK(made("Layer-Tap", "fn", "a") == std::string("Layer-Tap Fn a"));
    CHECK(made("Layer-Tap", "7", "a") == std::string("Layer-Tap Fn a"));
    CHECK(made("Bluetooth", "next profile", "") == std::string("Bluetooth Next Profile"));
    CHECK(made("Bluetooth", "Select Profile", "4") == std::string("Bluetooth Select Profile 4"));
    CHECK(made("4", "", "") == std::string("Transparent"));

    CHECK(made("Key Press", "", "") == std::string("refused"));
    CHECK(made("Key Press", "a+b", "") == std::string("refused"));
    CHECK(made("Key Press", "a", "a") == std::string("refused"));
    CHECK(made("Layer-Tap", "2", "a") == std::string("refused"));
    CHECK(made("Bluetooth", "Select Profile", "5") == std::string("refused"));
    CHECK(made("4", "a", "") == std::string("refused"));
    CHECK(made("Transparent", "", "") == std::string("refused")); // two behaviors share the name
    CHECK(made("Nothing", "", "") == std::string("refused"));
}

TEST(zmk_rpc_get_behaviors_parses_metadata) {
    FakeZmkTransport transport;
    ZmkRpc rpc(&transport);
    std::string ids;
    pb_write_varint(&ids, 5);
    pb_write_varint(&ids, 300);
    std::string list;
    pb_write_bytes(&list, 1, ids);
    std::string response;
    pb_write_message(&response, 1, list);
    transport.queue_response(1, 4, response);

    std::string range;
    pb_write_int(&range, 1, -5); // ten bytes on the wire
    pb_write_int(&range, 2, 9);
    std::string value;
    pb_write_string(&value, 1, "Amount");
    pb_write_message(&value, 4, range);
    std::string set;
    pb_write_message(&set, 1, value);
    std::string details;
    pb_write_uint(&details, 1, 5);
    pb_write_string(&details, 2, "Scroll");
    pb_write_message(&details, 3, set);
    response.clear();
    pb_write_message(&response, 2, details);
    transport.queue_response(2, 4, response);
    transport.queue_response(3, 4, response.substr(0, 0));

    std::vector<ZmkBehavior> behaviors;
    CHECK(rpc.get_behaviors(&behaviors).ok());
    CHECK(behaviors.size() == static_cast<size_t>(2));
    CHECK(behaviors[0].name == std::string("Scroll"));
    CHECK(behaviors[0].sets.size() == static_cast<size_t>(1));
    CHECK(behaviors[0].sets[0].param1[0].min == -5);
    CHECK(behaviors[0].sets[0].param1[0].max == 9);
    CHECK(behaviors[1].id == 300u);
}

namespace {
// Answers for: unsaved?, keymap before, set, keymap after.
void queue_edit(FakeZmkTransport *t, bool unsaved, const ZmkBinding &before, const ZmkBinding &after) {
    t->queue_response(1, 5, flag_response(3, unsaved));
    t->queue_response(2, 5, one_key_keymap(before));
    t->queue_response(3, 5, flag_response(2, false));
    t->queue_response(4, 5, one_key_keymap(after));
}
} // namespace

TEST(zmk_write_binding_saves_only_what_the_keyboard_took) {
    ZmkBinding old;
    ZmkBinding wanted;
    wanted.behavior_id = 1;
    wanted.param1 = 0x70004;
    std::string saved;
    pb_write_message(&saved, 4, flag_response(1, true));

    FakeZmkTransport good;
    ZmkRpc good_rpc(&good);
    queue_edit(&good, true, old, wanted);
    good.queue_response(5, 5, saved);
    CHECK(zmk_write_binding(&good_rpc, 7, 0, old, wanted).ok());
    CHECK(good.writes.size() == 5);

    // The keyboard answers "fine" but still has the old key: discard, never save.
    FakeZmkTransport ignored;
    ZmkRpc ignored_rpc(&ignored);
    queue_edit(&ignored, false, old, old);
    ignored.queue_response(5, 5, flag_response(5, true));
    const Error e = zmk_write_binding(&ignored_rpc, 7, 0, old, wanted);
    CHECK(!e.ok());
    CHECK(e.message.find("put back") == std::string::npos);
    CHECK(ignored.writes.size() == 5);

    // The same with someone else's unsaved work: only our key goes back.
    FakeZmkTransport shared;
    ZmkRpc shared_rpc(&shared);
    queue_edit(&shared, true, old, old);
    shared.queue_response(5, 5, flag_response(2, false));
    CHECK(!zmk_write_binding(&shared_rpc, 7, 0, old, wanted).ok());
    std::string request;
    std::string set;
    std::string undo;
    pb_write_uint(&set, 1, 7);
    pb_write_int(&set, 2, 0);
    std::string blank;
    pb_write_sint(&blank, 1, 0);
    pb_write_message(&set, 3, blank);
    pb_write_message(&undo, 2, set);
    pb_write_uint(&request, 1, 5);
    pb_write_message(&request, 5, undo);
    CHECK(shared.writes.back() == ZmkFraming::encode(request));

    // Changed since the user looked: touch nothing.
    FakeZmkTransport moved;
    ZmkRpc moved_rpc(&moved);
    queue_edit(&moved, false, wanted, wanted);
    CHECK(zmk_write_binding(&moved_rpc, 7, 0, old, wanted).code == ERR_CONFLICT);
    CHECK(moved.writes.size() == 2);
}

TEST(zmk_tui_changes_a_key_only_after_yes) {
    ZmkBinding old; // behavior 0: unknown to the list, shown as a number
    ZmkBinding wanted;
    wanted.behavior_id = 1;
    wanted.param1 = 0x70005;
    FakeZmkTransport t;
    ZmkRpc rpc(&t);
    t.queue_response(1, 3, core_device_info_payload("Adv360 Pro", "s"));
    t.queue_response(2, 5, one_key_keymap(old));
    std::string id;
    pb_write_varint(&id, 1);
    std::string list;
    pb_write_bytes(&list, 1, id);
    std::string response;
    pb_write_message(&response, 1, list);
    t.queue_response(3, 4, response);
    std::string value;
    pb_write_message(&value, 5, ""); // a HID usage
    std::string set;
    pb_write_message(&set, 1, value);
    std::string details;
    pb_write_uint(&details, 1, 1);
    pb_write_string(&details, 2, "Key Press");
    pb_write_message(&details, 3, set);
    response.clear();
    pb_write_message(&response, 2, details);
    t.queue_response(4, 4, response);
    ZmkTui tui(&rpc);
    CHECK(tui.init().ok());
    CHECK(tui.render_lines(24, 80)[0].find("Adv360 Pro") != std::string::npos);

    const TuiKey enter = TuiKey::special(TuiKey::ENTER);
    tui.handle_key(enter, "");
    tui.handle_key(TuiKey::character('z'), ""); // no function has a z
    tui.handle_key(enter, "");
    tui.handle_key(TuiKey::special(TuiKey::BACKSPACE), "");
    tui.handle_key(enter, "");
    tui.handle_key(TuiKey::character('?'), "");
    tui.handle_key(enter, "");
    CHECK(tui.status().find("error") == 0); // not a key; asked again, nothing sent
    CHECK(t.writes.size() == 4);
    tui.handle_key(TuiKey::character('b'), "");
    t.queue_response(5, 5, flag_response(3, true));
    tui.handle_key(enter, "");
    std::string screen;
    std::vector<std::string> lines = tui.render_lines(24, 80);
    for (size_t i = 0; i < lines.size(); ++i) screen += lines[i] + "\n";
    CHECK(screen.find("+ Key Press b\n") != std::string::npos);
    CHECK(screen.find("unsaved changes") != std::string::npos);
    tui.handle_key(enter, ""); // Enter is not a yes
    CHECK(t.writes.size() == 5);

    t.queue_response(6, 5, flag_response(3, true));
    t.queue_response(7, 5, one_key_keymap(old));
    t.queue_response(8, 5, flag_response(2, false));
    t.queue_response(9, 5, one_key_keymap(wanted));
    std::string saved;
    pb_write_message(&saved, 4, flag_response(1, true));
    t.queue_response(10, 5, saved);
    t.queue_response(11, 5, one_key_keymap(wanted));
    tui.handle_key(TuiKey::character('y'), "");
    CHECK(tui.status() == std::string("saved in the keyboard and read back"));
    CHECK(tui.render_lines(24, 80)[1].find("Key Press b") != std::string::npos);
    CHECK(!tui.quit());
    tui.handle_key(TuiKey::character('q'), "");
    CHECK(tui.quit());
}
