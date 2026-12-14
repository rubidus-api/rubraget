/* SPDX-License-Identifier: MIT */
#include "win_installed.h"
#include "win_paths.h"

#include <msi.h>
#include <msiquery.h>
#include <stdio.h>
#include <string.h>

bool rg_win_find_installed_product_code(
    const char *upgrade_code_utf8,
    char *out_product_code,
    int out_cap) {
    if (!out_product_code || out_cap <= 0) return false;
    out_product_code[0] = '\0';
    if (!upgrade_code_utf8 || upgrade_code_utf8[0] == '\0') return false;

    wchar_t wuc[64];
    if (!rg_win_utf8_to_wide(upgrade_code_utf8, wuc, 64)) return false;

    wchar_t prod_code[40] = { 0 };
    if (MsiEnumRelatedProductsW(wuc, 0, 0, prod_code) != ERROR_SUCCESS) {
        return false;
    }
    return rg_win_wide_to_utf8(prod_code, out_product_code, out_cap) && out_product_code[0] != '\0';
}

static bool rg_detect_via_msi(const char *upgrade_code_utf8, char *out_ver, int out_cap) {
    if (!upgrade_code_utf8 || upgrade_code_utf8[0] == '\0') return false;
    wchar_t wuc[64];
    if (!rg_win_utf8_to_wide(upgrade_code_utf8, wuc, 64)) return false;

    wchar_t prod_code[40] = { 0 };
    if (MsiEnumRelatedProductsW(wuc, 0, 0, prod_code) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t wver[128] = { 0 };
    DWORD cch = 128;
    if (MsiGetProductInfoW(prod_code, INSTALLPROPERTY_VERSIONSTRING, wver, &cch) != ERROR_SUCCESS) {
        return false;
    }
    return rg_win_wide_to_utf8(wver, out_ver, out_cap) && out_ver[0] != '\0';
}

static bool rg_scan_uninstall_hive(
    HKEY root,
    REGSAM sam,
    const wchar_t *target_name,
    char *out_ver,
    int out_cap) {
    HKEY hkey = nullptr;
    if (RegOpenKeyExW(root, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
                        0, KEY_READ | sam, &hkey) != ERROR_SUCCESS) {
        return false;
    }

    bool found = false;
    wchar_t subname[256];
    for (DWORD idx = 0; !found; idx++) {
        DWORD slen = 256;
        LONG rc = RegEnumKeyExW(hkey, idx, subname, &slen, nullptr, nullptr, nullptr, nullptr);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc != ERROR_SUCCESS) continue;

        HKEY hsub = nullptr;
        if (RegOpenKeyExW(hkey, subname, 0, KEY_READ | sam, &hsub) != ERROR_SUCCESS) continue;

        wchar_t dname[256] = { 0 };
        DWORD dsz = sizeof(dname);
        DWORD dtype = 0;
        if (RegQueryValueExW(hsub, L"DisplayName", nullptr, &dtype, (LPBYTE)dname, &dsz) == ERROR_SUCCESS &&
            (dtype == REG_SZ || dtype == REG_EXPAND_SZ) &&
            _wcsicmp(dname, target_name) == 0) {
            wchar_t dver[128] = { 0 };
            DWORD vsz = sizeof(dver);
            DWORD vtype = 0;
            if (RegQueryValueExW(hsub, L"DisplayVersion", nullptr, &vtype, (LPBYTE)dver, &vsz) == ERROR_SUCCESS &&
                (vtype == REG_SZ || vtype == REG_EXPAND_SZ) &&
                dver[0] != L'\0') {
                found = rg_win_wide_to_utf8(dver, out_ver, out_cap) && out_ver[0] != '\0';
            }
        }
        RegCloseKey(hsub);
    }
    RegCloseKey(hkey);
    return found;
}

static bool rg_detect_via_uninstall(const char *product_name_utf8, char *out_ver, int out_cap) {
    if (!product_name_utf8 || product_name_utf8[0] == '\0') return false;
    wchar_t wname[256];
    if (!rg_win_utf8_to_wide(product_name_utf8, wname, 256)) return false;

    if (rg_scan_uninstall_hive(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, wname, out_ver, out_cap)) return true;
    if (rg_scan_uninstall_hive(HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, wname, out_ver, out_cap)) return true;
    if (rg_scan_uninstall_hive(HKEY_CURRENT_USER, 0, wname, out_ver, out_cap)) return true;
    return false;
}

