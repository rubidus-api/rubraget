/* SPDX-License-Identifier: MIT */
#ifndef RUBRAGET_RG_SELF_OPS_H
#define RUBRAGET_RG_SELF_OPS_H

#include "proven/allocator.h"
#include "proven/error.h"
#include "proven/u8str.h"

#include <stdbool.h>

/** @brief Return true iff `s` matches `{XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX}` hex GUID. */
[[nodiscard]] bool rg_is_valid_guid(proven_u8str_view_t s);

/** @brief Return true iff `path` is a rooted Windows path free of cmd.exe metacharacters. */
[[nodiscard]] bool rg_is_safe_bat_path(proven_u8str_view_t path);

/**
 * @brief Format a CRLF .bat script that waits for `pid` to exit, runs system
 * `msiexec.exe /x {ProductCode}` (optionally `/qb`), and deletes itself.
 */
[[nodiscard]] proven_err_t rg_format_msi_uninstall_bat(
    proven_u32 pid,
    proven_u8str_view_t product_code,
    bool basic_ui,
    proven_allocator_t alloc,
    proven_u8str_t *out);

/**
 * @brief Format a CRLF .bat script that waits for `pid` to exit, deletes only
 * the explicit non-empty portable files (`exe_path`, `ini_path`, `queue_path`),
 * and deletes itself.
 */
[[nodiscard]] proven_err_t rg_format_portable_uninstall_bat(
    proven_u32 pid,
    proven_u8str_view_t exe_path,
    proven_u8str_view_t ini_path,
    proven_u8str_view_t queue_path,
    proven_allocator_t alloc,
    proven_u8str_t *out);

#endif /* RUBRAGET_RG_SELF_OPS_H */
