# Device support matrix

Descriptors live in `core/device_registry.cpp`; legacy dialects in `core/legacy_format.h/.cpp`;
contract fixtures under `tests/fixtures/<model>/`; tests in `tests/test_device_contract.cpp`.
`adv360-smartset` is the full editing workspace/UI target; legacy models have descriptor +
fixture + parser dialect + validation coverage and a read-only `devices` probe. The contract
suite (`tests/test_device_contract.cpp`) now runs across every registered descriptor and
checks capability/range/instruction invariants; UI code has no model-ID branching (it is
descriptor/capability driven for instructions and About model listing). Full legacy editing
workspace and real-device verification remain pending (tasks 4.1b-4.4b).

| Model | Labels | Layout/dialect | Fixtures/tests | Hardware checklist |
|---|---|---|---|---|
| Advantage 360 SmartSet | `ADV360` | `layouts/layoutN.txt`, `lighting/ledN.txt`, `settings/settings.txt`; 5 layers; gen2 headers | full workspace/TUI/GUI/CLI tests + fixture | `docs/testing/hardware-checklist.md` |
| Advantage 2 | `ADVANTAGE2`, `KINESIS KB`, `ADV2` | `active/qwerty.txt`/`dvorak` pointed by `active/state.txt`; `kp-` layer prefix; settings read-only | `advantage2` fixture + contract test | [ ] connect Adv2, read-only inspect/validate, then owner-approved edit/restore |
| Freestyle Pro | `FS PRO` | `layouts/layoutN.txt`, `settings/kbd_settings.txt`; `fn ` keypad prefix | `freestyle-pro` fixture + contract test | [ ] connect, read-only inspect; never write without owner approval |
| Freestyle Edge | `FS EDGE` | same as Pro, no lighting | `freestyle-edge` fixture + contract test | [ ] connect, read-only inspect |
| Freestyle Edge RGB | `FS EDGE RGB` | layouts + `lighting/ledN.txt` per-key/mode syntax | `freestyle-edge-rgb` layout/LED/settings fixtures | [ ] connect, read-only inspect lighting |
| TKO | `TKO` | layouts + lighting + settings | `tko` fixtures | [ ] connect, read-only inspect lighting |
| Savant Elite2 | `SE2`, `KINESIS FP` | `active/pedals.txt` lines `[lpedal]>...` / `{lpedal}>...`; 7 positions | `savant-elite2` fixture + contract test | [ ] connect, read-only inspect pedals |
| Advantage 360 Professional | wireless, ZMK Studio | USB CDC serial 12500 baud (verified codec/loopback/read-only GUI query) + gated BLE availability | ZMK protocol fixtures/loopback tests; BLE fails closed when native backend absent (task 5.5) | [ ] live device read-only then owner-approved apply/save (5.7); never flash firmware |

Release notes must only mark a model "supported" after its hardware checklist is completed and
recorded; until then label it "descriptor/fixture verified; hardware verification pending".
