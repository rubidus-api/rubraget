# Download Queue, Security & MSI Installer

RubraGet processes downloads serially through a persistent queue and verifies TLS certificates, redirects, and cryptographic hashes before invoking `msiexec.exe`.

## Persistent Queue & `.part` Resume

Queue entries are serialized atomically to `queue.ini` in your active configuration directory. Any item left in `RUNNING` state from an unexpected shutdown is safely restored as `FAILED` on next launch so nothing runs unrequested.

Active transfers write to `<target>.part` and persist HTTP `ETag`, `Last-Modified`, and `Content-Length` metadata:

- Only **strong** `ETag` validators or verified `Last-Modified` timestamps trigger `If-Range` + `Range: bytes=<offset>-` resume requests.
- `206 Partial Content` responses verify `Content-Range` boundaries before appending.
- `200 OK` responses restart cleanly from byte 0.
- `416 Range Not Satisfiable` responses inspect local size vs server `Content-Range` `/*total` and restart cleanly when mismatched.
- Transient failures use bounded retry backoff (`2s`, `5s`, `10s`).
- Completion atomically renames `.part` to the final filename with `MoveFileExW`.

## HTTPS, Downgrade Protection & Checksums

- **TLS Verification**: HTTPS requests use `proven_c_lib` (`proven_http_client` + `proven_tls_http_wrap`) backed by Windows `crypt32` system root CA certificates.
- **No Silent Downgrade**: Redirects or explicit URLs moving from `https://` to `http://` never happen silently; RubraGet prompts for explicit user confirmation per item.
- **Credential Hygiene**: Userinfo in URLs (`user:pass@host`) is masked in UI logs/errors and stripped from exported preset/settings INI files.
- **Multi-Format Checksum Verification**: Supports plain hex digests, prefixed digests (`sha256:...`), GNU `SHA256SUMS` files, and GitHub Releases asset `digest` metadata using streaming `MD5`, `SHA1`, `SHA256`, or `SHA512` verification before promoting `.part` files.

## Running `msiexec.exe` Safely

RubraGet resolves the Windows system folder explicitly via `GetSystemDirectoryW` and launches `msiexec.exe` directly via `CreateProcessW` (never `cmd.exe` or PowerShell):

- **Default Command**: `msiexec.exe /i "<downloaded_msi_path>" /qb` (displays Windows Installer basic progress and UAC prompt when elevation is required; never passes `/qn` silently by default).
- **Optional Full UI**: Clear **Basic MSI UI (`/qb`)** in Settings to run `/i "<path>"` with interactive installer dialogs.
- **Opt-In Auto-Install**: Disabled by default (`0`). When enabled globally or per preset, auto-install runs only after a verified download when the preset state is `Not installed` or `Update needed` — `Up to date` and `Local newer` packages are skipped.
- **Manual Install**: Clicking **Install** on any downloaded `.msi` opens an explicit confirmation prompt before invoking `msiexec.exe`.
- **Self-Update Helper**: When updating `RubraGet` itself, RubraGet copies its executable to `%TEMP%\rubraget-updater.exe`, launches `--self-update`, and exits cleanly. The helper waits for the parent PID to exit, runs `msiexec.exe /i "<path>" /qb` synchronously with zero file-lock conflicts, relaunches the updated `rubraget.exe`, and removes the temporary helper on next launch.
- **Self-Uninstall (`Settings -> Uninstall RubraGet...`)**: Validates the installed `ProductCode` GUID (or explicit portable `rubraget.exe`, `rubraget.ini`, and `queue.ini` paths without shell metacharacters), writes a self-deleting `.bat` script in `%TEMP%` with working directory set to `%TEMP%`, waits for PID exit, runs `%SystemRoot%\System32\msiexec.exe /x {ProductCode}` or deletes those explicit files, and deletes itself (`del /f /q "%~f0"`).
