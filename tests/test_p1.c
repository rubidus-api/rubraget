/* SPDX-License-Identifier: MIT */
#include "test_p1.h"

#include "rg_checksum.h"
#include "rg_http_util.h"
#include "rg_index_match.h"
#include "rg_preset.h"
#include "rg_queue.h"
#include "rg_resume.h"
#include "rg_self_ops.h"
#include "rg_settings.h"
#include "rg_template.h"

#include "proven/alloc_check.h"
#include "proven/heap.h"

#include <stdio.h>
#include <string.h>

static int *g_p1_fail = nullptr;

#define RG_P1_CHECK(expr)                                                          \
    do {                                                                           \
        if (!(expr)) {                                                             \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            (*g_p1_fail)++;                                                        \
        }                                                                          \
    } while (0)

static proven_u8str_view_t pv(const char *s) {
    return proven_u8str_view_from_cstr(s);
}

static bool pview_eq(proven_u8str_view_t a, const char *b) {
    return proven_u8str_view_eq(a, pv(b)) != 0;
}

static void test_template(proven_allocator_t alloc) {
    proven_u8str_view_t tmpl = pv("https://github.com/rubidus-api/rubraview/releases/download/v{1}/rubraview-v{1}-{arch}.msi");
    rg_template_tokens_t toks = { 0 };
    RG_P1_CHECK(rg_template_extract(tmpl, &toks) == PROVEN_OK);
    RG_P1_CHECK(toks.count == 2);
    RG_P1_CHECK(strcmp(toks.names[0], "1") == 0);
    RG_P1_CHECK(strcmp(toks.names[1], "arch") == 0);

    proven_u8str_t out = { 0 };
    proven_u8str_view_t vals[] = { pv("1.75.1"), pv("x64") };
    RG_P1_CHECK(rg_template_resolve_positional(tmpl, vals, 2, alloc, &out) == PROVEN_OK);
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&out),
        "https://github.com/rubidus-api/rubraview/releases/download/v1.75.1/rubraview-v1.75.1-x64.msi"));
    proven_u8str_destroy(alloc, &out);

    rg_template_binding_t b[] = { { .name = pv("1"), .value = pv("1.0.3") } };
    RG_P1_CHECK(rg_template_resolve(
        pv("https://example.com/{1}/{missing}/app.msi"), b, 1, alloc, &out) == PROVEN_OK);
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&out), "https://example.com/1.0.3//app.msi"));
    proven_u8str_destroy(alloc, &out);

    RG_P1_CHECK(rg_template_resolve(pv("https://example.com/static.msi"), nullptr, 0, alloc, &out) == PROVEN_OK);
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&out), "https://example.com/static.msi"));
    proven_u8str_destroy(alloc, &out);
}

