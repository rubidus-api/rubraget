/* SPDX-License-Identifier: MIT */
#ifndef RUBRAGET_RG_PRESET_H
#define RUBRAGET_RG_PRESET_H

#include "proven/allocator.h"
#include "proven/error.h"
#include "proven/u8str.h"

#define RG_PRESET_DEFAULTS_VERSION 1

typedef struct {
    proven_u8str_t name;
    proven_u8str_t url;
    proven_u8str_t index;
    proven_u8str_t upgrade_code;
    proven_u8str_t product_name;
    proven_u8str_t exe_path;
    proven_u8str_t expected_checksum;
    proven_u8str_t last_filename;
    proven_u8str_t last_version;
    proven_u8str_t last_sha256;
    proven_u8str_t last_sig;
    proven_u8str_t last_author;
    proven_i64 last_size;           /* -1 when unknown */
    proven_i64 last_downloaded_at;  /* epoch ms, 0 when unknown */
    int auto_install_override;      /* -1 inherit global, 0 off, 1 on */
    bool is_builtin;
} rg_preset_t;

typedef struct {
    rg_preset_t *items;
    proven_size_t count;
    proven_size_t cap;
} rg_preset_list_t;

void rg_preset_init(rg_preset_t *p);
void rg_preset_destroy(proven_allocator_t alloc, rg_preset_t *p);
[[nodiscard]] proven_err_t rg_preset_copy(
    proven_allocator_t alloc,
    rg_preset_t *dst,
    const rg_preset_t *src);

void rg_preset_list_init(rg_preset_list_t *list);
void rg_preset_list_destroy(proven_allocator_t alloc, rg_preset_list_t *list);
[[nodiscard]] proven_err_t rg_preset_list_push_copy(
    proven_allocator_t alloc,
    rg_preset_list_t *list,
    const rg_preset_t *src);

/** @brief Load the 6 built-in Rubra series presets (D7). */
[[nodiscard]] proven_err_t rg_preset_load_defaults(
    proven_allocator_t alloc,
    rg_preset_list_t *out);

/** @brief Merge built-in defaults with stored presets, preserving user presets and history. */
[[nodiscard]] proven_err_t rg_preset_merge_defaults(
    proven_allocator_t alloc,
    const rg_preset_list_t *stored,
    rg_preset_list_t *out);

/** @brief Expand "owner/repo" or "https://github.com/owner/repo" into name, .msi url pattern, and releases index. */
[[nodiscard]] proven_err_t rg_preset_expand_github_repo(
    proven_u8str_view_t input,
    proven_allocator_t alloc,
    proven_u8str_t *out_name,
    proven_u8str_t *out_url,
    proven_u8str_t *out_index);

#endif /* RUBRAGET_RG_PRESET_H */
