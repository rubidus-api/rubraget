/* SPDX-License-Identifier: MIT */
#include "rg_http_util.h"

#include "proven/bytes.h"
#include "proven/url.h"

static bool rg_find_userinfo_span(
    proven_u8str_view_t url,
    proven_size_t *out_start,
    proven_size_t *out_end) {
    if (!url.ptr || url.size == 0) return false;
    proven_size_t scheme_sep = proven_u8str_view_find(url, 0, PROVEN_LIT("://"));
    if (scheme_sep == PROVEN_INDEX_NOT_FOUND) return false;

    proven_size_t auth_start = scheme_sep + 3;
    proven_size_t auth_end = url.size;
    for (proven_size_t i = auth_start; i < url.size; i++) {
        proven_byte_t c = url.ptr[i];
        if (c == '/' || c == '?' || c == '#') {
            auth_end = i;
            break;
        }
    }
    proven_size_t at_pos = PROVEN_INDEX_NOT_FOUND;
    for (proven_size_t i = auth_start; i < auth_end; i++) {
        if (url.ptr[i] == '@') {
            at_pos = i;
        }
    }
    if (at_pos == PROVEN_INDEX_NOT_FOUND) return false;
    *out_start = auth_start;
    *out_end = at_pos;
    return true;
}

static proven_err_t rg_rewrite_userinfo(
    proven_u8str_view_t url,
    bool mask_only,
    proven_allocator_t alloc,
    proven_u8str_t *out) {
    if (!out || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    *out = (proven_u8str_t){ 0 };

    proven_size_t ui_start = 0;
    proven_size_t ui_end = 0;
    if (!rg_find_userinfo_span(url, &ui_start, &ui_end)) {
        proven_result_u8str_t r = proven_u8str_create_from_view(alloc, url);
        if (r.err != PROVEN_OK) return r.err;
        *out = r.value;
        return PROVEN_OK;
    }

    proven_u8str_view_t ui = proven_u8str_view_slice(url, ui_start, ui_end - ui_start);
    proven_size_t colon = proven_u8str_view_find(ui, 0, PROVEN_LIT(":"));

    proven_result_u8str_t res = proven_u8str_create(alloc, url.size + 4);
    if (res.err != PROVEN_OK) return res.err;
    proven_u8str_t s = res.value;

    proven_err_t err = proven_u8str_append_grow(alloc, &s, proven_u8str_view_slice(url, 0, ui_start));
    if (err == PROVEN_OK) {
        if (colon != PROVEN_INDEX_NOT_FOUND) {
            err = proven_u8str_append_grow(alloc, &s, proven_u8str_view_slice(ui, 0, colon));
            if (err == PROVEN_OK && mask_only) {
                err = proven_u8str_append_grow(alloc, &s, PROVEN_LIT(":***"));
            }
        } else if (mask_only && ui.size > 0) {
            err = proven_u8str_append_grow(alloc, &s, PROVEN_LIT("***"));
        } else {
            err = proven_u8str_append_grow(alloc, &s, ui);
        }
    }
    if (err == PROVEN_OK) {
        err = proven_u8str_append_grow(alloc, &s, proven_u8str_view_slice(url, ui_end, url.size - ui_end));
    }
    if (err != PROVEN_OK) {
        proven_u8str_destroy(alloc, &s);
        return err;
    }
    *out = s;
    return PROVEN_OK;
}

proven_err_t rg_url_mask_credentials(
    proven_u8str_view_t url,
    proven_allocator_t alloc,
    proven_u8str_t *out) {
    return rg_rewrite_userinfo(url, true, alloc, out);
}

proven_err_t rg_url_strip_password(
    proven_u8str_view_t url,
    proven_allocator_t alloc,
    proven_u8str_t *out) {
    return rg_rewrite_userinfo(url, false, alloc, out);
}

bool rg_url_same_origin(proven_u8str_view_t a, proven_u8str_view_t b) {
    proven_url_t ua = { 0 };
    proven_url_t ub = { 0 };
    if (proven_url_parse(a, &ua) != PROVEN_OK || proven_url_parse(b, &ub) != PROVEN_OK) {
        return false;
    }
    if (!proven_u8str_view_eq_ascii_ci(ua.scheme, ub.scheme)) return false;
    if (ua.host_is_ipv6 != ub.host_is_ipv6) return false;
    if (!proven_u8str_view_eq_ascii_ci(ua.host, ub.host)) return false;

    proven_u16 pa = proven_url_effective_port(&ua);
    proven_u16 pb = proven_url_effective_port(&ub);
    if (pa == 0 && pb == 0) {
        return ua.has_port == ub.has_port && ua.port == ub.port;
    }
    return pa == pb;
}

static proven_err_t rg_append_lower(
    proven_allocator_t alloc,
    proven_u8str_t *s,
    proven_u8str_view_t v) {
    for (proven_size_t i = 0; i < v.size; i++) {
        proven_err_t err = proven_u8str_append_byte(alloc, s, proven_ascii_lower(v.ptr[i]));
        if (err != PROVEN_OK) return err;
    }
    return PROVEN_OK;
}

proven_err_t rg_url_origin_string(
    proven_u8str_view_t url,
    proven_allocator_t alloc,
    proven_u8str_t *out) {
    if (!out || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    *out = (proven_u8str_t){ 0 };

    proven_url_t u = { 0 };
    proven_err_t err = proven_url_parse(url, &u);
    if (err != PROVEN_OK) return err;

    proven_result_u8str_t res = proven_u8str_create(alloc, u.scheme.size + u.host.size + 16);
    if (res.err != PROVEN_OK) return res.err;
    proven_u8str_t s = res.value;

    err = rg_append_lower(alloc, &s, u.scheme);
    if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &s, PROVEN_LIT("://"));
    if (err == PROVEN_OK && u.host_is_ipv6) err = proven_u8str_append_byte(alloc, &s, '[');
    if (err == PROVEN_OK) err = rg_append_lower(alloc, &s, u.host);
    if (err == PROVEN_OK && u.host_is_ipv6) err = proven_u8str_append_byte(alloc, &s, ']');

    proven_u16 eff = proven_url_effective_port(&u);
    proven_u16 def = proven_url_default_port(u.scheme);
    if (err == PROVEN_OK && eff != 0 && eff != def) {
        err = proven_u8str_append_byte(alloc, &s, ':');
        if (err == PROVEN_OK) {
            char buf[8];
            proven_u16 p = eff;
            int n = 0;
            do {
                buf[n++] = (char)('0' + (p % 10));
                p /= 10;
            } while (p > 0);
            for (int k = n - 1; k >= 0 && err == PROVEN_OK; k--) {
                err = proven_u8str_append_byte(alloc, &s, (proven_byte_t)buf[k]);
            }
        }
    }

    if (err != PROVEN_OK) {
        proven_u8str_destroy(alloc, &s);
        return err;
    }
    *out = s;
    return PROVEN_OK;
}

bool rg_redirect_is_https_downgrade(
    proven_u8str_view_t from_url,
    proven_u8str_view_t to_url) {
    proven_url_t uf = { 0 };
    proven_url_t ut = { 0 };
    if (proven_url_parse(from_url, &uf) != PROVEN_OK || proven_url_parse(to_url, &ut) != PROVEN_OK) {
        return false;
    }
    return proven_url_scheme_is(&uf, PROVEN_LIT("https")) &&
           proven_url_scheme_is(&ut, PROVEN_LIT("http"));
}

proven_err_t rg_http_validate_head_limits(
    proven_size_t line_len,
    proven_size_t header_lines,
    proven_size_t total_head_bytes) {
    if (line_len > RG_HTTP_MAX_LINE_BYTES ||
        header_lines > RG_HTTP_MAX_HEADER_LINES ||
        total_head_bytes > RG_HTTP_MAX_HEAD_BYTES) {
        return PROVEN_ERR_OUT_OF_BOUNDS;
    }
    return PROVEN_OK;
}

proven_err_t rg_http_parse_chunk_size(
    proven_u8str_view_t line,
    proven_u64 *out_size) {
    if (!out_size) return PROVEN_ERR_INVALID_ARG;
    proven_u8str_view_t trimmed = proven_u8str_view_trim(line);
    if (trimmed.size == 0) return PROVEN_ERR_INVALID_FORMAT;

    proven_size_t semi = proven_u8str_view_find(trimmed, 0, PROVEN_LIT(";"));
    if (semi != PROVEN_INDEX_NOT_FOUND) {
        trimmed = proven_u8str_view_trim(proven_u8str_view_slice(trimmed, 0, semi));
    }
    if (trimmed.size == 0 || trimmed.ptr[0] == '-') {
        return PROVEN_ERR_INVALID_FORMAT;
    }
    return proven_u8str_view_parse_u64(trimmed, 16, nullptr, out_size);
}
