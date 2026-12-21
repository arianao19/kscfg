// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_PROTOBUF_WIRE_H
#define KINESIS_PROTOBUF_WIRE_H

#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include <stdint.h>

namespace kinesis {

void pb_write_varint(std::string *out, uint32_t value);
void pb_write_tag(std::string *out, uint32_t field, uint32_t wire_type);
void pb_write_uint(std::string *out, uint32_t field, uint32_t value);
void pb_write_int(std::string *out, uint32_t field, int32_t value);
void pb_write_sint(std::string *out, uint32_t field, int32_t value);
void pb_write_bool(std::string *out, uint32_t field, bool value);
void pb_write_string(std::string *out, uint32_t field, const std::string &value);
void pb_write_bytes(std::string *out, uint32_t field, const std::string &value);
void pb_write_message(std::string *out, uint32_t field, const std::string &message);

struct PbField {
    uint32_t field;
    uint32_t wire_type;
    uint32_t uint_value;
    std::string bytes;
    PbField() : field(0), wire_type(0), uint_value(0) {}
};

bool pb_read_varint(const std::string &data, size_t *pos, uint32_t *value);
bool pb_next_field(const std::string &data, size_t *pos, PbField *field);
int32_t pb_zigzag_decode(uint32_t value);
uint32_t pb_zigzag_encode(int32_t value);

} // namespace kinesis

#endif
