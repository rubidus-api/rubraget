/* SPDX-License-Identifier: MIT */
#include "rg_index_match.h"

#include "rg_version.h"

#include "proven/bytes.h"
#include "proven/url.h"

#include <string.h>

static bool rg_is_tok_char(proven_byte_t c) {
    return proven_ascii_is_alnum(c) || c == '_';
}

static bool rg_is_version_body_char(proven_byte_t c) {
    return proven_ascii_is_alnum(c) || c == '.' || c == '_';
}

static bool rg_is_star_char(proven_byte_t c) {
    if (c == '/' || proven_ascii_is_space(c)) return false;
    return c != '"' && c != '\'' && c != '<' && c != '>' && c != '?' && c != '#';
}

static bool rg_is_url_end(proven_byte_t c) {
    if (proven_ascii_is_space(c)) return true;
    return c == '"' || c == '\'' || c == '<' || c == '>' ||
           c == ')' || c == ']' || c == ',' || c == ';';
}

proven_err_t rg_pattern_compile(
    proven_u8str_view_t pattern,
    rg_url_pattern_t *out) {
    if (!out) return PROVEN_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    proven_u8str_view_t trimmed = proven_u8str_view_trim(pattern);
    if (trimmed.size == 0 || !trimmed.ptr) return PROVEN_ERR_INVALID_ARG;
    out->source = trimmed;

    proven_u8str_view_t tok_names[RG_PATTERN_MAX_TOKENS] = { 0 };
    proven_size_t i = 0;
    proven_size_t lit_start = 0;

    while (i < trimmed.size) {
        if (trimmed.ptr[i] == '*') {
            if (i > lit_start) {
                if (out->seg_count >= RG_PATTERN_MAX_SEGS) return PROVEN_ERR_OUT_OF_BOUNDS;
                out->segs[out->seg_count++] = (rg_pat_seg_t){
                    .kind = RG_PAT_LIT,
                    .lit = proven_u8str_view_slice(trimmed, lit_start, i - lit_start),
                };
            }
            if (out->seg_count >= RG_PATTERN_MAX_SEGS) return PROVEN_ERR_OUT_OF_BOUNDS;
            out->segs[out->seg_count++] = (rg_pat_seg_t){ .kind = RG_PAT_STAR };
            i++;
            lit_start = i;
            continue;
        }
        if (trimmed.ptr[i] == '{') {
            proven_size_t j = i + 1;
            while (j < trimmed.size && rg_is_tok_char(trimmed.ptr[j])) j++;
            if (j > i + 1 && j < trimmed.size && trimmed.ptr[j] == '}') {
                proven_u8str_view_t name = proven_u8str_view_slice(trimmed, i + 1, j - (i + 1));
                proven_size_t tidx = RG_PATTERN_MAX_TOKENS;
                for (proven_size_t k = 0; k < out->token_count; k++) {
                    if (proven_u8str_view_eq(tok_names[k], name)) {
                        tidx = k;
                        break;
                    }
                }
                if (tidx == RG_PATTERN_MAX_TOKENS) {
                    if (out->token_count >= RG_PATTERN_MAX_TOKENS) return PROVEN_ERR_OUT_OF_BOUNDS;
                    tidx = out->token_count;
                    tok_names[out->token_count++] = name;
                }
                if (i > lit_start) {
                    if (out->seg_count >= RG_PATTERN_MAX_SEGS) return PROVEN_ERR_OUT_OF_BOUNDS;
                    out->segs[out->seg_count++] = (rg_pat_seg_t){
                        .kind = RG_PAT_LIT,
                        .lit = proven_u8str_view_slice(trimmed, lit_start, i - lit_start),
                    };
                }
                if (out->seg_count >= RG_PATTERN_MAX_SEGS) return PROVEN_ERR_OUT_OF_BOUNDS;
                out->segs[out->seg_count++] = (rg_pat_seg_t){
                    .kind = RG_PAT_TOKEN,
                    .token_idx = tidx,
                };
                i = j + 1;
                lit_start = i;
                continue;
            }
        }
        i++;
    }
    if (i > lit_start) {
        if (out->seg_count >= RG_PATTERN_MAX_SEGS) return PROVEN_ERR_OUT_OF_BOUNDS;
        out->segs[out->seg_count++] = (rg_pat_seg_t){
            .kind = RG_PAT_LIT,
            .lit = proven_u8str_view_slice(trimmed, lit_start, i - lit_start),
        };
    }
    return PROVEN_OK;
}

