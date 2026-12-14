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

const char *rg_win_msi_status_text(DWORD exit_code);

#endif /* RUBRAGET_WIN_MSI_H */
