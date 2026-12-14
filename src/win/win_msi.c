/* SPDX-License-Identifier: MIT */
#include "win_msi.h"
#include "win_paths.h"

#include "rg_self_ops.h"
#include "proven/heap.h"

#include <stdio.h>
#include <string.h>

static bool rg_escape_win_arg(const wchar_t *src, wchar_t *out, int cap) {
    int pos = 0;
    if (pos + 2 >= cap) return false;
    out[pos++] = L'"';
    for (int i = 0; src[i] != L'\0'; i++) {
        if (src[i] == L'"') {
            if (pos + 2 >= cap) return false;
            out[pos++] = L'\\';
            out[pos++] = L'"';
        } else {
            if (pos + 2 >= cap) return false;
            out[pos++] = src[i];
        }
    }
    if (pos + 2 >= cap) return false;
    out[pos++] = L'"';
    out[pos] = L'\0';
    return true;
}

static bool rg_spawn_detached(
    const wchar_t *app_path,
    wchar_t *cmdline,
    const wchar_t *work_dir,
    DWORD base_flags) {
    STARTUPINFOW si = { .cb = sizeof(si) };
    PROCESS_INFORMATION pi = { 0 };
    if (!CreateProcessW(app_path, cmdline, nullptr, nullptr, FALSE,
                        base_flags | CREATE_BREAKAWAY_FROM_JOB,
                        nullptr, work_dir, &si, &pi)) {
        if (!CreateProcessW(app_path, cmdline, nullptr, nullptr, FALSE,
                            base_flags, nullptr, work_dir, &si, &pi)) {
            return false;
        }
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

static bool rg_build_temp_file_w(const wchar_t *name, wchar_t *out, int cap) {
    wchar_t wtemp[RG_WIN_PATH_CAP] = { 0 };
    DWORD tn = GetTempPathW(RG_WIN_PATH_CAP, wtemp);
    if (tn == 0 || tn >= RG_WIN_PATH_CAP - 64) return false;
    int n = _snwprintf(out, (size_t)cap, L"%ls%ls", wtemp, name);
    return n > 0 && n < cap;
}

bool rg_win_msi_install(
    const char *msi_path_utf8,
    bool basic_ui,
    bool detach_self_update,
    DWORD *out_exit_code) {
    if (out_exit_code) *out_exit_code = 1;
    if (!msi_path_utf8 || msi_path_utf8[0] == '\0') return false;

    wchar_t sysdir[RG_WIN_PATH_CAP] = { 0 };
    UINT sn = GetSystemDirectoryW(sysdir, RG_WIN_PATH_CAP);
    if (sn == 0 || sn >= RG_WIN_PATH_CAP - 16) return false;

    wchar_t msiexec[RG_WIN_PATH_CAP] = { 0 };
    _snwprintf(msiexec, RG_WIN_PATH_CAP, L"%ls\\msiexec.exe", sysdir);

    wchar_t wpath[RG_WIN_PATH_CAP] = { 0 };
    if (!rg_win_utf8_to_wide(msi_path_utf8, wpath, RG_WIN_PATH_CAP)) return false;

    wchar_t quoted_path[RG_WIN_PATH_CAP + 32] = { 0 };
    if (!rg_escape_win_arg(wpath, quoted_path, RG_WIN_PATH_CAP + 32)) return false;

    wchar_t cmdline[RG_WIN_PATH_CAP + 96] = { 0 };
    _snwprintf(cmdline, RG_WIN_PATH_CAP + 96, L"\"%ls\" /i %ls%ls",
               msiexec, quoted_path, basic_ui ? L" /qb" : L"");

    if (detach_self_update) {
        if (!rg_spawn_detached(msiexec, cmdline, sysdir, 0)) return false;
        if (out_exit_code) *out_exit_code = 0;
        return true;
    }

    STARTUPINFOW si = { .cb = sizeof(si) };
    PROCESS_INFORMATION pi = { 0 };
    if (!CreateProcessW(msiexec, cmdline, nullptr, nullptr, FALSE,
                        0, nullptr, sysdir, &si, &pi)) {
        return false;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    (void)GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (out_exit_code) *out_exit_code = code;
    return true;
}

bool rg_win_msi_launch_self_update_helper(
    const char *msi_path_utf8,
    bool basic_ui,
    const char *relaunch_exe_utf8) {
    if (!msi_path_utf8 || msi_path_utf8[0] == '\0') return false;

    wchar_t cur_exe[RG_WIN_PATH_CAP] = { 0 };
    DWORD cn = GetModuleFileNameW(nullptr, cur_exe, RG_WIN_PATH_CAP);
    if (cn == 0 || cn >= RG_WIN_PATH_CAP) return false;

    wchar_t helper_w[RG_WIN_PATH_CAP] = { 0 };
    if (!rg_build_temp_file_w(L"rubraget-updater.exe", helper_w, RG_WIN_PATH_CAP)) return false;
    if (!CopyFileW(cur_exe, helper_w, FALSE)) return false;

    wchar_t msi_w[RG_WIN_PATH_CAP] = { 0 };
    if (!rg_win_utf8_to_wide(msi_path_utf8, msi_w, RG_WIN_PATH_CAP)) return false;
    wchar_t q_msi[RG_WIN_PATH_CAP + 32] = { 0 };
    if (!rg_escape_win_arg(msi_w, q_msi, RG_WIN_PATH_CAP + 32)) return false;

    wchar_t q_relaunch[RG_WIN_PATH_CAP + 32] = { 0 };
    if (relaunch_exe_utf8 && relaunch_exe_utf8[0] != '\0') {
        wchar_t rel_w[RG_WIN_PATH_CAP] = { 0 };
        if (rg_win_utf8_to_wide(relaunch_exe_utf8, rel_w, RG_WIN_PATH_CAP)) {
            (void)rg_escape_win_arg(rel_w, q_relaunch, RG_WIN_PATH_CAP + 32);
        }
    }

    wchar_t cmdline[RG_WIN_PATH_CAP * 3 + 96] = { 0 };
    if (q_relaunch[0] != L'\0') {
        _snwprintf(cmdline, RG_WIN_PATH_CAP * 3 + 96,
                   L"\"%ls\" --self-update %lu %d %ls %ls",
                   helper_w, (unsigned long)GetCurrentProcessId(),
                   basic_ui ? 1 : 0, q_msi, q_relaunch);
    } else {
        _snwprintf(cmdline, RG_WIN_PATH_CAP * 3 + 96,
                   L"\"%ls\" --self-update %lu %d %ls",
                   helper_w, (unsigned long)GetCurrentProcessId(),
                   basic_ui ? 1 : 0, q_msi);
    }

    wchar_t wtemp[RG_WIN_PATH_CAP] = { 0 };
    DWORD tn = GetTempPathW(RG_WIN_PATH_CAP, wtemp);
    return rg_spawn_detached(helper_w, cmdline, (tn > 0 && tn < RG_WIN_PATH_CAP) ? wtemp : nullptr, 0);
}

int rg_win_msi_run_self_update_helper(
    DWORD parent_pid,
    bool basic_ui,
    const wchar_t *msi_path_w,
    const wchar_t *relaunch_exe_w) {
    if (!msi_path_w || msi_path_w[0] == L'\0') return 1;

    if (parent_pid > 0) {
        HANDLE hp = OpenProcess(SYNCHRONIZE, FALSE, parent_pid);
        if (hp != nullptr) {
            (void)WaitForSingleObject(hp, 30000);
            CloseHandle(hp);
        }
        Sleep(250);
    }

    char msi_u8[RG_WIN_PATH_CAP] = { 0 };
    if (!rg_win_wide_to_utf8(msi_path_w, msi_u8, RG_WIN_PATH_CAP)) return 1;

    DWORD exit_code = 1;
    bool ok = rg_win_msi_install(msi_u8, basic_ui, false, &exit_code);
    if (ok && (exit_code == 0 || exit_code == 3010) &&
        relaunch_exe_w && relaunch_exe_w[0] != L'\0' &&
        GetFileAttributesW(relaunch_exe_w) != INVALID_FILE_ATTRIBUTES) {
        wchar_t cmdline[RG_WIN_PATH_CAP + 32] = { 0 };
        if (rg_escape_win_arg(relaunch_exe_w, cmdline, RG_WIN_PATH_CAP + 32)) {
            wchar_t wtemp[RG_WIN_PATH_CAP] = { 0 };
            DWORD tn = GetTempPathW(RG_WIN_PATH_CAP, wtemp);
            (void)rg_spawn_detached(relaunch_exe_w, cmdline,
                                    (tn > 0 && tn < RG_WIN_PATH_CAP) ? wtemp : nullptr, 0);
        }
    }
    return ok ? (int)exit_code : 1;
}

void rg_win_msi_cleanup_updater_helper(void) {
    wchar_t cur_exe[RG_WIN_PATH_CAP] = { 0 };
    wchar_t helper_w[RG_WIN_PATH_CAP] = { 0 };
    if (GetModuleFileNameW(nullptr, cur_exe, RG_WIN_PATH_CAP) == 0) return;
    if (!rg_build_temp_file_w(L"rubraget-updater.exe", helper_w, RG_WIN_PATH_CAP)) return;
    if (_wcsicmp(cur_exe, helper_w) != 0) {
        (void)DeleteFileW(helper_w);
    }
}

bool rg_win_msi_launch_self_uninstall_bat(
    const char *product_code_utf8,
    bool basic_ui,
    const char *portable_exe,
    const char *portable_ini,
    const char *portable_queue) {
    DWORD pid = GetCurrentProcessId();
    proven_allocator_t alloc = proven_heap_allocator();
    proven_u8str_t bat = { 0 };
    proven_err_t err = PROVEN_ERR_INVALID_ARG;

    if (product_code_utf8 && product_code_utf8[0] != '\0') {
        err = rg_format_msi_uninstall_bat(
            (proven_u32)pid, proven_u8str_view_from_cstr(product_code_utf8),
            basic_ui, alloc, &bat);
    } else {
        err = rg_format_portable_uninstall_bat(
            (proven_u32)pid,
            proven_u8str_view_from_cstr(portable_exe ? portable_exe : ""),
            proven_u8str_view_from_cstr(portable_ini ? portable_ini : ""),
            proven_u8str_view_from_cstr(portable_queue ? portable_queue : ""),
            alloc, &bat);
    }
    if (err != PROVEN_OK) return false;

    wchar_t bat_name[96] = { 0 };
    _snwprintf(bat_name, 96, L"rubraget-uninstall-%lu.bat", (unsigned long)pid);
    wchar_t bat_w[RG_WIN_PATH_CAP] = { 0 };
    char bat_u8[RG_WIN_PATH_CAP] = { 0 };
    if (!rg_build_temp_file_w(bat_name, bat_w, RG_WIN_PATH_CAP) ||
        !rg_win_wide_to_utf8(bat_w, bat_u8, RG_WIN_PATH_CAP)) {
        proven_u8str_destroy(alloc, &bat);
        return false;
    }

    bool wrote = rg_win_write_file_atomic(bat_u8, proven_u8str_as_view(&bat));
    proven_u8str_destroy(alloc, &bat);
    if (!wrote) return false;

    wchar_t sysdir[RG_WIN_PATH_CAP] = { 0 };
    UINT sn = GetSystemDirectoryW(sysdir, RG_WIN_PATH_CAP);
    if (sn == 0 || sn >= RG_WIN_PATH_CAP - 16) {
        (void)DeleteFileW(bat_w);
        return false;
    }
    wchar_t cmd_exe[RG_WIN_PATH_CAP] = { 0 };
    _snwprintf(cmd_exe, RG_WIN_PATH_CAP, L"%ls\\cmd.exe", sysdir);

    wchar_t q_bat[RG_WIN_PATH_CAP + 32] = { 0 };
    if (!rg_escape_win_arg(bat_w, q_bat, RG_WIN_PATH_CAP + 32)) {
        (void)DeleteFileW(bat_w);
        return false;
    }
    wchar_t cmdline[RG_WIN_PATH_CAP + 96] = { 0 };
    _snwprintf(cmdline, RG_WIN_PATH_CAP + 96, L"\"%ls\" /d /c %ls", cmd_exe, q_bat);

    wchar_t wtemp[RG_WIN_PATH_CAP] = { 0 };
    DWORD tn = GetTempPathW(RG_WIN_PATH_CAP, wtemp);
    if (!rg_spawn_detached(cmd_exe, cmdline,
                           (tn > 0 && tn < RG_WIN_PATH_CAP) ? wtemp : sysdir, CREATE_NO_WINDOW)) {
        (void)DeleteFileW(bat_w);
        return false;
    }
    return true;
}

const char *rg_win_msi_status_text(DWORD exit_code) {
    switch (exit_code) {
    case 0: return "Installed successfully";
    case 3010: return "Installed (reboot required)";
    case 1602: return "Installation canceled by user";
    case 1618: return "Another installation is already in progress";
    case 1619: return "MSI package could not be opened";
    case 1633: return "MSI package is not supported on this platform";
    default: return "Windows Installer returned an error";
    }
}
