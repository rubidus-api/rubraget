/* SPDX-License-Identifier: MIT */
#include "rg_version.h"
#include "test_p1.h"
#include "test_p2.h"

#include <stdio.h>

static int g_failures = 0;

#define RG_ASSERT_TRUE(expr)                                                       \
    do {                                                                           \
        if (!(expr)) {                                                             \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            g_failures++;                                                          \
        }                                                                          \
    } while (0)

static proven_u8str_view_t v(const char *s) {
    return proven_u8str_view_from_cstr(s);
}

static void test_natural_compare(void) {
    RG_ASSERT_TRUE(rg_natural_compare(v("0.3.9"), v("0.3.10")) < 0);
    RG_ASSERT_TRUE(rg_natural_compare(v("0.3.10"), v("0.3.9")) > 0);
    RG_ASSERT_TRUE(rg_natural_compare(v("file2"), v("File10")) < 0);
    RG_ASSERT_TRUE(rg_natural_compare(v("RubraView"), v("rubraview")) == 0);
    RG_ASSERT_TRUE(rg_natural_compare(v("v1"), v("v01")) < 0);
    RG_ASSERT_TRUE(rg_natural_compare(v(""), v("")) == 0);
    RG_ASSERT_TRUE(rg_natural_compare(v(""), v("1")) < 0);
}

static void test_version_compare(void) {
    RG_ASSERT_TRUE(rg_version_compare(v("v1.0.3"), v("1.0.3")) == 0);
    RG_ASSERT_TRUE(rg_version_compare(v("V1.0.3"), v("1.0.3.0")) == 0);
    RG_ASSERT_TRUE(rg_version_compare(v("1.0"), v("1.0.0.0")) == 0);
    RG_ASSERT_TRUE(rg_version_compare(v(" 1.74.0 "), v("v1.75.1")) < 0);
    RG_ASSERT_TRUE(rg_version_compare(v("1.76.0"), v("1.75.1")) > 0);
    RG_ASSERT_TRUE(rg_version_compare(v("1.0.3.1"), v("1.0.3")) > 0);
    RG_ASSERT_TRUE(rg_version_compare(v("0.0.0"), v("0")) == 0);
    RG_ASSERT_TRUE(rg_version_compare(v("1.0"), v("1.0-beta")) < 0);
    RG_ASSERT_TRUE(rg_version_compare(v("1.0-beta1"), v("1.0-beta2")) < 0);
}

static void test_version_classify(void) {
    RG_ASSERT_TRUE(rg_version_classify(v("1.74.0"), v("")) == RG_UPDATE_UNKNOWN);
    RG_ASSERT_TRUE(rg_version_classify(v(""), v("   ")) == RG_UPDATE_UNKNOWN);
    RG_ASSERT_TRUE(rg_version_classify(v(""), v("1.75.1")) == RG_UPDATE_NOT_INSTALLED);
    RG_ASSERT_TRUE(rg_version_classify(v("  "), v("1.75.1")) == RG_UPDATE_NOT_INSTALLED);
    RG_ASSERT_TRUE(rg_version_classify(v("1.74.0"), v("v1.75.1")) == RG_UPDATE_NEEDED);
    RG_ASSERT_TRUE(rg_version_classify(v("1.0.3.0"), v("v1.0.3")) == RG_UPDATE_UP_TO_DATE);
    RG_ASSERT_TRUE(rg_version_classify(v("1.76.0"), v("1.75.1")) == RG_UPDATE_LOCAL_NEWER);
}

int main(void) {
    test_natural_compare();
    test_version_compare();
    test_version_classify();
    rg_test_p1_run(&g_failures);
    rg_test_p2_run(&g_failures);
    if (g_failures != 0) {
        fprintf(stderr, "rubraget-tests: %d failure(s)\n", g_failures);
        return 1;
    }
    printf("rubraget-tests: all checks passed\n");
    return 0;
}
