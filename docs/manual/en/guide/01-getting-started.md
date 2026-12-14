# Getting Started

RubraGet is a native Windows x64 manager written in ISO C23 (`proven_c_lib`, `slit_gui_lib`, and Win32/WinAPI) for discovering, resuming, verifying, and installing `.msi` packages published on GitHub Releases.

## Installation Modes

Choose either deployment style from the [GitHub Releases](https://github.com/rubidus-api/rubraget/releases/latest) page:

- **Windows Installer (`rubraget-<version>.msi`)**: Installs `rubraget.exe`, documentation, and Start Menu shortcut under `Program Files\RubraGet`, and registers the package under Windows Installer (`UpgradeCode` `{8A4F2C1E-6B9D-4E3A-9C7B-2F5E1D8A4C60}`).
- **Standalone / Portable Executable (`rubraget-<version>-win-x64.exe`)**: Single static executable with no external DLL dependencies beyond standard Windows system DLLs.

## Configuration and Storage Layout

RubraGet automatically detects whether to use installed per-user directories or portable side-by-side storage:

| Mode | Trigger | Settings & Queue Files | Default Download Folder |
|---|---|---|---|
| Installed (default) | No `rubraget.ini` beside executable | `%LOCALAPPDATA%\RubraGet\rubraget.ini` and `queue.ini` | `%USERPROFILE%\Downloads\RubraGet` |
| Portable | Empty or populated `rubraget.ini` exists beside executable | `rubraget.ini` and `queue.ini` beside executable | Configured path or sibling directory |

To force portable mode from the standalone binary, create an empty `rubraget.ini` file next to `rubraget-<version>-win-x64.exe` before launching it.

## Interface Overview

The main window provides three tabs built on `slit_gui_lib`:

1. **Queue & URL**: Paste any direct `.msi`/archive URL, GitHub `owner/repo`, or URL template with `{placeholder}` tokens. Dynamic input boxes appear for template parameters, alongside **Download**, **Save as Preset**, per-item **Auto-install MSI** override, queue row selection/deletion, and **Open Downloads**.
2. **Presets**: Lists the 6 built-in Rubra series presets plus user-added repositories. Shows local installed version vs latest remote release state, **Check All**, **Update Selected**, per-preset **Check / Download / Install**, and **Add Repo / Preset**.
3. **Settings**: Configure the download directory, global **Auto-install downloaded MSI**, installer UI level (`/i "<path>" /qb` basic progress UI vs `/i "<path>"`), INI/TOML **Export / Import** via file or clipboard, and **Maintenance -> Uninstall RubraGet...** (self-deleting uninstall helper for either MSI or portable mode).

![RubraGet Queue & URL tab resolving a release URL template and listing a verified MSI download](../../../../screenshots/queue-tab.png)

![RubraGet Settings tab displaying portable storage and INI/TOML import/export controls](../../../../screenshots/settings-tab.png)
