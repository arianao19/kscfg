# VM test harness (UTM, disposable)

All legacy-OS tests MUST run with UTM's disposable flag or a throwaway clone so guest writes are
discarded. Never touch a mounted Kinesis v-Drive during VM work; test fixtures live only inside
the guest or on the test ISO.

## Start / stop a VM without saving changes

```sh
utmctl start --hide --disposable "FreeBSD13 Saakvm"
utmctl status "FreeBSD13 Saakvm"
utmctl ip-address "FreeBSD13 Saakvm"   # or inspect ~/Library/Containers/.../dhcpd leases
# ... run read/build/test commands via SSH or the guest console ...
utmctl stop "FreeBSD13 Saakvm"          # snapshot overlay discarded
```

For a VM that needs a changed CD (XP test ISO), clone it, edit only the clone's config, run the
clone with `--disposable`, then stop and delete the clone. Original VM disks/configs remain
untouched.

## SSH notes

- FreeBSD 13/15: `ssh root@<guest-ip>` with the host key; root shell is csh, so run
  `ssh root@<ip> "sh -s" < script.sh`.
- OpenBSD 8.0: `ssh root@<guest-ip> "sh -s" < script.sh`.
- Snow Leopard 10.6.8: modern OpenSSH needs `-o HostKeyAlgorithms=+ssh-rsa` if keys are installed;
  this VM currently has no key and no Xcode/gcc/make inside (Terminal via QMP sendkey works).
- Windows XP: UTM has no guest agent; use QMP (`screendump` + `send-key`) with a test CD ISO
  containing binaries/fixtures and a batch file (see `docs/testing/vm-evidence.md`).

## Verification commands run inside guests

```sh
CXX=clang++
FLAGS="-std=c++03 -O2 -g -Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion \
  -fno-exceptions -fno-rtti -I. -Icore -Itests"
# compile core/line_document.cpp ... platform/posix/*.cpp app/tui_screen.cpp app/tui_model.cpp app/tui_zmk.cpp tests/*.cpp
./tests
# then compile app/cli_main.cpp and app/tui_*.cpp (without tui_term_win.cpp) and run tests/cli_smoke.sh
```

Old Linux (glibc 2.3.6) used Debian 4.0 `etch` with GCC 4.1.2 and the equivalent flags with
`-std=c++98 -pedantic` instead of `-std=c++03 -Wpedantic`.

## Known environment limits

- Snow Leopard VM has no compiler/Xcode; 10.6 build/runtime proof needs toolchain injection.
- Actual hardware tests on other Kinesis models and Advantage360 Pro ZMK Studio need those
  devices; never run write tests against the owner's daily keyboard without explicit approval.
