/* SPDX-License-Identifier: MIT */
#include "rg_net.h"

#include "rg_http_util.h"
#include "rg_resume.h"

#include "proven/http_client.h"
#include "proven/time.h"
#include "proven/url.h"

#include <stdio.h>
#include <string.h>

/* ---- Default stdio filesystem implementation ---- */

static void *stdio_open_read(void *ctx, const char *path) {
    (void)ctx;
    return fopen(path, "rb");
}
static void *stdio_open_write_trunc(void *ctx, const char *path) {
    (void)ctx;
    return fopen(path, "wb");
}
static void *stdio_open_append(void *ctx, const char *path) {
    (void)ctx;
    return fopen(path, "ab");
}
static proven_size_t stdio_read(void *ctx, void *fh, proven_byte_t *buf, proven_size_t cap) {
    (void)ctx;
    return fread(buf, 1, cap, (FILE *)fh);
}
static bool stdio_write(void *ctx, void *fh, const proven_byte_t *buf, proven_size_t len) {
    (void)ctx;
    return len == 0 || fwrite(buf, 1, len, (FILE *)fh) == len;
}
static void stdio_close(void *ctx, void *fh) {
    (void)ctx;
    if (fh) (void)fclose((FILE *)fh);
}
static bool stdio_file_size(void *ctx, const char *path, proven_u64 *out_size) {
    (void)ctx;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    if (fseek(f, 0, SEEK_END) != 0) {
        (void)fclose(f);
        return false;
    }
    long pos = ftell(f);
    (void)fclose(f);
    if (pos < 0) return false;
    *out_size = (proven_u64)pos;
    return true;
}
static bool stdio_remove_file(void *ctx, const char *path) {
    (void)ctx;
    return remove(path) == 0;
}
static bool stdio_replace_file(void *ctx, const char *src_path, const char *dst_path) {
    (void)ctx;
    (void)remove(dst_path);
    return rename(src_path, dst_path) == 0;
}

rg_net_fs_t rg_net_fs_stdio(void) {
    return (rg_net_fs_t){
        .open_read = stdio_open_read,
        .open_write_trunc = stdio_open_write_trunc,
        .open_append = stdio_open_append,
        .read = stdio_read,
        .write = stdio_write,
        .close = stdio_close,
        .file_size = stdio_file_size,
        .remove_file = stdio_remove_file,
        .replace_file = stdio_replace_file,
    };
}

/* ---- Context lifecycle ---- */

