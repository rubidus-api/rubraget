/* SPDX-License-Identifier: MIT */
#ifndef RUBRAGET_RG_RESUME_H
#define RUBRAGET_RG_RESUME_H

#include "proven/allocator.h"
#include "proven/error.h"
#include "proven/u8str.h"

typedef struct {
    bool has_range;
    bool is_unsatisfied;
    proven_u64 start;
    proven_u64 end;
    proven_i64 total; /* -1 when "*" */
} rg_content_range_t;

typedef enum {
    RG_RESUME_APPEND = 0,
    RG_RESUME_RESTART,
    RG_RESUME_COMPLETE,
    RG_RESUME_RETRY_NO_RANGE,
    RG_RESUME_FAIL,
} rg_resume_action_t;

/** @brief Append ".part" suffix to a destination path. */
[[nodiscard]] proven_err_t rg_resume_part_path(
    proven_u8str_view_t dest_path,
    proven_allocator_t alloc,
    proven_u8str_t *out);

/** @brief Choose strong ETag (non-W/), else Last-Modified, else empty. */
[[nodiscard]] proven_u8str_view_t rg_resume_pick_validator(
    proven_u8str_view_t etag,
    proven_u8str_view_t last_modified);

/** @brief True when partial bytes and a validator are both present. */
[[nodiscard]] bool rg_resume_can_resume(
    proven_u64 part_bytes,
    proven_u8str_view_t validator);

/** @brief Parse HTTP Content-Range header ("bytes START-END/TOTAL" or "bytes * /TOTAL"). */
[[nodiscard]] proven_err_t rg_resume_parse_content_range(
    proven_u8str_view_t header,
    rg_content_range_t *out);

/** @brief Decide how to handle HTTP response when resuming at `requested_offset`. */
[[nodiscard]] rg_resume_action_t rg_resume_decide(
    int http_status,
    proven_u64 requested_offset,
    proven_i64 stored_total,
    proven_u8str_view_t content_range);

/** @brief Backoff delay in ms for auto-retry attempts 0, 1, 2 -> 2000, 5000, 10000; 0 thereafter. */
[[nodiscard]] proven_u32 rg_resume_retry_delay_ms(unsigned attempt);

#endif /* RUBRAGET_RG_RESUME_H */
