/* SPDX-License-Identifier: MIT */
#ifndef RUBRAGET_WIN_MSI_H
#define RUBRAGET_WIN_MSI_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdbool.h>

/**
 * @brief Invoke system msiexec.exe via CreateProcessW (/i "<path>" [/qb]).
 *
 * When `detach_self_update` is true, launches msiexec independently and returns immediately
 * so the calling process can exit before files are replaced.
 */
bool rg_win_msi_install(
    const char *msi_path_utf8,
    bool basic_ui,
    bool detach_self_update,
    DWORD *out_exit_code);

/** @brief Copy executable to `%TEMP%\rubraget-updater.exe` and spawn `--self-update`. */
bool rg_win_msi_launch_self_update_helper(
    const char *msi_path_utf8,
    bool basic_ui,
    const char *relaunch_exe_utf8);

/** @brief Entry point for `--self-update`: waits for parent PID, runs msiexec, relaunches app. */
int rg_win_msi_run_self_update_helper(
    DWORD parent_pid,
    bool basic_ui,
    const wchar_t *msi_path_w,
    const wchar_t *relaunch_exe_w);

/** @brief Remove `%TEMP%\rubraget-updater.exe` left behind by an earlier self-update. */
void rg_win_msi_cleanup_updater_helper(void);

/**
 * @brief Write and launch a self-deleting .bat script that waits for this process
 * to exit and removes either the MSI product (`/x {ProductCode}`) or explicit portable files.
 */
bool rg_win_msi_launch_self_uninstall_bat(
    const char *product_code_utf8,
    bool basic_ui,
    const char *portable_exe,
    const char *portable_ini,
    const char *portable_queue);

const char *rg_win_msi_status_text(DWORD exit_code);

#endif /* RUBRAGET_WIN_MSI_H */
