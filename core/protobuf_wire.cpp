// SPDX-License-Identifier: GPL-3.0-or-later
#include "protobuf_wire.h"

namespace kinesis {

void pb_write_varint(std::string *out, uint32_t value) {
    uint32_t v = value;
    do {
        unsigned char b = static_cast<unsigned char>(v & 0x7F);
        v >>= 7;
        if (v != 0) b |= 0x80;
        out->push_back(static_cast<char>(b));
    } while (v != 0);
}

void pb_write_tag(std::string *out, uint32_t field, uint32_t wire_type) {
    pb_write_varint(out, (field << 3) | (wire_type & 7));
}

void pb_write_uint(std::string *out, uint32_t field, uint32_t value) {
    pb_write_tag(out, field, 0);
    pb_write_varint(out, value);
}

void pb_write_int(std::string *out, uint32_t field, int32_t value) {
    pb_write_uint(out, field, static_cast<uint32_t>(value));
}

void pb_write_sint(std::string *out, uint32_t field, int32_t value) {
    pb_write_tag(out, field, 0);
    pb_write_varint(out, pb_zigzag_encode(value));
}

void pb_write_bool(std::string *out, uint32_t field, bool value) {
    pb_write_uint(out, field, value ? 1u : 0u);
}

static void pb_write_length_delimited(std::string *out, uint32_t field,
                                      const std::string &value) {
    pb_write_tag(out, field, 2);
    pb_write_varint(out, static_cast<uint32_t>(value.size()));
    out->append(value);
}

void pb_write_string(std::string *out, uint32_t field, const std::string &value) {
    pb_write_length_delimited(out, field, value);
}

void pb_write_bytes(std::string *out, uint32_t field, const std::string &value) {
    pb_write_length_delimited(out, field, value);
}

void pb_write_message(std::string *out, uint32_t field, const std::string &message) {
    pb_write_length_delimited(out, field, message);
}

bool pb_read_varint(const std::string &data, size_t *pos, uint32_t *value) {
    uint32_t result = 0;
    int shift = 0;
    size_t p = *pos;
    // A negative int32 is sent as ten bytes; the bits above 32 carry nothing.
    while (p < data.size() && shift <= 63) {
        unsigned char b = static_cast<unsigned char>(data[p++]);
        if (shift <= 28) result |= static_cast<uint32_t>(b & 0x7F) << shift;
        if ((b & 0x80) == 0) {
            *pos = p;
            *value = result;
            return true;
        }
        shift += 7;
    }
    return false;
}

bool pb_next_field(const std::string &data, size_t *pos, PbField *field) {
    size_t p = *pos;
    uint32_t tag = 0;
    if (!pb_read_varint(data, &p, &tag)) return false;
    PbField f;
    f.field = tag >> 3;
    f.wire_type = tag & 7;
    if (f.field == 0) return false;
    if (f.wire_type == 0) {
        if (!pb_read_varint(data, &p, &f.uint_value)) return false;
    } else if (f.wire_type == 2) {
        uint32_t len = 0;
        if (!pb_read_varint(data, &p, &len)) return false;
        if (len > data.size() - p) return false; // p + len would wrap where size_t is 32-bit
        f.bytes = data.substr(p, len);
        p += len;
    } else {
        return false; // unsupported wire types (fixed32/64/groups) in this protocol subset
    }
    *pos = p;
    if (field) *field = f;
    return true;
}

uint32_t pb_zigzag_encode(int32_t value) {
    return (static_cast<uint32_t>(value) << 1) ^ static_cast<uint32_t>(value >> 31);
}

int32_t pb_zigzag_decode(uint32_t value) {
    return static_cast<int32_t>((value >> 1) ^ (~(value & 1) + 1));
}

} // namespace kinesis
