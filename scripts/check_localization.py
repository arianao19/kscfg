#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check app source string hygiene and the English v1 localization inventory."""
import pathlib
import re
import sys

root = pathlib.Path(__file__).resolve().parent.parent
app_files = sorted((root / "app").glob("*.cpp")) + sorted((root / "app").glob("*.h"))
bad = []
literals = 0
for path in app_files:
    data = path.read_bytes()
    try:
        text = data.decode("ascii")
    except UnicodeDecodeError:
        bad.append(str(path))
        text = data.decode("utf-8", "replace")
    literals += len(re.findall(r'"(?:\\.|[^"\\])*"', text))

if bad:
    print("non-ASCII app sources:", ", ".join(bad))
    sys.exit(1)

gui = (root / "app" / "gui_main.cpp").read_text()
required = [
    "Keyboard shortcuts:",
    "Keyboard-only:",
    "Scope: supported Kinesis SmartSet/v-Drive and ZMK Studio devices only",
    "Registered device descriptors:",
    "Post-write verification",
]
missing = [s for s in required if s not in gui]
if missing:
    print("missing required GUI strings:", missing)
    sys.exit(1)

print("localization check OK: English-only source strings, %d string literals in %d app files" %
      (literals, len(app_files)))
