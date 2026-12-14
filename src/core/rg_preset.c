/* SPDX-License-Identifier: MIT */
#include "rg_preset.h"

#include "proven/bytes.h"

#include <string.h>

void rg_preset_init(rg_preset_t *p) {
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->last_size = -1;
    p->auto_install_override = -1;
}

void rg_preset_destroy(proven_allocator_t alloc, rg_preset_t *p) {
    if (!p || !proven_alloc_is_valid(alloc)) return;
    proven_u8str_destroy(alloc, &p->name);
    proven_u8str_destroy(alloc, &p->url);
    proven_u8str_destroy(alloc, &p->index);
    proven_u8str_destroy(alloc, &p->upgrade_code);
    proven_u8str_destroy(alloc, &p->product_name);
    proven_u8str_destroy(alloc, &p->exe_path);
    proven_u8str_destroy(alloc, &p->expected_checksum);
    proven_u8str_destroy(alloc, &p->last_filename);
    proven_u8str_destroy(alloc, &p->last_version);
    proven_u8str_destroy(alloc, &p->last_sha256);
    proven_u8str_destroy(alloc, &p->last_sig);
    proven_u8str_destroy(alloc, &p->last_author);
    rg_preset_init(p);
}

static proven_err_t rg_dup_str(
    proven_allocator_t alloc,
    proven_u8str_t *dst,
    const proven_u8str_t *src) {
    proven_u8str_view_t v = proven_u8str_as_view(src);
    if (v.size == 0) return PROVEN_OK;
    proven_result_u8str_t r = proven_u8str_create_from_view(alloc, v);
    if (r.err != PROVEN_OK) return r.err;
    *dst = r.value;
    return PROVEN_OK;
}

static proven_err_t rg_dup_view(
    proven_allocator_t alloc,
    proven_u8str_t *dst,
    proven_u8str_view_t v) {
    if (v.size == 0) return PROVEN_OK;
    proven_result_u8str_t r = proven_u8str_create_from_view(alloc, v);
    if (r.err != PROVEN_OK) return r.err;
    *dst = r.value;
    return PROVEN_OK;
}

