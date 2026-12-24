// SPDX-License-Identifier: GPL-3.0-or-later
// ZMK Studio over Bluetooth LE with the GATT functions of Windows 8 and later. They are loaded at
// run time and declared here (after bthledef.h and bluetoothleapis.h of the Windows SDK), so the
// same program starts on Windows XP and builds with toolchains that do not have those headers.
#include "../ble.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cfgmgr32.h>
#include <cstring>
#include <setupapi.h>

#include "win32_gatt.h"

namespace kinesis {

namespace {

const GUID kService = {0x00000000, 0x0196, 0x6107, {0xc9, 0x67, 0xc5, 0xcf, 0xb1, 0xc2, 0x48, 0x2a}};
const GUID kRpc = {0x00000001, 0x0196, 0x6107, {0xc9, 0x67, 0xc5, 0xcf, 0xb1, 0xc2, 0x48, 0x2a}};
// Windows does not tell the packet size and would split a longer write into parts with offsets,
// which the firmware ignores. 20 bytes always fit one packet.
const size_t kStep = 20;
const DWORD kReadTimeoutMs = 5000;

struct Link {
    HANDLE service;
    GattCharacteristic rpc;
    PVOID registration;
    HANDLE arrived;
    CRITICAL_SECTION lock;
    std::string received;
    Link() : service(INVALID_HANDLE_VALUE), registration(0), arrived(CreateEventW(0, FALSE, FALSE, 0)) {
        std::memset(&rpc, 0, sizeof(rpc));
        InitializeCriticalSection(&lock);
    }
    ~Link() {
        DeleteCriticalSection(&lock);
        if (arrived) CloseHandle(arrived);
    }

private:
    Link(const Link &);
    Link &operator=(const Link &);
};

struct GattApi {
    GattGetServicesFn get_services;
    GattGetCharacteristicsFn get_characteristics;
    GattGetDescriptorsFn get_descriptors;
    GattSetDescriptorValueFn set_descriptor;
    GattSetCharacteristicValueFn set_characteristic;
    GattRegisterEventFn register_event;
    GattUnregisterEventFn unregister_event;
};

template <typename Fn> bool load(HMODULE dll, const char *name, Fn *out) {
    const FARPROC f = GetProcAddress(dll, name);
    std::memcpy(out, &f, sizeof(f));
    return f != 0;
}

const GattApi *gatt() {
    static GattApi api;
    static bool ready = false;
    if (ready) return &api;
    const HMODULE dll = LoadLibraryW(L"BluetoothApis.dll");
    ready = dll && load(dll, "BluetoothGATTGetServices", &api.get_services) &&
            load(dll, "BluetoothGATTGetCharacteristics", &api.get_characteristics) &&
            load(dll, "BluetoothGATTGetDescriptors", &api.get_descriptors) &&
            load(dll, "BluetoothGATTSetDescriptorValue", &api.set_descriptor) &&
            load(dll, "BluetoothGATTSetCharacteristicValue", &api.set_characteristic) &&
            load(dll, "BluetoothGATTRegisterEvent", &api.register_event) &&
            load(dll, "BluetoothGATTUnregisterEvent", &api.unregister_event);
    return ready ? &api : 0;
}

Error no_gatt() {
    return make_error(ERR_UNSUPPORTED, "Bluetooth LE needs Windows 8 or later; connect the keyboard by USB");
}

Error gatt_error(const char *what, HRESULT code) {
    const DWORD win = static_cast<DWORD>(code) & 0xFFFF;
    const ErrorCode kind = win == ERROR_ACCESS_DENIED ? ERR_PERMISSION : ERR_IO;
    char hex[] = "0x00000000";
    for (int i = 9, shift = 0; i > 1; --i, shift += 4) {
        hex[i] = "0123456789ABCDEF"[static_cast<DWORD>(code) >> shift & 15];
    }
    return make_error(kind, what, 0, hex);
}

std::string to_utf8(const std::wstring &w) {
    if (w.empty()) return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), 0, 0, 0, 0);
    if (n <= 0) return std::string();
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), &out[0], n, 0, 0);
    return out;
}

