/* SPDX-License-Identifier: MIT */
#include "rg_queue.h"

#include "rg_resume.h"

#include "proven/bytes.h"

#include <stdio.h>
#include <string.h>

void rg_queue_item_init(rg_queue_item_t *item) {
    if (!item) return;
    memset(item, 0, sizeof(*item));
    item->total_bytes = -1;
}

void rg_queue_item_destroy(proven_allocator_t alloc, rg_queue_item_t *item) {
    if (!item || !proven_alloc_is_valid(alloc)) return;
    proven_u8str_destroy(alloc, &item->url);
    proven_u8str_destroy(alloc, &item->filename);
    proven_u8str_destroy(alloc, &item->dest_path);
    proven_u8str_destroy(alloc, &item->part_path);
    proven_u8str_destroy(alloc, &item->expected_checksum);
    proven_u8str_destroy(alloc, &item->validator);
    proven_u8str_destroy(alloc, &item->allowed_http_origin);
    proven_u8str_destroy(alloc, &item->error_msg);
    rg_queue_item_init(item);
}

void rg_queue_init(rg_queue_t *q) {
    if (!q) return;
    memset(q, 0, sizeof(*q));
    q->next_id = 1;
}

void rg_queue_destroy(proven_allocator_t alloc, rg_queue_t *q) {
    if (!q || !proven_alloc_is_valid(alloc)) return;
    for (proven_size_t i = 0; i < q->count; i++) {
        rg_queue_item_destroy(alloc, &q->items[i]);
    }
    if (q->items) {
        alloc.free_fn(alloc.ctx, q->items);
    }
    rg_queue_init(q);
}

static proven_err_t rg_queue_ensure_cap(proven_allocator_t alloc, rg_queue_t *q) {
    if (q->count < q->cap) return PROVEN_OK;
    proven_size_t new_cap = q->cap == 0 ? 8 : q->cap * 2;
    if (new_cap < q->cap) return PROVEN_ERR_OVERFLOW;
    proven_size_t old_bytes = 0;
    proven_size_t new_bytes = 0;
    if (PROVEN_CKD_MUL(&old_bytes, q->cap, sizeof(rg_queue_item_t)) ||
        PROVEN_CKD_MUL(&new_bytes, new_cap, sizeof(rg_queue_item_t))) {
        return PROVEN_ERR_OVERFLOW;
    }
    proven_result_mem_mut_t mr = q->items
        ? alloc.realloc_fn(alloc.ctx, q->items, old_bytes, new_bytes, alignof(rg_queue_item_t))
        : alloc.alloc_fn(alloc.ctx, new_bytes, alignof(rg_queue_item_t));
    if (mr.err != PROVEN_OK) return mr.err;
    q->items = (rg_queue_item_t *)mr.value.ptr;
    q->cap = new_cap;
    return PROVEN_OK;
}

static proven_err_t rg_set_view(
    proven_allocator_t alloc,
    proven_u8str_t *dst,
    proven_u8str_view_t v) {
    if (v.size == 0 || !v.ptr) return PROVEN_OK;
    proven_result_u8str_t r = proven_u8str_create_from_view(alloc, v);
    if (r.err != PROVEN_OK) return r.err;
    *dst = r.value;
    return PROVEN_OK;
}

proven_err_t rg_queue_enqueue(
    proven_allocator_t alloc,
    rg_queue_t *q,
    proven_u8str_view_t url,
    proven_u8str_view_t filename,
    proven_u8str_view_t dest_path,
    proven_u8str_view_t expected_checksum,
    bool auto_install,
    proven_u64 *out_id) {
    if (!q || !proven_alloc_is_valid(alloc) || url.size == 0 || dest_path.size == 0) {
        return PROVEN_ERR_INVALID_ARG;
    }
    proven_err_t err = rg_queue_ensure_cap(alloc, q);
    if (err != PROVEN_OK) return err;

    rg_queue_item_t item = { 0 };
    rg_queue_item_init(&item);
    item.id = q->next_id++;
    item.state = RG_TASK_PENDING;
    item.auto_install = auto_install;

    err = rg_set_view(alloc, &item.url, url);
    if (err == PROVEN_OK) err = rg_set_view(alloc, &item.filename, filename);
    if (err == PROVEN_OK) err = rg_set_view(alloc, &item.dest_path, dest_path);
    if (err == PROVEN_OK) err = rg_resume_part_path(dest_path, alloc, &item.part_path);
    if (err == PROVEN_OK) err = rg_set_view(alloc, &item.expected_checksum, expected_checksum);
    if (err != PROVEN_OK) {
        rg_queue_item_destroy(alloc, &item);
        return err;
    }

    q->items[q->count++] = item;
    if (out_id) *out_id = item.id;
    return PROVEN_OK;
}

