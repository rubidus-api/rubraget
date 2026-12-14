/* SPDX-License-Identifier: MIT */
#ifndef RUBRAGET_RG_VERSION_H
#define RUBRAGET_RG_VERSION_H

#include "proven/u8str.h"

/** @brief Comparison result of locally installed vs latest discovered version. */
typedef enum {
    RG_UPDATE_UNKNOWN = 0,
    RG_UPDATE_NOT_INSTALLED,
    RG_UPDATE_NEEDED,
    RG_UPDATE_UP_TO_DATE,
    RG_UPDATE_LOCAL_NEWER,
} rg_update_state_t;

/**
 * @brief Windows Explorer (StrCmpLogicalW) natural comparison.
 *
 * Digit runs compare by numeric value (with fewer leading zeros sorting first on ties);
 * non-digits compare ASCII case-insensitively.
 *
 * @return <0 if a < b, 0 if equal, >0 if a > b.
 */
[[nodiscard]] int rg_natural_compare(proven_u8str_view_t a, proven_u8str_view_t b);

/**
 * @brief Compare two version strings with optional leading 'v'/'V' and MSI 4-part '.0' normalization.
 *
 * When both strings (after trimming whitespace and optional leading 'v'/'V') are pure
 * dot-separated numeric segments, trailing '.0' segments are treated as zero so that
 * e.g. "1.0.3" and "1.0.3.0" compare equal. Otherwise falls back to rg_natural_compare.
 *
 * @return <0 if a < b, 0 if equal, >0 if a > b.
 */
[[nodiscard]] int rg_version_compare(proven_u8str_view_t a, proven_u8str_view_t b);

/**
 * @brief Classify whether an item needs installation or upgrade against latest.
 */
[[nodiscard]] rg_update_state_t rg_version_classify(
    proven_u8str_view_t installed,
    proven_u8str_view_t latest);

#endif /* RUBRAGET_RG_VERSION_H */
