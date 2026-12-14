/* SPDX-License-Identifier: MIT */
#include "win_paths.h"

#include <commdlg.h>
#include <shellapi.h>
#include <stdio.h>
#include <string.h>

bool rg_win_utf8_to_wide(const char *u8, wchar_t *out, int cap) {
    if (!out || cap <= 0) return false;
    out[0] = L'\0';
    if (!u8 || u8[0] == '\0') return true;
    int n = MultiByteToWideChar(CP_UTF8, 0, u8, -1, out, cap);
    if (n <= 0) {
        out[0] = L'\0';
        return false;
    }
    return true;
}

bool rg_win_wide_to_utf8(const wchar_t *ws, char *out, int cap) {
    if (!out || cap <= 0) return false;
    out[0] = '\0';
    if (!ws || ws[0] == L'\0') return true;
    int n = WideCharToMultiByte(CP_UTF8, 0, ws, -1, out, cap, nullptr, nullptr);
    if (n <= 0) {
        out[0] = '\0';
        return false;
    }
    return true;
}

bool rg_win_file_exists_utf8(const char *path_utf8) {
    wchar_t wp[RG_WIN_PATH_CAP];
    if (!rg_win_utf8_to_wide(path_utf8, wp, RG_WIN_PATH_CAP)) return false;
    DWORD attr = GetFileAttributesW(wp);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool rg_win_ensure_dir_utf8(const char *dir_utf8) {
    wchar_t wp[RG_WIN_PATH_CAP];
    if (!rg_win_utf8_to_wide(dir_utf8, wp, RG_WIN_PATH_CAP) || wp[0] == L'\0') return false;
    size_t len = wcslen(wp);
    for (size_t i = 0; i < len; i++) {
        if ((wp[i] == L'\\' || wp[i] == L'/') && i > 2) {
            wchar_t saved = wp[i];
            wp[i] = L'\0';
            (void)CreateDirectoryW(wp, nullptr);
            wp[i] = saved;
        }
    }
    if (CreateDirectoryW(wp, nullptr)) return true;
    return GetLastError() == ERROR_ALREADY_EXISTS;
}

bool rg_win_paths_resolve(rg_win_paths_t *out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));

    wchar_t wexe[RG_WIN_PATH_CAP] = { 0 };
    DWORD elen = GetModuleFileNameW(nullptr, wexe, RG_WIN_PATH_CAP);
    if (elen == 0 || elen >= RG_WIN_PATH_CAP) return false;
    (void)rg_win_wide_to_utf8(wexe, out->exe_path, RG_WIN_PATH_CAP);

    wchar_t wdir[RG_WIN_PATH_CAP] = { 0 };
    wcscpy(wdir, wexe);
    wchar_t *slash = wcsrchr(wdir, L'\\');
    if (slash) *slash = L'\0';

    char exe_dir[RG_WIN_PATH_CAP] = { 0 };
    (void)rg_win_wide_to_utf8(wdir, exe_dir, RG_WIN_PATH_CAP);

    char portable_ini[RG_WIN_PATH_CAP] = { 0 };
    int pn = snprintf(portable_ini, sizeof(portable_ini), "%s\\rubraget.ini", exe_dir);
    if (pn > 0 && (size_t)pn < sizeof(portable_ini) && rg_win_file_exists_utf8(portable_ini)) {
        out->portable_mode = true;
        snprintf(out->config_dir, sizeof(out->config_dir), "%s", exe_dir);
    } else {
        wchar_t wlocal[RG_WIN_PATH_CAP] = { 0 };
        DWORD ln = GetEnvironmentVariableW(L"LOCALAPPDATA", wlocal, RG_WIN_PATH_CAP);
        char local_u8[RG_WIN_PATH_CAP] = { 0 };
        if (ln > 0 && ln < RG_WIN_PATH_CAP && rg_win_wide_to_utf8(wlocal, local_u8, RG_WIN_PATH_CAP)) {
            snprintf(out->config_dir, sizeof(out->config_dir), "%s\\RubraGet", local_u8);
        } else {
            snprintf(out->config_dir, sizeof(out->config_dir), "%s", exe_dir);
        }
    }

    snprintf(out->settings_path, sizeof(out->settings_path), "%s\\rubraget.ini", out->config_dir);
    snprintf(out->queue_path, sizeof(out->queue_path), "%s\\queue.ini", out->config_dir);
    (void)rg_win_ensure_dir_utf8(out->config_dir);

    wchar_t wprofile[RG_WIN_PATH_CAP] = { 0 };
    DWORD un = GetEnvironmentVariableW(L"USERPROFILE", wprofile, RG_WIN_PATH_CAP);
    char prof_u8[RG_WIN_PATH_CAP] = { 0 };
    if (un > 0 && un < RG_WIN_PATH_CAP && rg_win_wide_to_utf8(wprofile, prof_u8, RG_WIN_PATH_CAP)) {
        snprintf(out->download_dir, sizeof(out->download_dir), "%s\\Downloads\\RubraGet", prof_u8);
    } else {
        snprintf(out->download_dir, sizeof(out->download_dir), "%s\\Downloads", out->config_dir);
    }
    (void)rg_win_ensure_dir_utf8(out->download_dir);
    return true;
}

