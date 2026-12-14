/* SPDX-License-Identifier: MIT */
#ifndef RUBRAGET_WIN_INSTALLED_H
#define RUBRAGET_WIN_INSTALLED_H

#include <stdbool.h>

/**
 * @brief Detect locally installed version using:
 *   1. MSI UpgradeCode (MsiEnumRelatedProductsW + MsiGetProductInfoW)
 *   2. Uninstall registry DisplayName -> DisplayVersion (HKLM, WOW6432Node, HKCU)
 *   3. PE file version resource (GetFileVersionInfoW) when exe_path is provided.
 */
bool rg_win_detect_installed(
    const char *upgrade_code_utf8,
    const char *product_name_utf8,
    const char *exe_path_utf8,
    char *out_version,
    int out_cap);

/**
 * @brief Lookup installed MSI ProductCode GUID (`{...}`) from an UpgradeCode GUID.
 */
bool rg_win_find_installed_product_code(
    const char *upgrade_code_utf8,
    char *out_product_code,
    int out_cap);

/**
 * @brief Read UpgradeCode, ProductName, and ProductVersion from a local .msi file.
 */
bool rg_win_read_msi_info(
    const char *msi_path_utf8,
    char *out_upgrade_code, int uc_cap,
    char *out_product_name, int pn_cap,
    char *out_version, int ver_cap);

#endif /* RUBRAGET_WIN_INSTALLED_H */
