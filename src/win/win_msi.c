/* SPDX-License-Identifier: MIT */
#include "win_msi.h"
#include "win_paths.h"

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

    STARTUPINFOW si = { .cb = sizeof(si) };
    PROCESS_INFORMATION pi = { 0 };
    if (!CreateProcessW(msiexec, cmdline, nullptr, nullptr, FALSE,
                        detach_self_update ? CREATE_BREAKAWAY_FROM_JOB : 0,
                        nullptr, nullptr, &si, &pi)) {
        /* Retry without CREATE_BREAKAWAY_FROM_JOB if job object forbids breakaway. */
        if (!detach_self_update ||
            !CreateProcessW(msiexec, cmdline, nullptr, nullptr, FALSE, 0,
                            nullptr, nullptr, &si, &pi)) {
            return false;
        }
    }

    if (detach_self_update) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        if (out_exit_code) *out_exit_code = 0;
        return true;
    }

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    (void)GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (out_exit_code) *out_exit_code = code;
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
