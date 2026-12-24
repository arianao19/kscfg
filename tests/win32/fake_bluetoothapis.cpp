// SPDX-License-Identifier: GPL-3.0-or-later
// A stand-in for BluetoothApis.dll with one ZMK Studio keyboard behind it, for machines without
// Bluetooth. It is as strict as the real keyboard: one packet per write, confirmed writes only,
// answers in 27-byte pieces and only after the program has subscribed.
#include <cstring>
#include <string>
#include <vector>

#include "platform/win32/win32_gatt.h"
#include "protobuf_wire.h"
#include "zmk_studio.h"

using namespace kinesis;

namespace {

const GUID kRpc = {0x00000001, 0x0196, 0x6107, {0xc9, 0x67, 0xc5, 0xcf, 0xb1, 0xc2, 0x48, 0x2a}};

GattEventFn g_callback = 0;
PVOID g_context = 0;
bool g_subscribed = false;
ZmkFrameDecoder g_decoder;
ZmkBinding g_keys[40];

std::string binding_message(const ZmkBinding &b) {
    std::string out;
    pb_write_sint(&out, 1, b.behavior_id);
    pb_write_uint(&out, 2, b.param1);
    pb_write_uint(&out, 3, b.param2);
    return out;
}

std::string answer_core() {
    std::string info;
    std::string out;
    pb_write_string(&info, 1, "Fake ZMK");
    pb_write_message(&out, 1, info);
    return out;
}

std::string answer_behaviors(const PbField &request) {
    std::string out;
    if (request.field == 1) {
        std::string ids;
        std::string list;
        pb_write_varint(&ids, 1);
        pb_write_bytes(&list, 1, ids);
        pb_write_message(&out, 1, list);
    } else {
        std::string value;
        std::string set;
        std::string details;
        pb_write_message(&value, 5, "");
        pb_write_message(&set, 1, value);
        pb_write_uint(&details, 1, 1);
        pb_write_string(&details, 2, "Key Press");
        pb_write_message(&details, 3, set);
        pb_write_message(&out, 2, details);
    }
    return out;
}

void set_key(const std::string &request) {
    size_t pos = 0;
    size_t key = 0;
    PbField f;
    while (pb_next_field(request, &pos, &f)) {
        if (f.field == 2) key = f.uint_value;
        if (f.field != 3 || key >= 40) continue;
        ZmkBinding b;
        size_t bp = 0;
        PbField bf;
        while (pb_next_field(f.bytes, &bp, &bf)) {
            if (bf.field == 1) b.behavior_id = pb_zigzag_decode(bf.uint_value);
            else if (bf.field == 2) b.param1 = bf.uint_value;
            else if (bf.field == 3) b.param2 = bf.uint_value;
        }
        g_keys[key] = b;
    }
}

std::string answer_keymap(const PbField &request) {
    std::string out;
    if (request.field == 1) {
        std::string layer;
        std::string keymap;
        pb_write_string(&layer, 2, "Base");
        for (size_t i = 0; i < 40; ++i) pb_write_message(&layer, 3, binding_message(g_keys[i]));
        pb_write_message(&keymap, 1, layer);
        pb_write_message(&out, 1, keymap);
    } else if (request.field == 2) {
        set_key(request.bytes);
        pb_write_uint(&out, 2, 0);
    } else if (request.field == 4) {
        std::string saved;
        pb_write_bool(&saved, 1, true);
        pb_write_message(&out, 4, saved);
    } else {
        pb_write_bool(&out, request.field, request.field == 5);
    }
    return out;
}

DWORD WINAPI send_answer(LPVOID parameter) {
    std::string *bytes = static_cast<std::string *>(parameter);
    for (size_t at = 0; at < bytes->size(); at += 27) {
        const std::string part = bytes->substr(at, 27);
        ULONG buffer[8];
        GattCharacteristicValue *value = reinterpret_cast<GattCharacteristicValue *>(buffer);
        value->size = static_cast<ULONG>(part.size());
        std::memcpy(value->data, part.data(), part.size());
        GattValueChangedEvent event = {3, part.size() + sizeof(ULONG), value};
        g_callback(kGattCharacteristicValueChanged, &event, g_context);
    }
    delete bytes;
    return 0;
}

void answer(const std::string &frame) {
    size_t pos = 0;
    PbField f;
    std::string response;
    while (pb_next_field(frame, &pos, &f)) {
        if (f.field == 1) {
            pb_write_uint(&response, 1, f.uint_value);
            continue;
        }
        size_t rp = 0;
        PbField request;
        if (!pb_next_field(f.bytes, &rp, &request)) continue;
        pb_write_message(&response, f.field, f.field == 3   ? answer_core()
                                             : f.field == 4 ? answer_behaviors(request)
                                                            : answer_keymap(request));
    }
    std::string envelope;
    pb_write_message(&envelope, 1, response);
    // Windows calls back on a thread of its own.
    CloseHandle(CreateThread(0, 0, send_answer, new std::string(ZmkFraming::encode(envelope)), 0, 0));
}

const HRESULT kMoreData = static_cast<HRESULT>(0x800700EAL);
const HRESULT kInvalid = static_cast<HRESULT>(0x80070057L);

} // namespace