proven_err_t rg_win_read_file_all(
    proven_allocator_t alloc,
    const char *path_utf8,
    proven_u8str_t *out) {
    if (!out || !proven_alloc_is_valid(alloc) || !path_utf8) return PROVEN_ERR_INVALID_ARG;
    *out = (proven_u8str_t){ 0 };

    wchar_t wp[RG_WIN_PATH_CAP];
    if (!rg_win_utf8_to_wide(path_utf8, wp, RG_WIN_PATH_CAP)) return PROVEN_ERR_INVALID_FORMAT;

    FILE *f = _wfopen(wp, L"rb");
    if (!f) return PROVEN_ERR_NOT_FOUND;

    proven_result_u8str_t r = proven_u8str_create(alloc, 1024);
    if (r.err != PROVEN_OK) {
        (void)fclose(f);
        return r.err;
    }
    proven_u8str_t s = r.value;
    proven_byte_t buf[4096];
    proven_err_t err = PROVEN_OK;
    for (;;) {
        size_t got = fread(buf, 1, sizeof(buf), f);
        if (got == 0) break;
        err = proven_u8str_append_grow(alloc, &s, proven_u8str_view_from_bytes(buf, got));
        if (err != PROVEN_OK) break;
        if (s.internal.len > 4u * 1024u * 1024u) {
            err = PROVEN_ERR_OUT_OF_BOUNDS;
            break;
        }
    }
    (void)fclose(f);
    if (err != PROVEN_OK) {
        proven_u8str_destroy(alloc, &s);
        return err;
    }
    *out = s;
    return PROVEN_OK;
}

bool rg_win_write_file_atomic(
    const char *path_utf8,
    proven_u8str_view_t data) {
    if (!path_utf8) return false;
    char tmp_path[RG_WIN_PATH_CAP];
    int tn = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path_utf8);
    if (tn <= 0 || (size_t)tn >= sizeof(tmp_path)) return false;

    wchar_t wtmp[RG_WIN_PATH_CAP], wdst[RG_WIN_PATH_CAP];
    if (!rg_win_utf8_to_wide(tmp_path, wtmp, RG_WIN_PATH_CAP) ||
        !rg_win_utf8_to_wide(path_utf8, wdst, RG_WIN_PATH_CAP)) {
        return false;
    }
    FILE *f = _wfopen(wtmp, L"wb");
    if (!f) return false;
    bool ok = (data.size == 0 || fwrite(data.ptr, 1, data.size, f) == data.size);
    if (fclose(f) != 0) ok = false;
    if (!ok) {
        (void)_wremove(wtmp);
        return false;
    }
    if (!MoveFileExW(wtmp, wdst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        (void)_wremove(wtmp);
        return false;
    }
    return true;
}

