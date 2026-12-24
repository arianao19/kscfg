// SPDX-License-Identifier: GPL-3.0-or-later
// The part of the Windows SDK's bthledef.h and bluetoothleapis.h that kscfg uses. MinGW does not
// ship them everywhere. tests/win32_gatt_layout.cpp compares this with the real SDK in CI.
#ifndef KINESIS_PLATFORM_WIN32_GATT_H
#define KINESIS_PLATFORM_WIN32_GATT_H

#include <windows.h>

namespace kinesis {

const int kGattCharacteristicValueChanged = 0; // CharacteristicValueChangedEvent
const int kGattClientConfiguration = 2;        // ClientCharacteristicConfiguration

struct GattUuid {
    BOOLEAN is_short;
    union {
        USHORT brief;
        GUID full;
    } value;
};

struct GattService {
    GattUuid uuid;
    USHORT handle;
};

struct GattCharacteristic {
    USHORT service_handle;
    GattUuid uuid;
    USHORT handle;
    USHORT value_handle;
    BOOLEAN broadcast, read, write, write_without_response, signed_write, notify, indicate, extended;
};

struct GattCharacteristicValue {
    ULONG size;
    UCHAR data[1];
};

struct GattDescriptor {
    USHORT service_handle;
    USHORT characteristic_handle;
    int type;
    GattUuid uuid;
    USHORT handle;
};

struct GattDescriptorValue {
    int type;
    GattUuid uuid;
    union {
        struct {
            BOOLEAN notification, indication;
        } client;
        struct { // the largest member of the SDK's union
            UCHAR format, exponent;
            GattUuid unit;
            UCHAR name_space;
            GattUuid description;
        } format;
    } u;
    ULONG size;
    UCHAR data[1];
};

struct GattValueChangedRegistration {
    USHORT count;
    GattCharacteristic characteristics[1];
};

struct GattValueChangedEvent {
    USHORT handle;
    size_t size;
    GattCharacteristicValue *value;
};

typedef void(CALLBACK *GattEventFn)(int type, PVOID parameter, PVOID context);

typedef HRESULT(WINAPI *GattGetServicesFn)(HANDLE, USHORT, GattService *, USHORT *, ULONG);
typedef HRESULT(WINAPI *GattGetCharacteristicsFn)(HANDLE, GattService *, USHORT, GattCharacteristic *, USHORT *,
                                                  ULONG);
typedef HRESULT(WINAPI *GattGetDescriptorsFn)(HANDLE, GattCharacteristic *, USHORT, GattDescriptor *, USHORT *,
                                              ULONG);
typedef HRESULT(WINAPI *GattSetDescriptorValueFn)(HANDLE, GattDescriptor *, GattDescriptorValue *, ULONG);
typedef HRESULT(WINAPI *GattSetCharacteristicValueFn)(HANDLE, GattCharacteristic *, GattCharacteristicValue *,
                                                      ULONGLONG reliable_write, ULONG);
typedef HRESULT(WINAPI *GattRegisterEventFn)(HANDLE, int type, PVOID, GattEventFn, PVOID, PVOID *, ULONG);
typedef HRESULT(WINAPI *GattUnregisterEventFn)(PVOID, ULONG);

} // namespace kinesis

#endif