proven_err_t rg_net_ctx_init(
    proven_allocator_t alloc,
    proven_u8str_view_t custom_ca_pem,
    proven_u8str_view_t user_agent,
    rg_net_ctx_t *out) {
    if (!out || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    out->alloc = alloc;
    out->connect_timeout_ms = 15000;
    out->io_timeout_ms = 30000;

    proven_u8str_view_t ua = user_agent.size > 0 ? user_agent : PROVEN_LIT("RubraGet/0.1.0");
    proven_result_u8str_t ures = proven_u8str_create_from_view(alloc, ua);
    if (ures.err != PROVEN_OK) return ures.err;
    out->user_agent = ures.value;

    proven_err_t err = proven_cert_store_create(alloc, &out->anchors);
    if (err != PROVEN_OK) {
        rg_net_ctx_destroy(out);
        return err;
    }

    proven_size_t added = 0;
    if (custom_ca_pem.size > 0 && custom_ca_pem.ptr) {
        err = proven_cert_store_add_pem(
            out->anchors,
            (proven_mem_view_t){ .ptr = custom_ca_pem.ptr, .size = custom_ca_pem.size },
            &added);
        if (err != PROVEN_OK || added == 0) {
            rg_net_ctx_destroy(out);
            return err != PROVEN_OK ? err : PROVEN_ERR_NOT_FOUND;
        }
    } else {
        err = proven_cert_store_add_system(out->anchors, &added);
        if (err != PROVEN_OK || added == 0) {
            /* No OS CA store available (e.g. minimal container): keep tls_cfg NULL so
             * plain http:// loopback tests work while https:// refuses cleanly. */
            proven_cert_store_destroy(out->anchors);
            out->anchors = nullptr;
            return PROVEN_OK;
        }
    }

    proven_tls_options_t topts = {
        .alloc = alloc,
        .anchors = out->anchors,
        .verify = PROVEN_TLS_VERIFY_CHAIN,
        .min_version = PROVEN_TLS_VERSION_1_2,
        .max_version = PROVEN_TLS_VERSION_1_3,
    };
    err = proven_tls_config_create(&topts, &out->tls_cfg);
    if (err != PROVEN_OK) {
        rg_net_ctx_destroy(out);
        return err;
    }
    return PROVEN_OK;
}

void rg_net_ctx_destroy(rg_net_ctx_t *ctx) {
    if (!ctx) return;
    if (ctx->tls_cfg) {
        proven_tls_config_destroy(ctx->tls_cfg);
        ctx->tls_cfg = nullptr;
    }
    if (ctx->anchors) {
        proven_cert_store_destroy(ctx->anchors);
        ctx->anchors = nullptr;
    }
    if (proven_alloc_is_valid(ctx->alloc)) {
        proven_u8str_destroy(ctx->alloc, &ctx->user_agent);
    }
    memset(ctx, 0, sizeof(*ctx));
}

/* ---- Helpers ---- */

static proven_u8str_view_t rg_find_resp_header(
    const proven_http_client_response_t *resp,
    proven_u8str_view_t name) {
    if (!resp || !resp->headers) return (proven_u8str_view_t){ 0 };
    for (proven_size_t i = 0; i < resp->header_count; i++) {
        if (proven_u8str_view_eq_ascii_ci(resp->headers[i].name, name)) {
            return resp->headers[i].value;
        }
    }
    return (proven_u8str_view_t){ 0 };
}

static proven_err_t rg_resolve_redirect_target(
    proven_allocator_t alloc,
    proven_u8str_view_t base_url,
    proven_u8str_view_t location,
    proven_u8str_t *out) {
    proven_size_t cap = base_url.size + location.size + 4;
    proven_result_u8str_t r = proven_u8str_create(alloc, cap);
    if (r.err != PROVEN_OK) return r.err;
    proven_size_t written = 0;
    proven_err_t err = proven_url_resolve(
        base_url, location,
        (proven_mem_mut_t){ .ptr = r.value.internal.ptr, .size = cap - 1 },
        &written);
    if (err != PROVEN_OK) {
        proven_u8str_destroy(alloc, &r.value);
        return err;
    }
    r.value.internal.len = written;
    r.value.internal.ptr[written] = '\0';
    *out = r.value;
    return PROVEN_OK;
}

static proven_err_t rg_make_http_client(
    rg_net_ctx_t *ctx,
    proven_http_client_t **out) {
    proven_http_client_config_t cfg = {
        .alloc = ctx->alloc,
        .connect_timeout_ms = ctx->connect_timeout_ms,
        .io_timeout_ms = ctx->io_timeout_ms,
        .max_head_bytes = RG_HTTP_MAX_HEAD_BYTES,
        .max_redirects = 8,
        .max_idle_connections = 4,
        .user_agent = proven_u8str_as_view(&ctx->user_agent),
        .tls_wrap = ctx->tls_cfg ? proven_tls_http_wrap : nullptr,
        .tls_ctx = ctx->tls_cfg,
        .decompress = true,
    };
    return proven_http_client_create(&cfg, out);
}

static proven_err_t rg_set_err_msg(
    proven_allocator_t alloc,
    rg_download_result_t *r,
    const char *msg) {
    proven_u8str_destroy(alloc, &r->error_msg);
    proven_result_u8str_t sr = proven_u8str_create_from_view(alloc, proven_u8str_view_from_cstr(msg));
    if (sr.err != PROVEN_OK) return sr.err;
    r->error_msg = sr.value;
    return PROVEN_OK;
}

proven_err_t rg_net_fetch_text(
    rg_net_ctx_t *ctx,
    proven_u8str_view_t url,
    proven_u8str_view_t accept_hdr,
    proven_size_t max_bytes,
    int *out_status,
    proven_u8str_t *out_body,
    proven_u8str_t *out_downgrade_url) {
    if (out_status) *out_status = 0;
    if (out_body) *out_body = (proven_u8str_t){ 0 };
    if (out_downgrade_url) *out_downgrade_url = (proven_u8str_t){ 0 };
    if (!ctx || !out_body || url.size == 0) return PROVEN_ERR_INVALID_ARG;

    proven_http_client_t *client = nullptr;
    proven_err_t err = rg_make_http_client(ctx, &client);
    if (err != PROVEN_OK) return err;

    proven_http_header_t hdrs[1];
    proven_size_t hcount = 0;
    if (accept_hdr.size > 0) {
        hdrs[0] = (proven_http_header_t){ .name = PROVEN_LIT("Accept"), .value = accept_hdr };
        hcount = 1;
    }
    proven_http_client_request_t req = {
        .method = PROVEN_LIT("GET"),
        .url = url,
        .headers = hcount > 0 ? hdrs : nullptr,
        .header_count = hcount,
    };
    proven_http_client_response_t resp = { 0 };
    err = proven_http_client_send(client, &req, &resp);
    if (err != PROVEN_OK) {
        proven_http_client_finish(&resp);
        proven_http_client_destroy(client);
        return err;
    }

    if (out_status) *out_status = (int)resp.status;
    if (resp.status >= 300 && resp.status < 400) {
        proven_u8str_view_t loc = rg_find_resp_header(&resp, PROVEN_LIT("Location"));
        if (loc.size > 0) {
            proven_u8str_t resolved = { 0 };
            if (rg_resolve_redirect_target(ctx->alloc, resp.url, loc, &resolved) == PROVEN_OK) {
                if (rg_redirect_is_https_downgrade(resp.url, proven_u8str_as_view(&resolved))) {
                    if (out_downgrade_url) {
                        *out_downgrade_url = resolved;
                    } else {
                        proven_u8str_destroy(ctx->alloc, &resolved);
                    }
                    proven_http_client_finish(&resp);
                    proven_http_client_destroy(client);
                    return PROVEN_ERR_UNTRUSTED;
                }
                proven_u8str_destroy(ctx->alloc, &resolved);
            }
        }
    }

    proven_u8str_t body = { 0 };
    proven_result_u8str_t bres = proven_u8str_create(ctx->alloc, 1024);
    if (bres.err != PROVEN_OK) {
        proven_http_client_finish(&resp);
        proven_http_client_destroy(client);
        return bres.err;
    }
    body = bres.value;
    err = proven_http_client_read_all(&resp, ctx->alloc, &body, max_bytes);
    proven_http_client_finish(&resp);
    proven_http_client_destroy(client);
    if (err != PROVEN_OK) {
        proven_u8str_destroy(ctx->alloc, &body);
        return err;
    }
    *out_body = body;
    return PROVEN_OK;
}

static bool rg_hash_existing_file(
    const rg_net_fs_t *fs,
    const char *path,
    rg_hasher_t *sha256_h,
    rg_hasher_t *exp_h) {
    void *fh = fs->open_read(fs->ctx, path);
    if (!fh) return false;
    proven_byte_t buf[16384];
    for (;;) {
        proven_size_t got = fs->read(fs->ctx, fh, buf, sizeof(buf));
        if (got == 0) break;
        proven_mem_view_t mv = { .ptr = buf, .size = got };
        rg_hasher_update(sha256_h, mv);
        if (exp_h) rg_hasher_update(exp_h, mv);
    }
    fs->close(fs->ctx, fh);
    return true;
}

static proven_err_t rg_to_cstr(
    proven_allocator_t alloc,
    proven_u8str_view_t v,
    const char **out_cstr) {
    proven_result_cstr_t r = proven_u8str_view_to_cstr(v, alloc);
    if (r.err != PROVEN_OK) return r.err;
    *out_cstr = r.value;
    return PROVEN_OK;
}

static void rg_free_cstr(proven_allocator_t alloc, const char *s) {
    if (s) alloc.free_fn(alloc.ctx, (void *)s);
}

proven_err_t rg_net_download_file(
    rg_net_ctx_t *ctx,
    const rg_net_fs_t *fs,
    const rg_download_req_t *req,
    rg_download_result_t *out) {
    if (!ctx || !fs || !req || !out || req->url.size == 0 ||
        req->dest_path.size == 0 || req->part_path.size == 0) {
        return PROVEN_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    out->total_bytes = req->stored_total;
    out->outcome = RG_DL_FAILED;

    rg_checksum_spec_t exp_spec = { 0 };
    bool has_expected = false;
    if (req->expected_checksum.size > 0) {
        if (rg_checksum_parse(req->expected_checksum, &exp_spec) != PROVEN_OK) {
            (void)rg_set_err_msg(ctx->alloc, out, "Invalid expected checksum format");
            return PROVEN_OK;
        }
        has_expected = true;
    }

    const char *dest_c = nullptr;
    const char *part_c = nullptr;
    if (rg_to_cstr(ctx->alloc, req->dest_path, &dest_c) != PROVEN_OK ||
        rg_to_cstr(ctx->alloc, req->part_path, &part_c) != PROVEN_OK) {
        rg_free_cstr(ctx->alloc, dest_c);
        rg_free_cstr(ctx->alloc, part_c);
        return PROVEN_ERR_NOMEM;
    }

    proven_result_u8str_t cur_url_res = proven_u8str_create_from_view(ctx->alloc, req->url);
    if (cur_url_res.err != PROVEN_OK) {
        rg_free_cstr(ctx->alloc, dest_c);
        rg_free_cstr(ctx->alloc, part_c);
        return cur_url_res.err;
    }
    proven_u8str_t cur_url = cur_url_res.value;

    proven_u8str_t cur_validator = { 0 };
    if (req->validator.size > 0) {
        proven_result_u8str_t vr = proven_u8str_create_from_view(ctx->alloc, req->validator);
        if (vr.err == PROVEN_OK) cur_validator = vr.value;
    }

    proven_http_client_t *client = nullptr;
    proven_err_t err = rg_make_http_client(ctx, &client);
    if (err != PROVEN_OK) {
        proven_u8str_destroy(ctx->alloc, &cur_url);
        proven_u8str_destroy(ctx->alloc, &cur_validator);
        rg_free_cstr(ctx->alloc, dest_c);
        rg_free_cstr(ctx->alloc, part_c);
        return err;
    }

    proven_u32 scale = req->retry_delay_scale_ms > 0 ? req->retry_delay_scale_ms : 1000;
    unsigned retries = 0;
    unsigned redirect_hops = 0;
    bool disable_range_once = false;
    bool done_transfer = false;

    while (!done_transfer) {
        if (req->cancel_flag && *req->cancel_flag) {
            (void)fs->remove_file(fs->ctx, part_c);
            out->outcome = RG_DL_CANCELED;
            (void)rg_set_err_msg(ctx->alloc, out, "Canceled");
            break;
        }

        proven_u64 existing = 0;
        if (!disable_range_once && fs->file_size(fs->ctx, part_c, &existing)) {
            out->bytes_done = existing;
        } else {
            existing = 0;
        }

        proven_http_header_t hdrs[2];
        proven_size_t hcount = 0;
        char range_buf[64];
        bool sent_range = false;
        proven_u8str_view_t val_view = proven_u8str_as_view(&cur_validator);
        if (!disable_range_once && rg_resume_can_resume(existing, val_view)) {
            int rn = snprintf(range_buf, sizeof(range_buf), "bytes=%llu-", (unsigned long long)existing);
            if (rn > 0 && (size_t)rn < sizeof(range_buf)) {
                hdrs[hcount++] = (proven_http_header_t){
                    .name = PROVEN_LIT("Range"),
                    .value = proven_u8str_view_from_bytes(range_buf, (proven_size_t)rn),
                };
                hdrs[hcount++] = (proven_http_header_t){
                    .name = PROVEN_LIT("If-Range"),
                    .value = val_view,
                };
                sent_range = true;
            }
        }
        disable_range_once = false;

        proven_http_client_request_t hreq = {
            .method = PROVEN_LIT("GET"),
            .url = proven_u8str_as_view(&cur_url),
            .headers = hcount > 0 ? hdrs : nullptr,
            .header_count = hcount,
        };
        proven_http_client_response_t resp = { 0 };
        err = proven_http_client_send(client, &hreq, &resp);
        if (err != PROVEN_OK) {
            proven_http_client_finish(&resp);
            (void)rg_set_err_msg(ctx->alloc, out, "Network connection or TLS error");
            break;
        }
        out->http_status = (int)resp.status;

        if (resp.status >= 300 && resp.status < 400) {
            proven_u8str_view_t loc = rg_find_resp_header(&resp, PROVEN_LIT("Location"));
            if (loc.size > 0 && redirect_hops < 8) {
                proven_u8str_t next_url = { 0 };
                if (rg_resolve_redirect_target(ctx->alloc, resp.url, loc, &next_url) == PROVEN_OK) {
                    bool downgrade = rg_redirect_is_https_downgrade(resp.url, proven_u8str_as_view(&next_url));
                    if (downgrade) {
                        proven_u8str_t next_orig = { 0 };
                        bool allowed = false;
                        if (req->allowed_http_origin.size > 0 &&
                            rg_url_origin_string(proven_u8str_as_view(&next_url), ctx->alloc, &next_orig) == PROVEN_OK) {
                            allowed = proven_u8str_view_eq(proven_u8str_as_view(&next_orig), req->allowed_http_origin) != 0;
                        }
                        proven_u8str_destroy(ctx->alloc, &next_orig);
                        if (!allowed) {
                            out->outcome = RG_DL_ASK_HTTP;
                            out->pending_http_url = next_url;
                            (void)rg_set_err_msg(ctx->alloc, out, "HTTPS redirected to plaintext HTTP");
                            proven_http_client_finish(&resp);
                            break;
                        }
                    }
                    proven_u8str_destroy(ctx->alloc, &cur_url);
                    cur_url = next_url;
                    redirect_hops++;
                    proven_http_client_finish(&resp);
                    continue;
                }
            }
            proven_http_client_finish(&resp);
            (void)rg_set_err_msg(ctx->alloc, out, "Too many redirects");
            break;
        }

        proven_u8str_view_t etag = rg_find_resp_header(&resp, PROVEN_LIT("ETag"));
        proven_u8str_view_t lmod = rg_find_resp_header(&resp, PROVEN_LIT("Last-Modified"));
        proven_u8str_view_t picked = rg_resume_pick_validator(etag, lmod);
        if (picked.size > 0) {
            proven_u8str_destroy(ctx->alloc, &cur_validator);
            cur_validator = proven_u8str_create_from_view(ctx->alloc, picked).value;
        }

        proven_u8str_view_t cr = rg_find_resp_header(&resp, PROVEN_LIT("Content-Range"));
        proven_u8str_view_t cl = rg_find_resp_header(&resp, PROVEN_LIT("Content-Length"));
        rg_resume_action_t act = sent_range
            ? rg_resume_decide((int)resp.status, existing, out->total_bytes, cr)
            : (resp.status == 200 ? RG_RESUME_RESTART : RG_RESUME_FAIL);

        if (act == RG_RESUME_RETRY_NO_RANGE) {
            proven_http_client_finish(&resp);
            (void)fs->remove_file(fs->ctx, part_c);
            out->bytes_done = 0;
            disable_range_once = true;
            continue;
        }
        if (act == RG_RESUME_FAIL) {
            proven_http_client_finish(&resp);
            (void)rg_set_err_msg(ctx->alloc, out, "HTTP error status");
            break;
        }

        if (act == RG_RESUME_RESTART && cl.size > 0) {
            proven_u64 cl_val = 0;
            if (proven_u8str_view_parse_u64(cl, 10, nullptr, &cl_val) == PROVEN_OK &&
                cl_val <= (proven_u64)INT64_MAX) {
                out->total_bytes = (proven_i64)cl_val;
            }
        } else if (act == RG_RESUME_APPEND) {
            rg_content_range_t cr_parsed = { 0 };
            if (rg_resume_parse_content_range(cr, &cr_parsed) == PROVEN_OK && cr_parsed.total >= 0) {
                out->total_bytes = cr_parsed.total;
            }
        }

        rg_hasher_t sha256_h = { 0 };
        rg_hasher_t exp_h = { 0 };
        (void)rg_hasher_init(&sha256_h, RG_HASH_SHA256);
        bool use_exp_h = has_expected && exp_spec.alg != RG_HASH_SHA256;
        if (use_exp_h) (void)rg_hasher_init(&exp_h, exp_spec.alg);

        if (act == RG_RESUME_COMPLETE) {
            proven_http_client_finish(&resp);
            if (!rg_hash_existing_file(fs, part_c, &sha256_h, use_exp_h ? &exp_h : nullptr)) {
                (void)rg_set_err_msg(ctx->alloc, out, "Failed to read .part file");
                break;
            }
        } else {
            void *fh = nullptr;
            if (act == RG_RESUME_APPEND) {
                if (!rg_hash_existing_file(fs, part_c, &sha256_h, use_exp_h ? &exp_h : nullptr)) {
                    proven_http_client_finish(&resp);
                    (void)rg_set_err_msg(ctx->alloc, out, "Failed to read existing .part prefix");
                    break;
                }
                fh = fs->open_append(fs->ctx, part_c);
                out->bytes_done = existing;
            } else {
                out->bytes_done = 0;
                fh = fs->open_write_trunc(fs->ctx, part_c);
            }
            if (!fh) {
                proven_http_client_finish(&resp);
                (void)rg_set_err_msg(ctx->alloc, out, "Cannot open .part file for writing");
                break;
            }

            proven_byte_t buf[16384];
            proven_u64 arrived_this_conn = 0;
            bool body_ok = false;
            bool canceled = false;
            bool broken_mid_body = false;

            for (;;) {
                if (req->cancel_flag && *req->cancel_flag) {
                    canceled = true;
                    break;
                }
                proven_result_size_t rr = proven_http_client_read(
                    &resp, (proven_mem_mut_t){ .ptr = buf, .size = sizeof(buf) });
                if (rr.err == PROVEN_ERR_EOF) {
                    body_ok = true;
                    break;
                }
                if (rr.err != PROVEN_OK) {
                    if (arrived_this_conn > 0) broken_mid_body = true;
                    break;
                }
                if (rr.value > 0) {
                    if (!fs->write(fs->ctx, fh, buf, rr.value)) {
                        break;
                    }
                    arrived_this_conn += rr.value;
                    out->bytes_done += rr.value;
                    proven_mem_view_t mv = { .ptr = buf, .size = rr.value };
                    rg_hasher_update(&sha256_h, mv);
                    if (use_exp_h) rg_hasher_update(&exp_h, mv);
                    if (req->progress_cb) {
                        req->progress_cb(req->progress_user, out->bytes_done, out->total_bytes);
                    }
                }
            }
            fs->close(fs->ctx, fh);
            proven_http_client_finish(&resp);

            if (canceled) {
                (void)fs->remove_file(fs->ctx, part_c);
                out->outcome = RG_DL_CANCELED;
                (void)rg_set_err_msg(ctx->alloc, out, "Canceled");
                break;
            }
            if (!body_ok) {
                proven_u32 delay = rg_resume_retry_delay_ms(retries);
                if (broken_mid_body && delay > 0 && rg_resume_can_resume(out->bytes_done, proven_u8str_as_view(&cur_validator))) {
                    retries++;
                    proven_u32 scaled = (delay / 1000u) * scale;
                    if (scaled > 0) proven_time_sleep(scaled);
                    continue;
                }
                (void)rg_set_err_msg(ctx->alloc, out, "Download interrupted");
                break;
            }
        }

        proven_byte_t sha_raw[PROVEN_SHA512_SIZE] = { 0 };
        proven_size_t sha_len = 0;
        char sha_hex[129] = { 0 };
        (void)rg_hasher_final(&sha256_h, sha_raw, &sha_len);
        (void)rg_hasher_to_hex(RG_HASH_SHA256, sha_raw, sha_len, sha_hex);
        memcpy(out->computed_sha256, sha_hex, sizeof(out->computed_sha256));

        if (has_expected) {
            bool match = false;
            if (exp_spec.alg == RG_HASH_SHA256) {
                match = rg_checksum_matches(&exp_spec, sha_raw, sha_len);
            } else {
                proven_byte_t exp_raw[PROVEN_SHA512_SIZE] = { 0 };
                proven_size_t exp_len = 0;
                (void)rg_hasher_final(&exp_h, exp_raw, &exp_len);
                match = rg_checksum_matches(&exp_spec, exp_raw, exp_len);
            }
            if (!match) {
                (void)fs->remove_file(fs->ctx, part_c);
                out->outcome = RG_DL_CHECKSUM_MISMATCH;
                (void)rg_set_err_msg(ctx->alloc, out, "Checksum mismatch");
                break;
            }
        }

        if (!fs->replace_file(fs->ctx, part_c, dest_c)) {
            (void)rg_set_err_msg(ctx->alloc, out, "Failed to finalize downloaded file");
            break;
        }
        out->outcome = RG_DL_OK;
        done_transfer = true;
    }

    if (proven_u8str_as_view(&cur_validator).size > 0) {
        out->validator = cur_validator;
    } else {
        proven_u8str_destroy(ctx->alloc, &cur_validator);
    }
    proven_http_client_destroy(client);
    proven_u8str_destroy(ctx->alloc, &cur_url);
    rg_free_cstr(ctx->alloc, dest_c);
    rg_free_cstr(ctx->alloc, part_c);
    return PROVEN_OK;
}

void rg_download_result_destroy(proven_allocator_t alloc, rg_download_result_t *r) {
    if (!r || !proven_alloc_is_valid(alloc)) return;
    proven_u8str_destroy(alloc, &r->validator);
    proven_u8str_destroy(alloc, &r->pending_http_url);
    proven_u8str_destroy(alloc, &r->error_msg);
    memset(r, 0, sizeof(*r));
}

/* ---- GitHub JSON asset digest & SHA256SUMS helpers ---- */

static proven_err_t rg_norm_slashes(
    proven_u8str_view_t src,
    proven_allocator_t alloc,
    proven_u8str_t *out) {
    proven_result_u8str_t r = proven_u8str_create(alloc, src.size + 1);
    if (r.err != PROVEN_OK) return r.err;
    proven_err_t err = PROVEN_OK;
    proven_size_t i = 0;
    while (i < src.size && err == PROVEN_OK) {
        if (i + 1 < src.size && src.ptr[i] == '\\' && src.ptr[i + 1] == '/') {
            err = proven_u8str_append_byte(alloc, &r.value, '/');
            i += 2;
        } else {
            err = proven_u8str_append_byte(alloc, &r.value, src.ptr[i]);
            i++;
        }
    }
    if (err != PROVEN_OK) {
        proven_u8str_destroy(alloc, &r.value);
        return err;
    }
    *out = r.value;
    return PROVEN_OK;
}

static bool rg_extract_json_str_field(
    proven_u8str_view_t obj,
    proven_u8str_view_t key,
    proven_u8str_view_t *out_val) {
    *out_val = (proven_u8str_view_t){ 0 };
    proven_size_t pos = 0;
    while (pos < obj.size) {
        proven_size_t k = proven_u8str_view_find(obj, pos, key);
        if (k == PROVEN_INDEX_NOT_FOUND) return false;
        if (k == 0 || obj.ptr[k - 1] != '"' ||
            k + key.size >= obj.size || obj.ptr[k + key.size] != '"') {
            pos = k + 1;
            continue;
        }
        proven_size_t p = k + key.size + 1;
        while (p < obj.size && (obj.ptr[p] == ' ' || obj.ptr[p] == '\t')) p++;
        if (p >= obj.size || obj.ptr[p] != ':') {
            pos = k + 1;
            continue;
        }
        p++;
        while (p < obj.size && (obj.ptr[p] == ' ' || obj.ptr[p] == '\t')) p++;
        if (p >= obj.size || obj.ptr[p] != '"') return false;
        p++;
        proven_size_t start = p;
        while (p < obj.size && obj.ptr[p] != '"') {
            if (obj.ptr[p] == '\\' && p + 1 < obj.size) p += 2;
            else p++;
        }
        *out_val = proven_u8str_view_slice(obj, start, p - start);
        return true;
    }
    return false;
}

static bool rg_find_enclosing_braces(
    proven_u8str_view_t json,
    proven_size_t offset,
    proven_size_t *out_start,
    proven_size_t *out_end) {
    /* Forward scan from 0 avoids string-quote parity inversion when `offset` lies inside a JSON string. */
    proven_size_t stack[64];
    proven_size_t sp = 0;
    bool in_str = false;
    bool found_open = false;
    proven_size_t open_pos = 0;
    proven_size_t target_depth = 0;

    for (proven_size_t j = 0; j < json.size; j++) {
        proven_byte_t c = json.ptr[j];
        if (c == '"' && (j == 0 || json.ptr[j - 1] != '\\')) {
            in_str = !in_str;
            continue;
        }
        if (in_str) continue;
        if (c == '{') {
            if (sp < 64) stack[sp++] = j;
        } else if (c == '}') {
            if (sp > 0) {
                proven_size_t start = stack[--sp];
                if (!found_open && start < offset && offset <= j) {
                    *out_start = start;
                    *out_end = j + 1;
                    return true;
                }
                if (found_open && sp == target_depth) {
                    *out_start = open_pos;
                    *out_end = j + 1;
                    return true;
                }
            }
        }
        if (!found_open && j >= offset && sp > 0) {
            found_open = true;
            target_depth = sp - 1;
            open_pos = stack[target_depth];
        }
    }
    return false;
}

proven_err_t rg_net_extract_github_asset_digest(
    proven_u8str_view_t json,
    proven_u8str_view_t asset_url,
    proven_allocator_t alloc,
    rg_checksum_spec_t *out_spec) {
    if (!out_spec || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    memset(out_spec, 0, sizeof(*out_spec));
    if (json.size == 0 || asset_url.size == 0) return PROVEN_ERR_NOT_FOUND;

    proven_u8str_t norm = { 0 };
    proven_err_t err = rg_norm_slashes(json, alloc, &norm);
    if (err != PROVEN_OK) return err;

    proven_u8str_view_t nv = proven_u8str_as_view(&norm);
    proven_size_t pos = proven_u8str_view_find(nv, 0, asset_url);
    proven_err_t res = PROVEN_ERR_NOT_FOUND;
    if (pos != PROVEN_INDEX_NOT_FOUND) {
        proven_size_t os = 0, oe = 0;
        if (rg_find_enclosing_braces(nv, pos, &os, &oe)) {
            proven_u8str_view_t obj = proven_u8str_view_slice(nv, os, oe - os);
            proven_u8str_view_t digest_v = { 0 };
            if (rg_extract_json_str_field(obj, PROVEN_LIT("digest"), &digest_v)) {
                res = rg_checksum_parse(digest_v, out_spec);
            }
        }
    }
    proven_u8str_destroy(alloc, &norm);
    return res;
}

proven_err_t rg_net_find_sums_url(
    proven_u8str_view_t json,
    proven_u8str_view_t asset_url,
    proven_allocator_t alloc,
    proven_u8str_t *out_url) {
    if (!out_url || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    *out_url = (proven_u8str_t){ 0 };
    if (json.size == 0 || asset_url.size == 0) return PROVEN_ERR_NOT_FOUND;

    proven_u8str_t norm = { 0 };
    proven_err_t err = rg_norm_slashes(json, alloc, &norm);
    if (err != PROVEN_OK) return err;

    proven_u8str_view_t nv = proven_u8str_as_view(&norm);
    proven_size_t pos = proven_u8str_view_find(nv, 0, asset_url);
    proven_err_t res = PROVEN_ERR_NOT_FOUND;
    if (pos != PROVEN_INDEX_NOT_FOUND) {
        proven_size_t aos = 0, aoe = 0;
        if (rg_find_enclosing_braces(nv, pos, &aos, &aoe)) {
            /* Walk up from the asset object into the enclosing release object. */
            proven_size_t ros = 0, roe = 0;
            if (aos > 0 && rg_find_enclosing_braces(nv, aos - 1, &ros, &roe)) {
                proven_u8str_view_t rel = proven_u8str_view_slice(nv, ros, roe - ros);
                proven_size_t scan = 0;
                while (scan < rel.size) {
                    proven_size_t np = proven_u8str_view_find(rel, scan, PROVEN_LIT("\"SHA256SUMS"));
                    if (np == PROVEN_INDEX_NOT_FOUND) break;
                    proven_size_t bs = 0, be = 0;
                    if (rg_find_enclosing_braces(rel, np, &bs, &be)) {
                        proven_u8str_view_t aobj = proven_u8str_view_slice(rel, bs, be - bs);
                        proven_u8str_view_t name_v = { 0 }, url_v = { 0 };
                        if (rg_extract_json_str_field(aobj, PROVEN_LIT("name"), &name_v) &&
                            (proven_u8str_view_eq(name_v, PROVEN_LIT("SHA256SUMS")) ||
                             proven_u8str_view_eq(name_v, PROVEN_LIT("SHA256SUMS.txt"))) &&
                            rg_extract_json_str_field(aobj, PROVEN_LIT("browser_download_url"), &url_v) &&
                            url_v.size > 0) {
                            proven_result_u8str_t ur = proven_u8str_create_from_view(alloc, url_v);
                            if (ur.err == PROVEN_OK) {
                                *out_url = ur.value;
                                res = PROVEN_OK;
                            } else {
                                res = ur.err;
                            }
                            break;
                        }
                    }
                    scan = np + 11;
                }
            }
        }
    }
    proven_u8str_destroy(alloc, &norm);
    return res;
}
