/* SPDX-License-Identifier: MIT */
#include "rg_checksum.h"

#include "proven/bytes.h"

#include <string.h>

static proven_size_t rg_alg_digest_len(rg_hash_alg_t alg) {
    switch (alg) {
    case RG_HASH_MD5: return PROVEN_MD5_SIZE;
    case RG_HASH_SHA1: return PROVEN_SHA1_SIZE;
    case RG_HASH_SHA256: return PROVEN_SHA256_SIZE;
    case RG_HASH_SHA512: return PROVEN_SHA512_SIZE;
    default: return 0;
    }
}

static rg_hash_alg_t rg_alg_from_hex_len(proven_size_t hex_len) {
    switch (hex_len) {
    case 32: return RG_HASH_MD5;
    case 40: return RG_HASH_SHA1;
    case 64: return RG_HASH_SHA256;
    case 128: return RG_HASH_SHA512;
    default: return RG_HASH_NONE;
    }
}

static rg_hash_alg_t rg_parse_alg_label(proven_u8str_view_t label) {
    proven_u8str_view_t t = proven_u8str_view_trim(label);
    if (proven_u8str_view_eq_ascii_ci(t, PROVEN_LIT("md5"))) return RG_HASH_MD5;
    if (proven_u8str_view_eq_ascii_ci(t, PROVEN_LIT("sha1")) ||
        proven_u8str_view_eq_ascii_ci(t, PROVEN_LIT("sha-1"))) return RG_HASH_SHA1;
    if (proven_u8str_view_eq_ascii_ci(t, PROVEN_LIT("sha256")) ||
        proven_u8str_view_eq_ascii_ci(t, PROVEN_LIT("sha-256"))) return RG_HASH_SHA256;
    if (proven_u8str_view_eq_ascii_ci(t, PROVEN_LIT("sha512")) ||
        proven_u8str_view_eq_ascii_ci(t, PROVEN_LIT("sha-512"))) return RG_HASH_SHA512;
    return RG_HASH_NONE;
}

proven_err_t rg_checksum_parse(
    proven_u8str_view_t input,
    rg_checksum_spec_t *out) {
    if (!out) return PROVEN_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));

    proven_u8str_view_t s = proven_u8str_view_trim(input);
    if (s.size == 0 || !s.ptr) return PROVEN_ERR_INVALID_FORMAT;

    rg_hash_alg_t labeled_alg = RG_HASH_NONE;
    proven_size_t colon = proven_u8str_view_find(s, 0, PROVEN_LIT(":"));
    if (colon != PROVEN_INDEX_NOT_FOUND && colon <= 10) {
        labeled_alg = rg_parse_alg_label(proven_u8str_view_slice(s, 0, colon));
        if (labeled_alg == RG_HASH_NONE) {
            return PROVEN_ERR_INVALID_FORMAT;
        }
        s = proven_u8str_view_trim_start(
            proven_u8str_view_slice(s, colon + 1, s.size - (colon + 1)));
    }

    proven_size_t hex_len = 0;
    while (hex_len < s.size && proven_ascii_is_xdigit(s.ptr[hex_len])) {
        hex_len++;
    }
    if (hex_len == 0) return PROVEN_ERR_INVALID_FORMAT;
    if (hex_len < s.size && !proven_ascii_is_space(s.ptr[hex_len])) {
        return PROVEN_ERR_INVALID_FORMAT;
    }

    rg_hash_alg_t detected = rg_alg_from_hex_len(hex_len);
    if (detected == RG_HASH_NONE) return PROVEN_ERR_INVALID_FORMAT;
    if (labeled_alg != RG_HASH_NONE && labeled_alg != detected) {
        return PROVEN_ERR_INVALID_FORMAT;
    }

    out->alg = detected;
    out->digest_len = hex_len / 2;
    for (proven_size_t i = 0; i < out->digest_len; i++) {
        proven_u8 hi = proven_ascii_digit_value(s.ptr[2 * i]);
        proven_u8 lo = proven_ascii_digit_value(s.ptr[2 * i + 1]);
        out->digest[i] = (proven_byte_t)((hi << 4) | lo);
        out->hex[2 * i] = (char)proven_ascii_lower(s.ptr[2 * i]);
        out->hex[2 * i + 1] = (char)proven_ascii_lower(s.ptr[2 * i + 1]);
    }
    out->hex[hex_len] = '\0';
    return PROVEN_OK;
}

static proven_u8str_view_t rg_strip_dot_slash(proven_u8str_view_t v) {
    proven_u8str_view_t t = proven_u8str_view_trim(v);
    if (proven_u8str_view_starts_with(t, PROVEN_LIT("./"))) {
        return proven_u8str_view_slice(t, 2, t.size - 2);
    }
    return t;
}

