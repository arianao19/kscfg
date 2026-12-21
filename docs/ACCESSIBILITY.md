# Accessibility, keyboard-only, localization and HiDPI review

## Keyboard-only operation

- TUI: fully keyboard driven; no mouse required. Arrows/j/k move, Enter opens,
  Esc backs out, Tab/number switches layers, `?` opens help, `q` quits. Write review is
  shown before `y` confirmation and cancellation is available with `n`/Esc.
- CLI: every operation has a non-interactive flag path; `--dry-run`, `--yes`,
  `--read-only`, and diff previews are available without a pointer.
- GUI: Tab/Shift+Tab traverse focusable controls, Enter/Space activate, Esc closes
  modal dialogs. Dialog text uses `fl_message`/`fl_alert`/`fl_choice` so it is reachable
  without a mouse. Focus starts in the Source field; action catalogue can be filtered with
  Ctrl+F, and all destructive flows require an explicit button/choice.

### GUI shortcuts

| Shortcut | Action |
|---|---|
| Ctrl+O | Open source folder |
| Ctrl+R | Scan mounted volumes |
| Ctrl+F | Focus/find key |
| Ctrl+Z / Ctrl+Y | Undo / redo layout draft |
| Ctrl+S | Write review/confirm |
| F5 | Validate |
| F1 | About/help (also lists scope and shortcuts) |
| F2 / F3 | Presets / backups |
| Ctrl+E / Ctrl+I | Export / import snapshot |

Write review shows files, changed line count, line diff, expected backup path, reload
instruction and safe-eject reminder. A modal progress window reports transaction phases and
allows cancelling before the first device write; cancelling reports that no files changed.
After write, a post-write verification view lists read-back-verified files, backup path,
reload instruction, safe-eject reminder, and offers Reload from disk. Error dialogs show
the failed step/detail, backup location hint, and recovery instructions; a write with no
changes explicitly confirms that nothing was written.

## Layout and scaling

- GUI minimum size is 1040x660 (`Fl_Window::size_range`), with all controls visible at the
  design size and no scroll-hidden controls. Linux/BSD/Windows builds use the same layout.
- The macOS bundle sets `NSHighResolutionCapable=true`; FLTK 1.4.5 is used for the host
  arm64 slice (FLTK 1.3.11 static for legacy 10.6/XP slices). Layout metrics are device-scale
  aware through FLTK's native screen scaling; manual checks were done at 1x and Retina 2x on
  the host arm64 GUI, and at 1x in the SnowLeopard/Windows XP VMs.
- Text is clipped/wrapped in dialogs with `FL_ALIGN_WRAP`/`fl_message` wrapping; long paths
  are shown in status/output fields and can be selected/copied.

## Localization string table check

v1 ships English-only user-facing strings in source files; there is no runtime locale or
network string loading. `scripts/check_localization.py` scans `app/` for non-ASCII source
text, counts user-facing string literals, and verifies the About/scope/disclaimer and
shortcut help strings are present in the GUI. CI/verification command:

```sh
python3 scripts/check_localization.py
```

## Verification record

- `python3 scripts/check_localization.py` -> PASS (ASCII-only app sources, string inventory)
- `make check` -> 105 tests / 3022 checks (host arm64)
- TUI model keyboard/screen-size tests remain in `tests/test_tui_model.cpp`
- GUI launched in host arm64 and SnowLeopard 10.6.8 VM smoke flows
