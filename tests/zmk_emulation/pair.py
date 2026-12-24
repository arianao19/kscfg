#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Pairs the emulated keyboard with BlueZ, as a desktop's Bluetooth settings would. Needs root.

usage: pair.py COMMAND...   (COMMAND starts the keyboard once the scan is running: the emulated
controllers report an advertiser only when it starts after the scan)
"""
import subprocess
import sys
import time

import dbus
import dbus.mainloop.glib
import dbus.service
from gi.repository import GLib

dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
bus = dbus.SystemBus()
loop = GLib.MainLoop()


class Agent(dbus.service.Object):
    @dbus.service.method("org.bluez.Agent1", in_signature="o", out_signature="")
    def RequestAuthorization(self, device):
        pass

    @dbus.service.method("org.bluez.Agent1", in_signature="os", out_signature="")
    def AuthorizeService(self, device, uuid):
        pass


def bluez(path, interface):
    return dbus.Interface(bus.get_object("org.bluez", path), interface)


agent = Agent(bus, "/agent")
manager = bluez("/org/bluez", "org.bluez.AgentManager1")
manager.RegisterAgent("/agent", "NoInputNoOutput")
manager.RequestDefaultAgent("/agent")
adapter = bluez("/org/bluez/hci0", "org.bluez.Adapter1")
adapter.SetDiscoveryFilter({"Transport": "le"})
adapter.StartDiscovery()
time.sleep(1)
subprocess.check_call(sys.argv[1:])
deadline = time.time() + 20
result = ["keyboard not found"]


def finish(error=None):
    result[0] = error
    loop.quit()


def look():
    objects = bluez("/", "org.freedesktop.DBus.ObjectManager").GetManagedObjects()
    for path, interfaces in objects.items():
        if "ZMK" in str(interfaces.get("org.bluez.Device1", {}).get("Name", "")):
            adapter.StopDiscovery()
            bluez(path, "org.bluez.Device1").Pair(reply_handler=finish, error_handler=finish, timeout=30)
            return False
    if time.time() > deadline:
        loop.quit()
        return False
    return True


GLib.timeout_add(500, look)
loop.run()
sys.exit(result[0] and "pairing failed: %s" % result[0])
