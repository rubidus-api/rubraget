/* SPDX-License-Identifier: MIT */
#include "rg_settings.h"

#include "rg_http_util.h"

#include "proven/bytes.h"

#include <stdio.h>
#include <string.h>

void rg_settings_init(rg_settings_t *s) {
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->options.auto_install_msi = false;
    s->options.msi_ui_basic = true;
    s->options.verify_tls = true;
    s->options.defaults_version = 0;
    rg_preset_list_init(&s->presets);
}

void rg_settings_destroy(proven_allocator_t alloc, rg_settings_t *s) {
    if (!s || !proven_alloc_is_valid(alloc)) return;
    proven_u8str_destroy(alloc, &s->options.download_dir);
    rg_preset_list_destroy(alloc, &s->presets);
    for (proven_size_t i = 0; i < s->complaint_count; i++) {
        proven_u8str_destroy(alloc, &s->complaints[i]);
    }
    if (s->complaints) {
        alloc.free_fn(alloc.ctx, s->complaints);
    }
    rg_settings_init(s);
}

static proven_err_t rg_add_complaint(
    proven_allocator_t alloc,
    rg_settings_t *s,
    proven_size_t line_no,
    proven_u8str_view_t msg) {
    if (s->complaint_count == s->complaint_cap) {
        proven_size_t new_cap = s->complaint_cap == 0 ? 4 : s->complaint_cap * 2;
        proven_size_t old_bytes = 0;
        proven_size_t new_bytes = 0;
        if (PROVEN_CKD_MUL(&old_bytes, s->complaint_cap, sizeof(proven_u8str_t)) ||
            PROVEN_CKD_MUL(&new_bytes, new_cap, sizeof(proven_u8str_t))) {
            return PROVEN_ERR_OVERFLOW;
        }
        proven_result_mem_mut_t mr = s->complaints
            ? alloc.realloc_fn(alloc.ctx, s->complaints, old_bytes, new_bytes, alignof(proven_u8str_t))
            : alloc.alloc_fn(alloc.ctx, new_bytes, alignof(proven_u8str_t));
        if (mr.err != PROVEN_OK) return mr.err;
        s->complaints = (proven_u8str_t *)mr.value.ptr;
        s->complaint_cap = new_cap;
    }

    char prefix[48];
    int n = snprintf(prefix, sizeof(prefix), "line %zu: ", line_no);
    if (n < 0 || (size_t)n >= sizeof(prefix)) return PROVEN_ERR_OUT_OF_BOUNDS;
    proven_result_u8str_t r = proven_u8str_create(alloc, (proven_size_t)n + msg.size + 1);
    if (r.err != PROVEN_OK) return r.err;
    proven_err_t err = proven_u8str_append_grow(alloc, &r.value, proven_u8str_view_from_bytes(prefix, (proven_size_t)n));
    if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &r.value, msg);
    if (err != PROVEN_OK) {
        proven_u8str_destroy(alloc, &r.value);
        return err;
    }
    s->complaints[s->complaint_count++] = r.value;
    return PROVEN_OK;
}

static proven_err_t rg_write_kv_str(
    proven_allocator_t alloc,
    proven_u8str_t *out,
    const char *key,
    proven_u8str_view_t val) {
    if (val.size == 0 || !val.ptr) return PROVEN_OK;
    proven_err_t err = proven_u8str_append_grow(alloc, out, proven_u8str_view_from_cstr(key));
    if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, out, PROVEN_LIT(" = \""));
    for (proven_size_t i = 0; i < val.size && err == PROVEN_OK; i++) {
        proven_byte_t c = val.ptr[i];
        if (c == '\\') err = proven_u8str_append_grow(alloc, out, PROVEN_LIT("\\\\"));
        else if (c == '"') err = proven_u8str_append_grow(alloc, out, PROVEN_LIT("\\\""));
        else if (c == '\n') err = proven_u8str_append_grow(alloc, out, PROVEN_LIT("\\n"));
        else if (c == '\r') err = proven_u8str_append_grow(alloc, out, PROVEN_LIT("\\r"));
        else if (c == '\t') err = proven_u8str_append_grow(alloc, out, PROVEN_LIT("\\t"));
        else err = proven_u8str_append_byte(alloc, out, c);
    }
    if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, out, PROVEN_LIT("\"\n"));
    return err;
}

