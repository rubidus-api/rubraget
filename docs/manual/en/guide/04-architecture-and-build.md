# Architecture & Build Guide

RubraGet separates portable ISO C23 core logic from Windows-specific UI, registry/MSI inspection, and process orchestration.

## Repository Layout

| Directory / File | Role |
|---|---|
| `src/core/` | Portable ISO C23 modules (`rg_version`, `rg_template`, `rg_index_match`, `rg_http_util`, `rg_checksum`, `rg_resume`, `rg_preset`, `rg_settings`, `rg_queue`, `rg_net`) with zero `<windows.h>` dependencies |
| `src/win/` | Win32 + `slit_gui_lib` frontend (`win_main`, `win_ui`, `win_worker`, `win_paths`, `win_installed`, `win_msi`, `rubraget.rc`, `rubraget.ico`) |
| `tests/` | Linux ASan + UBSan + `proven_alloc_check_wrap` suites (`test_core.c`, `test_p1.c`, `test_p2.c` loopback HTTP server tests) |
| `vendor/proven/` | Vendored `proven_c_lib` (`v0.136.0`) |
| `vendor/slit/` | Vendored `slit_gui_lib` (`v0.0.7`) |
| `resources/distribution/` | `rubrapack` `.toml` installer manifest (`rubraget.toml`) |
| `scripts/dist.sh` | Stages `dist/rubraget-<ver>-win-x64.exe`, builds + lints `dist/rubraget-<ver>.msi`, copies PDF manuals, writes `SHA256SUMS` |
| `nob.c` | Single-file C23 build and test driver |

## Building & Testing

Prerequisites on Linux: a C23 host compiler (`cc`), `x86_64-w64-mingw32-gcc` + `x86_64-w64-mingw32-windres` for Windows x64 cross-compilation, and `rubrapack` + `typst` when packaging `.msi` and documentation PDFs.

```sh
cc nob.c -o nob
./nob test                   # Build and run core + loopback HTTP tests under ASan/UBSan
./nob build -target windows  # Cross-compile build/windows/rubraget.exe
sh scripts/dist.sh           # Build dist/rubraget-<ver>.msi, -win-x64.exe, and SHA256SUMS
```

All C translation units compile under `-std=c23 -Wall -Wextra -Werror`.

## Verification Scope

- **Verified (`v0.1.1`)**:
  - Linux ASan + UBSan + leak detection across all portable `src/core/` unit tests and loopback `proven_http_server` integration tests (`./nob test`).
  - MinGW-w64 Windows x64 cross-compilation (`./nob build -target windows`) and `.msi` static validation (`rubrapack lint`, 0 errors / 0 warnings).
  - Native Windows 11 VM execution: `rubraget-tests.exe` (3 consecutive clean runs), silent `msiexec.exe` install and uninstall (`rubraget.msi`), live GitHub Releases `crypt32` TLS query & `.msi` download with SHA-256 verification and `queue.ini` persistence, and `UpgradeCode`/Uninstall registry version comparison (`RubraGet` / `RubraKey`).
- **Future test coverage**: Interactive `/qb` / self-update upgrade path from an older installed RubraGet package and enterprise HTTP proxy / WPAD environments.
