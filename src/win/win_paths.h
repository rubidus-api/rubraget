/* SPDX-License-Identifier: MIT */
#ifndef RUBRAGET_WIN_PATHS_H
#define RUBRAGET_WIN_PATHS_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdbool.h>

#include "rg_net.h"
#include "proven/allocator.h"
#include "proven/u8str.h"

#define RG_WIN_PATH_CAP 1024

/** @brief Null-safe UTF-8 C-string view helper (`proven_u8str_as_cstr` returns nullptr on zero-init strings). */
static inline const char *rg_u8_cstr(const proven_u8str_t *s) {
    const char *p = s ? proven_u8str_as_cstr(s) : nullptr;
    return p ? p : "";
}

typedef struct {
    bool portable_mode;
    char exe_path[RG_WIN_PATH_CAP];
    char config_dir[RG_WIN_PATH_CAP];
    char settings_path[RG_WIN_PATH_CAP];
    char queue_path[RG_WIN_PATH_CAP];
    char download_dir[RG_WIN_PATH_CAP];
} rg_win_paths_t;

bool rg_win_utf8_to_wide(const char *u8, wchar_t *out, int cap);
bool rg_win_wide_to_utf8(const wchar_t *ws, char *out, int cap);

bool rg_win_paths_resolve(rg_win_paths_t *out);
bool rg_win_ensure_dir_utf8(const char *dir_utf8);
bool rg_win_file_exists_utf8(const char *path_utf8);

[[nodiscard]] proven_err_t rg_win_read_file_all(
    proven_allocator_t alloc,
    const char *path_utf8,
    proven_u8str_t *out);

[[nodiscard]] bool rg_win_write_file_atomic(
    const char *path_utf8,
    proven_u8str_view_t data);

rg_net_fs_t rg_win_net_fs(void);

bool rg_win_clipboard_set(HWND owner, proven_u8str_view_t text);
[[nodiscard]] proven_err_t rg_win_clipboard_get(
    HWND owner,
    proven_allocator_t alloc,
    proven_u8str_t *out);

bool rg_win_pick_open_ini(HWND owner, char *out_path, int cap);
bool rg_win_pick_save_ini(HWND owner, const char *default_name, char *out_path, int cap);
void rg_win_open_folder(HWND owner, const char *dir_utf8);

#endif /* RUBRAGET_WIN_PATHS_H */
