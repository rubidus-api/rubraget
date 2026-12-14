# Vendored slit_gui_lib

A copied snapshot of `slit_gui_lib` (MIT License). Do not edit files here. If a defect is found or a feature is missing, report it upstream and resync from a released tag.

- Snapshot: release tag `v0.0.7` (commit `c4fae64`), taken `2026-12-14`, MIT License.
- Files taken: `src/slit_gui.h`, `src/core/` (including `win_core.{c,h}`), `LICENSE`.
- Scope: Minimal Win32 GDI UI library used for the 3-tab `SLIT_GUI_PANEL` (`Queue & URL`, `Presets`, `Settings`).
- Windows compile/link requirements: `-Ivendor/slit/src` and `-lgdi32 -luser32 -ladvapi32`.
