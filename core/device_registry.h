// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_DEVICE_REGISTRY_H
#define KINESIS_DEVICE_REGISTRY_H

#include <cstddef>
#include <string>

#include "descriptor.h"

namespace kinesis {

const DeviceDescriptor *device_descriptors(size_t *count);
const DeviceDescriptor *find_descriptor_by_id(const std::string &id);
const DeviceDescriptor *find_descriptor_by_label(const std::string &label);

} // namespace kinesis

#endif
