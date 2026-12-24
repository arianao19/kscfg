#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Drives kscfg-tui through a real pseudo-terminal.

tui_smoke.py             edit, review and write a key in a copy of a fixture
tui_smoke.py --zmk DEV   change key 2 of a ZMK Studio keyboard to b (used by tests/zmk_emulation)
"""
import fcntl, os, pty, select, shutil, struct, sys, tempfile, termios

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def session(args, steps):
    """Types each step's keys once the text of the step before it is on the screen."""
    pid, fd = pty.fork()
    if pid == 0:
        os.execv(os.path.join(ROOT, "build/kscfg-tui"), ["kscfg-tui"] + args)
    fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 80, 0, 0))
    for keys, text in steps:
        os.write(fd, keys)
        seen = b""
        while text not in seen:
            data = b""
            if select.select([fd], [], [], 60)[0]:
                try:
                    data = os.read(fd, 4096)
                except OSError:  # Linux: the other side is gone
                    pass
            if not data:
                sys.exit("no %r after %r; got %r" % (text, keys, seen[-600:]))
            seen += data
    status = os.waitpid(pid, 0)[1]
    if status != 0:
        sys.exit("exit status %d" % status)


QUIT = (b"q", b"\x1b[?1049l")  # the normal screen is back


def smartset():
    tmp = tempfile.mkdtemp()
    try:
        device = os.path.join(tmp, "copy")
        shutil.copytree(os.path.join(ROOT, "tests/fixtures/tko"), device)
        session(["--source", device, "--model", "tko", "--app-data", os.path.join(tmp, "app")],
                [(b"", b"profile 1/9"),
                 (b"/caps\r", b"> caps"),
                 (b"\x1b[B", b"> a "),  # an arrow key is three bytes
                 (b"\x1b[A", b"> caps"),
                 (b"x", b"custom  null"),
                 (b"w", b"+ [caps]>[null]"),
                 (b"y", b"written and verified"),
                 QUIT])
        with open(os.path.join(device, "layouts/layout1.txt")) as f:
            if "[caps]>[null]" not in f.read():
                sys.exit("the key was not written")
    finally:
        shutil.rmtree(tmp)


def zmk(device):
    session(["--device", device],
            [(b"", b"j/k key"),
             (b"/2\r", b"> 2 "),
             (b"\r", b"Function: _"),
             (b"key press\r", b"param1: _"),
             (b"b\r", b"+ Key Press b"),
             (b"y", b"saved in the keyboard and read back"),
             QUIT])


if sys.argv[1:2] == ["--zmk"]:
    zmk(sys.argv[2])
else:
    smartset()
print("TUI smoke OK")
