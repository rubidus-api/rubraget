/* SPDX-License-Identifier: MIT */
#include "test_p2.h"

#include "rg_checksum.h"
#include "rg_index_match.h"
#include "rg_net.h"

#include "proven/alloc_check.h"
#include "proven/heap.h"
#include "proven/http_server.h"
#include "proven/thread.h"
#include "proven/time.h"

#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

static int *g_p2_fail = nullptr;

#define RG_P2_CHECK(expr)                                                          \
    do {                                                                           \
        if (!(expr)) {                                                             \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            (*g_p2_fail)++;                                                        \
        }                                                                          \
    } while (0)

static proven_u8str_view_t p2v(const char *s) {
    return proven_u8str_view_from_cstr(s);
}

static proven_u8str_view_t find_req_hdr(const proven_http_request_t *req, proven_u8str_view_t name) {
    for (proven_size_t i = 0; i < req->header_count; i++) {
        if (proven_u8str_view_eq_ascii_ci(req->headers[i].name, name)) {
            return req->headers[i].value;
        }
    }
    return (proven_u8str_view_t){ 0 };
}

typedef struct {
    proven_byte_t payload[256];
    char payload_sha256[65];
    volatile bool cancel_trigger;
} p2_srv_ctx_t;

static void p2_srv_handler(void *ctx, proven_http_exchange_t *ex) {
    p2_srv_ctx_t *sc = (p2_srv_ctx_t *)ctx;
    const proven_http_request_t *req = proven_http_exchange_request(ex);
    if (!req) return;

    if (proven_u8str_view_eq(req->target, p2v("/releases.json"))) {
        static const char json[] =
            "[{"
            "\"tag_name\":\"v1.0.3\","
            "\"assets\":["
            "{\"name\":\"app-1.0.3.msi\",\"digest\":\"sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\","
            "\"browser_download_url\":\"http://127.0.0.1/dl/v1.0.3/app-1.0.3.msi\"},"
            "{\"name\":\"SHA256SUMS\",\"browser_download_url\":\"http://127.0.0.1/dl/v1.0.3/SHA256SUMS\"}"
            "]}]";
        proven_http_header_t h[] = {
            { .name = PROVEN_LIT("Content-Type"), .value = PROVEN_LIT("application/json") },
        };
        (void)proven_http_exchange_respond(ex, 200, h, 1,
            (proven_mem_view_t){ .ptr = (const proven_byte_t *)json, .size = sizeof(json) - 1 });
        return;
    }

    if (proven_u8str_view_eq(req->target, p2v("/pkg.msi"))) {
        proven_http_header_t h[] = {
            { .name = PROVEN_LIT("ETag"), .value = PROVEN_LIT("\"v1\"") },
        };
        (void)proven_http_exchange_respond(ex, 200, h, 1,
            (proven_mem_view_t){ .ptr = sc->payload, .size = sizeof(sc->payload) });
        return;
    }

    if (proven_u8str_view_eq(req->target, p2v("/resume.msi"))) {
        proven_u8str_view_t rng = find_req_hdr(req, PROVEN_LIT("Range"));
        proven_u8str_view_t ifr = find_req_hdr(req, PROVEN_LIT("If-Range"));
        if (proven_u8str_view_eq(rng, p2v("bytes=8-")) && proven_u8str_view_eq(ifr, p2v("\"v1\""))) {
            proven_http_header_t h[] = {
                { .name = PROVEN_LIT("ETag"), .value = PROVEN_LIT("\"v1\"") },
                { .name = PROVEN_LIT("Content-Range"), .value = PROVEN_LIT("bytes 8-255/256") },
            };
            (void)proven_http_exchange_respond(ex, 206, h, 2,
                (proven_mem_view_t){ .ptr = sc->payload + 8, .size = sizeof(sc->payload) - 8 });
            return;
        }
        proven_http_header_t h[] = {
            { .name = PROVEN_LIT("ETag"), .value = PROVEN_LIT("\"v1\"") },
        };
        (void)proven_http_exchange_respond(ex, 200, h, 1,
            (proven_mem_view_t){ .ptr = sc->payload, .size = sizeof(sc->payload) });
        return;
    }

    if (proven_u8str_view_eq(req->target, p2v("/etag-changed.msi"))) {
        static const char body[] = "fresh-file-after-change";
        proven_http_header_t h[] = {
            { .name = PROVEN_LIT("ETag"), .value = PROVEN_LIT("\"new\"") },
        };
        (void)proven_http_exchange_respond(ex, 200, h, 1,
            (proven_mem_view_t){ .ptr = (const proven_byte_t *)body, .size = sizeof(body) - 1 });
        return;
    }

    if (proven_u8str_view_eq(req->target, p2v("/cancel.msi"))) {
        if (proven_http_exchange_begin(ex, 200, nullptr, 0, sizeof(sc->payload)) == PROVEN_OK) {
            (void)proven_http_exchange_write(ex,
                (proven_mem_view_t){ .ptr = sc->payload, .size = 64 });
            (void)proven_http_exchange_flush(ex);
            sc->cancel_trigger = true;
            proven_time_sleep(30);
            (void)proven_http_exchange_write(ex,
                (proven_mem_view_t){ .ptr = sc->payload + 64, .size = sizeof(sc->payload) - 64 });
            (void)proven_http_exchange_end(ex);
        }
        return;
    }

    (void)proven_http_exchange_respond(ex, 404, nullptr, 0, (proven_mem_view_t){ 0 });
}