typedef struct {
    proven_u8str_view_t caps[RG_PATTERN_MAX_TOKENS];
    bool has_cap[RG_PATTERN_MAX_TOKENS];
    proven_size_t steps;
} rg_match_ctx_t;

static bool rg_match_rec(
    const rg_url_pattern_t *pat,
    proven_size_t si,
    proven_u8str_view_t cand,
    proven_size_t ci,
    rg_match_ctx_t *ctx) {
    if (ctx->steps++ > 8192) return false;
    if (si == pat->seg_count) return ci == cand.size;

    const rg_pat_seg_t *seg = &pat->segs[si];
    if (seg->kind == RG_PAT_LIT) {
        if (ci + seg->lit.size > cand.size) return false;
        if (memcmp(cand.ptr + ci, seg->lit.ptr, seg->lit.size) != 0) return false;
        return rg_match_rec(pat, si + 1, cand, ci + seg->lit.size, ctx);
    }
    if (seg->kind == RG_PAT_STAR) {
        proven_size_t max_len = 0;
        while (ci + max_len < cand.size && rg_is_star_char(cand.ptr[ci + max_len])) {
            max_len++;
        }
        for (proven_size_t len = max_len + 1; len > 0; len--) {
            if (rg_match_rec(pat, si + 1, cand, ci + (len - 1), ctx)) return true;
        }
        return false;
    }

    proven_size_t idx = seg->token_idx;
    if (ctx->has_cap[idx]) {
        proven_u8str_view_t prev = ctx->caps[idx];
        if (ci + prev.size > cand.size) return false;
        if (memcmp(cand.ptr + ci, prev.ptr, prev.size) != 0) return false;
        return rg_match_rec(pat, si + 1, cand, ci + prev.size, ctx);
    }

    if (ci >= cand.size || !proven_ascii_is_digit(cand.ptr[ci])) return false;
    proven_size_t max_len = 1;
    while (ci + max_len < cand.size && rg_is_version_body_char(cand.ptr[ci + max_len])) {
        max_len++;
    }
    for (proven_size_t len = max_len; len >= 1; len--) {
        ctx->caps[idx] = proven_u8str_view_slice(cand, ci, len);
        ctx->has_cap[idx] = true;
        if (rg_match_rec(pat, si + 1, cand, ci + len, ctx)) return true;
    }
    ctx->has_cap[idx] = false;
    ctx->caps[idx] = (proven_u8str_view_t){ 0 };
    return false;
}

bool rg_pattern_match(
    const rg_url_pattern_t *pat,
    proven_u8str_view_t candidate,
    proven_u8str_view_t *out_version) {
    if (out_version) *out_version = (proven_u8str_view_t){ 0 };
    if (!pat || pat->seg_count == 0 || !candidate.ptr || candidate.size == 0) return false;

    rg_match_ctx_t ctx = { 0 };
    if (!rg_match_rec(pat, 0, candidate, 0, &ctx)) return false;
    if (out_version && pat->token_count > 0 && ctx.has_cap[0]) {
        *out_version = ctx.caps[0];
    }
    return true;
}

static proven_err_t rg_normalize_index_page(
    proven_u8str_view_t page,
    proven_allocator_t alloc,
    proven_u8str_t *out) {
    proven_result_u8str_t res = proven_u8str_create(alloc, page.size + 1);
    if (res.err != PROVEN_OK) return res.err;
    proven_u8str_t s = res.value;

    proven_err_t err = PROVEN_OK;
    proven_size_t i = 0;
    while (i < page.size) {
        if (i + 1 < page.size && page.ptr[i] == '\\' && page.ptr[i + 1] == '/') {
            err = proven_u8str_append_byte(alloc, &s, '/');
            i += 2;
        } else if (i + 5 <= page.size &&
                   proven_u8str_view_eq_ascii_ci(
                       proven_u8str_view_slice(page, i, 5), PROVEN_LIT("&amp;"))) {
            err = proven_u8str_append_byte(alloc, &s, '&');
            i += 5;
        } else {
            err = proven_u8str_append_byte(alloc, &s, page.ptr[i]);
            i++;
        }
        if (err != PROVEN_OK) break;
    }
    if (err != PROVEN_OK) {
        proven_u8str_destroy(alloc, &s);
        return err;
    }
    *out = s;
    return PROVEN_OK;
}

