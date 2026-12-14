/* SPDX-License-Identifier: MIT */
#ifndef RUBRAGET_RG_INDEX_MATCH_H
#define RUBRAGET_RG_INDEX_MATCH_H

#include "proven/allocator.h"
#include "proven/error.h"
#include "proven/u8str.h"

#define RG_INDEX_MAX_PAGE_BYTES ((proven_size_t)(4u * 1024u * 1024u))
#define RG_PATTERN_MAX_SEGS ((proven_size_t)64)
#define RG_PATTERN_MAX_TOKENS ((proven_size_t)16)

typedef enum {
    RG_PAT_LIT = 0,
    RG_PAT_STAR,
    RG_PAT_TOKEN,
} rg_pat_kind_t;

typedef struct {
    rg_pat_kind_t kind;
    proven_u8str_view_t lit;
    proven_size_t token_idx;
} rg_pat_seg_t;

typedef struct {
    rg_pat_seg_t segs[RG_PATTERN_MAX_SEGS];
    proven_size_t seg_count;
    proven_size_t token_count;
    proven_u8str_view_t source;
} rg_url_pattern_t;

typedef struct {
    bool found;
    proven_u8str_t url;
    proven_u8str_t version;
} rg_index_match_t;

/** @brief Compile a URL pattern containing `{name}` version tokens and `*` segment wildcards. */
[[nodiscard]] proven_err_t rg_pattern_compile(
    proven_u8str_view_t pattern,
    rg_url_pattern_t *out);

/** @brief Match a candidate URL against a compiled pattern; outputs first token capture if any. */
[[nodiscard]] bool rg_pattern_match(
    const rg_url_pattern_t *pat,
    proven_u8str_view_t candidate,
    proven_u8str_view_t *out_version);

/** @brief Scan a GitHub Releases JSON or HTML index page and select the newest matching URL. */
[[nodiscard]] proven_err_t rg_index_find_latest(
    proven_u8str_view_t page,
    proven_u8str_view_t page_url,
    proven_u8str_view_t url_pattern,
    proven_allocator_t alloc,
    rg_index_match_t *out);

/** @brief Free any owned strings inside an `rg_index_match_t`. */
void rg_index_match_destroy(proven_allocator_t alloc, rg_index_match_t *m);

/** @brief True when `page_url` is GitHub API and status is 403 or 429. */
[[nodiscard]] bool rg_index_is_github_rate_limited(
    proven_u8str_view_t page_url,
    int http_status);

#endif /* RUBRAGET_RG_INDEX_MATCH_H */