static void test_index_match(proven_allocator_t alloc) {
    proven_u8str_view_t pat = pv("https://github.com/rubidus-api/rubraview/releases/download/v{1}/rubraview-v{1}.msi");
    proven_u8str_view_t json = pv(
        "[{"
        "\"browser_download_url\":\"https:\\/\\/github.com\\/rubidus-api\\/rubraview\\/releases\\/download\\/v0.3.9\\/rubraview-v0.3.9.msi\""
        "},{"
        "\"browser_download_url\":\"https:\\/\\/github.com\\/rubidus-api\\/rubraview\\/releases\\/download\\/v0.3.10\\/rubraview-v0.3.10.msi\""
        "},{"
        "\"browser_download_url\":\"https:\\/\\/github.com\\/rubidus-api\\/rubraview\\/releases\\/download\\/v1.0.0\\/rubraview-v1.0.0-beta.msi\""
        "},{"
        "\"browser_download_url\":\"https:\\/\\/github.com\\/rubidus-api\\/rubraview\\/releases\\/download\\/v2.0.0\\/rubraview-v1.9.9.msi\""
        "}]");
    rg_index_match_t m = { 0 };
    RG_P1_CHECK(rg_index_find_latest(
        json,
        pv("https://api.github.com/repos/rubidus-api/rubraview/releases?per_page=20"),
        pat, alloc, &m) == PROVEN_OK);
    RG_P1_CHECK(m.found);
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&m.version), "0.3.10"));
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&m.url),
        "https://github.com/rubidus-api/rubraview/releases/download/v0.3.10/rubraview-v0.3.10.msi"));
    rg_index_match_destroy(alloc, &m);

    /* Wildcard '*' does not cross '/' and stops before '-legacy' when {1} is followed by '.' */
    rg_url_pattern_t cpat = { 0 };
    RG_P1_CHECK(rg_pattern_compile(pv("https://ex.com/*/app-{1}.msi"), &cpat) == PROVEN_OK);
    proven_u8str_view_t cap = { 0 };
    RG_P1_CHECK(rg_pattern_match(&cpat, pv("https://ex.com/rel/app-1.0.msi"), &cap));
    RG_P1_CHECK(pview_eq(cap, "1.0"));
    RG_P1_CHECK(!rg_pattern_match(&cpat, pv("https://ex.com/a/b/app-1.0.msi"), &cap));
    RG_P1_CHECK(!rg_pattern_match(&cpat, pv("https://ex.com/rel/app-1.0-legacy.msi"), &cap));

    /* HTML relative links + &amp; decoding */
    proven_u8str_view_t html = pv(
        "<a href=\"files/app-1.2.msi?dl=1&amp;x=1\">old</a>"
        "<a href='files/app-1.10.msi?dl=1&amp;x=1'>new</a>");
    RG_P1_CHECK(rg_index_find_latest(
        html,
        pv("https://dl.example.com/index.html"),
        pv("https://dl.example.com/files/app-{1}.msi?dl=1&x=1"),
        alloc, &m) == PROVEN_OK);
    RG_P1_CHECK(m.found);
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&m.version), "1.10"));
    rg_index_match_destroy(alloc, &m);

    /* Unmatched returns found == false */
    RG_P1_CHECK(rg_index_find_latest(pv("{\"assets\":[]}"), pv("https://api.github.com/repos/a/b/releases"),
                                     pat, alloc, &m) == PROVEN_OK);
    RG_P1_CHECK(!m.found);
    rg_index_match_destroy(alloc, &m);

    RG_P1_CHECK(rg_index_is_github_rate_limited(pv("https://api.github.com/repos/a/b/releases"), 403));
    RG_P1_CHECK(rg_index_is_github_rate_limited(pv("https://api.github.com/repos/a/b/releases"), 429));
    RG_P1_CHECK(!rg_index_is_github_rate_limited(pv("https://example.com/releases"), 403));
    RG_P1_CHECK(!rg_index_is_github_rate_limited(pv("https://api.github.com/repos/a/b/releases"), 404));
}

static void test_http_util(proven_allocator_t alloc) {
    proven_u8str_t s = { 0 };
    RG_P1_CHECK(rg_url_mask_credentials(pv("https://alice:s3cr3t@example.com/a.msi"), alloc, &s) == PROVEN_OK);
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&s), "https://alice:***@example.com/a.msi"));
    proven_u8str_destroy(alloc, &s);

    RG_P1_CHECK(rg_url_strip_password(pv("https://alice:s3cr3t@example.com/a.msi"), alloc, &s) == PROVEN_OK);
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&s), "https://alice@example.com/a.msi"));
    proven_u8str_destroy(alloc, &s);

    RG_P1_CHECK(rg_url_same_origin(pv("HTTPS://Example.COM:443/a"), pv("https://example.com/b")));
    RG_P1_CHECK(!rg_url_same_origin(pv("https://example.com/a"), pv("http://example.com/a")));

    RG_P1_CHECK(rg_url_origin_string(pv("HTTPS://Example.COM:443/path"), alloc, &s) == PROVEN_OK);
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&s), "https://example.com"));
    proven_u8str_destroy(alloc, &s);

    RG_P1_CHECK(rg_redirect_is_https_downgrade(pv("https://github.com/a"), pv("http://cdn.example.com/a")));
    RG_P1_CHECK(!rg_redirect_is_https_downgrade(pv("https://github.com/a"), pv("https://objects.githubusercontent.com/a")));
    RG_P1_CHECK(!rg_redirect_is_https_downgrade(pv("http://a/1"), pv("http://b/2")));

    RG_P1_CHECK(rg_http_validate_head_limits(32768, 200, 131072) == PROVEN_OK);
    RG_P1_CHECK(rg_http_validate_head_limits(32769, 1, 32769) == PROVEN_ERR_OUT_OF_BOUNDS);
    RG_P1_CHECK(rg_http_validate_head_limits(10, 201, 100) == PROVEN_ERR_OUT_OF_BOUNDS);

    proven_u64 csz = 0;
    RG_P1_CHECK(rg_http_parse_chunk_size(pv("1aF;ext=1\r\n"), &csz) == PROVEN_OK && csz == 0x1aF);
    RG_P1_CHECK(rg_http_parse_chunk_size(pv("-5"), &csz) != PROVEN_OK);
    RG_P1_CHECK(rg_http_parse_chunk_size(pv("xyz"), &csz) != PROVEN_OK);
}

