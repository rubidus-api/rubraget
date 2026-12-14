# Changelog

All notable changes to this project will be documented in this file.

This project follows Keep a Changelog.

## [0.1.2] - 2026-12-14

### Added

- Race-free `--self-update` helper (`rg_win_msi_launch_self_update_helper`, `rg_win_msi_run_self_update_helper`): copies the running binary to `%TEMP%\rubraget-updater.exe`, waits for parent PID exit, runs `msiexec.exe /i "<path>" /qb`, relaunches RubraGet cleanly, and cleans up the temporary helper on next start.
- Safe `.bat` self-uninstall (`Settings -> Maintenance -> Uninstall RubraGet...`, `src/core/rg_self_ops.{h,c}`): validates ProductCode GUID and rooted paths without `cmd.exe` metacharacters, switches working directory to `%TEMP%` so install folders are unlocked cleanly, waits for PID exit, invokes `%SystemRoot%\System32\msiexec.exe /x {ProductCode}` (or deletes explicit portable `rubraget.exe`, `rubraget.ini`, `queue.ini` files), and deletes itself (`del /f /q "%~f0"`).

### Verified

- Core tests (`T001`–`T011`) on Linux ASan+UBSan (`./nob test`) and Windows 11 (`rubraget-tests.exe`).
- Windows 11 VM end-to-end upgrade & self-ops: `0.1.1 -> 0.1.2` `/qb` MSI major upgrade, `0.1.2 -> 0.1.99` live `--self-update` helper upgrade + relaunch, and `.bat` self-uninstall for both MSI and portable modes.

## [0.1.1] - 2026-12-14

### Fixed

- Null-safe `rg_u8_cstr()` wrapper across `src/win/` (`win_ui`, `win_worker`) so empty `proven_u8str_t` fields (such as an empty optional Checksum) pass `""` instead of `NULL` (`"(null)"` in `snprintf`).
- Strip optional UTF-8 BOM (`0xEF 0xBB 0xBF`) in `rg_settings_parse()` so Windows editors and PowerShell BOM-encoded `.ini` files parse cleanly.
- Widened the main window and `slit_gui_lib` layout (`880x540` DIP, explicit edit box widths) so every Presets row fits cleanly on a single line without wrapping.
- Auto-create temporary `build/` directory in `tests/test_p2.c` and isolate `proven_http_server` onto `proven_heap_allocator()` so `rubraget-tests.exe` passes reliably from any directory on Windows.

### Documentation & Verification

- Added real Windows 11 screenshots (`screenshots/{presets-tab,queue-tab,settings-tab}.png`) to `README.md`, `README.ko.md`, bilingual manuals, and GitHub Pages.
- Verified natively on Windows 11 x64: `rubraget-tests.exe` (3 consecutive runs PASS), `msiexec` install & uninstall (`RubraGet.msi`), live GitHub Releases `crypt32` TLS check & 6.96 MB `.msi` download with SHA-256 verification and `queue.ini` persistence, and `UpgradeCode`/Uninstall registry version detection (`0.1.0` / `1.0.3` Up to date).

## [0.1.0] - 2026-12-14

### Added

- Portable ISO C23 core (`src/core/`) using `proven_c_lib` for natural version comparison and MSI 4-part `.0` normalization (`rg_version`), URL placeholder templating (`rg_template`), GitHub JSON/HTML release pattern matching (`rg_index_match`), HTTP origin/credential safety (`rg_http_util`), streaming `MD5`/`SHA1`/`SHA256`/`SHA512` and `SHA256SUMS` verification (`rg_checksum`), `.part` `Range`/`If-Range` resume state machine (`rg_resume`), 6 built-in Rubra presets with GitHub repo expansion (`rg_preset`), INI/TOML settings import/export (`rg_settings`), persistent serial queue (`rg_queue`), and verified HTTPS transfer client (`rg_net`).
- Native Windows x64 frontend (`src/win/`) using `slit_gui_lib` + Win32/WinAPI: 3-tab interface (`Queue & URL`, `Presets`, `Settings`), installed package detection via `msi.dll` (`UpgradeCode`/`MsiOpenDatabaseW`), Uninstall registry scan, and `version.dll` (`win_installed`), background download/check worker (`win_worker`), safe `CreateProcessW` `msiexec.exe` launcher with detached self-update (`win_msi`), portable/installed path routing (`win_paths`), and embedded application icon/version resources (`rubraget.rc`, `rubraget.ico`).
- Build, packaging, and documentation pipeline: single-file `nob.c` driver, `resources/distribution/rubraget.toml` and `scripts/dist.sh` producing `.msi` (via `rubrapack`) + standalone `-win-x64.exe` + `SHA256SUMS`, bilingual EN/KO user and developer manuals (`docs/manual/`), and GitHub Pages + PDF outputs.

### Verified

- Linux ASan + UBSan + leak-checked unit and loopback `proven_http_server` tests (`./nob test`).
- MinGW-w64 Windows x64 cross-build (`./nob build -target windows`) and `rubrapack lint` (0 errors, 0 warnings).
- Native Windows 10/11 VM GUI, live `crypt32` TLS, and `msiexec.exe` execution remain pending runtime verification.