/* ---- UTF-16 Windows rg_net_fs_t ---- */

static void *wfs_open_read(void *ctx, const char *path) {
    (void)ctx;
    wchar_t wp[RG_WIN_PATH_CAP];
    return rg_win_utf8_to_wide(path, wp, RG_WIN_PATH_CAP) ? _wfopen(wp, L"rb") : nullptr;
}
static void *wfs_open_write_trunc(void *ctx, const char *path) {
    (void)ctx;
    wchar_t wp[RG_WIN_PATH_CAP];
    return rg_win_utf8_to_wide(path, wp, RG_WIN_PATH_CAP) ? _wfopen(wp, L"wb") : nullptr;
}
static void *wfs_open_append(void *ctx, const char *path) {
    (void)ctx;
    wchar_t wp[RG_WIN_PATH_CAP];
    return rg_win_utf8_to_wide(path, wp, RG_WIN_PATH_CAP) ? _wfopen(wp, L"ab") : nullptr;
}
static proven_size_t wfs_read(void *ctx, void *fh, proven_byte_t *buf, proven_size_t cap) {
    (void)ctx;
    return fread(buf, 1, cap, (FILE *)fh);
}
static bool wfs_write(void *ctx, void *fh, const proven_byte_t *buf, proven_size_t len) {
    (void)ctx;
    return len == 0 || fwrite(buf, 1, len, (FILE *)fh) == len;
}
static void wfs_close(void *ctx, void *fh) {
    (void)ctx;
    if (fh) (void)fclose((FILE *)fh);
}
static bool wfs_file_size(void *ctx, const char *path, proven_u64 *out_size) {
    (void)ctx;
    wchar_t wp[RG_WIN_PATH_CAP];
    if (!rg_win_utf8_to_wide(path, wp, RG_WIN_PATH_CAP)) return false;
    WIN32_FILE_ATTRIBUTE_DATA fad = { 0 };
    if (!GetFileAttributesExW(wp, GetFileExInfoStandard, &fad)) return false;
    if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return false;
    *out_size = (((proven_u64)fad.nFileSizeHigh) << 32) | (proven_u64)fad.nFileSizeLow;
    return true;
}
static bool wfs_remove_file(void *ctx, const char *path) {
    (void)ctx;
    wchar_t wp[RG_WIN_PATH_CAP];
    return rg_win_utf8_to_wide(path, wp, RG_WIN_PATH_CAP) && DeleteFileW(wp);
}
static bool wfs_replace_file(void *ctx, const char *src_path, const char *dst_path) {
    (void)ctx;
    wchar_t ws[RG_WIN_PATH_CAP], wd[RG_WIN_PATH_CAP];
    if (!rg_win_utf8_to_wide(src_path, ws, RG_WIN_PATH_CAP) ||
        !rg_win_utf8_to_wide(dst_path, wd, RG_WIN_PATH_CAP)) {
        return false;
    }
    return MoveFileExW(ws, wd, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

rg_net_fs_t rg_win_net_fs(void) {
    return (rg_net_fs_t){
        .open_read = wfs_open_read,
        .open_write_trunc = wfs_open_write_trunc,
        .open_append = wfs_open_append,
        .read = wfs_read,
        .write = wfs_write,
        .close = wfs_close,
        .file_size = wfs_file_size,
        .remove_file = wfs_remove_file,
        .replace_file = wfs_replace_file,
    };
}

bool rg_win_clipboard_set(HWND owner, proven_u8str_view_t text) {
    int wlen = MultiByteToWideChar(CP_UTF8, 0, (const char *)text.ptr, (int)text.size, nullptr, 0);
    if (wlen < 0) return false;
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, ((size_t)wlen + 1) * sizeof(wchar_t));
    if (!hg) return false;
    wchar_t *p = (wchar_t *)GlobalLock(hg);
    if (!p) {
        GlobalFree(hg);
        return false;
    }
    if (wlen > 0) {
        (void)MultiByteToWideChar(CP_UTF8, 0, (const char *)text.ptr, (int)text.size, p, wlen);
    }
    p[wlen] = L'\0';
    GlobalUnlock(hg);

    if (!OpenClipboard(owner)) {
        GlobalFree(hg);
        return false;
    }
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, hg)) {
        CloseClipboard();
        GlobalFree(hg);
        return false;
    }
    CloseClipboard();
    return true;
}

