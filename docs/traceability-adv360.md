# Advantage 360 SmartSet traceability matrix

Legend: C = CLI, T = TUI, G = FLTK GUI. "draft" = pending edit; "write" = diff preview,
confirmation, backup, in-place write with read-back verification, reload instructions.

| Official app/book feature | Implementation | Where |
|---|---|---|
| Detect v-Drive (`ADV360`) + manual folder source | POSIX/Win32 volume scan, `--source`, signature check | C/T/G |
| Profile 1-9, profile 0 read-only | profiles 1-9 editable; profile 0 shown as factory read-only from documented defaults | C/T/G |
| Five layers (`<base>`..`<function3>`) | layer navigation/select | C/T/G |
| Remap key `[pos]>[action]` | searchable catalogue (282 action tokens), current vs default, uncertain defaults marked | C/T/G |
| Tap-and-hold `[pos]>[tap][t&hNNN][hold]` | editor, 1-999 ms validation, unverified-firmware warning | C/T/G |
| Macros `{trigger}{cotrigger}>{tokens}` | editor with speed/repeat/delay/stroke tokens, limits 100 macros/500 keystrokes | C/T/G |
| Disable binding (`*`) | line preserved, `*` prefix; macros also disableable | C/T/G |
| LED indicators `[INDn]>[func][r][g][b]`, `[batt]`, `[null]` | per-indicator editor | C/T/G |
| Global settings (`profile`, `status`, `lock`) | explicit editor; firmware/model fields preserved | C/T/G |
| Quick presets (Dvorak/Colemak/Workman) | reviewable draft as one undo step | C/T/G |
| File error / invalid lines / comments preserved | lossless line model; warnings/errors with line numbers | core tests |
| Backup before write | timestamped backup + manifest + fsync | C/T/G |
| Save both layout + LED in one cycle | single transaction, single eject/reload guidance | C/T/G |
| Restore backup as draft | backup list → restore → review/confirm/write | C/T/G |
| Export/import configuration snapshot | manifest v1 + checksum, import is draft only | C/T/G |
| Conflict detection when file changed on disk | conflict error; reload/discard flow | C/T/G |
| Post-write verification | read-back byte compare; transaction fails on mismatch | core + C/T/G |
| Firmware version display + official instructions | shown in inspect/About; never writes firmware | C/T/G |
| Diagnostics / error recovery guidance | errors include detail/line; backup path printed; diagnostic bundle not yet | partial |

Out of scope for Adv360 v1: firmware download/flashing, network/telemetry, root/elevated helper.

Hardware checklist: `docs/testing/hardware-checklist.md` (read-only first; do not modify an
in-use configuration without explicit owner approval).