std::wstring to_wide(const std::string &s) {
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), 0, 0);
    if (n <= 0) return std::wstring();
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

// The service is a child of the keyboard, and only the keyboard has the name people know.
std::string keyboard_name(DEVINST service) {
    DEVINST keyboard = 0;
    WCHAR name[256];
    ULONG size = sizeof(name) - sizeof(WCHAR);
    std::memset(name, 0, sizeof(name));
    if (CM_Get_Parent(&keyboard, service, 0) != CR_SUCCESS ||
        CM_Get_DevNode_Registry_PropertyW(keyboard, CM_DRP_FRIENDLYNAME, 0, name, &size, 0) != CR_SUCCESS) {
        return std::string();
    }
    return to_utf8(name);
}

void CALLBACK on_value(int type, PVOID parameter, PVOID context) {
    if (type != kGattCharacteristicValueChanged || !parameter || !context) return;
    Link *link = static_cast<Link *>(context);
    const GattCharacteristicValue *value = static_cast<GattValueChangedEvent *>(parameter)->value;
    if (!value) return;
    EnterCriticalSection(&link->lock);
    link->received.append(reinterpret_cast<const char *>(value->data), value->size);
    LeaveCriticalSection(&link->lock);
    SetEvent(link->arrived);
}

Error find_rpc(const GattApi *api, Link *link) {
    USHORT count = 0;
    GattService service;
    HRESULT hr = api->get_services(link->service, 1, &service, &count, 0);
    if (FAILED(hr) || count != 1) return gatt_error("cannot read the ZMK Studio service", hr);
    hr = api->get_characteristics(link->service, &service, 0, 0, &count, 0);
    if (count == 0) return gatt_error("ZMK Studio characteristic not found", hr);
    std::vector<GattCharacteristic> all(count);
    hr = api->get_characteristics(link->service, &service, count, &all[0], &count, 0);
    if (FAILED(hr)) return gatt_error("cannot read the ZMK Studio service", hr);
    for (size_t i = 0; i < all.size() && i < count; ++i) {
        if (all[i].uuid.is_short || std::memcmp(&all[i].uuid.value.full, &kRpc, sizeof(kRpc)) != 0) continue;
        link->rpc = all[i];
        return Error();
    }
    return make_error(ERR_NOT_FOUND, "ZMK Studio characteristic not found");
}

Error subscribe(const GattApi *api, Link *link) {
    GattValueChangedRegistration what;
    what.count = 1;
    what.characteristics[0] = link->rpc;
    HRESULT hr = api->register_event(link->service, kGattCharacteristicValueChanged, &what, on_value, link,
                                     &link->registration, 0);
    if (FAILED(hr)) {
        link->registration = 0;
        return gatt_error("cannot listen to the keyboard", hr);
    }
    USHORT count = 0;
    hr = api->get_descriptors(link->service, &link->rpc, 0, 0, &count, 0);
    if (count == 0) return gatt_error("keyboard refused the ZMK Studio link", hr);
    std::vector<GattDescriptor> all(count);
    hr = api->get_descriptors(link->service, &link->rpc, count, &all[0], &count, 0);
    if (FAILED(hr)) return gatt_error("keyboard refused the ZMK Studio link", hr);
    for (size_t i = 0; i < all.size() && i < count; ++i) {
        if (all[i].type != kGattClientConfiguration) continue;
        GattDescriptorValue value;
        std::memset(&value, 0, sizeof(value));
        value.type = kGattClientConfiguration;
        value.u.client.indication = TRUE;
        hr = api->set_descriptor(link->service, &all[i], &value, 0);
        return FAILED(hr) ? gatt_error("keyboard refused the ZMK Studio link", hr) : Error();
    }
    return make_error(ERR_NOT_FOUND, "ZMK Studio characteristic cannot notify");
}

} // namespace