static void test_checksum(void) {
    /* Known SHA-256("abc") */
    const char *abc_sha256 = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    rg_checksum_spec_t spec = { 0 };

    RG_P1_CHECK(rg_checksum_parse(pv(abc_sha256), &spec) == PROVEN_OK);
    RG_P1_CHECK(spec.alg == RG_HASH_SHA256 && spec.digest_len == 32);

    RG_P1_CHECK(rg_checksum_parse(pv("SHA-256: BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD"), &spec) == PROVEN_OK);
    RG_P1_CHECK(strcmp(spec.hex, abc_sha256) == 0);

    RG_P1_CHECK(rg_checksum_parse(pv("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad  app-1.0.msi"), &spec) == PROVEN_OK);
    RG_P1_CHECK(spec.alg == RG_HASH_SHA256);

    /* Label mismatch rejected */
    rg_checksum_spec_t tmp_spec = { 0 };
    RG_P1_CHECK(rg_checksum_parse(pv("md5: ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"), &tmp_spec) != PROVEN_OK);
    RG_P1_CHECK(rg_checksum_parse(pv("d41d8cd98f00b204e9800998ecf8427e"), &tmp_spec) == PROVEN_OK && tmp_spec.alg == RG_HASH_MD5);
    RG_P1_CHECK(rg_checksum_parse(pv("da39a3ee5e6b4b0d3255bfef95601890afd80709"), &tmp_spec) == PROVEN_OK && tmp_spec.alg == RG_HASH_SHA1);

    /* Streaming hasher on "abc" */
    rg_hasher_t h = { 0 };
    proven_byte_t digest[PROVEN_SHA512_SIZE] = { 0 };
    proven_size_t dlen = 0;
    RG_P1_CHECK(rg_hasher_init(&h, RG_HASH_SHA256) == PROVEN_OK);
    rg_hasher_update(&h, (proven_mem_view_t){ .ptr = (const proven_byte_t *)"a", .size = 1 });
    rg_hasher_update(&h, (proven_mem_view_t){ .ptr = (const proven_byte_t *)"bc", .size = 2 });
    RG_P1_CHECK(rg_hasher_final(&h, digest, &dlen) == PROVEN_OK);
    RG_P1_CHECK(rg_checksum_matches(&spec, digest, dlen));
    digest[0] ^= 0xff;
    RG_P1_CHECK(!rg_checksum_matches(&spec, digest, dlen));

    /* SHA256SUMS lookup */
    proven_u8str_view_t sums = pv(
        "# comment\n"
        "0000000000000000000000000000000000000000000000000000000000000000  other.zip\n"
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad *./rubraview-v1.75.1.msi\n");
    RG_P1_CHECK(rg_checksum_find_in_sums(sums, pv("rubraview-v1.75.1.msi"), &spec) == PROVEN_OK);
    RG_P1_CHECK(strcmp(spec.hex, abc_sha256) == 0);
    RG_P1_CHECK(rg_checksum_find_in_sums(sums, pv("missing.msi"), &spec) == PROVEN_ERR_NOT_FOUND);
}

static void test_resume(proven_allocator_t alloc) {
    proven_u8str_t ppath = { 0 };
    RG_P1_CHECK(rg_resume_part_path(pv("C:\\Downloads\\app.msi"), alloc, &ppath) == PROVEN_OK);
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&ppath), "C:\\Downloads\\app.msi.part"));
    proven_u8str_destroy(alloc, &ppath);

    RG_P1_CHECK(pview_eq(rg_resume_pick_validator(pv("\"abc\""), pv("Mon, 01 Jan 2026 00:00:00 GMT")), "\"abc\""));
    RG_P1_CHECK(pview_eq(rg_resume_pick_validator(pv("W/\"weak\""), pv("Mon, 01 Jan 2026 00:00:00 GMT")),
                         "Mon, 01 Jan 2026 00:00:00 GMT"));
    RG_P1_CHECK(rg_resume_pick_validator(pv("W/\"weak\""), pv("")).size == 0);

    RG_P1_CHECK(rg_resume_can_resume(100, pv("\"abc\"")));
    RG_P1_CHECK(!rg_resume_can_resume(0, pv("\"abc\"")));
    RG_P1_CHECK(!rg_resume_can_resume(100, pv("")));

    RG_P1_CHECK(rg_resume_decide(206, 100, 200, pv("bytes 100-199/200")) == RG_RESUME_APPEND);
    RG_P1_CHECK(rg_resume_decide(206, 100, 200, pv("bytes 0-199/200")) == RG_RESUME_RETRY_NO_RANGE);
    RG_P1_CHECK(rg_resume_decide(206, 100, 200, pv("bytes 100-299/300")) == RG_RESUME_RETRY_NO_RANGE);
    RG_P1_CHECK(rg_resume_decide(200, 100, 200, pv("")) == RG_RESUME_RESTART);
    RG_P1_CHECK(rg_resume_decide(416, 200, 200, pv("bytes */200")) == RG_RESUME_COMPLETE);
    RG_P1_CHECK(rg_resume_decide(416, 100, 200, pv("bytes */200")) == RG_RESUME_RETRY_NO_RANGE);
    RG_P1_CHECK(rg_resume_decide(404, 100, 200, pv("")) == RG_RESUME_FAIL);

    RG_P1_CHECK(rg_resume_retry_delay_ms(0) == 2000);
    RG_P1_CHECK(rg_resume_retry_delay_ms(1) == 5000);
    RG_P1_CHECK(rg_resume_retry_delay_ms(2) == 10000);
    RG_P1_CHECK(rg_resume_retry_delay_ms(3) == 0);
}

