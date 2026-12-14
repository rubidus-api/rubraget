# Templates, Presets & Version Comparison

RubraGet pairs flexible URL templates and wildcard pattern matching with local Windows installation detection so you only download and install when an update is needed.

## Built-in Rubra Presets

On startup, RubraGet populates 6 default presets targeting the `rubidus-api` ecosystem while preserving any user-added presets and history across upgrades:

| Preset | Default Release Pattern | MSI Match Rule |
|---|---|---|
| `RubraGet` | `rubidus-api/rubraget` | `rubraget-*{1}*.msi` (UpgradeCode `{8A4F2C1E-6B9D-4E3A-9C7B-2F5E1D8A4C60}`) |
| `RubraView` | `rubidus-api/rubraview` | `rubraview-*{1}*.msi` (UpgradeCode `{C3CBE9C7-8E3F-4E2D-9E98-A28BD69E5714}`) |
| `RubraKey` | `rubidus-api/rubrakey` | `rubrakey-*{1}*.msi` |
| `RubraBox` | `rubidus-api/rubrabox` | `rubrabox-*{1}*.msi` |
| `RubraSpice` | `rubidus-api/rubraspice` | `rubraspice-*{1}*.msi` |
| `RubraPack` | `rubidus-api/rubrapack` | `rubrapack-*{1}*.msi` |

Each built-in preset queries `https://api.github.com/repos/rubidus-api/<repo>/releases?per_page=20` by default to discover available release assets.

![RubraGet Presets tab on Windows 11 displaying local installed versions and remote GitHub releases](../../../../screenshots/presets-tab.png)

## GitHub Repo Expansion & Templates

Entering a repository shorthand such as `owner/repo` or `https://github.com/owner/repo` and clicking **Expand Repo** automatically fills:

- **URL Pattern**: `https://github.com/<owner>/<repo>/releases/download/v{1}/<repo>-*{1}*.msi`
- **Index URL**: `https://api.github.com/repos/<owner>/<repo>/releases?per_page=20`

URL templates support up to 16 named or positional `{token}` placeholders (such as `{1}`, `{version}`, `{arch}`) plus `*` wildcard filename matching in `rg_index_match`. When multiple candidate assets or versions match an index page or GitHub JSON payload, RubraGet compares candidates with Windows-style natural comparison (`rg_natural_compare`) and selects the highest version.

## Local Version Detection & Update States

Before prompting or starting an `.msi` installation, RubraGet queries local installation sources in priority order:

1. **Windows Installer (`msi.dll`)**: Enumerates products matching `UpgradeCode` (`MsiEnumRelatedProductsW` + `MsiGetProductInfoW`) and falls back to reading `.msi` `Property` tables (`MsiOpenDatabaseW`) when inspecting a downloaded package.
2. **Uninstall Registry**: Scans `HKLM` (64-bit and `WOW6432Node`) and `HKCU` `Uninstall` keys for matching `DisplayName` / `DisplayVersion`.
3. **Executable File Version (`version.dll`)**: Reads `VS_FIXEDFILEINFO` / `StringFileInfo` via `GetFileVersionInfoW` when an `exe_path` is configured.

Using `rg_version_compare` (which strips leading `v`/`V` and normalizes 3-part vs 4-part MSI trailing `.0` segments so `0.1.0` matches `0.1.0.0`), every preset is classified into one of five states:

| State | Meaning | Action |
|---|---|---|
| `Update needed` | Latest remote version > installed version | Highlights item for download / upgrade |
| `Not installed` | Remote package exists; no local install found | Ready to download and install |
| `Up to date` | Installed version equals latest remote version | Auto-install skipped |
| `Local newer` | Installed version > latest remote version | Auto-install skipped |
| `Unknown` | Remote or local version not yet queried | Check preset or inspect details |