proven_err_t rg_preset_copy(
    proven_allocator_t alloc,
    rg_preset_t *dst,
    const rg_preset_t *src) {
    if (!dst || !src || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    rg_preset_init(dst);

    proven_err_t err = rg_dup_str(alloc, &dst->name, &src->name);
    if (err == PROVEN_OK) err = rg_dup_str(alloc, &dst->url, &src->url);
    if (err == PROVEN_OK) err = rg_dup_str(alloc, &dst->index, &src->index);
    if (err == PROVEN_OK) err = rg_dup_str(alloc, &dst->upgrade_code, &src->upgrade_code);
    if (err == PROVEN_OK) err = rg_dup_str(alloc, &dst->product_name, &src->product_name);
    if (err == PROVEN_OK) err = rg_dup_str(alloc, &dst->exe_path, &src->exe_path);
    if (err == PROVEN_OK) err = rg_dup_str(alloc, &dst->expected_checksum, &src->expected_checksum);
    if (err == PROVEN_OK) err = rg_dup_str(alloc, &dst->last_filename, &src->last_filename);
    if (err == PROVEN_OK) err = rg_dup_str(alloc, &dst->last_version, &src->last_version);
    if (err == PROVEN_OK) err = rg_dup_str(alloc, &dst->last_sha256, &src->last_sha256);
    if (err == PROVEN_OK) err = rg_dup_str(alloc, &dst->last_sig, &src->last_sig);
    if (err == PROVEN_OK) err = rg_dup_str(alloc, &dst->last_author, &src->last_author);
    if (err != PROVEN_OK) {
        rg_preset_destroy(alloc, dst);
        return err;
    }
    dst->last_size = src->last_size;
    dst->last_downloaded_at = src->last_downloaded_at;
    dst->auto_install_override = src->auto_install_override;
    dst->is_builtin = src->is_builtin;
    return PROVEN_OK;
}

void rg_preset_list_init(rg_preset_list_t *list) {
    if (!list) return;
    memset(list, 0, sizeof(*list));
}

void rg_preset_list_destroy(proven_allocator_t alloc, rg_preset_list_t *list) {
    if (!list || !proven_alloc_is_valid(alloc)) return;
    for (proven_size_t i = 0; i < list->count; i++) {
        rg_preset_destroy(alloc, &list->items[i]);
    }
    if (list->items) {
        alloc.free_fn(alloc.ctx, list->items);
    }
    rg_preset_list_init(list);
}

proven_err_t rg_preset_list_push_copy(
    proven_allocator_t alloc,
    rg_preset_list_t *list,
    const rg_preset_t *src) {
    if (!list || !src || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    if (list->count == list->cap) {
        proven_size_t new_cap = list->cap == 0 ? 8 : list->cap * 2;
        if (new_cap < list->cap) return PROVEN_ERR_OVERFLOW;
        proven_size_t old_bytes = 0;
        proven_size_t new_bytes = 0;
        if (PROVEN_CKD_MUL(&old_bytes, list->cap, sizeof(rg_preset_t)) ||
            PROVEN_CKD_MUL(&new_bytes, new_cap, sizeof(rg_preset_t))) {
            return PROVEN_ERR_OVERFLOW;
        }
        proven_result_mem_mut_t mr = list->items
            ? alloc.realloc_fn(alloc.ctx, list->items, old_bytes, new_bytes, alignof(rg_preset_t))
            : alloc.alloc_fn(alloc.ctx, new_bytes, alignof(rg_preset_t));
        if (mr.err != PROVEN_OK) return mr.err;
        list->items = (rg_preset_t *)mr.value.ptr;
        list->cap = new_cap;
    }
    proven_err_t err = rg_preset_copy(alloc, &list->items[list->count], src);
    if (err != PROVEN_OK) return err;
    list->count++;
    return PROVEN_OK;
}

typedef struct {
    const char *name;
    const char *repo;
    const char *url;
    const char *upgrade_code;
    const char *product_name;
} rg_builtin_def_t;

static const rg_builtin_def_t g_builtins[] = {
    {
        "RubraGet",
        "rubraget",
        "https://github.com/rubidus-api/rubraget/releases/download/v{1}/rubraget-{1}.msi",
        "{8A4F2C1E-6B9D-4E3A-9C7B-2F5E1D8A4C60}",
        "RubraGet",
    },
    {
        "RubraView",
        "rubraview",
        "https://github.com/rubidus-api/rubraview/releases/download/v{1}/rubraview-v{1}.msi",
        "{C3CBE9C7-8E3F-4E2D-9E98-A28BD69E5714}",
        "Rubraview",
    },
    {
        "RubraKey",
        "rubrakey",
        "https://github.com/rubidus-api/rubrakey/releases/download/v{1}/rubrakey-{1}.msi",
        "",
        "RubraKey",
    },
    {
        "RubraBox",
        "rubrabox",
        "https://github.com/rubidus-api/rubrabox/releases/download/v{1}/rubrabox-*{1}*.msi",
        "",
        "RubraBox",
    },
    {
        "RubraSpice",
        "rubraspice",
        "https://github.com/rubidus-api/rubraspice/releases/download/v{1}/rubraspice-*{1}*.msi",
        "",
        "RubraSpice",
    },
    {
        "RubraPack",
        "rubrapack",
        "https://github.com/rubidus-api/rubrapack/releases/download/v{1}/rubrapack-*{1}*.msi",
        "",
        "RubraPack",
    },
};

proven_err_t rg_preset_load_defaults(
    proven_allocator_t alloc,
    rg_preset_list_t *out) {
    if (!out || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    rg_preset_list_init(out);

    for (proven_size_t i = 0; i < sizeof(g_builtins) / sizeof(g_builtins[0]); i++) {
        rg_preset_t p = { 0 };
        rg_preset_init(&p);
        p.is_builtin = true;

        proven_result_u8str_t idx_res = proven_u8str_create(alloc, 96);
        if (idx_res.err != PROVEN_OK) {
            rg_preset_list_destroy(alloc, out);
            return idx_res.err;
        }
        proven_u8str_t idx = idx_res.value;
        proven_err_t err = proven_u8str_append_grow(alloc, &idx, PROVEN_LIT("https://api.github.com/repos/rubidus-api/"));
        if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &idx, proven_u8str_view_from_cstr(g_builtins[i].repo));
        if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &idx, PROVEN_LIT("/releases?per_page=20"));
        if (err == PROVEN_OK) err = rg_dup_view(alloc, &p.name, proven_u8str_view_from_cstr(g_builtins[i].name));
        if (err == PROVEN_OK) err = rg_dup_view(alloc, &p.url, proven_u8str_view_from_cstr(g_builtins[i].url));
        if (err == PROVEN_OK) {
            p.index = idx;
            idx = (proven_u8str_t){ 0 };
        }
        if (err == PROVEN_OK) err = rg_dup_view(alloc, &p.upgrade_code, proven_u8str_view_from_cstr(g_builtins[i].upgrade_code));
        if (err == PROVEN_OK) err = rg_dup_view(alloc, &p.product_name, proven_u8str_view_from_cstr(g_builtins[i].product_name));
        if (err == PROVEN_OK) err = rg_preset_list_push_copy(alloc, out, &p);

        proven_u8str_destroy(alloc, &idx);
        rg_preset_destroy(alloc, &p);
        if (err != PROVEN_OK) {
            rg_preset_list_destroy(alloc, out);
            return err;
        }
    }
    return PROVEN_OK;
}

static bool rg_is_builtin_preset_url(proven_u8str_view_t url) {
    if (!proven_u8str_view_starts_with_ascii_ci(url, PROVEN_LIT("https://github.com/rubidus-api/"))) {
        return false;
    }
    if (!proven_u8str_view_contains(url, PROVEN_LIT("{1}"))) return false;
    for (proven_size_t i = 0; i < sizeof(g_builtins) / sizeof(g_builtins[0]); i++) {
        proven_u8str_view_t repo = proven_u8str_view_from_cstr(g_builtins[i].repo);
        proven_u8str_view_t after = proven_u8str_view_slice(
            url, sizeof("https://github.com/rubidus-api/") - 1,
            url.size - (sizeof("https://github.com/rubidus-api/") - 1));
        if (proven_u8str_view_starts_with_ascii_ci(after, repo) &&
            after.size > repo.size && after.ptr[repo.size] == '/') {
            return true;
        }
    }
    return false;
}

static proven_err_t rg_copy_history_if_present(
    proven_allocator_t alloc,
    rg_preset_t *dst,
    const rg_preset_t *src) {
    proven_err_t err = PROVEN_OK;
    if (proven_u8str_as_view(&src->expected_checksum).size > 0) {
        proven_u8str_destroy(alloc, &dst->expected_checksum);
        err = rg_dup_str(alloc, &dst->expected_checksum, &src->expected_checksum);
    }
    if (err == PROVEN_OK && proven_u8str_as_view(&src->exe_path).size > 0) {
        proven_u8str_destroy(alloc, &dst->exe_path);
        err = rg_dup_str(alloc, &dst->exe_path, &src->exe_path);
    }
    if (err == PROVEN_OK && proven_u8str_as_view(&src->last_filename).size > 0) {
        err = rg_dup_str(alloc, &dst->last_filename, &src->last_filename);
    }
    if (err == PROVEN_OK && proven_u8str_as_view(&src->last_version).size > 0) {
        err = rg_dup_str(alloc, &dst->last_version, &src->last_version);
    }
    if (err == PROVEN_OK && proven_u8str_as_view(&src->last_sha256).size > 0) {
        err = rg_dup_str(alloc, &dst->last_sha256, &src->last_sha256);
    }
    if (err == PROVEN_OK && proven_u8str_as_view(&src->last_sig).size > 0) {
        err = rg_dup_str(alloc, &dst->last_sig, &src->last_sig);
    }
    if (err == PROVEN_OK && proven_u8str_as_view(&src->last_author).size > 0) {
        err = rg_dup_str(alloc, &dst->last_author, &src->last_author);
    }
    if (err == PROVEN_OK) {
        dst->last_size = src->last_size;
        dst->last_downloaded_at = src->last_downloaded_at;
        dst->auto_install_override = src->auto_install_override;
    }
    return err;
}

proven_err_t rg_preset_merge_defaults(
    proven_allocator_t alloc,
    const rg_preset_list_t *stored,
    rg_preset_list_t *out) {
    if (!out || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    proven_err_t err = rg_preset_load_defaults(alloc, out);
    if (err != PROVEN_OK) return err;
    if (!stored || stored->count == 0) return PROVEN_OK;

    for (proven_size_t i = 0; i < out->count; i++) {
        rg_preset_t *def = &out->items[i];
        proven_u8str_view_t def_url = proven_u8str_as_view(&def->url);
        for (proven_size_t j = 0; j < stored->count; j++) {
            const rg_preset_t *st = &stored->items[j];
            if (proven_u8str_view_eq(def_url, proven_u8str_as_view(&st->url)) ||
                (proven_u8str_as_view(&st->name).size > 0 &&
                 proven_u8str_view_eq_ascii_ci(proven_u8str_as_view(&def->name), proven_u8str_as_view(&st->name)) &&
                 rg_is_builtin_preset_url(proven_u8str_as_view(&st->url)))) {
                err = rg_copy_history_if_present(alloc, def, st);
                if (err != PROVEN_OK) {
                    rg_preset_list_destroy(alloc, out);
                    return err;
                }
                break;
            }
        }
    }

    for (proven_size_t j = 0; j < stored->count; j++) {
        const rg_preset_t *st = &stored->items[j];
        proven_u8str_view_t st_url = proven_u8str_as_view(&st->url);
        if (st_url.size == 0 || rg_is_builtin_preset_url(st_url)) continue;

        bool dup = false;
        for (proven_size_t k = 0; k < out->count; k++) {
            if (proven_u8str_view_eq(proven_u8str_as_view(&out->items[k].url), st_url) &&
                proven_u8str_view_eq(proven_u8str_as_view(&out->items[k].index), proven_u8str_as_view(&st->index))) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            err = rg_preset_list_push_copy(alloc, out, st);
            if (err != PROVEN_OK) {
                rg_preset_list_destroy(alloc, out);
                return err;
            }
        }
    }
    return PROVEN_OK;
}

static bool rg_is_repo_segment_valid(proven_u8str_view_t s) {
    if (s.size == 0 || !s.ptr) return false;
    for (proven_size_t i = 0; i < s.size; i++) {
        proven_byte_t c = s.ptr[i];
        if (!(proven_ascii_is_alnum(c) || c == '-' || c == '_' || c == '.')) return false;
    }
    return !proven_u8str_view_eq(s, PROVEN_LIT(".")) &&
           !proven_u8str_view_eq(s, PROVEN_LIT(".."));
}

proven_err_t rg_preset_expand_github_repo(
    proven_u8str_view_t input,
    proven_allocator_t alloc,
    proven_u8str_t *out_name,
    proven_u8str_t *out_url,
    proven_u8str_t *out_index) {
    if (!out_name || !out_url || !out_index || !proven_alloc_is_valid(alloc)) {
        return PROVEN_ERR_INVALID_ARG;
    }
    *out_name = (proven_u8str_t){ 0 };
    *out_url = (proven_u8str_t){ 0 };
    *out_index = (proven_u8str_t){ 0 };

    proven_u8str_view_t s = proven_u8str_view_trim(input);
    if (proven_u8str_view_starts_with_ascii_ci(s, PROVEN_LIT("https://github.com/"))) {
        s = proven_u8str_view_slice(s, 19, s.size - 19);
    } else if (proven_u8str_view_starts_with_ascii_ci(s, PROVEN_LIT("http://github.com/"))) {
        s = proven_u8str_view_slice(s, 18, s.size - 18);
    } else if (proven_u8str_view_starts_with_ascii_ci(s, PROVEN_LIT("github.com/"))) {
        s = proven_u8str_view_slice(s, 11, s.size - 11);
    }
    while (s.size > 0 && s.ptr[s.size - 1] == '/') s.size--;
    if (proven_u8str_view_ends_with_ascii_ci(s, PROVEN_LIT(".git"))) {
        s.size -= 4;
    }

    proven_size_t slash = proven_u8str_view_find(s, 0, PROVEN_LIT("/"));
    if (slash == PROVEN_INDEX_NOT_FOUND || slash == 0 || slash + 1 >= s.size) {
        return PROVEN_ERR_INVALID_FORMAT;
    }
    proven_u8str_view_t owner = proven_u8str_view_slice(s, 0, slash);
    proven_u8str_view_t repo = proven_u8str_view_slice(s, slash + 1, s.size - (slash + 1));
    if (!rg_is_repo_segment_valid(owner) || !rg_is_repo_segment_valid(repo)) {
        return PROVEN_ERR_INVALID_FORMAT;
    }

    proven_result_u8str_t rn = proven_u8str_create_from_view(alloc, repo);
    proven_result_u8str_t ru = proven_u8str_create(alloc, 128);
    proven_result_u8str_t ri = proven_u8str_create(alloc, 128);
    if (rn.err != PROVEN_OK || ru.err != PROVEN_OK || ri.err != PROVEN_OK) {
        if (rn.err == PROVEN_OK) proven_u8str_destroy(alloc, &rn.value);
        if (ru.err == PROVEN_OK) proven_u8str_destroy(alloc, &ru.value);
        if (ri.err == PROVEN_OK) proven_u8str_destroy(alloc, &ri.value);
        return PROVEN_ERR_NOMEM;
    }

    proven_err_t err = proven_u8str_append_grow(alloc, &ru.value, PROVEN_LIT("https://github.com/"));
    if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &ru.value, owner);
    if (err == PROVEN_OK) err = proven_u8str_append_byte(alloc, &ru.value, '/');
    if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &ru.value, repo);
    if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &ru.value, PROVEN_LIT("/releases/download/v{1}/"));
    if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &ru.value, repo);
    if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &ru.value, PROVEN_LIT("-*{1}*.msi"));

    if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &ri.value, PROVEN_LIT("https://api.github.com/repos/"));
    if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &ri.value, owner);
    if (err == PROVEN_OK) err = proven_u8str_append_byte(alloc, &ri.value, '/');
    if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &ri.value, repo);
    if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &ri.value, PROVEN_LIT("/releases?per_page=20"));

    if (err != PROVEN_OK) {
        proven_u8str_destroy(alloc, &rn.value);
        proven_u8str_destroy(alloc, &ru.value);
        proven_u8str_destroy(alloc, &ri.value);
        return err;
    }
    *out_name = rn.value;
    *out_url = ru.value;
    *out_index = ri.value;
    return PROVEN_OK;
}