static void test_preset(proven_allocator_t alloc) {
    rg_preset_list_t defs = { 0 };
    RG_P1_CHECK(rg_preset_load_defaults(alloc, &defs) == PROVEN_OK);
    RG_P1_CHECK(defs.count == 6);
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&defs.items[1].name), "RubraView"));
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&defs.items[1].upgrade_code), "{C3CBE9C7-8E3F-4E2D-9E98-A28BD69E5714}"));

    /* Stored list: older RubraView with download history + custom preset */
    rg_preset_list_t stored = { 0 };
    rg_preset_list_init(&stored);
    rg_preset_t p1 = { 0 };
    rg_preset_init(&p1);
    p1.name = proven_u8str_create_from_view(alloc, pv("RubraView")).value;
    p1.url = proven_u8str_create_from_view(alloc, pv("https://github.com/rubidus-api/rubraview/releases/download/v{1}/rubraview-v{1}.msi")).value;
    p1.last_version = proven_u8str_create_from_view(alloc, pv("1.74.0")).value;
    p1.auto_install_override = 1;
    RG_P1_CHECK(rg_preset_list_push_copy(alloc, &stored, &p1) == PROVEN_OK);
    rg_preset_destroy(alloc, &p1);

    rg_preset_t custom = { 0 };
    rg_preset_init(&custom);
    custom.name = proven_u8str_create_from_view(alloc, pv("MyTool")).value;
    custom.url = proven_u8str_create_from_view(alloc, pv("https://github.com/org/mytool/releases/download/v{1}/mytool-{1}.msi")).value;
    RG_P1_CHECK(rg_preset_list_push_copy(alloc, &stored, &custom) == PROVEN_OK);
    rg_preset_destroy(alloc, &custom);

    rg_preset_list_t merged = { 0 };
    RG_P1_CHECK(rg_preset_merge_defaults(alloc, &stored, &merged) == PROVEN_OK);
    RG_P1_CHECK(merged.count == 7);
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&merged.items[1].last_version), "1.74.0"));
    RG_P1_CHECK(merged.items[1].auto_install_override == 1);
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&merged.items[6].name), "MyTool"));

    rg_preset_list_destroy(alloc, &merged);
    rg_preset_list_destroy(alloc, &stored);
    rg_preset_list_destroy(alloc, &defs);

    proven_u8str_t en = { 0 }, eu = { 0 }, ei = { 0 };
    RG_P1_CHECK(rg_preset_expand_github_repo(pv("https://github.com/foo/bar/"), alloc, &en, &eu, &ei) == PROVEN_OK);
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&en), "bar"));
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&eu), "https://github.com/foo/bar/releases/download/v{1}/bar-*{1}*.msi"));
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&ei), "https://api.github.com/repos/foo/bar/releases?per_page=20"));
    proven_u8str_destroy(alloc, &en);
    proven_u8str_destroy(alloc, &eu);
    proven_u8str_destroy(alloc, &ei);
}