Error platform_list_ble_devices(std::vector<BleDevice> *out) {
    out->clear();
    if (!gatt()) return no_gatt();
    const HDEVINFO set = SetupDiGetClassDevsW(&kService, 0, 0, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return make_error(ERR_IO, "cannot list Bluetooth devices");
    SP_DEVICE_INTERFACE_DATA item;
    item.cbSize = sizeof(item);
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, 0, &kService, i, &item); ++i) {
        DWORD size = 0;
        SetupDiGetDeviceInterfaceDetailW(set, &item, 0, 0, &size, 0);
        if (size < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) continue;
        std::vector<ULONG_PTR> buffer(size / sizeof(ULONG_PTR) + 1);
        SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail =
            reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W *>(&buffer[0]);
        detail->cbSize = sizeof(*detail);
        SP_DEVINFO_DATA device;
        device.cbSize = sizeof(device);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &item, detail, size, 0, &device)) continue;
        BleDevice d;
        d.id = to_utf8(detail->DevicePath);
        d.name = keyboard_name(device.DevInst);
        out->push_back(d);
    }
    SetupDiDestroyDeviceInfoList(set);
    return Error();
}

BleTransport::BleTransport() : link_(0) {}
BleTransport::~BleTransport() { close(); }

void BleTransport::close() {
    Link *link = static_cast<Link *>(link_);
    if (!link) return;
    // Returns only after a running on_value has finished, so the link can go away.
    if (link->registration) gatt()->unregister_event(link->registration, 0);
    if (link->service != INVALID_HANDLE_VALUE) CloseHandle(link->service);
    delete link;
    link_ = 0;
}

Error BleTransport::open(const std::string &id) {
    close();
    id_ = id;
    const GattApi *api = gatt();
    if (!api) return no_gatt();
    Link *link = new Link;
    link_ = link;
    link->service = CreateFileW(to_wide(id).c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                0, OPEN_EXISTING, 0, 0);
    Error e;
    if (link->service == INVALID_HANDLE_VALUE) {
        const DWORD win = GetLastError();
        e = win == ERROR_ACCESS_DENIED || win == ERROR_SHARING_VIOLATION
                ? make_error(ERR_PERMISSION, "another program is using the keyboard's ZMK Studio service", 0, id)
                : make_error(ERR_NOT_FOUND, "keyboard is not paired over Bluetooth, or its firmware has no ZMK "
                                            "Studio; pair it in the Windows Bluetooth settings first", 0, id);
    }
    if (e.ok()) e = find_rpc(api, link);
    if (e.ok()) e = subscribe(api, link);
    if (!e.ok()) close();
    return e;
}

Error BleTransport::write(const std::string &bytes) {
    Link *link = static_cast<Link *>(link_);
    if (!link) return make_error(ERR_IO, "Bluetooth link is not open");
    for (size_t at = 0; at < bytes.size(); at += kStep) {
        const std::string part = bytes.substr(at, kStep);
        ULONG buffer[1 + (kStep + sizeof(ULONG) - 1) / sizeof(ULONG)];
        buffer[0] = static_cast<ULONG>(part.size());
        std::memcpy(&buffer[1], part.data(), part.size());
        // No flags: the keyboard confirms every write.
        const HRESULT hr = gatt()->set_characteristic(
            link->service, &link->rpc, reinterpret_cast<GattCharacteristicValue *>(buffer), 0, 0);
        if (FAILED(hr)) return gatt_error("cannot send to the keyboard", hr);
    }
    return Error();
}

Error BleTransport::read(std::string *bytes) {
    Link *link = static_cast<Link *>(link_);
    if (!link) return make_error(ERR_IO, "Bluetooth link is not open");
    std::string got;
    const DWORD start = GetTickCount();
    for (;;) {
        EnterCriticalSection(&link->lock);
        got.swap(link->received);
        LeaveCriticalSection(&link->lock);
        if (!got.empty()) break;
        const DWORD waited = GetTickCount() - start;
        if (waited >= kReadTimeoutMs || WaitForSingleObject(link->arrived, kReadTimeoutMs - waited) != WAIT_OBJECT_0) {
            return make_error(ERR_IO, "Bluetooth timeout", 0, "waiting for an answer");
        }
    }
    if (bytes) *bytes = got;
    return Error();
}

} // namespace kinesis
