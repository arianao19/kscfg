// SPDX-License-Identifier: GPL-3.0-or-later
// ZMK Studio over Bluetooth LE with BlueZ (org.bluez on the D-Bus system bus). UUID and properties
// come from ZMK app/src/studio/uuid.h and gatt_rpc_transport.c: one characteristic, write +
// indicate, both only on an encrypted link.
#include "../ble.h"

#include <cstring>
#include <map>
#include <time.h>

#include <dbus/dbus.h>

namespace kinesis {

namespace {

const char *const kRpc = "00000001-0196-6107-c967-c5cfb1c2482a";
const char *const kBluez = "org.bluez";
const char *const kProperties = "org.freedesktop.DBus.Properties";
const char *const kCharacteristic = "org.bluez.GattCharacteristic1";
const char *const kDevice = "org.bluez.Device1";
const int kCallTimeoutMs = 10000;
const int kReadTimeoutMs = 5000;

struct Link {
    DBusConnection *bus;
    std::string characteristic; // object paths
    std::string device;
    size_t step;                // bytes per write
    Link() : bus(0), step(20) {}
};

struct Keyboard {
    BleDevice id;
    std::string characteristic;
    std::string device;
    unsigned mtu;
    Keyboard() : mtu(0) {}
};

struct Properties {
    std::map<std::string, std::string> text;
    std::map<std::string, bool> flag;
    unsigned mtu;
    Properties() : mtu(0) {}
};

Error bus_error(const char *what, DBusError *err) {
    const std::string name = err->name ? err->name : "";
    const std::string detail = err->message ? err->message : name;
    dbus_error_free(err);
    if (name == DBUS_ERROR_SERVICE_UNKNOWN || name == DBUS_ERROR_NAME_HAS_NO_OWNER ||
        name.compare(0, 32, "org.freedesktop.DBus.Error.Spawn") == 0 || name == DBUS_ERROR_FILE_NOT_FOUND) {
        return make_error(ERR_UNSUPPORTED, "the Bluetooth service (BlueZ) is not running", 0, detail);
    }
    if (name == DBUS_ERROR_ACCESS_DENIED) return make_error(ERR_PERMISSION, what, 0, detail);
    return make_error(ERR_IO, what, 0, detail);
}

Error connect_bus(DBusConnection **out) {
    DBusError err;
    dbus_error_init(&err);
    *out = dbus_bus_get_private(DBUS_BUS_SYSTEM, &err);
    if (!*out) return bus_error("cannot reach the D-Bus system bus", &err);
    dbus_connection_set_exit_on_disconnect(*out, FALSE);
    return Error();
}

void close_bus(DBusConnection *bus) {
    dbus_connection_close(bus);
    dbus_connection_unref(bus);
}

// Sends `call`, frees it, and waits for the answer. `reply` may be null.
Error call_and_wait(DBusConnection *bus, DBusMessage *call, const char *what, DBusMessage **reply) {
    DBusError err;
    dbus_error_init(&err);
    DBusMessage *answer = dbus_connection_send_with_reply_and_block(bus, call, kCallTimeoutMs, &err);
    dbus_message_unref(call);
    if (!answer) return bus_error(what, &err);
    if (reply) *reply = answer;
    else dbus_message_unref(answer);
    return Error();
}

// `props` stands on an a{sv}.
void read_properties(DBusMessageIter *props, Properties *out) {
    DBusMessageIter entry;
    for (dbus_message_iter_recurse(props, &entry);
         dbus_message_iter_get_arg_type(&entry) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&entry)) {
        DBusMessageIter pair;
        DBusMessageIter value;
        const char *name = 0;
        dbus_message_iter_recurse(&entry, &pair);
        dbus_message_iter_get_basic(&pair, &name);
        dbus_message_iter_next(&pair);
        dbus_message_iter_recurse(&pair, &value);
        const int type = dbus_message_iter_get_arg_type(&value);
        if (type == DBUS_TYPE_STRING || type == DBUS_TYPE_OBJECT_PATH) {
            const char *text = 0;
            dbus_message_iter_get_basic(&value, &text);
            out->text[name] = text;
        } else if (type == DBUS_TYPE_BOOLEAN) {
            dbus_bool_t flag = FALSE;
            dbus_message_iter_get_basic(&value, &flag);
            out->flag[name] = flag != FALSE;
        } else if (type == DBUS_TYPE_UINT16 && std::strcmp(name, "MTU") == 0) {
            dbus_uint16_t mtu = 0;
            dbus_message_iter_get_basic(&value, &mtu);
            out->mtu = mtu;
        }
    }
}

Error find_keyboards(DBusConnection *bus, std::vector<Keyboard> *out) {
    DBusMessage *reply = 0;
    Error e = call_and_wait(bus, dbus_message_new_method_call(kBluez, "/", "org.freedesktop.DBus.ObjectManager",
                                                              "GetManagedObjects"),
                            "cannot list Bluetooth devices", &reply);
    if (!e.ok()) return e;
    if (std::strcmp(dbus_message_get_signature(reply), "a{oa{sa{sv}}}") != 0) {
        dbus_message_unref(reply);
        return make_error(ERR_PARSE, "unexpected answer from BlueZ");
    }
    std::map<std::string, Properties> devices;
    std::map<std::string, Properties> characteristics;
    DBusMessageIter top;
    DBusMessageIter object;
    dbus_message_iter_init(reply, &top);
    for (dbus_message_iter_recurse(&top, &object);
         dbus_message_iter_get_arg_type(&object) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&object)) {
        DBusMessageIter pair;
        DBusMessageIter interface;
        const char *path = 0;
        dbus_message_iter_recurse(&object, &pair);
        dbus_message_iter_get_basic(&pair, &path);
        dbus_message_iter_next(&pair);
        for (dbus_message_iter_recurse(&pair, &interface);
             dbus_message_iter_get_arg_type(&interface) == DBUS_TYPE_DICT_ENTRY;
             dbus_message_iter_next(&interface)) {
            DBusMessageIter body;
            const char *name = 0;
            dbus_message_iter_recurse(&interface, &body);
            dbus_message_iter_get_basic(&body, &name);
            dbus_message_iter_next(&body);
            if (std::strcmp(name, kDevice) == 0) read_properties(&body, &devices[path]);
            else if (std::strcmp(name, kCharacteristic) == 0) read_properties(&body, &characteristics[path]);
        }
    }
    dbus_message_unref(reply);
    for (std::map<std::string, Properties>::iterator c = characteristics.begin(); c != characteristics.end(); ++c) {
        if (c->second.text["UUID"] != kRpc) continue;
        Keyboard k;
        k.characteristic = c->first;
        k.device = c->first.substr(0, c->first.find("/service"));
        k.mtu = c->second.mtu;
        Properties &d = devices[k.device];
        if (!d.flag["Connected"]) continue; // BlueZ remembers the services of absent keyboards
        k.id.id = d.text["Address"];
        k.id.name = d.text["Alias"];
        out->push_back(k);
    }
    return e;
}

