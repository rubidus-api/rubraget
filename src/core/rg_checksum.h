/* SPDX-License-Identifier: MIT */
#ifndef RUBRAGET_RG_CHECKSUM_H
#define RUBRAGET_RG_CHECKSUM_H

#include "proven/error.h"
#include "proven/hash_legacy.h"
#include "proven/sha2.h"
#include "proven/u8str.h"

typedef enum {
    RG_HASH_NONE = 0,
    RG_HASH_MD5,
    RG_HASH_SHA1,
    RG_HASH_SHA256,
    RG_HASH_SHA512,
} rg_hash_alg_t;

typedef struct {
    rg_hash_alg_t alg;
    proven_byte_t digest[PROVEN_SHA512_SIZE];
    proven_size_t digest_len;
    char hex[129];
} rg_checksum_spec_t;

typedef struct {
    rg_hash_alg_t alg;
    union {
        proven_md5_t md5;
        proven_sha1_t sha1;
        proven_sha256_t sha256;
        proven_sha512_t sha512;
    } state;
} rg_hasher_t;

/** @brief Parse plain hex, labeled hex ("sha256: ..."), or GNU sha256sum output line. */
[[nodiscard]] proven_err_t rg_checksum_parse(
    proven_u8str_view_t input,
    rg_checksum_spec_t *out);

/** @brief Find a filename's checksum in a SHA256SUMS-formatted text block. */
[[nodiscard]] proven_err_t rg_checksum_find_in_sums(
    proven_u8str_view_t sums_text,
    proven_u8str_view_t filename,
    rg_checksum_spec_t *out);

/** @brief Initialize a streaming hasher for `alg`. */
[[nodiscard]] proven_err_t rg_hasher_init(rg_hasher_t *h, rg_hash_alg_t alg);

/** @brief Feed bytes into a streaming hasher. */
void rg_hasher_update(rg_hasher_t *h, proven_mem_view_t data);

/** @brief Finalize digest bytes into `out_digest` (up to 64 bytes) and return length. */
[[nodiscard]] proven_err_t rg_hasher_final(
    rg_hasher_t *h,
    proven_byte_t out_digest[PROVEN_SHA512_SIZE],
    proven_size_t *out_len);

/** @brief Convert raw digest bytes for `alg` into lowercase NUL-terminated hex. */
[[nodiscard]] proven_err_t rg_hasher_to_hex(
    rg_hash_alg_t alg,
    const proven_byte_t *digest,
    proven_size_t digest_len,
    char out_hex[129]);

/** @brief Constant-length comparison against expected spec. */
[[nodiscard]] bool rg_checksum_matches(
    const rg_checksum_spec_t *expected,
    const proven_byte_t *actual,
    proven_size_t actual_len);

#endif /* RUBRAGET_RG_CHECKSUM_H */