static bool rg_detect_via_exe(const char *exe_path_utf8, char *out_ver, int out_cap) {
    if (!exe_path_utf8 || exe_path_utf8[0] == '\0') return false;
    wchar_t wp[RG_WIN_PATH_CAP];
    if (!rg_win_utf8_to_wide(exe_path_utf8, wp, RG_WIN_PATH_CAP)) return false;

    DWORD dummy = 0;
    DWORD sz = GetFileVersionInfoSizeW(wp, &dummy);
    if (sz == 0 || sz > 1024u * 1024u) return false;

    void *buf = HeapAlloc(GetProcessHeap(), 0, sz);
    if (!buf) return false;
    bool ok = false;
    if (GetFileVersionInfoW(wp, 0, sz, buf)) {
        VS_FIXEDFILEINFO *ffi = nullptr;
        UINT flen = 0;
        if (VerQueryValueW(buf, L"\\", (LPVOID *)&ffi, &flen) &&
            ffi != nullptr && flen >= sizeof(VS_FIXEDFILEINFO)) {
            int n = snprintf(out_ver, (size_t)out_cap, "%u.%u.%u.%u",
                             (unsigned)HIWORD(ffi->dwProductVersionMS),
                             (unsigned)LOWORD(ffi->dwProductVersionMS),
                             (unsigned)HIWORD(ffi->dwProductVersionLS),
                             (unsigned)LOWORD(ffi->dwProductVersionLS));
            ok = n > 0 && n < out_cap;
        }
    }
    HeapFree(GetProcessHeap(), 0, buf);
    return ok;
}

bool rg_win_detect_installed(
    const char *upgrade_code_utf8,
    const char *product_name_utf8,
    const char *exe_path_utf8,
    char *out_version,
    int out_cap) {
    if (!out_version || out_cap <= 0) return false;
    out_version[0] = '\0';

    if (rg_detect_via_msi(upgrade_code_utf8, out_version, out_cap)) return true;
    if (rg_detect_via_uninstall(product_name_utf8, out_version, out_cap)) return true;
    if (rg_detect_via_exe(exe_path_utf8, out_version, out_cap)) return true;
    return false;
}

static bool rg_read_msi_prop(MSIHANDLE hdb, const wchar_t *prop, char *out, int cap) {
    if (!out || cap <= 0) return true;
    out[0] = '\0';
    wchar_t query[160];
    _snwprintf(query, 160, L"SELECT `Value` FROM `Property` WHERE `Property`='%ls'", prop);

    MSIHANDLE hview = 0;
    if (MsiDatabaseOpenViewW(hdb, query, &hview) != ERROR_SUCCESS) return false;
    bool ok = false;
    if (MsiViewExecute(hview, 0) == ERROR_SUCCESS) {
        MSIHANDLE hrec = 0;
        if (MsiViewFetch(hview, &hrec) == ERROR_SUCCESS) {
            wchar_t wval[256] = { 0 };
            DWORD cch = 256;
            if (MsiRecordGetStringW(hrec, 1, wval, &cch) == ERROR_SUCCESS) {
                ok = rg_win_wide_to_utf8(wval, out, cap);
            }
            MsiCloseHandle(hrec);
        }
    }
    MsiCloseHandle(hview);
    return ok;
}

bool rg_win_read_msi_info(
    const char *msi_path_utf8,
    char *out_upgrade_code, int uc_cap,
    char *out_product_name, int pn_cap,
    char *out_version, int ver_cap) {
    if (out_upgrade_code && uc_cap > 0) out_upgrade_code[0] = '\0';
    if (out_product_name && pn_cap > 0) out_product_name[0] = '\0';
    if (out_version && ver_cap > 0) out_version[0] = '\0';
    if (!msi_path_utf8 || msi_path_utf8[0] == '\0') return false;

    wchar_t wpath[RG_WIN_PATH_CAP];
    if (!rg_win_utf8_to_wide(msi_path_utf8, wpath, RG_WIN_PATH_CAP)) return false;

    MSIHANDLE hdb = 0;
    if (MsiOpenDatabaseW(wpath, MSIDBOPEN_READONLY, &hdb) != ERROR_SUCCESS) {
        return false;
    }
    bool ok = rg_read_msi_prop(hdb, L"ProductVersion", out_version, ver_cap);
    (void)rg_read_msi_prop(hdb, L"UpgradeCode", out_upgrade_code, uc_cap);
    (void)rg_read_msi_prop(hdb, L"ProductName", out_product_name, pn_cap);
    MsiCloseHandle(hdb);
    return ok && out_version != nullptr && out_version[0] != '\0';
}