proven_err_t rg_win_clipboard_get(
    HWND owner,
    proven_allocator_t alloc,
    proven_u8str_t *out) {
    if (!out || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    *out = (proven_u8str_t){ 0 };
    if (!OpenClipboard(owner)) return PROVEN_ERR_IO;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (!h) {
        CloseClipboard();
        return PROVEN_ERR_NOT_FOUND;
    }
    const wchar_t *ws = (const wchar_t *)GlobalLock(h);
    if (!ws) {
        CloseClipboard();
        return PROVEN_ERR_IO;
    }
    int ulen = WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    proven_err_t err = PROVEN_ERR_INVALID_FORMAT;
    if (ulen > 1) {
        proven_result_u8str_t r = proven_u8str_create(alloc, (proven_size_t)ulen);
        if (r.err == PROVEN_OK) {
            int written = WideCharToMultiByte(
                CP_UTF8, 0, ws, -1, (char *)r.value.internal.ptr, ulen, nullptr, nullptr);
            if (written > 0) {
                r.value.internal.len = (proven_size_t)(written - 1);
                *out = r.value;
                err = PROVEN_OK;
            } else {
                proven_u8str_destroy(alloc, &r.value);
            }
        } else {
            err = r.err;
        }
    }
    GlobalUnlock(h);
    CloseClipboard();
    return err;
}

bool rg_win_pick_open_ini(HWND owner, char *out_path, int cap) {
    wchar_t wfile[RG_WIN_PATH_CAP] = { 0 };
    OPENFILENAMEW ofn = {
        .lStructSize = sizeof(ofn),
        .hwndOwner = owner,
        .lpstrFilter = L"INI / Settings (*.ini)\0*.ini\0All files (*.*)\0*.*\0",
        .lpstrFile = wfile,
        .nMaxFile = RG_WIN_PATH_CAP,
        .Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR,
    };
    if (!GetOpenFileNameW(&ofn)) return false;
    return rg_win_wide_to_utf8(wfile, out_path, cap);
}

bool rg_win_pick_save_ini(HWND owner, const char *default_name, char *out_path, int cap) {
    wchar_t wfile[RG_WIN_PATH_CAP] = { 0 };
    if (default_name) (void)rg_win_utf8_to_wide(default_name, wfile, RG_WIN_PATH_CAP);
    OPENFILENAMEW ofn = {
        .lStructSize = sizeof(ofn),
        .hwndOwner = owner,
        .lpstrFilter = L"INI / Settings (*.ini)\0*.ini\0All files (*.*)\0*.*\0",
        .lpstrFile = wfile,
        .nMaxFile = RG_WIN_PATH_CAP,
        .lpstrDefExt = L"ini",
        .Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR,
    };
    if (!GetSaveFileNameW(&ofn)) return false;
    return rg_win_wide_to_utf8(wfile, out_path, cap);
}

void rg_win_open_folder(HWND owner, const char *dir_utf8) {
    wchar_t wp[RG_WIN_PATH_CAP];
    if (rg_win_utf8_to_wide(dir_utf8, wp, RG_WIN_PATH_CAP) && wp[0] != L'\0') {
        (void)ShellExecuteW(owner, L"open", wp, nullptr, nullptr, SW_SHOWNORMAL);
    }
}