rg_queue_item_t *rg_queue_next_pending(rg_queue_t *q) {
    if (!q) return nullptr;
    for (proven_size_t i = 0; i < q->count; i++) {
        if (q->items[i].state == RG_TASK_RUNNING) return nullptr;
    }
    for (proven_size_t i = 0; i < q->count; i++) {
        if (q->items[i].state == RG_TASK_PENDING) return &q->items[i];
    }
    return nullptr;
}

proven_err_t rg_queue_remove_at(
    proven_allocator_t alloc,
    rg_queue_t *q,
    proven_size_t idx) {
    if (!q || !proven_alloc_is_valid(alloc) || idx >= q->count) {
        return PROVEN_ERR_INVALID_ARG;
    }
    rg_queue_item_destroy(alloc, &q->items[idx]);
    for (proven_size_t i = idx; i + 1 < q->count; i++) {
        q->items[i] = q->items[i + 1];
    }
    q->count--;
    return PROVEN_OK;
}

proven_size_t rg_queue_remove_selected(proven_allocator_t alloc, rg_queue_t *q) {
    if (!q || !proven_alloc_is_valid(alloc)) return 0;
    proven_size_t removed = 0;
    proven_size_t w = 0;
    for (proven_size_t r = 0; r < q->count; r++) {
        if (q->items[r].selected) {
            rg_queue_item_destroy(alloc, &q->items[r]);
            removed++;
        } else {
            if (w != r) q->items[w] = q->items[r];
            w++;
        }
    }
    q->count = w;
    return removed;
}

static const char *rg_state_name(rg_task_state_t st) {
    switch (st) {
    case RG_TASK_PENDING: return "pending";
    case RG_TASK_RUNNING: return "running";
    case RG_TASK_ASK_HTTP: return "ask_http";
    case RG_TASK_DONE: return "done";
    case RG_TASK_FAILED: return "failed";
    case RG_TASK_CANCELED: return "canceled";
    default: return "failed";
    }
}

static rg_task_state_t rg_parse_state_name(proven_u8str_view_t s) {
    if (proven_u8str_view_eq_ascii_ci(s, PROVEN_LIT("pending"))) return RG_TASK_PENDING;
    if (proven_u8str_view_eq_ascii_ci(s, PROVEN_LIT("running"))) return RG_TASK_RUNNING;
    if (proven_u8str_view_eq_ascii_ci(s, PROVEN_LIT("ask_http"))) return RG_TASK_ASK_HTTP;
    if (proven_u8str_view_eq_ascii_ci(s, PROVEN_LIT("done"))) return RG_TASK_DONE;
    if (proven_u8str_view_eq_ascii_ci(s, PROVEN_LIT("canceled"))) return RG_TASK_CANCELED;
    return RG_TASK_FAILED;
}

static proven_err_t rg_q_write_str(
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
        else err = proven_u8str_append_byte(alloc, out, c);
    }
    if (err == PROVEN_OK) err = proven_u8str_append_grow(alloc, out, PROVEN_LIT("\"\n"));
    return err;
}