typedef struct {
    bool has_best;
    proven_u8str_t best_url;
    proven_u8str_t best_version;
} rg_best_tracker_t;

static proven_err_t rg_consider_candidate(
    const rg_url_pattern_t *pat,
    proven_u8str_view_t cand_url,
    proven_allocator_t alloc,
    rg_best_tracker_t *tracker) {
    proven_u8str_view_t ver = { 0 };
    if (!rg_pattern_match(pat, cand_url, &ver)) return PROVEN_OK;

    if (!tracker->has_best ||
        rg_natural_compare(cand_url, proven_u8str_as_view(&tracker->best_url)) > 0) {
        proven_result_u8str_t nu = proven_u8str_create_from_view(alloc, cand_url);
        if (nu.err != PROVEN_OK) return nu.err;
        proven_result_u8str_t nv = proven_u8str_create_from_view(alloc, ver);
        if (nv.err != PROVEN_OK) {
            proven_u8str_destroy(alloc, &nu.value);
            return nv.err;
        }
        if (tracker->has_best) {
            proven_u8str_destroy(alloc, &tracker->best_url);
            proven_u8str_destroy(alloc, &tracker->best_version);
        }
        tracker->best_url = nu.value;
        tracker->best_version = nv.value;
        tracker->has_best = true;
    }
    return PROVEN_OK;
}

static proven_err_t rg_scan_running_urls(
    const rg_url_pattern_t *pat,
    proven_u8str_view_t text,
    proven_allocator_t alloc,
    rg_best_tracker_t *tracker) {
    proven_size_t i = 0;
    while (i + 7 <= text.size) {
        bool is_http = proven_u8str_view_starts_with_ascii_ci(
            proven_u8str_view_slice(text, i, text.size - i), PROVEN_LIT("http://"));
        bool is_https = !is_http && proven_u8str_view_starts_with_ascii_ci(
            proven_u8str_view_slice(text, i, text.size - i), PROVEN_LIT("https://"));
        if (!is_http && !is_https) {
            i++;
            continue;
        }
        if (i > 0 && (proven_ascii_is_alnum(text.ptr[i - 1]) || text.ptr[i - 1] == '_')) {
            i++;
            continue;
        }
        proven_size_t end = i + (is_https ? 8 : 7);
        while (end < text.size && !rg_is_url_end(text.ptr[end])) {
            end++;
        }
        proven_err_t err = rg_consider_candidate(
            pat, proven_u8str_view_slice(text, i, end - i), alloc, tracker);
        if (err != PROVEN_OK) return err;
        i = end;
    }
    return PROVEN_OK;
}

