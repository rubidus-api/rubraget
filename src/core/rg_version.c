/* SPDX-License-Identifier: MIT */
#include "rg_version.h"

static bool rg_is_digit(proven_byte_t c) {
    return c >= '0' && c <= '9';
}

static bool rg_is_space(proven_byte_t c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static proven_byte_t rg_ascii_lower(proven_byte_t c) {
    if (c >= 'A' && c <= 'Z') {
        return (proven_byte_t)(c + ('a' - 'A'));
    }
    return c;
}

static proven_u8str_view_t rg_normalize_view(proven_u8str_view_t s) {
    if (!s.ptr || s.size == 0) {
        return (proven_u8str_view_t){ .ptr = nullptr, .size = 0 };
    }
    proven_size_t start = 0;
    proven_size_t end = s.size;
    while (start < end && rg_is_space(s.ptr[start])) {
        start++;
    }
    while (end > start && rg_is_space(s.ptr[end - 1])) {
        end--;
    }
    return (proven_u8str_view_t){ .ptr = s.ptr + start, .size = end - start };
}

static proven_u8str_view_t rg_strip_v_prefix(proven_u8str_view_t s) {
    if (s.size >= 2 && (s.ptr[0] == 'v' || s.ptr[0] == 'V') && rg_is_digit(s.ptr[1])) {
        return (proven_u8str_view_t){ .ptr = s.ptr + 1, .size = s.size - 1 };
    }
    return s;
}

static int rg_compare_digit_slice(
    const proven_byte_t *a, proven_size_t a_len,
    const proven_byte_t *b, proven_size_t b_len) {
    proven_size_t az = 0;
    while (az + 1 < a_len && a[az] == '0') az++;
    proven_size_t bz = 0;
    while (bz + 1 < b_len && b[bz] == '0') bz++;

    proven_size_t a_sig = a_len - az;
    proven_size_t b_sig = b_len - bz;
    if (a_sig != b_sig) {
        return a_sig < b_sig ? -1 : 1;
    }
    for (proven_size_t k = 0; k < a_sig; k++) {
        if (a[az + k] != b[bz + k]) {
            return a[az + k] < b[bz + k] ? -1 : 1;
        }
    }
    return 0;
}

int rg_natural_compare(proven_u8str_view_t a_in, proven_u8str_view_t b_in) {
    const proven_byte_t *ap = a_in.ptr ? a_in.ptr : (const proven_byte_t *)"";
    const proven_byte_t *bp = b_in.ptr ? b_in.ptr : (const proven_byte_t *)"";
    proven_size_t an = a_in.ptr ? a_in.size : 0;
    proven_size_t bn = b_in.ptr ? b_in.size : 0;

    proven_size_t i = 0;
    proven_size_t j = 0;
    while (i < an && j < bn) {
        if (rg_is_digit(ap[i]) && rg_is_digit(bp[j])) {
            proven_size_t si = i;
            proven_size_t sj = j;
            while (i < an && rg_is_digit(ap[i])) i++;
            while (j < bn && rg_is_digit(bp[j])) j++;

            int cmp = rg_compare_digit_slice(ap + si, i - si, bp + sj, j - sj);
            if (cmp != 0) return cmp;

            if ((i - si) != (j - sj)) {
                return (i - si) < (j - sj) ? -1 : 1;
            }
            continue;
        }
        proven_byte_t ca = rg_ascii_lower(ap[i]);
        proven_byte_t cb = rg_ascii_lower(bp[j]);
        if (ca != cb) {
            return ca < cb ? -1 : 1;
        }
        i++;
        j++;
    }
    proven_size_t rest_a = an - i;
    proven_size_t rest_b = bn - j;
    if (rest_a == rest_b) return 0;
    return rest_a < rest_b ? -1 : 1;
}

static bool rg_is_pure_dot_numeric(proven_u8str_view_t s) {
    if (s.size == 0 || !s.ptr) return false;
    bool prev_dot = true;
    for (proven_size_t i = 0; i < s.size; i++) {
        if (s.ptr[i] == '.') {
            if (prev_dot) return false;
            prev_dot = true;
        } else if (rg_is_digit(s.ptr[i])) {
            prev_dot = false;
        } else {
            return false;
        }
    }
    return !prev_dot;
}

static proven_u8str_view_t rg_next_dot_segment(proven_u8str_view_t s, proven_size_t *cursor) {
    if (*cursor >= s.size) {
        return (proven_u8str_view_t){ .ptr = (const proven_byte_t *)"0", .size = 1 };
    }
    proven_size_t start = *cursor;
    proven_size_t end = start;
    while (end < s.size && s.ptr[end] != '.') {
        end++;
    }
    *cursor = (end < s.size) ? end + 1 : end;
    return (proven_u8str_view_t){ .ptr = s.ptr + start, .size = end - start };
}

int rg_version_compare(proven_u8str_view_t a_in, proven_u8str_view_t b_in) {
    proven_u8str_view_t a = rg_strip_v_prefix(rg_normalize_view(a_in));
    proven_u8str_view_t b = rg_strip_v_prefix(rg_normalize_view(b_in));

    if (rg_is_pure_dot_numeric(a) && rg_is_pure_dot_numeric(b)) {
        proven_size_t ca = 0;
        proven_size_t cb = 0;
        while (ca < a.size || cb < b.size) {
            proven_u8str_view_t sa = rg_next_dot_segment(a, &ca);
            proven_u8str_view_t sb = rg_next_dot_segment(b, &cb);
            int cmp = rg_compare_digit_slice(sa.ptr, sa.size, sb.ptr, sb.size);
            if (cmp != 0) return cmp;
        }
        return 0;
    }
    return rg_natural_compare(a, b);
}

rg_update_state_t rg_version_classify(
    proven_u8str_view_t installed_in,
    proven_u8str_view_t latest_in) {
    proven_u8str_view_t latest = rg_normalize_view(latest_in);
    if (latest.size == 0) {
        return RG_UPDATE_UNKNOWN;
    }
    proven_u8str_view_t installed = rg_normalize_view(installed_in);
    if (installed.size == 0) {
        return RG_UPDATE_NOT_INSTALLED;
    }
    int cmp = rg_version_compare(installed, latest);
    if (cmp < 0) return RG_UPDATE_NEEDED;
    if (cmp > 0) return RG_UPDATE_LOCAL_NEWER;
    return RG_UPDATE_UP_TO_DATE;
}
