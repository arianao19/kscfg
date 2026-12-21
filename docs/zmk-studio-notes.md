# ZMK Studio protocol notes (Advantage 360 Professional)

Sources: `zmkfirmware/zmk-studio-messages` (protobuf definitions) and
`zmkfirmware/zmk-studio-ts-client` (framing/transports). No real device was connected or
modified during this spike.

- Transports: USB CDC ACM serial (`navigator.serial`, baudRate 12500, 8N1) and BLE GATT on
  platforms with native BLE. This is not USB HID; the earlier HID assumption in draft specs is
  corrected here.
- Framing: SOF `0xAB`, ESC `0xAC`, EOF `0xAD`; payload bytes equal to SOF/ESC/EOF are escaped
  with ESC; decoder states IDLE -> AWAITING_DATA -> ESCAPED.
- Envelope: `zmk.studio.Request { request_id=1; oneof core=3|behaviors=4|keymap=5 }`;
  response `Response.request_response=1` with `RequestResponse { request_id=1;
  meta=2|core=3|behaviors=4|keymap=5 }`. Notifications are `Response.notification=2`.
- Transports implemented in C++03: `platform/posix/posix_serial.*` and `platform/win32/win32_serial.*` (raw 8N1 CDC ACM; POSIX/Windows port list); CLI `zmk-ports` and read-only `zmk-info --device PATH`.
- Protocol implemented in C++03 (`core/protobuf_wire.*`, `core/zmk_studio.*`) with loopback tests:
  framing roundtrip/split/malformed, `get_device_info`, `get_keymap`, `set_layer_binding`,
  `check_unsaved_changes`, `save_changes`, `discard_changes`, disconnect/malformed errors.
- Not yet: BLE GATT transport, lock/capability negotiation from a
  live device, GUI wireless panel, real hardware verify, BLE implementation. Never flash.
