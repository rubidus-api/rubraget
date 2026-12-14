/* SPDX-License-Identifier: MIT */
#include "rg_template.h"

#include "proven/bytes.h"

#include <string.h>

static bool rg_is_token_char(proven_byte_t c) {
    return proven_ascii_is_alnum(c) || c == '_';
}

static bool rg_parse_token_at(
    proven_u8str_view_t tmpl,
    proven_size_t pos,
    proven_size_t *out_end,
    proven_u8str_view_t *out_name) {
    if (!tmpl.ptr || pos >= tmpl.size || tmpl.ptr[pos] != '{') {
        return false;
    }
    proven_size_t i = pos + 1;
    while (i < tmpl.size && rg_is_token_char(tmpl.ptr[i])) {
        i++;
    }
    proven_size_t name_len = i - (pos + 1);
    if (name_len == 0 || name_len >= RG_TEMPLATE_MAX_NAME || i >= tmpl.size || tmpl.ptr[i] != '}') {
        return false;
    }
    *out_end = i + 1;
    *out_name = proven_u8str_view_slice(tmpl, pos + 1, name_len);
    return true;
}

proven_err_t rg_template_extract(
    proven_u8str_view_t tmpl,
    rg_template_tokens_t *out) {
    if (!out) return PROVEN_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    if (!tmpl.ptr || tmpl.size == 0) return PROVEN_OK;

    proven_size_t i = 0;
    while (i < tmpl.size) {
        proven_size_t next = 0;
        proven_u8str_view_t name = { 0 };
        if (rg_parse_token_at(tmpl, i, &next, &name)) {
            bool seen = false;
            for (proven_size_t k = 0; k < out->count; k++) {
                proven_u8str_view_t existing = proven_u8str_view_from_cstr(out->names[k]);
                if (proven_u8str_view_eq(existing, name)) {
                    seen = true;
                    break;
                }
            }
            if (!seen) {
                if (out->count >= RG_TEMPLATE_MAX_TOKENS) {
                    return PROVEN_ERR_OUT_OF_BOUNDS;
                }
                memcpy(out->names[out->count], name.ptr, name.size);
                out->names[out->count][name.size] = '\0';
                out->count++;
            }
            i = next;
        } else {
            i++;
        }
    }
    return PROVEN_OK;
}

proven_err_t rg_template_resolve(
    proven_u8str_view_t tmpl,
    const rg_template_binding_t *bindings,
    proven_size_t count,
    proven_allocator_t alloc,
    proven_u8str_t *out) {
    if (!out || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    *out = (proven_u8str_t){ 0 };

    proven_result_u8str_t res = proven_u8str_create(alloc, tmpl.size + 1);
    if (res.err != PROVEN_OK) return res.err;
    proven_u8str_t s = res.value;

    proven_size_t i = 0;
    proven_err_t err = PROVEN_OK;
    while (i < tmpl.size) {
        proven_size_t next = 0;
        proven_u8str_view_t name = { 0 };
        if (rg_parse_token_at(tmpl, i, &next, &name)) {
            proven_u8str_view_t val = { 0 };
            for (proven_size_t k = 0; k < count; k++) {
                if (bindings && proven_u8str_view_eq(bindings[k].name, name)) {
                    val = bindings[k].value;
                    break;
                }
            }
            if (val.size > 0 && val.ptr) {
                err = proven_u8str_append_grow(alloc, &s, val);
                if (err != PROVEN_OK) break;
            }
            i = next;
        } else {
            err = proven_u8str_append_byte(alloc, &s, tmpl.ptr[i]);
            if (err != PROVEN_OK) break;
            i++;
        }
    }

    if (err != PROVEN_OK) {
        proven_u8str_destroy(alloc, &s);
        return err;
    }
    *out = s;
    return PROVEN_OK;
}

proven_err_t rg_template_resolve_positional(
    proven_u8str_view_t tmpl,
    const proven_u8str_view_t *vals,
    proven_size_t val_count,
    proven_allocator_t alloc,
    proven_u8str_t *out) {
    if (!out || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    rg_template_tokens_t tokens = { 0 };
    proven_err_t err = rg_template_extract(tmpl, &tokens);
    if (err != PROVEN_OK) return err;

    rg_template_binding_t bindings[RG_TEMPLATE_MAX_TOKENS] = { 0 };
    proven_size_t n = tokens.count < val_count ? tokens.count : val_count;
    for (proven_size_t i = 0; i < n; i++) {
        bindings[i].name = proven_u8str_view_from_cstr(tokens.names[i]);
        bindings[i].value = vals ? vals[i] : (proven_u8str_view_t){ 0 };
    }
    return rg_template_resolve(tmpl, bindings, n, alloc, out);
}