static proven_err_t rg_scan_html_links(
    const rg_url_pattern_t *pat,
    proven_u8str_view_t text,
    proven_u8str_view_t page_url,
    proven_allocator_t alloc,
    rg_best_tracker_t *tracker) {
    proven_size_t scratch_cap = page_url.size + 4096;
    proven_result_mem_mut_t buf_res = alloc.alloc_fn(alloc.ctx, scratch_cap, alignof(proven_byte_t));
    if (buf_res.err != PROVEN_OK) return buf_res.err;
    proven_mem_mut_t scratch = buf_res.value;

    proven_err_t err = PROVEN_OK;
    proven_size_t i = 0;
    while (i + 4 <= text.size) {
        proven_size_t attr_len = 0;
        if (i + 4 <= text.size &&
            proven_u8str_view_eq_ascii_ci(proven_u8str_view_slice(text, i, 4), PROVEN_LIT("href"))) {
            attr_len = 4;
        } else if (i + 3 <= text.size &&
                   proven_u8str_view_eq_ascii_ci(proven_u8str_view_slice(text, i, 3), PROVEN_LIT("src"))) {
            attr_len = 3;
        } else {
            i++;
            continue;
        }
        if (i > 0 && (proven_ascii_is_alnum(text.ptr[i - 1]) || text.ptr[i - 1] == '_')) {
            i++;
            continue;
        }
        proven_size_t p = i + attr_len;
        while (p < text.size && proven_ascii_is_space(text.ptr[p])) p++;
        if (p >= text.size || text.ptr[p] != '=') {
            i += attr_len;
            continue;
        }
        p++;
        while (p < text.size && proven_ascii_is_space(text.ptr[p])) p++;
        if (p >= text.size) break;

        proven_u8str_view_t raw_href = { 0 };
        if (text.ptr[p] == '"' || text.ptr[p] == '\'') {
            proven_byte_t q = text.ptr[p++];
            proven_size_t start = p;
            while (p < text.size && text.ptr[p] != q) p++;
            raw_href = proven_u8str_view_slice(text, start, p - start);
            if (p < text.size) p++;
        } else {
            proven_size_t start = p;
            while (p < text.size && !proven_ascii_is_space(text.ptr[p]) && text.ptr[p] != '>') {
                p++;
            }
            raw_href = proven_u8str_view_slice(text, start, p - start);
        }
        raw_href = proven_u8str_view_trim(raw_href);
        if (raw_href.size > 0) {
            if (page_url.size > 0) {
                proven_size_t need = page_url.size + raw_href.size + 2;
                if (need <= scratch.size) {
                    proven_size_t written = 0;
                    if (proven_url_resolve(page_url, raw_href, scratch, &written) == PROVEN_OK) {
                        err = rg_consider_candidate(
                            pat, proven_u8str_view_from_bytes(scratch.ptr, written), alloc, tracker);
                    }
                }
            } else {
                err = rg_consider_candidate(pat, raw_href, alloc, tracker);
            }
            if (err != PROVEN_OK) break;
        }
        i = p;
    }

    alloc.free_fn(alloc.ctx, scratch.ptr);
    return err;
}

proven_err_t rg_index_find_latest(
    proven_u8str_view_t page,
    proven_u8str_view_t page_url,
    proven_u8str_view_t url_pattern,
    proven_allocator_t alloc,
    rg_index_match_t *out) {
    if (!out || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    *out = (rg_index_match_t){ 0 };
    if (page.size > RG_INDEX_MAX_PAGE_BYTES) return PROVEN_ERR_OUT_OF_BOUNDS;

    rg_url_pattern_t pat = { 0 };
    proven_err_t err = rg_pattern_compile(url_pattern, &pat);
    if (err != PROVEN_OK) return err;
    if (page.size == 0 || !page.ptr) return PROVEN_OK;

    proven_u8str_t norm = { 0 };
    err = rg_normalize_index_page(page, alloc, &norm);
    if (err != PROVEN_OK) return err;

    rg_best_tracker_t tracker = { 0 };
    proven_u8str_view_t norm_view = proven_u8str_as_view(&norm);

    err = rg_scan_running_urls(&pat, norm_view, alloc, &tracker);
    if (err == PROVEN_OK) {
        err = rg_scan_html_links(&pat, norm_view, page_url, alloc, &tracker);
    }

    proven_u8str_destroy(alloc, &norm);

    if (err != PROVEN_OK) {
        if (tracker.has_best) {
            proven_u8str_destroy(alloc, &tracker.best_url);
            proven_u8str_destroy(alloc, &tracker.best_version);
        }
        return err;
    }

    if (tracker.has_best) {
        out->found = true;
        out->url = tracker.best_url;
        out->version = tracker.best_version;
    }
    return PROVEN_OK;
}

void rg_index_match_destroy(proven_allocator_t alloc, rg_index_match_t *m) {
    if (!m || !proven_alloc_is_valid(alloc)) return;
    proven_u8str_destroy(alloc, &m->url);
    proven_u8str_destroy(alloc, &m->version);
    *m = (rg_index_match_t){ 0 };
}

bool rg_index_is_github_rate_limited(
    proven_u8str_view_t page_url,
    int http_status) {
    if (http_status != 403 && http_status != 429) return false;
    proven_u8str_view_t u = proven_u8str_view_trim(page_url);
    return proven_u8str_view_starts_with_ascii_ci(u, PROVEN_LIT("https://api.github.com/")) ||
           proven_u8str_view_starts_with_ascii_ci(u, PROVEN_LIT("http://api.github.com/"));
}
