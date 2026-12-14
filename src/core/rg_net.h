/* SPDX-License-Identifier: MIT */
#ifndef RUBRAGET_RG_NET_H
#define RUBRAGET_RG_NET_H

#include "rg_checksum.h"

#include "proven/allocator.h"
#include "proven/cert.h"
#include "proven/error.h"
#include "proven/tls.h"
#include "proven/u8str.h"

typedef struct {
    void *ctx;
    void *(*open_read)(void *ctx, const char *path);
    void *(*open_write_trunc)(void *ctx, const char *path);
    void *(*open_append)(void *ctx, const char *path);
    proven_size_t (*read)(void *ctx, void *fh, proven_byte_t *buf, proven_size_t cap);
    bool (*write)(void *ctx, void *fh, const proven_byte_t *buf, proven_size_t len);
    void (*close)(void *ctx, void *fh);
    bool (*file_size)(void *ctx, const char *path, proven_u64 *out_size);
    bool (*remove_file)(void *ctx, const char *path);
    bool (*replace_file)(void *ctx, const char *src_path, const char *dst_path);
} rg_net_fs_t;

/** @brief Default stdio-backed filesystem callbacks for POSIX/tests. */
[[nodiscard]] rg_net_fs_t rg_net_fs_stdio(void);

typedef struct {
    proven_allocator_t alloc;
    proven_cert_store_t *anchors;
    proven_tls_config_t *tls_cfg;
    proven_u8str_t user_agent;
    proven_u32 connect_timeout_ms;
    proven_u32 io_timeout_ms;
} rg_net_ctx_t;

typedef void (*rg_progress_fn)(void *user, proven_u64 bytes_done, proven_i64 total_bytes);

typedef struct {
    proven_u8str_view_t url;
    proven_u8str_view_t dest_path;
    proven_u8str_view_t part_path;
    proven_u8str_view_t validator;
    proven_u8str_view_t expected_checksum;
    proven_u8str_view_t allowed_http_origin;
    proven_i64 stored_total;          /* -1 when unknown */
    proven_u32 retry_delay_scale_ms;  /* 0 defaults to 1000 (2/5/10 s); 1 for fast tests */
    volatile bool *cancel_flag;
    rg_progress_fn progress_cb;
    void *progress_user;
} rg_download_req_t;

typedef enum {
    RG_DL_OK = 0,
    RG_DL_ASK_HTTP,
    RG_DL_CHECKSUM_MISMATCH,
    RG_DL_CANCELED,
    RG_DL_FAILED,
} rg_download_outcome_t;

typedef struct {
    rg_download_outcome_t outcome;
    int http_status;
    proven_u64 bytes_done;
    proven_i64 total_bytes;
    proven_u8str_t validator;
    char computed_sha256[65];
    proven_u8str_t pending_http_url;
    proven_u8str_t error_msg;
} rg_download_result_t;

/** @brief Initialize HTTP/TLS context (loads system root anchors or custom CA PEM). */
[[nodiscard]] proven_err_t rg_net_ctx_init(
    proven_allocator_t alloc,
    proven_u8str_view_t custom_ca_pem,
    proven_u8str_view_t user_agent,
    rg_net_ctx_t *out);

void rg_net_ctx_destroy(rg_net_ctx_t *ctx);

/** @brief Fetch UTF-8 text (e.g. GitHub Releases JSON or SHA256SUMS) up to `max_bytes`. */
[[nodiscard]] proven_err_t rg_net_fetch_text(
    rg_net_ctx_t *ctx,
    proven_u8str_view_t url,
    proven_u8str_view_t accept_hdr,
    proven_size_t max_bytes,
    int *out_status,
    proven_u8str_t *out_body,
    proven_u8str_t *out_downgrade_url);

/** @brief Download file with .part staging, Range/If-Range resume, 2/5/10s retries, and checksum check. */
[[nodiscard]] proven_err_t rg_net_download_file(
    rg_net_ctx_t *ctx,
    const rg_net_fs_t *fs,
    const rg_download_req_t *req,
    rg_download_result_t *out);

void rg_download_result_destroy(proven_allocator_t alloc, rg_download_result_t *r);

/** @brief Extract asset SHA-256 digest from GitHub Releases API JSON for `asset_url`. */
[[nodiscard]] proven_err_t rg_net_extract_github_asset_digest(
    proven_u8str_view_t json,
    proven_u8str_view_t asset_url,
    proven_allocator_t alloc,
    rg_checksum_spec_t *out_spec);

/** @brief Find sibling SHA256SUMS download URL in the same release object as `asset_url`. */
[[nodiscard]] proven_err_t rg_net_find_sums_url(
    proven_u8str_view_t json,
    proven_u8str_view_t asset_url,
    proven_allocator_t alloc,
    proven_u8str_t *out_url);

#endif /* RUBRAGET_RG_NET_H */