static void test_settings(proven_allocator_t alloc) {
    rg_settings_t s = { 0 };
    rg_settings_init(&s);
    s.options.auto_install_msi = true;
    s.options.msi_ui_basic = false;
    s.options.defaults_version = RG_PRESET_DEFAULTS_VERSION;
    s.options.download_dir = proven_u8str_create_from_view(alloc, pv("C:\\DL")).value;

    rg_preset_t p = { 0 };
    rg_preset_init(&p);
    p.name = proven_u8str_create_from_view(alloc, pv("Private")).value;
    p.url = proven_u8str_create_from_view(alloc, pv("https://user:secret@ex.com/app-{1}.msi")).value;
    p.index = proven_u8str_create_from_view(alloc, pv("https://user:secret@ex.com/")).value;
    RG_P1_CHECK(rg_preset_list_push_copy(alloc, &s.presets, &p) == PROVEN_OK);
    rg_preset_destroy(alloc, &p);

    proven_u8str_t exported = { 0 };
    RG_P1_CHECK(rg_settings_write(&s, true, alloc, &exported) == PROVEN_OK);
    RG_P1_CHECK(!proven_u8str_view_contains(proven_u8str_as_view(&exported), pv("secret")));
    RG_P1_CHECK(!proven_u8str_view_contains(proven_u8str_as_view(&exported), pv("download_dir")));

    proven_u8str_t saved = { 0 };
    RG_P1_CHECK(rg_settings_write(&s, false, alloc, &saved) == PROVEN_OK);
    rg_settings_t parsed = { 0 };
    RG_P1_CHECK(rg_settings_parse(proven_u8str_as_view(&saved), alloc, &parsed) == PROVEN_OK);
    RG_P1_CHECK(parsed.complaint_count == 0);
    RG_P1_CHECK(parsed.options.auto_install_msi == true);
    RG_P1_CHECK(parsed.options.msi_ui_basic == false);
    RG_P1_CHECK(parsed.presets.count == 1);
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&parsed.presets.items[0].url),
                         "https://user:secret@ex.com/app-{1}.msi"));
    rg_settings_destroy(alloc, &parsed);
    proven_u8str_destroy(alloc, &saved);
    proven_u8str_destroy(alloc, &exported);

    /* Forgiving parser + complaints */
    proven_u8str_view_t messy = pv(
        "; comment\r\n"
        "[OPTIONS]\r\n"
        "AUTO_INSTALL_MSI : false\r\n"
        "unknown_opt = 1\r\n"
        "[preset-1]\r\n"
        "name : HandEdited\r\n"
        "url = https://ex.com/a-{1}.msi\r\n"
        "bad line without sep\r\n");
    RG_P1_CHECK(rg_settings_parse(messy, alloc, &parsed) == PROVEN_OK);
    RG_P1_CHECK(parsed.complaint_count == 2);
    RG_P1_CHECK(parsed.presets.count == 1);
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&parsed.presets.items[0].name), "HandEdited"));

    proven_size_t added = 0, updated = 0;
    RG_P1_CHECK(rg_settings_merge_import(alloc, &s, &parsed, &added, &updated) == PROVEN_OK);
    RG_P1_CHECK(added == 1 && updated == 0 && s.presets.count == 2);

    rg_settings_destroy(alloc, &parsed);
    rg_settings_destroy(alloc, &s);
}

