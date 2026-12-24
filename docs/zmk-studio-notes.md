# ZMK Studio protocol notes (Advantage 360 Professional)

Sources: `zmkfirmware/zmk-studio-messages` (protobuf definitions) and
`zmkfirmware/zmk-studio-ts-client` (framing/transports), and the firmware side in
`zmkfirmware/zmk` (`app/src/studio`, commit 603bc3c).

- Transports: USB CDC ACM serial (`navigator.serial`, baudRate 12500, 8N1) and BLE GATT on
  platforms with native BLE. This is not USB HID; the earlier HID assumption in draft specs is
  corrected here.
- Framing: SOF `0xAB`, ESC `0xAC`, EOF `0xAD`; payload bytes equal to SOF/ESC/EOF are escaped
  with ESC; decoder states IDLE -> AWAITING_DATA -> ESCAPED.
- Envelope: `zmk.studio.Request { request_id=1; oneof core=3|behaviors=4|keymap=5 }`;
  response `Response.request_response=1` with `RequestResponse { request_id=1;
  meta=2|core=3|behaviors=4|keymap=5 }`. Notifications are `Response.notification=2`.
- Transports implemented in C++03: `platform/posix/posix_serial.*` and `platform/win32/win32_serial.*` (raw 8N1 CDC ACM; POSIX/Windows port list); CLI `zmk-ports`, `zmk-info`, `zmk-keymap`, `zmk-behaviors`, `zmk-set`.
- Protocol implemented in C++03 (`core/protobuf_wire.*`, `core/zmk_studio.*`) with loopback tests:
  framing roundtrip/split/malformed, `get_device_info`, `get_keymap`, `set_layer_binding`,
  `check_unsaved_changes`, `save_changes`, `discard_changes`, disconnect/malformed errors.
- Editing (`core/zmk_edit.*`): the keyboard names its behaviors and says which values each one
  takes, so nothing about a keyboard is built in. A change is set, read back, then saved; after a
  failure it is discarded, or only the old key is put back if there was other unsaved work.
- Firmware with a `reserved` layer reports unsaved changes until its first save. That is why
  unsaved changes are a note and not a reason to refuse.
- The firmware answers only on the transport in use: over Bluetooth, only to the computer of the
  selected profile. Otherwise requests time out.
- BLE GATT (`platform/ble.h`; CoreBluetooth in `platform/macos`, BlueZ over D-Bus in
  `platform/linux`, the Win32 GATT functions in `platform/win32`): service
  `00000000-0196-6107-c967-c5cfb1c2482a`, one characteristic `00000001-...` with write + indicate,
  both only on an encrypted link; same framing as USB, at most 27 bytes per indication (ZMK
  `app/src/studio/gatt_rpc_transport.c`). A paired keyboard is found among the connected devices,
  not by scanning. Writes never exceed one packet, because the firmware ignores write offsets.
- Tested: `tests/zmk_emulation/run.sh` runs the real firmware (Zephyr `native_sim`) on a virtual
  Bluetooth controller and edits it through BlueZ: locked keyboard, edits, bad values, restart,
  and the key code the firmware sends afterwards. USB serial was tried by hand the same way.
  Windows: `tests/win32/ble_smoke.sh` in CI, with a stand-in `BluetoothApis.dll`; the declarations
  are compared with the Windows SDK. macOS: a round trip with a mouse that has a write + notify
  characteristic.
- Not tested: any real ZMK Studio keyboard, a real Bluetooth radio on Linux or Windows, the
  Windows device list with a keyboard in it. It is not confirmed that Kinesis' own firmware offers
  Studio over BLE. Never flash.