static proven_err_t rg_write_kv_bool(
    proven_allocator_t alloc,
    proven_u8str_t *out,
    const char *key,
    bool val) {
    proven_err_t err = proven_u8str_append_grow(alloc, out, proven_u8str_view_from_cstr(key));
    if (err == PROVEN_OK) {
        err = proven_u8str_append_grow(alloc, out, val ? PROVEN_LIT(" = true\n") : PROVEN_LIT(" = false\n"));
    }
    return err;
}

static proven_err_t rg_write_kv_i64(
    proven_allocator_t alloc,
    proven_u8str_t *out,
    const char *key,
    proven_i64 val) {
    char buf[96];
    int n = snprintf(buf, sizeof(buf), "%s = %lld\n", key, (long long)val);
    if (n < 0 || (size_t)n >= sizeof(buf)) return PROVEN_ERR_OUT_OF_BOUNDS;
    return proven_u8str_append_grow(alloc, out, proven_u8str_view_from_bytes(buf, (proven_size_t)n));
}

proven_err_t rg_settings_write(
    const rg_settings_t *s,
    bool for_export,
    proven_allocator_t alloc,
    proven_u8str_t *out) {
    if (!s || !out || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    *out = (proven_u8str_t){ 0 };

    proven_result_u8str_t res = proven_u8str_create(alloc, 512);
    if (res.err != PROVEN_OK) return res.err;
    proven_u8str_t buf = res.value;

    proven_err_t err = proven_u8str_append_grow(alloc, &buf, PROVEN_LIT(RG_SETTINGS_HEADER "\n"));
    if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, &buf, PROVEN_LIT("\n[options]\n"));
    if (err == PROVEN_OK) err = rg_write_kv_bool(alloc, &buf, "auto_install_msi", s->options.auto_install_msi);
    if (err == PROVEN_OK) err = rg_write_kv_bool(alloc, &buf, "msi_ui_basic", s->options.msi_ui_basic);
    if (err == PROVEN_OK) err = rg_write_kv_bool(alloc, &buf, "verify_tls", s->options.verify_tls);
    if (err == PROVEN_OK) err = rg_write_kv_i64(alloc, &buf, "defaults_version", s->options.defaults_version);
    if (err == PROVEN_OK && !for_export) {
        err = rg_write_kv_str(alloc, &buf, "download_dir", proven_u8str_as_view(&s->options.download_dir));
    }

    for (proven_size_t i = 0; i < s->presets.count && err == PROVEN_OK; i++) {
        const rg_preset_t *p = &s->presets.items[i];
        char hdr[64];
        int hn = snprintf(hdr, sizeof(hdr), "\n[preset-%zu]\n", i + 1);
        if (hn < 0 || (size_t)hn >= sizeof(hdr)) {
            err = PROVEN_ERR_OUT_OF_BOUNDS;
            break;
        }
        err = proven_u8str_append_grow(alloc, &buf, proven_u8str_view_from_bytes(hdr, (proven_size_t)hn));
        if (err != PROVEN_OK) break;

        err = rg_write_kv_str(alloc, &buf, "name", proven_u8str_as_view(&p->name));
        if (err == PROVEN_OK) {
            if (for_export) {
                proven_u8str_t clean_u = { 0 };
                err = rg_url_strip_password(proven_u8str_as_view(&p->url), alloc, &clean_u);
                if (err == PROVEN_OK) err = rg_write_kv_str(alloc, &buf, "url", proven_u8str_as_view(&clean_u));
                proven_u8str_destroy(alloc, &clean_u);
            } else {
                err = rg_write_kv_str(alloc, &buf, "url", proven_u8str_as_view(&p->url));
            }
        }
        if (err == PROVEN_OK) {
            if (for_export) {
                proven_u8str_t clean_i = { 0 };
                err = rg_url_strip_password(proven_u8str_as_view(&p->index), alloc, &clean_i);
                if (err == PROVEN_OK) err = rg_write_kv_str(alloc, &buf, "index", proven_u8str_as_view(&clean_i));
                proven_u8str_destroy(alloc, &clean_i);
            } else {
                err = rg_write_kv_str(alloc, &buf, "index", proven_u8str_as_view(&p->index));
            }
        }
        if (err == PROVEN_OK) err = rg_write_kv_str(alloc, &buf, "upgrade_code", proven_u8str_as_view(&p->upgrade_code));
        if (err == PROVEN_OK) err = rg_write_kv_str(alloc, &buf, "product_name", proven_u8str_as_view(&p->product_name));
        if (err == PROVEN_OK && !for_export) err = rg_write_kv_str(alloc, &buf, "exe_path", proven_u8str_as_view(&p->exe_path));
        if (err == PROVEN_OK) err = rg_write_kv_str(alloc, &buf, "checksum", proven_u8str_as_view(&p->expected_checksum));
        if (err == PROVEN_OK) err = rg_write_kv_str(alloc, &buf, "filename", proven_u8str_as_view(&p->last_filename));
        if (err == PROVEN_OK && p->last_size >= 0) err = rg_write_kv_i64(alloc, &buf, "size", p->last_size);
        if (err == PROVEN_OK) err = rg_write_kv_str(alloc, &buf, "version", proven_u8str_as_view(&p->last_version));
        if (err == PROVEN_OK && p->last_downloaded_at > 0) err = rg_write_kv_i64(alloc, &buf, "time", p->last_downloaded_at);
        if (err == PROVEN_OK) err = rg_write_kv_str(alloc, &buf, "sha256", proven_u8str_as_view(&p->last_sha256));
        if (err == PROVEN_OK) err = rg_write_kv_str(alloc, &buf, "sig", proven_u8str_as_view(&p->last_sig));
        if (err == PROVEN_OK) err = rg_write_kv_str(alloc, &buf, "author", proven_u8str_as_view(&p->last_author));
        if (err == PROVEN_OK && p->auto_install_override >= 0) {
            err = rg_write_kv_i64(alloc, &buf, "auto_install", p->auto_install_override);
        }
    }

    if (err != PROVEN_OK) {
        proven_u8str_destroy(alloc, &buf);
        return err;
    }
    *out = buf;
    return PROVEN_OK;
}

