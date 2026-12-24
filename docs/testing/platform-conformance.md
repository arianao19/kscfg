# Platform backend conformance

Backends implement `FileSystem` (`core/transaction.h`) plus environment helpers selected by
`platform/platform.h`:

| Capability | POSIX (`platform/posix/`) | Win32 (`platform/win32/`) |
|---|---|---|
| stat/make_dirs/list_dir/read/write | POSIX file API, typed errno mapping (`EACCES/EPERM/EROFS` -> `ERR_PERMISSION`, `ENOENT` -> `ERR_NOT_FOUND`, `EEXIST` -> `ERR_BUSY`) | `CreateFile`/`MoveFileEx`/directory listing; UTF-8 path conversion; Win32 error mapping |
| fsync_file/fsync_dir | `fsync` on file/dir fd | `FlushFileBuffers` |
| atomic replace | rename(2) over target after temp write + fsync | `MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)` |
| create_exclusive | `O_CREAT|O_EXCL`; existing -> `ERR_BUSY` | `CREATE_NEW`; existing -> `ERR_BUSY` |
| volumes/eject | mounted volume list; explicit eject via `diskutil` (macOS), `umount2` then `udisksctl` (Linux), `unmount` (BSD); never automatic | `GetLogicalDrives` + `DeviceIoControl` lock/dismount; never automatic |
| app dirs/timestamp | XDG/home app-data dir; safe timestamp without `:` | `%APPDATA%/kscfg`; safe timestamp |
| dialogs | FLTK `fl_message`/`fl_alert`/`fl_choice` in GUI; CLI/TUI text flows | same FLTK/text flows |
| serial | termios raw 8N1 12500 for ZMK USB CDC | Win32 COM raw 8N1 12500 |

## Conformance tests and evidence

`tests/test_platform_conformance.cpp` and `tests/test_posix_fs.cpp` run on host and legacy
POSIX builds:

- typed read-only/permission failures preserve original bytes (`chmod 0444` file, `0555` dir)
- directory create/list/stat/missing-entry behavior
- exclusive create returns `ERR_BUSY`
- atomic rename replaces target and old bytes are no longer present
- file/dir fsync succeeds; remove_file removes; missing read is `ERR_NOT_FOUND`
- selected `PlatformFileSystem`/env surface compiles and behaves through `platform/platform.h`
- invalid eject path fails closed and non-destructively

Win32 source was compiled for XP i686 with MinGW-w64 and exercised in the XP VM smoke flow
(inspect/edit/backup/validate/CLI/TUI/GUI); POSIX builds were compiled/run on macOS, Linux
modern/old, FreeBSD 13 and OpenBSD 8. Real removable-volume eject remains an explicit
owner-approval hardware step and is never called automatically by write flows.