// True when `signal` says that `interface` changed on `path`; `changed` then stands on the a{sv}.
bool is_change(DBusMessage *signal, const std::string &path, const char *interface, DBusMessageIter *changed) {
    const char *from = dbus_message_get_path(signal);
    if (!dbus_message_is_signal(signal, kProperties, "PropertiesChanged") || !from || path != from ||
        std::strcmp(dbus_message_get_signature(signal), "sa{sv}as") != 0) {
        return false;
    }
    const char *name = 0;
    dbus_message_iter_init(signal, changed);
    dbus_message_iter_get_basic(changed, &name);
    dbus_message_iter_next(changed);
    return std::strcmp(name, interface) == 0;
}

void append_value(DBusMessageIter *props, std::string *bytes) {
    DBusMessageIter entry;
    for (dbus_message_iter_recurse(props, &entry);
         dbus_message_iter_get_arg_type(&entry) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&entry)) {
        DBusMessageIter pair;
        DBusMessageIter value;
        const char *name = 0;
        dbus_message_iter_recurse(&entry, &pair);
        dbus_message_iter_get_basic(&pair, &name);
        dbus_message_iter_next(&pair);
        dbus_message_iter_recurse(&pair, &value);
        if (std::strcmp(name, "Value") != 0 || dbus_message_iter_get_arg_type(&value) != DBUS_TYPE_ARRAY ||
            dbus_message_iter_get_element_type(&value) != DBUS_TYPE_BYTE) {
            continue;
        }
        DBusMessageIter array;
        const char *data = 0;
        int size = 0;
        dbus_message_iter_recurse(&value, &array);
        dbus_message_iter_get_fixed_array(&array, &data, &size);
        if (size > 0) bytes->append(data, static_cast<size_t>(size));
    }
}

long now_ms() {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<long>(t.tv_sec) * 1000L + t.tv_nsec / 1000000L;
}

Error watch(DBusConnection *bus, const std::string &path) {
    const std::string rule = std::string("type='signal',sender='") + kBluez + "',interface='" + kProperties +
                             "',member='PropertiesChanged',path='" + path + "'";
    DBusError err;
    dbus_error_init(&err);
    dbus_bus_add_match(bus, rule.c_str(), &err);
    return dbus_error_is_set(&err) ? bus_error("cannot watch the keyboard", &err) : Error();
}

} // namespace

Error platform_list_ble_devices(std::vector<BleDevice> *out) {
    out->clear();
    DBusConnection *bus = 0;
    Error e = connect_bus(&bus);
    if (!e.ok()) return e;
    std::vector<Keyboard> found;
    e = find_keyboards(bus, &found);
    for (size_t i = 0; i < found.size(); ++i) out->push_back(found[i].id);
    close_bus(bus);
    return e;
}