static proven_err_t rg_decode_value(
    proven_u8str_view_t raw,
    proven_allocator_t alloc,
    proven_u8str_t *out) {
    proven_u8str_view_t t = proven_u8str_view_trim(raw);
    if (t.size >= 2 && t.ptr[0] == '"' && t.ptr[t.size - 1] == '"') {
        proven_result_u8str_t r = proven_u8str_create(alloc, t.size);
        if (r.err != PROVEN_OK) return r.err;
        proven_err_t err = PROVEN_OK;
        for (proven_size_t i = 1; i + 1 < t.size && err == PROVEN_OK; i++) {
            if (t.ptr[i] == '\\' && i + 2 < t.size) {
                proven_byte_t esc = t.ptr[++i];
                if (esc == 'n') err = proven_u8str_append_byte(alloc, &r.value, '\n');
                else if (esc == 'r') err = proven_u8str_append_byte(alloc, &r.value, '\r');
                else if (esc == 't') err = proven_u8str_append_byte(alloc, &r.value, '\t');
                else err = proven_u8str_append_byte(alloc, &r.value, esc);
            } else {
                err = proven_u8str_append_byte(alloc, &r.value, t.ptr[i]);
            }
        }
        if (err != PROVEN_OK) {
            proven_u8str_destroy(alloc, &r.value);
            return err;
        }
        *out = r.value;
        return PROVEN_OK;
    }
    proven_result_u8str_t r = proven_u8str_create_from_view(alloc, t);
    if (r.err != PROVEN_OK) return r.err;
    *out = r.value;
    return PROVEN_OK;
}

static bool rg_parse_bool_view(proven_u8str_view_t v, bool *out) {
    proven_u8str_view_t t = proven_u8str_view_trim(v);
    if (proven_u8str_view_eq_ascii_ci(t, PROVEN_LIT("true")) || proven_u8str_view_eq(t, PROVEN_LIT("1"))) {
        *out = true;
        return true;
    }
    if (proven_u8str_view_eq_ascii_ci(t, PROVEN_LIT("false")) || proven_u8str_view_eq(t, PROVEN_LIT("0"))) {
        *out = false;
        return true;
    }
    return false;
}

static proven_err_t rg_assign_str_field(
    proven_allocator_t alloc,
    proven_u8str_t *field,
    proven_u8str_view_t raw_val) {
    proven_u8str_t decoded = { 0 };
    proven_err_t err = rg_decode_value(raw_val, alloc, &decoded);
    if (err != PROVEN_OK) return err;
    proven_u8str_destroy(alloc, field);
    *field = decoded;
    return PROVEN_OK;
}

typedef enum {
    RG_SEC_NONE = 0,
    RG_SEC_OPTIONS,
    RG_SEC_PRESET,
    RG_SEC_UNKNOWN,
} rg_sec_kind_t;

