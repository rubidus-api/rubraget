/* SPDX-License-Identifier: MIT */
#ifndef RUBRAGET_RG_TEMPLATE_H
#define RUBRAGET_RG_TEMPLATE_H

#include "proven/allocator.h"
#include "proven/error.h"
#include "proven/u8str.h"

#define RG_TEMPLATE_MAX_TOKENS ((proven_size_t)16)
#define RG_TEMPLATE_MAX_NAME ((proven_size_t)64)

typedef struct {
    char names[RG_TEMPLATE_MAX_TOKENS][RG_TEMPLATE_MAX_NAME];
    proven_size_t count;
} rg_template_tokens_t;

typedef struct {
    proven_u8str_view_t name;
    proven_u8str_view_t value;
} rg_template_binding_t;

/** @brief Extract unique `{name}` placeholder tokens in first-appearance order. */
[[nodiscard]] proven_err_t rg_template_extract(
    proven_u8str_view_t tmpl,
    rg_template_tokens_t *out);

/** @brief Resolve `{name}` placeholders using named bindings (missing bindings become ""). */
[[nodiscard]] proven_err_t rg_template_resolve(
    proven_u8str_view_t tmpl,
    const rg_template_binding_t *bindings,
    proven_size_t count,
    proven_allocator_t alloc,
    proven_u8str_t *out);

/** @brief Resolve unique placeholders in first-appearance order using positional values. */
[[nodiscard]] proven_err_t rg_template_resolve_positional(
    proven_u8str_view_t tmpl,
    const proven_u8str_view_t *vals,
    proven_size_t val_count,
    proven_allocator_t alloc,
    proven_u8str_t *out);

#endif /* RUBRAGET_RG_TEMPLATE_H */