BleTransport::BleTransport() : link_(0) {}
BleTransport::~BleTransport() { close(); }

void BleTransport::close() {
    Link *link = static_cast<Link *>(link_);
    if (!link) return;
    // BlueZ ends this program's notifications when its bus connection goes away.
    close_bus(link->bus);
    delete link;
    link_ = 0;
}

Error BleTransport::open(const std::string &id) {
    close();
    id_ = id;
    DBusConnection *bus = 0;
    Error e = connect_bus(&bus);
    if (!e.ok()) return e;
    Link *link = new Link;
    link->bus = bus;
    link_ = link;
    std::vector<Keyboard> found;
    e = find_keyboards(bus, &found);
    for (size_t i = 0; e.ok() && i < found.size(); ++i) {
        if (found[i].id.id != id) continue;
        link->characteristic = found[i].characteristic;
        link->device = found[i].device;
        // The firmware ignores write offsets, so a write must fit one packet (MTU - 3).
        if (found[i].mtu > 23) link->step = found[i].mtu - 3;
    }
    if (e.ok() && link->characteristic.empty()) {
        e = make_error(ERR_NOT_FOUND, "keyboard is not connected over Bluetooth, or its firmware has no ZMK Studio; "
                                      "pair it in the system's Bluetooth settings first", 0, id);
    }
    if (e.ok()) e = watch(bus, link->characteristic);
    if (e.ok()) e = watch(bus, link->device);
    if (e.ok()) {
        e = call_and_wait(bus, dbus_message_new_method_call(kBluez, link->characteristic.c_str(), kCharacteristic,
                                                            "StartNotify"),
                          "keyboard refused the ZMK Studio link", 0);
    }
    if (!e.ok()) close();
    return e;
}

Error BleTransport::write(const std::string &bytes) {
    Link *link = static_cast<Link *>(link_);
    if (!link) return make_error(ERR_IO, "Bluetooth link is not open");
    for (size_t at = 0; at < bytes.size(); at += link->step) {
        const std::string part = bytes.substr(at, link->step);
        const char *data = part.data();
        const char *key = "type";
        const char *type = "request"; // write with response
        DBusMessage *call = dbus_message_new_method_call(kBluez, link->characteristic.c_str(), kCharacteristic,
                                                         "WriteValue");
        DBusMessageIter args;
        DBusMessageIter array;
        DBusMessageIter options;
        DBusMessageIter entry;
        DBusMessageIter value;
        dbus_message_iter_init_append(call, &args);
        dbus_message_iter_open_container(&args, DBUS_TYPE_ARRAY, "y", &array);
        dbus_message_iter_append_fixed_array(&array, DBUS_TYPE_BYTE, &data, static_cast<int>(part.size()));
        dbus_message_iter_close_container(&args, &array);
        dbus_message_iter_open_container(&args, DBUS_TYPE_ARRAY, "{sv}", &options);
        dbus_message_iter_open_container(&options, DBUS_TYPE_DICT_ENTRY, 0, &entry);
        dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &key);
        dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "s", &value);
        dbus_message_iter_append_basic(&value, DBUS_TYPE_STRING, &type);
        dbus_message_iter_close_container(&entry, &value);
        dbus_message_iter_close_container(&options, &entry);
        dbus_message_iter_close_container(&args, &options);
        const Error e = call_and_wait(link->bus, call, "cannot send to the keyboard", 0);
        if (!e.ok()) return e;
    }
    return Error();
}

Error BleTransport::read(std::string *bytes) {
    Link *link = static_cast<Link *>(link_);
    if (!link) return make_error(ERR_IO, "Bluetooth link is not open");
    std::string got;
    const long deadline = now_ms() + kReadTimeoutMs;
    for (;;) {
        DBusMessage *signal = dbus_connection_pop_message(link->bus);
        if (signal) {
            DBusMessageIter changed;
            bool lost = dbus_message_is_signal(signal, DBUS_INTERFACE_LOCAL, "Disconnected") != FALSE;
            if (is_change(signal, link->characteristic, kCharacteristic, &changed)) {
                append_value(&changed, &got);
            } else if (is_change(signal, link->device, kDevice, &changed)) {
                Properties p;
                read_properties(&changed, &p);
                lost = p.flag.count("Connected") != 0 && !p.flag["Connected"];
            }
            dbus_message_unref(signal);
            if (lost) return make_error(ERR_IO, "Bluetooth link failed", 0, "keyboard disconnected");
            continue;
        }
        if (!got.empty()) break;
        const long left = deadline - now_ms();
        if (left <= 0) return make_error(ERR_IO, "Bluetooth timeout", 0, "waiting for an answer");
        if (!dbus_connection_read_write(link->bus, static_cast<int>(left))) {
            return make_error(ERR_IO, "Bluetooth link failed", 0, "D-Bus connection closed");
        }
    }
    if (bytes) *bytes = got;
    return Error();
}

} // namespace kinesis
