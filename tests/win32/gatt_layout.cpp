// SPDX-License-Identifier: GPL-3.0-or-later
// Compile-only check (MSVC): platform/win32/win32_gatt.h against the real Windows SDK headers.
#include <winsock2.h>
#include <windows.h>

#include <bthdef.h>
#include <bthledef.h>

#include <bluetoothleapis.h>
#include <cstddef>

#include "platform/win32/win32_gatt.h"

using namespace kinesis;

#define SAME_SIZE(ours, theirs) static_assert(sizeof(ours) == sizeof(theirs), #ours)
#define SAME_FIELD(ours, field, theirs, member)                                \
    static_assert(offsetof(ours, field) == offsetof(theirs, member), #ours "." #field)

SAME_SIZE(GattUuid, BTH_LE_UUID);
SAME_FIELD(GattUuid, value, BTH_LE_UUID, Value);
SAME_SIZE(GattService, BTH_LE_GATT_SERVICE);
SAME_FIELD(GattService, handle, BTH_LE_GATT_SERVICE, AttributeHandle);
SAME_SIZE(GattCharacteristic, BTH_LE_GATT_CHARACTERISTIC);
SAME_FIELD(GattCharacteristic, uuid, BTH_LE_GATT_CHARACTERISTIC, CharacteristicUuid);
SAME_FIELD(GattCharacteristic, value_handle, BTH_LE_GATT_CHARACTERISTIC, CharacteristicValueHandle);
SAME_FIELD(GattCharacteristic, indicate, BTH_LE_GATT_CHARACTERISTIC, IsIndicatable);
SAME_SIZE(GattCharacteristicValue, BTH_LE_GATT_CHARACTERISTIC_VALUE);
SAME_FIELD(GattCharacteristicValue, data, BTH_LE_GATT_CHARACTERISTIC_VALUE, Data);
SAME_SIZE(GattDescriptor, BTH_LE_GATT_DESCRIPTOR);
SAME_FIELD(GattDescriptor, type, BTH_LE_GATT_DESCRIPTOR, DescriptorType);
SAME_FIELD(GattDescriptor, uuid, BTH_LE_GATT_DESCRIPTOR, DescriptorUuid);
SAME_SIZE(GattDescriptorValue, BTH_LE_GATT_DESCRIPTOR_VALUE);
SAME_FIELD(GattDescriptorValue, u.client.indication, BTH_LE_GATT_DESCRIPTOR_VALUE,
           ClientCharacteristicConfiguration.IsSubscribeToIndication);
SAME_FIELD(GattDescriptorValue, size, BTH_LE_GATT_DESCRIPTOR_VALUE, DataSize);
SAME_SIZE(GattValueChangedRegistration, BLUETOOTH_GATT_VALUE_CHANGED_EVENT_REGISTRATION);
SAME_FIELD(GattValueChangedRegistration, characteristics, BLUETOOTH_GATT_VALUE_CHANGED_EVENT_REGISTRATION,
           Characteristics);
SAME_SIZE(GattValueChangedEvent, BLUETOOTH_GATT_VALUE_CHANGED_EVENT);
SAME_FIELD(GattValueChangedEvent, value, BLUETOOTH_GATT_VALUE_CHANGED_EVENT, CharacteristicValue);

static_assert(kGattCharacteristicValueChanged == CharacteristicValueChangedEvent, "event type");
static_assert(kGattClientConfiguration == ClientCharacteristicConfiguration, "descriptor type");
static_assert(sizeof(BTH_LE_GATT_RELIABLE_WRITE_CONTEXT) == sizeof(ULONGLONG), "reliable write");
static_assert(sizeof(BLUETOOTH_GATT_EVENT_HANDLE) == sizeof(PVOID), "event handle");

// The parameter lists, spelled with the SDK's types.
static HRESULT(WINAPI *set_value)(HANDLE, PBTH_LE_GATT_CHARACTERISTIC, PBTH_LE_GATT_CHARACTERISTIC_VALUE,
                                  BTH_LE_GATT_RELIABLE_WRITE_CONTEXT, ULONG) = BluetoothGATTSetCharacteristicValue;
static HRESULT(WINAPI *register_event)(HANDLE, BTH_LE_GATT_EVENT_TYPE, PVOID, PFNBLUETOOTH_GATT_EVENT_CALLBACK, PVOID,
                               BLUETOOTH_GATT_EVENT_HANDLE *, ULONG) = BluetoothGATTRegisterEvent;
static HRESULT(WINAPI *unregister_event)(BLUETOOTH_GATT_EVENT_HANDLE, ULONG) = BluetoothGATTUnregisterEvent;
static HRESULT(WINAPI *services)(HANDLE, USHORT, PBTH_LE_GATT_SERVICE, USHORT *, ULONG) = BluetoothGATTGetServices;
static HRESULT(WINAPI *characteristics)(HANDLE, PBTH_LE_GATT_SERVICE, USHORT, PBTH_LE_GATT_CHARACTERISTIC, USHORT *,
                                        ULONG) = BluetoothGATTGetCharacteristics;
static HRESULT(WINAPI *descriptors)(HANDLE, PBTH_LE_GATT_CHARACTERISTIC, USHORT, PBTH_LE_GATT_DESCRIPTOR, USHORT *,
                                    ULONG) = BluetoothGATTGetDescriptors;
static HRESULT(WINAPI *set_descriptor)(HANDLE, PBTH_LE_GATT_DESCRIPTOR, PBTH_LE_GATT_DESCRIPTOR_VALUE,
                                       ULONG) = BluetoothGATTSetDescriptorValue;

int main() {
    return set_value && register_event && unregister_event && services && characteristics && descriptors && set_descriptor ? 0 : 1;
}
