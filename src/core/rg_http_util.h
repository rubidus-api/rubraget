/* SPDX-License-Identifier: MIT */
#ifndef RUBRAGET_RG_HTTP_UTIL_H
#define RUBRAGET_RG_HTTP_UTIL_H

#include "proven/allocator.h"
#include "proven/error.h"
#include "proven/u8str.h"

#define RG_HTTP_MAX_LINE_BYTES ((proven_size_t)32768)
#define RG_HTTP_MAX_HEADER_LINES ((proven_size_t)200)
#define RG_HTTP_MAX_HEAD_BYTES ((proven_size_t)131072)

/** @brief Replace URL password (or bare userinfo) with "***" for UI/log display. */
[[nodiscard]] proven_err_t rg_url_mask_credentials(
    proven_u8str_view_t url,
    proven_allocator_t alloc,
    proven_u8str_t *out);

/** @brief Strip password from URL userinfo ("user:pw@" -> "user@") for settings export. */
[[nodiscard]] proven_err_t rg_url_strip_password(
    proven_u8str_view_t url,
    proven_allocator_t alloc,
    proven_u8str_t *out);

/** @brief True when both URLs parse cleanly and share scheme, host, and effective port. */
[[nodiscard]] bool rg_url_same_origin(proven_u8str_view_t a, proven_u8str_view_t b);

/** @brief Normalized lowercase "scheme://host[:port]" string (omitting default port). */
[[nodiscard]] proven_err_t rg_url_origin_string(
    proven_u8str_view_t url,
    proven_allocator_t alloc,
    proven_u8str_t *out);

/** @brief True when redirecting from https:// to plaintext http://. */
[[nodiscard]] bool rg_redirect_is_https_downgrade(
    proven_u8str_view_t from_url,
    proven_u8str_view_t to_url);

/** @brief Validate HTTP response head sizes against ReteGet bounds. */
[[nodiscard]] proven_err_t rg_http_validate_head_limits(
    proven_size_t line_len,
    proven_size_t header_lines,
    proven_size_t total_head_bytes);

/** @brief Parse an HTTP chunk-size line (hex with optional ;ext); rejects negative/overflow. */
[[nodiscard]] proven_err_t rg_http_parse_chunk_size(
    proven_u8str_view_t line,
    proven_u64 *out_size);

#endif /* RUBRAGET_RG_HTTP_UTIL_H */