proven_err_t rg_settings_parse(
    proven_u8str_view_t text,
    proven_allocator_t alloc,
    rg_settings_t *out) {
    if (!out || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    rg_settings_init(out);
    if (!text.ptr || text.size == 0) return PROVEN_OK;
    if (text.size >= 3 && text.ptr[0] == 0xEF && text.ptr[1] == 0xBB && text.ptr[2] == 0xBF) {
        text = proven_u8str_view_slice(text, 3, text.size - 3);
    }

    rg_sec_kind_t sec = RG_SEC_NONE;
    rg_preset_t cur = { 0 };
    rg_preset_init(&cur);
    bool has_cur = false;

    proven_u8str_view_split_t lines = proven_u8str_view_split(text, PROVEN_LIT("\n"));
    proven_u8str_view_t line = { 0 };
    proven_size_t line_no = 0;
    proven_err_t err = PROVEN_OK;

    while (proven_u8str_view_split_next(&lines, &line)) {
        line_no++;
        proven_u8str_view_t t = proven_u8str_view_trim(line);
        if (t.size == 0 || t.ptr[0] == '#' || t.ptr[0] == ';') continue;

        if (t.ptr[0] == '[' && t.ptr[t.size - 1] == ']') {
            if (has_cur) {
                if (proven_u8str_as_view(&cur.url).size > 0) {
                    err = rg_preset_list_push_copy(alloc, &out->presets, &cur);
                    if (err != PROVEN_OK) break;
                }
                rg_preset_destroy(alloc, &cur);
                has_cur = false;
            }
            proven_u8str_view_t sec_name = proven_u8str_view_trim(
                proven_u8str_view_slice(t, 1, t.size - 2));
            if (proven_u8str_view_eq_ascii_ci(sec_name, PROVEN_LIT("options"))) {
                sec = RG_SEC_OPTIONS;
            } else if (proven_u8str_view_starts_with_ascii_ci(sec_name, PROVEN_LIT("preset"))) {
                sec = RG_SEC_PRESET;
                rg_preset_init(&cur);
                has_cur = true;
            } else {
                sec = RG_SEC_UNKNOWN;
                err = rg_add_complaint(alloc, out, line_no, PROVEN_LIT("unknown section"));
                if (err != PROVEN_OK) break;
            }
            continue;
        }

        proven_size_t sep = proven_u8str_view_find(t, 0, PROVEN_LIT("="));
        if (sep == PROVEN_INDEX_NOT_FOUND) sep = proven_u8str_view_find(t, 0, PROVEN_LIT(":"));
        if (sep == PROVEN_INDEX_NOT_FOUND || sep == 0) {
            err = rg_add_complaint(alloc, out, line_no, PROVEN_LIT("expected key = value"));
            if (err != PROVEN_OK) break;
            continue;
        }

        proven_u8str_view_t key = proven_u8str_view_trim(proven_u8str_view_slice(t, 0, sep));
        proven_u8str_view_t val = proven_u8str_view_trim(
            proven_u8str_view_slice(t, sep + 1, t.size - (sep + 1)));

        if (sec == RG_SEC_OPTIONS) {
            bool b = false;
            proven_i64 iv = 0;
            if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("auto_install_msi"))) {
                if (rg_parse_bool_view(val, &b)) out->options.auto_install_msi = b;
                else err = rg_add_complaint(alloc, out, line_no, PROVEN_LIT("invalid boolean"));
            } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("msi_ui_basic"))) {
                if (rg_parse_bool_view(val, &b)) out->options.msi_ui_basic = b;
                else err = rg_add_complaint(alloc, out, line_no, PROVEN_LIT("invalid boolean"));
            } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("verify_tls"))) {
                if (rg_parse_bool_view(val, &b)) out->options.verify_tls = b;
                else err = rg_add_complaint(alloc, out, line_no, PROVEN_LIT("invalid boolean"));
            } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("defaults_version"))) {
                if (proven_u8str_view_parse_i64(val, 10, nullptr, &iv) == PROVEN_OK) {
                    out->options.defaults_version = (int)iv;
                } else {
                    err = rg_add_complaint(alloc, out, line_no, PROVEN_LIT("invalid integer"));
                }
            } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("download_dir"))) {
                err = rg_assign_str_field(alloc, &out->options.download_dir, val);
            } else {
                err = rg_add_complaint(alloc, out, line_no, PROVEN_LIT("unknown option key"));
            }
        } else if (sec == RG_SEC_PRESET && has_cur) {
            proven_i64 iv = 0;
            if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("name"))) err = rg_assign_str_field(alloc, &cur.name, val);
            else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("url"))) err = rg_assign_str_field(alloc, &cur.url, val);
            else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("index"))) err = rg_assign_str_field(alloc, &cur.index, val);
            else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("upgrade_code"))) err = rg_assign_str_field(alloc, &cur.upgrade_code, val);
            else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("product_name"))) err = rg_assign_str_field(alloc, &cur.product_name, val);
            else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("exe_path"))) err = rg_assign_str_field(alloc, &cur.exe_path, val);
            else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("checksum"))) err = rg_assign_str_field(alloc, &cur.expected_checksum, val);
            else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("filename"))) err = rg_assign_str_field(alloc, &cur.last_filename, val);
            else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("version"))) err = rg_assign_str_field(alloc, &cur.last_version, val);
            else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("sha256"))) err = rg_assign_str_field(alloc, &cur.last_sha256, val);
            else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("sig"))) err = rg_assign_str_field(alloc, &cur.last_sig, val);
            else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("author"))) err = rg_assign_str_field(alloc, &cur.last_author, val);
            else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("size"))) {
                if (proven_u8str_view_parse_i64(val, 10, nullptr, &iv) == PROVEN_OK) cur.last_size = iv;
                else err = rg_add_complaint(alloc, out, line_no, PROVEN_LIT("invalid size"));
            } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("time"))) {
                if (proven_u8str_view_parse_i64(val, 10, nullptr, &iv) == PROVEN_OK) cur.last_downloaded_at = iv;
                else err = rg_add_complaint(alloc, out, line_no, PROVEN_LIT("invalid time"));
            } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("auto_install"))) {
                if (proven_u8str_view_parse_i64(val, 10, nullptr, &iv) == PROVEN_OK) cur.auto_install_override = (int)iv;
                else err = rg_add_complaint(alloc, out, line_no, PROVEN_LIT("invalid auto_install"));
            } else {
                err = rg_add_complaint(alloc, out, line_no, PROVEN_LIT("unknown preset key"));
            }
        } else {
            err = rg_add_complaint(alloc, out, line_no, PROVEN_LIT("key outside known section"));
        }
        if (err != PROVEN_OK) break;
    }

    if (err == PROVEN_OK && has_cur && proven_u8str_as_view(&cur.url).size > 0) {
        err = rg_preset_list_push_copy(alloc, &out->presets, &cur);
    }
    rg_preset_destroy(alloc, &cur);
    if (err != PROVEN_OK) {
        rg_settings_destroy(alloc, out);
    }
    return err;
}

