/* SPDX-License-Identifier: MIT */
#ifndef RUBRAGET_RG_SETTINGS_H
#define RUBRAGET_RG_SETTINGS_H

#include "rg_preset.h"

#include "proven/allocator.h"
#include "proven/error.h"
#include "proven/u8str.h"

#define RG_SETTINGS_HEADER "# rubraget settings 1"

typedef struct {
    bool auto_install_msi;
    bool msi_ui_basic;      /* true: /qb progress UI; false: interactive /i */
    bool verify_tls;
    int defaults_version;
    proven_u8str_t download_dir;
} rg_options_t;

typedef struct {
    rg_options_t options;
    rg_preset_list_t presets;
    proven_u8str_t *complaints;
    proven_size_t complaint_count;
    proven_size_t complaint_cap;
} rg_settings_t;

void rg_settings_init(rg_settings_t *s);
void rg_settings_destroy(proven_allocator_t alloc, rg_settings_t *s);

/** @brief Serialize settings in INI/TOML common subset; strips URL passwords when `for_export` is true. */
[[nodiscard]] proven_err_t rg_settings_write(
    const rg_settings_t *s,
    bool for_export,
    proven_allocator_t alloc,
    proven_u8str_t *out);

/** @brief Forgiving parser; records unrecognized/malformed lines in `out->complaints`. */
[[nodiscard]] proven_err_t rg_settings_parse(
    proven_u8str_view_t text,
    proven_allocator_t alloc,
    rg_settings_t *out);

/** @brief Merge imported settings into `target` by preset URL while keeping local-only presets. */
[[nodiscard]] proven_err_t rg_settings_merge_import(
    proven_allocator_t alloc,
    rg_settings_t *target,
    const rg_settings_t *imported,
    proven_size_t *out_added,
    proven_size_t *out_updated);

#endif /* RUBRAGET_RG_SETTINGS_H */
