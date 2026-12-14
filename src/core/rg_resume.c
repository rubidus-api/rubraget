/* SPDX-License-Identifier: MIT */
#include "rg_resume.h"

#include <string.h>

proven_err_t rg_resume_part_path(
    proven_u8str_view_t dest_path,
    proven_allocator_t alloc,
    proven_u8str_t *out) {
    if (!out || !proven_alloc_is_valid(alloc) || dest_path.size == 0 || !dest_path.ptr) {
        return PROVEN_ERR_INVALID_ARG;
    }
    *out = (proven_u8str_t){ 0 };
    proven_result_u8str_t res = proven_u8str_create(alloc, dest_path.size + 6);
    if (res.err != PROVEN_OK) return res.err;
    proven_u8str_t s = res.value;
    proven_err_t err = proven_u8str_append_grow(alloc, &s, dest_path);
    if (err == PROVEN_OK) {
        err = proven_u8str_append_grow(alloc, &s, PROVEN_LIT(".part"));
    }
    if (err != PROVEN_OK) {
        proven_u8str_destroy(alloc, &s);
        return err;
    }
    *out = s;
    return PROVEN_OK;
}

proven_u8str_view_t rg_resume_pick_validator(
    proven_u8str_view_t etag,
    proven_u8str_view_t last_modified) {
    proven_u8str_view_t e = proven_u8str_view_trim(etag);
    if (e.size > 0 && !proven_u8str_view_starts_with_ascii_ci(e, PROVEN_LIT("w/"))) {
        return e;
    }
    proven_u8str_view_t lm = proven_u8str_view_trim(last_modified);
    if (lm.size > 0) return lm;
    return (proven_u8str_view_t){ 0 };
}

bool rg_resume_can_resume(
    proven_u64 part_bytes,
    proven_u8str_view_t validator) {
    return part_bytes > 0 && proven_u8str_view_trim(validator).size > 0;
}

proven_err_t rg_resume_parse_content_range(
    proven_u8str_view_t header,
    rg_content_range_t *out) {
    if (!out) return PROVEN_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    out->total = -1;

    proven_u8str_view_t h = proven_u8str_view_trim(header);
    if (!proven_u8str_view_starts_with_ascii_ci(h, PROVEN_LIT("bytes "))) {
        return PROVEN_ERR_INVALID_FORMAT;
    }
    proven_u8str_view_t rest = proven_u8str_view_trim_start(
        proven_u8str_view_slice(h, 6, h.size - 6));

    proven_size_t slash = proven_u8str_view_find(rest, 0, PROVEN_LIT("/"));
    if (slash == PROVEN_INDEX_NOT_FOUND || slash == 0 || slash + 1 >= rest.size) {
        return PROVEN_ERR_INVALID_FORMAT;
    }
    proven_u8str_view_t range_part = proven_u8str_view_trim(proven_u8str_view_slice(rest, 0, slash));
    proven_u8str_view_t total_part = proven_u8str_view_trim(
        proven_u8str_view_slice(rest, slash + 1, rest.size - (slash + 1)));

    if (!proven_u8str_view_eq(total_part, PROVEN_LIT("*"))) {
        proven_u64 tot_u = 0;
        if (proven_u8str_view_parse_u64(total_part, 10, nullptr, &tot_u) != PROVEN_OK ||
            tot_u > (proven_u64)INT64_MAX) {
            return PROVEN_ERR_INVALID_FORMAT;
        }
        out->total = (proven_i64)tot_u;
    }

    if (proven_u8str_view_eq(range_part, PROVEN_LIT("*"))) {
        out->is_unsatisfied = true;
        return PROVEN_OK;
    }

    proven_size_t dash = proven_u8str_view_find(range_part, 0, PROVEN_LIT("-"));
    if (dash == PROVEN_INDEX_NOT_FOUND || dash == 0 || dash + 1 >= range_part.size) {
        return PROVEN_ERR_INVALID_FORMAT;
    }
    proven_u8str_view_t start_s = proven_u8str_view_slice(range_part, 0, dash);
    proven_u8str_view_t end_s = proven_u8str_view_slice(
        range_part, dash + 1, range_part.size - (dash + 1));

    proven_u64 s_val = 0;
    proven_u64 e_val = 0;
    if (proven_u8str_view_parse_u64(start_s, 10, nullptr, &s_val) != PROVEN_OK ||
        proven_u8str_view_parse_u64(end_s, 10, nullptr, &e_val) != PROVEN_OK) {
        return PROVEN_ERR_INVALID_FORMAT;
    }
    if (s_val > e_val) return PROVEN_ERR_INVALID_FORMAT;
    if (out->total >= 0 && e_val >= (proven_u64)out->total) {
        return PROVEN_ERR_INVALID_FORMAT;
    }
    out->has_range = true;
    out->start = s_val;
    out->end = e_val;
    return PROVEN_OK;
}

rg_resume_action_t rg_resume_decide(
    int http_status,
    proven_u64 requested_offset,
    proven_i64 stored_total,
    proven_u8str_view_t content_range) {
    if (http_status == 200) {
        return RG_RESUME_RESTART;
    }
    if (http_status == 206) {
        rg_content_range_t cr = { 0 };
        if (rg_resume_parse_content_range(content_range, &cr) != PROVEN_OK || !cr.has_range) {
            return RG_RESUME_RETRY_NO_RANGE;
        }
        if (cr.start != requested_offset) {
            return RG_RESUME_RETRY_NO_RANGE;
        }
        if (stored_total >= 0 && cr.total != stored_total) {
            return RG_RESUME_RETRY_NO_RANGE;
        }
        return RG_RESUME_APPEND;
    }
    if (http_status == 416) {
        rg_content_range_t cr = { 0 };
        if (rg_resume_parse_content_range(content_range, &cr) == PROVEN_OK &&
            cr.is_unsatisfied && cr.total >= 0 &&
            (proven_u64)cr.total == requested_offset &&
            (stored_total < 0 || cr.total == stored_total)) {
            return RG_RESUME_COMPLETE;
        }
        return RG_RESUME_RETRY_NO_RANGE;
    }
    return RG_RESUME_FAIL;
}

proven_u32 rg_resume_retry_delay_ms(unsigned attempt) {
    switch (attempt) {
    case 0: return 2000;
    case 1: return 5000;
    case 2: return 10000;
    default: return 0;
    }
}