proven_err_t rg_queue_serialize(
    const rg_queue_t *q,
    proven_allocator_t alloc,
    proven_u8str_t *out) {
    if (!q || !out || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    *out = (proven_u8str_t){ 0 };

    proven_result_u8str_t res = proven_u8str_create(alloc, 256);
    if (res.err != PROVEN_OK) return res.err;
    proven_u8str_t buf = res.value;

    proven_err_t err = proven_u8str_append_grow(alloc, &buf, PROVEN_LIT(RG_QUEUE_HEADER "\n"));
    for (proven_size_t i = 0; i < q->count && err == PROVEN_OK; i++) {
        const rg_queue_item_t *it = &q->items[i];
        char hdr[512];
        int hn = snprintf(hdr, sizeof(hdr),
                          "\n[item-%zu]\nid = %llu\nstate = \"%s\"\nbytes_done = %llu\n"
                          "total_bytes = %lld\nretry_count = %u\nauto_install = %s\nchecksum_mismatch = %s\n",
                          i + 1, (unsigned long long)it->id, rg_state_name(it->state),
                          (unsigned long long)it->bytes_done, (long long)it->total_bytes,
                          it->retry_count,
                          it->auto_install ? "true" : "false",
                          it->checksum_mismatch ? "true" : "false");
        if (hn < 0 || (size_t)hn >= sizeof(hdr)) {
            err = PROVEN_ERR_OUT_OF_BOUNDS;
            break;
        }
        err = proven_u8str_append_grow(alloc, &buf, proven_u8str_view_from_bytes(hdr, (proven_size_t)hn));
        if (err == PROVEN_OK) err = rg_q_write_str(alloc, &buf, "url", proven_u8str_as_view(&it->url));
        if (err == PROVEN_OK) err = rg_q_write_str(alloc, &buf, "filename", proven_u8str_as_view(&it->filename));
        if (err == PROVEN_OK) err = rg_q_write_str(alloc, &buf, "dest_path", proven_u8str_as_view(&it->dest_path));
        if (err == PROVEN_OK) err = rg_q_write_str(alloc, &buf, "part_path", proven_u8str_as_view(&it->part_path));
        if (err == PROVEN_OK) err = rg_q_write_str(alloc, &buf, "checksum", proven_u8str_as_view(&it->expected_checksum));
        if (err == PROVEN_OK) err = rg_q_write_str(alloc, &buf, "validator", proven_u8str_as_view(&it->validator));
        if (err == PROVEN_OK) err = rg_q_write_str(alloc, &buf, "allowed_http_origin", proven_u8str_as_view(&it->allowed_http_origin));
        if (err == PROVEN_OK) err = rg_q_write_str(alloc, &buf, "error", proven_u8str_as_view(&it->error_msg));
    }

    if (err != PROVEN_OK) {
        proven_u8str_destroy(alloc, &buf);
        return err;
    }
    *out = buf;
    return PROVEN_OK;
}

static proven_err_t rg_q_decode_into(
    proven_allocator_t alloc,
    proven_u8str_t *dst,
    proven_u8str_view_t raw) {
    proven_u8str_view_t t = proven_u8str_view_trim(raw);
    proven_result_u8str_t r = proven_u8str_create(alloc, t.size + 1);
    if (r.err != PROVEN_OK) return r.err;
    proven_err_t err = PROVEN_OK;
    if (t.size >= 2 && t.ptr[0] == '"' && t.ptr[t.size - 1] == '"') {
        for (proven_size_t i = 1; i + 1 < t.size && err == PROVEN_OK; i++) {
            if (t.ptr[i] == '\\' && i + 2 < t.size) {
                proven_byte_t esc = t.ptr[++i];
                if (esc == 'n') err = proven_u8str_append_byte(alloc, &r.value, '\n');
                else if (esc == 'r') err = proven_u8str_append_byte(alloc, &r.value, '\r');
                else err = proven_u8str_append_byte(alloc, &r.value, esc);
            } else {
                err = proven_u8str_append_byte(alloc, &r.value, t.ptr[i]);
            }
        }
    } else {
        err = proven_u8str_append_grow(alloc, &r.value, t);
    }
    if (err != PROVEN_OK) {
        proven_u8str_destroy(alloc, &r.value);
        return err;
    }
    proven_u8str_destroy(alloc, dst);
    *dst = r.value;
    return PROVEN_OK;
}

static proven_err_t rg_finalize_parsed_item(
    proven_allocator_t alloc,
    rg_queue_t *out,
    rg_queue_item_t *cur) {
    if (proven_u8str_as_view(&cur->url).size == 0) {
        rg_queue_item_destroy(alloc, cur);
        return PROVEN_OK;
    }
    if (cur->state == RG_TASK_RUNNING) {
        cur->state = RG_TASK_FAILED;
        if (proven_u8str_as_view(&cur->error_msg).size == 0) {
            proven_err_t err = rg_q_decode_into(
                alloc, &cur->error_msg, PROVEN_LIT("Interrupted; click Retry to resume"));
            if (err != PROVEN_OK) {
                rg_queue_item_destroy(alloc, cur);
                return err;
            }
        }
    }
    proven_err_t err = rg_queue_ensure_cap(alloc, out);
    if (err != PROVEN_OK) {
        rg_queue_item_destroy(alloc, cur);
        return err;
    }
    if (cur->id == 0) cur->id = out->next_id++;
    else if (cur->id >= out->next_id) out->next_id = cur->id + 1;
    out->items[out->count++] = *cur;
    rg_queue_item_init(cur);
    return PROVEN_OK;
}

proven_err_t rg_queue_parse(
    proven_u8str_view_t text,
    proven_allocator_t alloc,
    rg_queue_t *out) {
    if (!out || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    rg_queue_init(out);
    if (!text.ptr || text.size == 0) return PROVEN_OK;

    rg_queue_item_t cur = { 0 };
    rg_queue_item_init(&cur);
    bool in_item = false;
    proven_err_t err = PROVEN_OK;

    proven_u8str_view_split_t lines = proven_u8str_view_split(text, PROVEN_LIT("\n"));
    proven_u8str_view_t line = { 0 };
    while (proven_u8str_view_split_next(&lines, &line)) {
        proven_u8str_view_t t = proven_u8str_view_trim(line);
        if (t.size == 0 || t.ptr[0] == '#' || t.ptr[0] == ';') continue;

        if (t.ptr[0] == '[' && t.ptr[t.size - 1] == ']') {
            if (in_item) {
                err = rg_finalize_parsed_item(alloc, out, &cur);
                if (err != PROVEN_OK) break;
                in_item = false;
            }
            proven_u8str_view_t sec = proven_u8str_view_trim(proven_u8str_view_slice(t, 1, t.size - 2));
            if (proven_u8str_view_starts_with_ascii_ci(sec, PROVEN_LIT("item"))) {
                rg_queue_item_init(&cur);
                in_item = true;
            }
            continue;
        }
        if (!in_item) continue;

        proven_size_t eq = proven_u8str_view_find(t, 0, PROVEN_LIT("="));
        if (eq == PROVEN_INDEX_NOT_FOUND || eq == 0) continue;
        proven_u8str_view_t key = proven_u8str_view_trim(proven_u8str_view_slice(t, 0, eq));
        proven_u8str_view_t val = proven_u8str_view_trim(proven_u8str_view_slice(t, eq + 1, t.size - (eq + 1)));

        if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("id"))) {
            (void)proven_u8str_view_parse_u64(val, 10, nullptr, &cur.id);
        } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("state"))) {
            proven_u8str_t sv = { 0 };
            err = rg_q_decode_into(alloc, &sv, val);
            if (err == PROVEN_OK) cur.state = rg_parse_state_name(proven_u8str_as_view(&sv));
            proven_u8str_destroy(alloc, &sv);
        } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("bytes_done"))) {
            (void)proven_u8str_view_parse_u64(val, 10, nullptr, &cur.bytes_done);
        } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("total_bytes"))) {
            (void)proven_u8str_view_parse_i64(val, 10, nullptr, &cur.total_bytes);
        } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("retry_count"))) {
            proven_u32 rc = 0;
            if (proven_u8str_view_parse_u32(val, 10, nullptr, &rc) == PROVEN_OK) cur.retry_count = rc;
        } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("auto_install"))) {
            cur.auto_install = proven_u8str_view_eq_ascii_ci(val, PROVEN_LIT("true"));
        } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("checksum_mismatch"))) {
            cur.checksum_mismatch = proven_u8str_view_eq_ascii_ci(val, PROVEN_LIT("true"));
        } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("url"))) {
            err = rg_q_decode_into(alloc, &cur.url, val);
        } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("filename"))) {
            err = rg_q_decode_into(alloc, &cur.filename, val);
        } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("dest_path"))) {
            err = rg_q_decode_into(alloc, &cur.dest_path, val);
        } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("part_path"))) {
            err = rg_q_decode_into(alloc, &cur.part_path, val);
        } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("checksum"))) {
            err = rg_q_decode_into(alloc, &cur.expected_checksum, val);
        } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("validator"))) {
            err = rg_q_decode_into(alloc, &cur.validator, val);
        } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("allowed_http_origin"))) {
            err = rg_q_decode_into(alloc, &cur.allowed_http_origin, val);
        } else if (proven_u8str_view_eq_ascii_ci(key, PROVEN_LIT("error"))) {
            err = rg_q_decode_into(alloc, &cur.error_msg, val);
        }
        if (err != PROVEN_OK) break;
    }

    if (err == PROVEN_OK && in_item) {
        err = rg_finalize_parsed_item(alloc, out, &cur);
    } else {
        rg_queue_item_destroy(alloc, &cur);
    }
    if (err != PROVEN_OK) {
        rg_queue_destroy(alloc, out);
    }
    return err;
}
