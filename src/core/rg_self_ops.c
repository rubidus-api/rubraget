/* SPDX-License-Identifier: MIT */
#include "rg_self_ops.h"

#include "proven/bytes.h"

#include <stdio.h>

bool rg_is_valid_guid(proven_u8str_view_t s) {
    if (!s.ptr || s.size != 38) return false;
    if (s.ptr[0] != '{' || s.ptr[37] != '}') return false;
    for (proven_size_t i = 1; i < 37; i++) {
        if (i == 9 || i == 14 || i == 19 || i == 24) {
            if (s.ptr[i] != '-') return false;
        } else {
            if (!proven_ascii_is_xdigit(s.ptr[i])) return false;
        }
    }
    return true;
}

bool rg_is_safe_bat_path(proven_u8str_view_t path) {
    if (!path.ptr || path.size < 4 || path.size > 512) return false;
    bool drive_root = proven_ascii_is_alpha(path.ptr[0]) &&
                      path.ptr[1] == ':' &&
                      (path.ptr[2] == '\\' || path.ptr[2] == '/');
    bool unc_root = path.ptr[0] == '\\' && path.ptr[1] == '\\';
    if (!drive_root && !unc_root) return false;

    for (proven_size_t i = 0; i < path.size; i++) {
        proven_byte_t c = path.ptr[i];
        if (c < 0x20 || c == 0x7f) return false;
        if (c == '&' || c == '|' || c == '<' || c == '>' ||
            c == '^' || c == '%' || c == '!' || c == '"') {
            return false;
        }
    }
    return true;
}

static proven_err_t rg_append_bat_wait(
    proven_allocator_t alloc,
    proven_u8str_t *buf,
    proven_u32 pid) {
    char hdr[512];
    int n = snprintf(
        hdr, sizeof(hdr),
        "@echo off\r\n"
        "chcp 65001 >nul 2>&1\r\n"
        "cd /d \"%%TEMP%%\" >nul 2>&1\r\n"
        "set \"TRIES=0\"\r\n"
        ":wait_loop\r\n"
        "tasklist /FI \"PID eq %u\" /FO CSV /NH 2>nul | find \"\\\"%u\\\"\" >nul\r\n"
        "if errorlevel 1 goto run_action\r\n"
        "set /a TRIES+=1\r\n"
        "if %%TRIES%% GEQ 60 goto run_action\r\n"
        "ping -n 2 127.0.0.1 >nul\r\n"
        "goto wait_loop\r\n"
        ":run_action\r\n",
        (unsigned)pid, (unsigned)pid);
    if (n < 0 || (size_t)n >= sizeof(hdr)) return PROVEN_ERR_OUT_OF_BOUNDS;
    return proven_u8str_append_grow(alloc, buf, proven_u8str_view_from_bytes(hdr, (proven_size_t)n));
}

proven_err_t rg_format_msi_uninstall_bat(
    proven_u32 pid,
    proven_u8str_view_t product_code,
    bool basic_ui,
    proven_allocator_t alloc,
    proven_u8str_t *out) {
    if (!out || !proven_alloc_is_valid(alloc) || pid == 0 || !rg_is_valid_guid(product_code)) {
        return PROVEN_ERR_INVALID_ARG;
    }
    *out = (proven_u8str_t){ 0 };

    proven_result_u8str_t r = proven_u8str_create(alloc, 512);
    if (r.err != PROVEN_OK) return r.err;
    proven_u8str_t buf = r.value;

    proven_err_t err = rg_append_bat_wait(alloc, &buf, pid);
    if (err == PROVEN_OK) {
        err = proven_u8str_append_grow(alloc, &buf, PROVEN_LIT("\"%SystemRoot%\\System32\\msiexec.exe\" /x "));
    }
    if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &buf, product_code);
    if (err == PROVEN_OK && basic_ui) {
        err = proven_u8str_append_grow(alloc, &buf, PROVEN_LIT(" /qb"));
    }
    if (err == PROVEN_OK) {
        err = proven_u8str_append_grow(alloc, &buf, PROVEN_LIT("\r\n(goto) 2>nul & del /f /q \"%~f0\"\r\n"));
    }
    if (err != PROVEN_OK) {
        proven_u8str_destroy(alloc, &buf);
        return err;
    }
    *out = buf;
    return PROVEN_OK;
}

proven_err_t rg_format_portable_uninstall_bat(
    proven_u32 pid,
    proven_u8str_view_t exe_path,
    proven_u8str_view_t ini_path,
    proven_u8str_view_t queue_path,
    proven_allocator_t alloc,
    proven_u8str_t *out) {
    if (!out || !proven_alloc_is_valid(alloc) || pid == 0 || !rg_is_safe_bat_path(exe_path)) {
        return PROVEN_ERR_INVALID_ARG;
    }
    if (ini_path.size > 0 && !rg_is_safe_bat_path(ini_path)) return PROVEN_ERR_INVALID_ARG;
    if (queue_path.size > 0 && !rg_is_safe_bat_path(queue_path)) return PROVEN_ERR_INVALID_ARG;

    *out = (proven_u8str_t){ 0 };
    proven_result_u8str_t r = proven_u8str_create(alloc, 768);
    if (r.err != PROVEN_OK) return r.err;
    proven_u8str_t buf = r.value;

    proven_err_t err = rg_append_bat_wait(alloc, &buf, pid);
    const proven_u8str_view_t paths[3] = { exe_path, ini_path, queue_path };
    for (int i = 0; i < 3 && err == PROVEN_OK; i++) {
        if (paths[i].size == 0) continue;
        err = proven_u8str_append_grow(alloc, &buf, PROVEN_LIT("if exist \""));
        if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &buf, paths[i]);
        if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &buf, PROVEN_LIT("\" del /f /q \""));
        if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &buf, paths[i]);
        if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &buf, PROVEN_LIT("\"\r\n"));
    }
    if (err == PROVEN_OK) {
        err = proven_u8str_append_grow(alloc, &buf, PROVEN_LIT("(goto) 2>nul & del /f /q \"%~f0\"\r\n"));
    }
    if (err != PROVEN_OK) {
        proven_u8str_destroy(alloc, &buf);
        return err;
    }
    *out = buf;
    return PROVEN_OK;
}
