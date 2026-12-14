# Changelog

All notable changes to this project will be documented in this file.

This project follows Keep a Changelog.

## [0.1.0] - 2026-12-14

### Added

- Portable ISO C23 core (`src/core/`) using `proven_c_lib` for natural version comparison and MSI 4-part `.0` normalization (`rg_version`), URL placeholder templating (`rg_template`), GitHub JSON/HTML release pattern matching (`rg_index_match`), HTTP origin/credential safety (`rg_http_util`), streaming `MD5`/`SHA1`/`SHA256`/`SHA512` and `SHA256SUMS` verification (`rg_checksum`), `.part` `Range`/`If-Range` resume state machine (`rg_resume`), 6 built-in Rubra presets with GitHub repo expansion (`rg_preset`), INI/TOML settings import/export (`rg_settings`), persistent serial queue (`rg_queue`), and verified HTTPS transfer client (`rg_net`).
- Native Windows x64 frontend (`src/win/`) using `slit_gui_lib` + Win32/WinAPI: 3-tab interface (`Queue & URL`, `Presets`, `Settings`), installed package detection via `msi.dll` (`UpgradeCode`/`MsiOpenDatabaseW`), Uninstall registry scan, and `version.dll` (`win_installed`), background download/check worker (`win_worker`), safe `CreateProcessW` `msiexec.exe` launcher with detached self-update (`win_msi`), portable/installed path routing (`win_paths`), and embedded application icon/version resources (`rubraget.rc`, `rubraget.ico`).
- Build, packaging, and documentation pipeline: single-file `nob.c` driver, `resources/distribution/rubraget.toml` and `scripts/dist.sh` producing `.msi` (via `rubrapack`) + standalone `-win-x64.exe` + `SHA256SUMS`, bilingual EN/KO user and developer manuals (`docs/manual/`), and GitHub Pages + PDF outputs.

### Verified

- Linux ASan + UBSan + leak-checked unit and loopback `proven_http_server` tests (`./nob test`).
- MinGW-w64 Windows x64 cross-build (`./nob build -target windows`) and `rubrapack lint` (0 errors, 0 warnings).
- Native Windows 10/11 VM GUI, live `crypt32` TLS, and `msiexec.exe` execution remain pending runtime verification.