static void test_queue(proven_allocator_t alloc) {
    rg_queue_t q = { 0 };
    rg_queue_init(&q);
    proven_u64 id1 = 0, id2 = 0;
    RG_P1_CHECK(rg_queue_enqueue(alloc, &q, pv("https://ex.com/1.msi"), pv("1.msi"),
                                 pv("C:\\DL\\1.msi"), pv(""), true, &id1) == PROVEN_OK);
    RG_P1_CHECK(rg_queue_enqueue(alloc, &q, pv("https://ex.com/2.msi"), pv("2.msi"),
                                 pv("C:\\DL\\2.msi"), pv(""), false, &id2) == PROVEN_OK);
    RG_P1_CHECK(id1 == 1 && id2 == 2 && q.count == 2);

    rg_queue_item_t *nxt = rg_queue_next_pending(&q);
    RG_P1_CHECK(nxt != nullptr && nxt->id == id1);
    nxt->state = RG_TASK_RUNNING;
    nxt->bytes_done = 512;
    nxt->total_bytes = 1024;
    nxt->validator = proven_u8str_create_from_view(alloc, pv("\"etag1\"")).value;
    /* Serial queue: while one item is RUNNING, next_pending returns nullptr */
    RG_P1_CHECK(rg_queue_next_pending(&q) == nullptr);

    proven_u8str_t ser = { 0 };
    RG_P1_CHECK(rg_queue_serialize(&q, alloc, &ser) == PROVEN_OK);

    rg_queue_t restored = { 0 };
    RG_P1_CHECK(rg_queue_parse(proven_u8str_as_view(&ser), alloc, &restored) == PROVEN_OK);
    RG_P1_CHECK(restored.count == 2);
    /* RUNNING item becomes FAILED on restart so it can be retried/resumed */
    RG_P1_CHECK(restored.items[0].state == RG_TASK_FAILED);
    RG_P1_CHECK(restored.items[0].bytes_done == 512 && restored.items[0].total_bytes == 1024);
    RG_P1_CHECK(pview_eq(proven_u8str_as_view(&restored.items[0].validator), "\"etag1\""));
    RG_P1_CHECK(restored.items[1].state == RG_TASK_PENDING);

    restored.items[0].selected = true;
    RG_P1_CHECK(rg_queue_remove_selected(alloc, &restored) == 1);
    RG_P1_CHECK(restored.count == 1 && restored.items[0].id == id2);
    RG_P1_CHECK(rg_queue_remove_at(alloc, &restored, 0) == PROVEN_OK && restored.count == 0);

    proven_u8str_destroy(alloc, &ser);
    rg_queue_destroy(alloc, &restored);
    rg_queue_destroy(alloc, &q);
}