proven_err_t rg_settings_merge_import(
    proven_allocator_t alloc,
    rg_settings_t *target,
    const rg_settings_t *imported,
    proven_size_t *out_added,
    proven_size_t *out_updated) {
    if (!target || !imported || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    if (out_added) *out_added = 0;
    if (out_updated) *out_updated = 0;

    target->options.auto_install_msi = imported->options.auto_install_msi;
    target->options.msi_ui_basic = imported->options.msi_ui_basic;
    target->options.verify_tls = imported->options.verify_tls;

    for (proven_size_t i = 0; i < imported->presets.count; i++) {
        const rg_preset_t *imp = &imported->presets.items[i];
        proven_u8str_view_t imp_url = proven_u8str_as_view(&imp->url);
        if (imp_url.size == 0) continue;

        proven_size_t match_idx = PROVEN_INDEX_NOT_FOUND;
        for (proven_size_t j = 0; j < target->presets.count; j++) {
            if (proven_u8str_view_eq(proven_u8str_as_view(&target->presets.items[j].url), imp_url)) {
                match_idx = j;
                break;
            }
        }
        if (match_idx != PROVEN_INDEX_NOT_FOUND) {
            rg_preset_t updated = { 0 };
            proven_err_t err = rg_preset_copy(alloc, &updated, imp);
            if (err != PROVEN_OK) return err;
            rg_preset_destroy(alloc, &target->presets.items[match_idx]);
            target->presets.items[match_idx] = updated;
            if (out_updated) (*out_updated)++;
        } else {
            proven_err_t err = rg_preset_list_push_copy(alloc, &target->presets, imp);
            if (err != PROVEN_OK) return err;
            if (out_added) (*out_added)++;
        }
    }
    return PROVEN_OK;
}