extern "C" {

__declspec(dllexport) HRESULT WINAPI BluetoothGATTGetServices(HANDLE, USHORT room, GattService *out, USHORT *count,
                                                              ULONG) {
    *count = 1;
    if (room < 1 || !out) return kMoreData;
    std::memset(out, 0, sizeof(*out));
    out->handle = 1;
    return S_OK;
}

__declspec(dllexport) HRESULT WINAPI BluetoothGATTGetCharacteristics(HANDLE, GattService *service, USHORT room,
                                                                     GattCharacteristic *out, USHORT *count, ULONG) {
    if (!service || service->handle != 1) return kInvalid;
    *count = 1;
    if (room < 1 || !out) return kMoreData;
    std::memset(out, 0, sizeof(*out));
    out->uuid.value.full = kRpc;
    out->value_handle = 3;
    out->write = out->indicate = TRUE;
    return S_OK;
}

__declspec(dllexport) HRESULT WINAPI BluetoothGATTGetDescriptors(HANDLE, GattCharacteristic *c, USHORT room,
                                                                 GattDescriptor *out, USHORT *count, ULONG) {
    if (!c || c->value_handle != 3) return kInvalid;
    *count = 1;
    if (room < 1 || !out) return kMoreData;
    std::memset(out, 0, sizeof(*out));
    out->type = kGattClientConfiguration;
    out->handle = 4;
    return S_OK;
}

__declspec(dllexport) HRESULT WINAPI BluetoothGATTSetDescriptorValue(HANDLE, GattDescriptor *d,
                                                                     GattDescriptorValue *value, ULONG) {
    if (d->handle != 4 || value->type != kGattClientConfiguration || !value->u.client.indication) return kInvalid;
    g_subscribed = true;
    return S_OK;
}

__declspec(dllexport) HRESULT WINAPI BluetoothGATTRegisterEvent(HANDLE, int type, PVOID what, GattEventFn callback,
                                                                PVOID context, PVOID *handle, ULONG) {
    const GattValueChangedRegistration *r = static_cast<GattValueChangedRegistration *>(what);
    if (type != kGattCharacteristicValueChanged || r->count != 1 || r->characteristics[0].value_handle != 3) {
        return kInvalid;
    }
    g_callback = callback;
    g_context = context;
    *handle = &g_context;
    return S_OK;
}

__declspec(dllexport) HRESULT WINAPI BluetoothGATTUnregisterEvent(PVOID handle, ULONG) {
    return handle == &g_context ? S_OK : kInvalid;
}

__declspec(dllexport) HRESULT WINAPI BluetoothGATTSetCharacteristicValue(HANDLE, GattCharacteristic *c,
                                                                         GattCharacteristicValue *value,
                                                                         ULONGLONG reliable, ULONG flags) {
    if (!g_subscribed || c->value_handle != 3 || value->size > 20 || reliable != 0 || flags != 0) return kInvalid;
    std::vector<std::string> frames;
    const std::string bytes(reinterpret_cast<const char *>(value->data), value->size);
    if (!g_decoder.feed(bytes, &frames).ok()) return kInvalid;
    for (size_t i = 0; i < frames.size(); ++i) answer(frames[i]);
    return S_OK;
}

} // extern "C"