static void test_self_ops(proven_allocator_t alloc) {
    RG_P1_CHECK(rg_is_valid_guid(pv("{8A4F2C1E-6B9D-4E3A-9C7B-2F5E1D8A4C60}")));
    RG_P1_CHECK(!rg_is_valid_guid(pv("8A4F2C1E-6B9D-4E3A-9C7B-2F5E1D8A4C60")));
    RG_P1_CHECK(!rg_is_valid_guid(pv("{8A4F2C1E-6B9D-4E3A-9C7B-2F5E1D8A4C6G}")));
    RG_P1_CHECK(!rg_is_valid_guid(pv("{8A4F2C1E-6B9D-4E3A-9C7B-2F5E1D8A4C60} & calc")));

    RG_P1_CHECK(rg_is_safe_bat_path(pv("C:\\RubraGet\\rubraget.exe")));
    RG_P1_CHECK(rg_is_safe_bat_path(pv("\\\\server\\share\\rubraget.exe")));
    RG_P1_CHECK(!rg_is_safe_bat_path(pv("relative\\rubraget.exe")));
    RG_P1_CHECK(!rg_is_safe_bat_path(pv("C:\\foo&calc.exe")));
    RG_P1_CHECK(!rg_is_safe_bat_path(pv("C:\\%COMSPEC%\\a.exe")));
    RG_P1_CHECK(!rg_is_safe_bat_path(pv("C:\\foo\"bar\\a.exe")));
    RG_P1_CHECK(!rg_is_safe_bat_path(pv("C:\\foo\nbar")));

    proven_u8str_t bat = { 0 };
    RG_P1_CHECK(rg_format_msi_uninstall_bat(0, pv("{8A4F2C1E-6B9D-4E3A-9C7B-2F5E1D8A4C60}"), true, alloc, &bat) == PROVEN_ERR_INVALID_ARG);
    RG_P1_CHECK(rg_format_msi_uninstall_bat(1234, pv("bad"), true, alloc, &bat) == PROVEN_ERR_INVALID_ARG);

    RG_P1_CHECK(rg_format_msi_uninstall_bat(4321, pv("{C38759ED-9617-899E-A22D-1D3C63854502}"), true, alloc, &bat) == PROVEN_OK);
    proven_u8str_view_t bv = proven_u8str_as_view(&bat);
    RG_P1_CHECK(proven_u8str_view_contains(bv, pv("PID eq 4321")));
    RG_P1_CHECK(proven_u8str_view_contains(bv, pv("\"%SystemRoot%\\System32\\msiexec.exe\" /x {C38759ED-9617-899E-A22D-1D3C63854502} /qb")));
    RG_P1_CHECK(proven_u8str_view_contains(bv, pv("del /f /q \"%~f0\"")));
    proven_u8str_destroy(alloc, &bat);

    RG_P1_CHECK(rg_format_portable_uninstall_bat(
        5678,
        pv("C:\\RubraGet\\rubraget.exe"),
        pv("C:\\RubraGet\\rubraget.ini"),
        pv("C:\\RubraGet\\queue.ini"),
        alloc, &bat) == PROVEN_OK);
    bv = proven_u8str_as_view(&bat);
    RG_P1_CHECK(proven_u8str_view_contains(bv, pv("if exist \"C:\\RubraGet\\rubraget.exe\" del /f /q \"C:\\RubraGet\\rubraget.exe\"")));
    RG_P1_CHECK(proven_u8str_view_contains(bv, pv("if exist \"C:\\RubraGet\\rubraget.ini\" del /f /q \"C:\\RubraGet\\rubraget.ini\"")));
    RG_P1_CHECK(proven_u8str_view_contains(bv, pv("if exist \"C:\\RubraGet\\queue.ini\" del /f /q \"C:\\RubraGet\\queue.ini\"")));
    RG_P1_CHECK(proven_u8str_view_contains(bv, pv("del /f /q \"%~f0\"")));
    proven_u8str_destroy(alloc, &bat);
}

void rg_test_p1_run(int *failures) {
    g_p1_fail = failures;
    proven_alloc_check_entry_t entries[512] = { 0 };
    proven_alloc_check_t ac = { 0 };
    proven_allocator_t alloc = proven_alloc_check_wrap(&ac, proven_heap_allocator(), entries, 512);
    RG_P1_CHECK(proven_alloc_is_valid(alloc));

    test_template(alloc);
    test_index_match(alloc);
    test_http_util(alloc);
    test_checksum();
    test_resume(alloc);
    test_preset(alloc);
    test_settings(alloc);
    test_queue(alloc);
    test_self_ops(alloc);

    RG_P1_CHECK(proven_alloc_check_live(&ac) == 0);
    RG_P1_CHECK(ac.faults == 0);
}
