English · [한국어](README.ko.md) · [Project Page](https://rubidus-api.github.io/rubraget/) · [Releases](https://github.com/rubidus-api/rubraget/releases/latest) · [Manual](https://rubidus-api.github.io/rubraget/en/manual/index.html)

# <img src="docs/assets/icon.svg" alt="" width="32" height="32" align="absmiddle"> RubraGet

Native Windows x64 GitHub release downloader and MSI installer manager built in ISO C23 using `proven_c_lib`, `slit_gui_lib`, and Win32/WinAPI.

![RubraGet Presets tab checking GitHub releases and local versions on Windows 11](screenshots/presets-tab.png)

RubraGet is the Windows counterpart of [ReteGet](https://github.com/rubidus-api/reteget_apk): it tracks pre-registered GitHub repositories (the 6 built-in Rubra series packages plus user-defined repos or URL templates), checks GitHub Releases against locally installed Windows versions, safely downloads and verifies `.msi` packages over HTTPS with `.part` resume, and launches `msiexec.exe` either on confirmation or opt-in auto-install.

![RubraGet Queue & URL tab showing template resolution and completed MSI download](screenshots/queue-tab.png)

## Highlights

- **Version-Aware Update Guidance**: Inspects Windows Installer `UpgradeCode` (`msi.dll`), `Uninstall` registry keys, and executable `VERSIONINFO` (`version.dll`), compares installed vs remote latest versions (handling `v`-prefixes and 4-part MSI `.0` segments), and classifies packages as `Not installed`, `Update needed`, `Up to date`, or `Local newer`.
- **Pre-Registered Rubra Presets & Templates**: Built-in presets for `RubraGet`, `RubraView`, `RubraKey`, `RubraBox`, `RubraSpice`, and `RubraPack`, plus `owner/repo` expansion, positional/named `{token}` URL templates, `*` wildcard matching, and natural version sorting.
- **Resumable Verified HTTPS & Checksums**: Uses `proven_c_lib` TLS + Windows `crypt32` system CA roots, explicit confirmation before any `https://` -> `http://` downgrade, strong ETag / `Last-Modified` `If-Range` `.part` resume with bounded backoff (`2s`, `5s`, `10s`), credential masking/stripping, and streaming `MD5`/`SHA1`/`SHA256`/`SHA512` or `SHA256SUMS`/GitHub `digest` verification.
- **Controlled `msiexec.exe` Execution & Clean Self-Ops**: Resolves `%SystemRoot%\System32\msiexec.exe` directly via `CreateProcessW` (`/i "<path>" /qb` basic UI default, optional full UI, opt-in auto-install skipping up-to-date/local-newer items), uses a temporary `--self-update` helper so self-upgrades avoid file-lock conflicts and relaunch cleanly, and provides `Settings -> Uninstall RubraGet...` using a hardened self-deleting `.bat` launcher for either MSI `/x` removal or portable cleanup.
- **Portable or Installed Mode**: Stores `rubraget.ini` and `queue.ini` in `%LOCALAPPDATA%\RubraGet\` by default, or switches to portable side-by-side storage automatically when `rubraget.ini` exists beside `rubraget.exe`.

## Download & Install

Latest Windows x64 packages and manuals are published on [GitHub Releases](https://github.com/rubidus-api/rubraget/releases/latest):

- `rubraget-<version>.msi` — Windows x64 installer (`Program Files\RubraGet`, Start Menu shortcut, upgradeable via `UpgradeCode`).
- `rubraget-<version>-win-x64.exe` — Standalone static executable (create an empty `rubraget.ini` beside it for portable mode).
- `rubraget-manual-<version>-en.pdf` / `rubraget-manual-<version>-ko.pdf` — Typeset offline manuals.

## Build & Verification

```sh
cc nob.c -o nob
./nob test                   # Run core + loopback HTTP tests under Linux ASan + UBSan
./nob build -target windows  # Cross-compile build/windows/rubraget.exe
sh scripts/dist.sh           # Stage dist/ .exe, build & lint .msi, and generate SHA256SUMS
```

All C translation units build under `-std=c23 -Wall -Wextra -Werror`.

## Status

- **Verified (`v0.1.2`)**:
  - Linux ASan + UBSan + leak-checked unit and loopback `proven_http_server` suite (`./nob test`, `T001`–`T011`).
  - MinGW-w64 Windows x64 cross-build (`./nob build -target windows`) and `rubrapack lint` (0 errors, 0 warnings).
  - Native Windows 11 VM verification: `rubraget-tests.exe`, `0.1.1 -> 0.1.2` `/qb` MSI major upgrade, live `--self-update` helper upgrade + automatic relaunch, `.bat` self-uninstall in both MSI and portable modes, live `crypt32` TLS GitHub Releases query & `.msi` download with SHA-256 verification and `queue.ini` persistence, and `UpgradeCode`/Uninstall registry version comparison.
- **Pending Future Verification**: Enterprise HTTP proxy / WPAD support.

## Documentation

- [Project Homepage & Web Manual](https://rubidus-api.github.io/rubraget/)
- [English Manual](docs/manual/en/README.md) · [한국어 매뉴얼](docs/manual/ko/README.md) · [Manual Index](docs/manual/README.md)
- [Changelog](CHANGELOG.md) · [Third-Party Notices](THIRD_PARTY_NOTICES.md) · [MIT License](LICENSE)