static void p2_srv_thread(void *ctx) {
    proven_http_server_t *srv = (proven_http_server_t *)ctx;
    (void)proven_http_server_run(srv);
}

static void p2_cancel_cb(void *user, proven_u64 done, proven_i64 total) {
    (void)done;
    (void)total;
    p2_srv_ctx_t *sc = (p2_srv_ctx_t *)user;
    sc->cancel_trigger = true;
}

void rg_test_p2_run(int *failures) {
    g_p2_fail = failures;
    proven_alloc_check_entry_t entries[1024] = { 0 };
    proven_alloc_check_t ac = { 0 };
    proven_allocator_t alloc = proven_alloc_check_wrap(&ac, proven_heap_allocator(), entries, 1024);
    RG_P2_CHECK(proven_alloc_is_valid(alloc));

    p2_srv_ctx_t sc = { 0 };
    for (size_t i = 0; i < sizeof(sc.payload); i++) {
        sc.payload[i] = (proven_byte_t)('A' + (i % 26));
    }
    proven_byte_t raw_sha[PROVEN_SHA256_SIZE] = { 0 };
    proven_sha256((proven_mem_view_t){ .ptr = sc.payload, .size = sizeof(sc.payload) }, raw_sha);
    proven_sha256_to_hex(raw_sha, sc.payload_sha256);

    proven_http_server_config_t scfg = {
        .alloc = proven_heap_allocator(),
        .handler = p2_srv_handler,
        .handler_ctx = &sc,
    };
    proven_http_server_t *srv = nullptr;
    RG_P2_CHECK(proven_http_server_create(&scfg, &srv) == PROVEN_OK);
    proven_net_addr_t bound = { 0 };
    RG_P2_CHECK(proven_http_server_listen(
        srv, proven_net_addr_loopback(PROVEN_NET_FAMILY_IPV4, 0), &bound) == PROVEN_OK);

    proven_thread_t th = { 0 };
    RG_P2_CHECK(proven_thread_create(&th, nullptr, p2_srv_thread, srv) == PROVEN_OK);

#ifdef _WIN32
    (void)_mkdir("build");
#else
    (void)mkdir("build", 0755);
#endif
    rg_net_ctx_t nctx = { 0 };
    RG_P2_CHECK(rg_net_ctx_init(alloc, (proven_u8str_view_t){ 0 }, p2v("RubraGetTest/0.1.0"), &nctx) == PROVEN_OK);
    rg_net_fs_t fs = rg_net_fs_stdio();

    char url_buf[128];

    /* 1. Fetch JSON + extract digest + find SHA256SUMS */
    snprintf(url_buf, sizeof(url_buf), "http://127.0.0.1:%u/releases.json", (unsigned)bound.port);
    int status = 0;
    proven_u8str_t body = { 0 }, dw = { 0 };
    RG_P2_CHECK(rg_net_fetch_text(&nctx, p2v(url_buf), p2v("application/json"),
                                  65536, &status, &body, &dw) == PROVEN_OK);
    RG_P2_CHECK(status == 200);
    rg_index_match_t im = { 0 };
    RG_P2_CHECK(rg_index_find_latest(
        proven_u8str_as_view(&body), p2v(url_buf),
        p2v("http://127.0.0.1/dl/v{1}/app-{1}.msi"), alloc, &im) == PROVEN_OK);
    RG_P2_CHECK(im.found && proven_u8str_view_eq(proven_u8str_as_view(&im.version), p2v("1.0.3")));

    rg_checksum_spec_t cspec = { 0 };
    RG_P2_CHECK(rg_net_extract_github_asset_digest(
        proven_u8str_as_view(&body), proven_u8str_as_view(&im.url), alloc, &cspec) == PROVEN_OK);
    RG_P2_CHECK(strcmp(cspec.hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);

    proven_u8str_t sums_url = { 0 };
    RG_P2_CHECK(rg_net_find_sums_url(
        proven_u8str_as_view(&body), proven_u8str_as_view(&im.url), alloc, &sums_url) == PROVEN_OK);
    RG_P2_CHECK(proven_u8str_view_eq(proven_u8str_as_view(&sums_url), p2v("http://127.0.0.1/dl/v1.0.3/SHA256SUMS")));
    proven_u8str_destroy(alloc, &sums_url);
    rg_index_match_destroy(alloc, &im);
    proven_u8str_destroy(alloc, &body);
    proven_u8str_destroy(alloc, &dw);

    /* 2. Full 200 OK download + SHA-256 verification */
    const char *f2_dest = "build/p2_pkg.msi";
    const char *f2_part = "build/p2_pkg.msi.part";
    (void)remove(f2_dest);
    (void)remove(f2_part);
    snprintf(url_buf, sizeof(url_buf), "http://127.0.0.1:%u/pkg.msi", (unsigned)bound.port);
    rg_download_req_t req2 = {
        .url = p2v(url_buf),
        .dest_path = p2v(f2_dest),
        .part_path = p2v(f2_part),
        .expected_checksum = p2v(sc.payload_sha256),
        .stored_total = -1,
        .retry_delay_scale_ms = 1,
    };
    rg_download_result_t res2 = { 0 };
    RG_P2_CHECK(rg_net_download_file(&nctx, &fs, &req2, &res2) == PROVEN_OK);
    RG_P2_CHECK(res2.outcome == RG_DL_OK);
    RG_P2_CHECK(strcmp(res2.computed_sha256, sc.payload_sha256) == 0);
    RG_P2_CHECK(proven_u8str_view_eq(proven_u8str_as_view(&res2.validator), p2v("\"v1\"")));
    proven_u64 fsz = 0;
    RG_P2_CHECK(fs.file_size(fs.ctx, f2_dest, &fsz) && fsz == sizeof(sc.payload));
    RG_P2_CHECK(!fs.file_size(fs.ctx, f2_part, &fsz));
    rg_download_result_destroy(alloc, &res2);
    (void)remove(f2_dest);

    /* 3. 206 Partial Content resume with Range + If-Range */
    const char *f3_dest = "build/p2_res.msi";
    const char *f3_part = "build/p2_res.msi.part";
    (void)remove(f3_dest);
    FILE *fp = fopen(f3_part, "wb");
    RG_P2_CHECK(fp != nullptr);
    if (fp) {
        RG_P2_CHECK(fwrite(sc.payload, 1, 8, fp) == 8);
        (void)fclose(fp);
    }
    snprintf(url_buf, sizeof(url_buf), "http://127.0.0.1:%u/resume.msi", (unsigned)bound.port);
    rg_download_req_t req3 = {
        .url = p2v(url_buf),
        .dest_path = p2v(f3_dest),
        .part_path = p2v(f3_part),
        .validator = p2v("\"v1\""),
        .expected_checksum = p2v(sc.payload_sha256),
        .stored_total = 256,
        .retry_delay_scale_ms = 1,
    };
    rg_download_result_t res3 = { 0 };
    RG_P2_CHECK(rg_net_download_file(&nctx, &fs, &req3, &res3) == PROVEN_OK);
    RG_P2_CHECK(res3.outcome == RG_DL_OK && res3.http_status == 206);
    RG_P2_CHECK(strcmp(res3.computed_sha256, sc.payload_sha256) == 0);
    rg_download_result_destroy(alloc, &res3);
    (void)remove(f3_dest);

    /* 4. 200 OK restart when server ETag changed (never splice stale .part) */
    const char *f4_dest = "build/p2_chg.msi";
    const char *f4_part = "build/p2_chg.msi.part";
    (void)remove(f4_dest);
    fp = fopen(f4_part, "wb");
    if (fp) {
        (void)fwrite("STALE", 1, 5, fp);
        (void)fclose(fp);
    }
    snprintf(url_buf, sizeof(url_buf), "http://127.0.0.1:%u/etag-changed.msi", (unsigned)bound.port);
    rg_download_req_t req4 = {
        .url = p2v(url_buf),
        .dest_path = p2v(f4_dest),
        .part_path = p2v(f4_part),
        .validator = p2v("\"old\""),
        .stored_total = 100,
        .retry_delay_scale_ms = 1,
    };
    rg_download_result_t res4 = { 0 };
    RG_P2_CHECK(rg_net_download_file(&nctx, &fs, &req4, &res4) == PROVEN_OK);
    RG_P2_CHECK(res4.outcome == RG_DL_OK && res4.http_status == 200);
    RG_P2_CHECK(res4.bytes_done == sizeof("fresh-file-after-change") - 1);
    rg_download_result_destroy(alloc, &res4);
    (void)remove(f4_dest);

    /* 5. Checksum mismatch deletes .part and keeps dest absent */
    const char *f5_dest = "build/p2_bad.msi";
    const char *f5_part = "build/p2_bad.msi.part";
    (void)remove(f5_dest);
    (void)remove(f5_part);
    snprintf(url_buf, sizeof(url_buf), "http://127.0.0.1:%u/pkg.msi", (unsigned)bound.port);
    rg_download_req_t req5 = {
        .url = p2v(url_buf),
        .dest_path = p2v(f5_dest),
        .part_path = p2v(f5_part),
        .expected_checksum = p2v("0000000000000000000000000000000000000000000000000000000000000000"),
        .stored_total = -1,
        .retry_delay_scale_ms = 1,
    };
    rg_download_result_t res5 = { 0 };
    RG_P2_CHECK(rg_net_download_file(&nctx, &fs, &req5, &res5) == PROVEN_OK);
    RG_P2_CHECK(res5.outcome == RG_DL_CHECKSUM_MISMATCH);
    RG_P2_CHECK(!fs.file_size(fs.ctx, f5_dest, &fsz));
    RG_P2_CHECK(!fs.file_size(fs.ctx, f5_part, &fsz));
    rg_download_result_destroy(alloc, &res5);

    /* 6. Mid-download cancel */
    const char *f6_dest = "build/p2_can.msi";
    const char *f6_part = "build/p2_can.msi.part";
    (void)remove(f6_dest);
    (void)remove(f6_part);
    sc.cancel_trigger = false;
    snprintf(url_buf, sizeof(url_buf), "http://127.0.0.1:%u/cancel.msi", (unsigned)bound.port);
    rg_download_req_t req6 = {
        .url = p2v(url_buf),
        .dest_path = p2v(f6_dest),
        .part_path = p2v(f6_part),
        .stored_total = -1,
        .retry_delay_scale_ms = 1,
        .cancel_flag = &sc.cancel_trigger,
        .progress_cb = p2_cancel_cb,
        .progress_user = &sc,
    };
    rg_download_result_t res6 = { 0 };
    RG_P2_CHECK(rg_net_download_file(&nctx, &fs, &req6, &res6) == PROVEN_OK);
    RG_P2_CHECK(res6.outcome == RG_DL_CANCELED);
    RG_P2_CHECK(!fs.file_size(fs.ctx, f6_dest, &fsz));
    rg_download_result_destroy(alloc, &res6);

    rg_net_ctx_destroy(&nctx);
    proven_http_server_stop(srv);
    (void)proven_thread_join(&th);
    proven_http_server_destroy(srv);

    RG_P2_CHECK(proven_alloc_check_live(&ac) == 0);
    RG_P2_CHECK(ac.faults == 0);
}