proven_err_t rg_checksum_find_in_sums(
    proven_u8str_view_t sums_text,
    proven_u8str_view_t filename,
    rg_checksum_spec_t *out) {
    if (!out) return PROVEN_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    proven_u8str_view_t target = rg_strip_dot_slash(filename);
    if (target.size == 0 || !sums_text.ptr || sums_text.size == 0) {
        return PROVEN_ERR_NOT_FOUND;
    }

    proven_u8str_view_split_t lines = proven_u8str_view_split(sums_text, PROVEN_LIT("\n"));
    proven_u8str_view_t line = { 0 };
    while (proven_u8str_view_split_next(&lines, &line)) {
        proven_u8str_view_t t = proven_u8str_view_trim(line);
        if (t.size == 0 || t.ptr[0] == '#') continue;

        rg_checksum_spec_t spec = { 0 };
        if (rg_checksum_parse(t, &spec) != PROVEN_OK) continue;

        proven_size_t hex_chars = spec.digest_len * 2;
        if (hex_chars >= t.size) continue;
        proven_u8str_view_t rest = proven_u8str_view_trim_start(
            proven_u8str_view_slice(t, hex_chars, t.size - hex_chars));
        if (rest.size > 0 && rest.ptr[0] == '*') {
            rest = proven_u8str_view_slice(rest, 1, rest.size - 1);
        }
        rest = rg_strip_dot_slash(rest);
        if (proven_u8str_view_eq(rest, target)) {
            *out = spec;
            return PROVEN_OK;
        }
    }
    return PROVEN_ERR_NOT_FOUND;
}

proven_err_t rg_hasher_init(rg_hasher_t *h, rg_hash_alg_t alg) {
    if (!h) return PROVEN_ERR_INVALID_ARG;
    memset(h, 0, sizeof(*h));
    h->alg = alg;
    switch (alg) {
    case RG_HASH_MD5: proven_md5_init(&h->state.md5); return PROVEN_OK;
    case RG_HASH_SHA1: proven_sha1_init(&h->state.sha1); return PROVEN_OK;
    case RG_HASH_SHA256: proven_sha256_init(&h->state.sha256); return PROVEN_OK;
    case RG_HASH_SHA512: proven_sha512_init(&h->state.sha512); return PROVEN_OK;
    default: h->alg = RG_HASH_NONE; return PROVEN_ERR_INVALID_ARG;
    }
}

void rg_hasher_update(rg_hasher_t *h, proven_mem_view_t data) {
    if (!h || !data.ptr || data.size == 0) return;
    switch (h->alg) {
    case RG_HASH_MD5: proven_md5_update(&h->state.md5, data); break;
    case RG_HASH_SHA1: proven_sha1_update(&h->state.sha1, data); break;
    case RG_HASH_SHA256: proven_sha256_update(&h->state.sha256, data); break;
    case RG_HASH_SHA512: proven_sha512_update(&h->state.sha512, data); break;
    default: break;
    }
}

proven_err_t rg_hasher_final(
    rg_hasher_t *h,
    proven_byte_t out_digest[PROVEN_SHA512_SIZE],
    proven_size_t *out_len) {
    if (!h || !out_digest || !out_len) return PROVEN_ERR_INVALID_ARG;
    *out_len = 0;
    memset(out_digest, 0, PROVEN_SHA512_SIZE);
    switch (h->alg) {
    case RG_HASH_MD5:
        proven_md5_final(&h->state.md5, out_digest);
        *out_len = PROVEN_MD5_SIZE;
        return PROVEN_OK;
    case RG_HASH_SHA1:
        proven_sha1_final(&h->state.sha1, out_digest);
        *out_len = PROVEN_SHA1_SIZE;
        return PROVEN_OK;
    case RG_HASH_SHA256:
        proven_sha256_final(&h->state.sha256, out_digest);
        *out_len = PROVEN_SHA256_SIZE;
        return PROVEN_OK;
    case RG_HASH_SHA512:
        proven_sha512_final(&h->state.sha512, out_digest);
        *out_len = PROVEN_SHA512_SIZE;
        return PROVEN_OK;
    default:
        return PROVEN_ERR_INVALID_STATE;
    }
}

proven_err_t rg_hasher_to_hex(
    rg_hash_alg_t alg,
    const proven_byte_t *digest,
    proven_size_t digest_len,
    char out_hex[129]) {
    if (!digest || !out_hex) return PROVEN_ERR_INVALID_ARG;
    proven_size_t expected = rg_alg_digest_len(alg);
    if (expected == 0 || digest_len != expected) return PROVEN_ERR_INVALID_ARG;
    static const char hex_digits[] = "0123456789abcdef";
    for (proven_size_t i = 0; i < digest_len; i++) {
        out_hex[2 * i] = hex_digits[(digest[i] >> 4) & 0x0f];
        out_hex[2 * i + 1] = hex_digits[digest[i] & 0x0f];
    }
    out_hex[2 * digest_len] = '\0';
    return PROVEN_OK;
}

bool rg_checksum_matches(
    const rg_checksum_spec_t *expected,
    const proven_byte_t *actual,
    proven_size_t actual_len) {
    if (!expected || !actual || expected->alg == RG_HASH_NONE) return false;
    if (expected->digest_len == 0 || expected->digest_len != actual_len) return false;
    proven_byte_t diff = 0;
    for (proven_size_t i = 0; i < actual_len; i++) {
        diff |= (proven_byte_t)(expected->digest[i] ^ actual[i]);
    }
    return diff == 0;
}
