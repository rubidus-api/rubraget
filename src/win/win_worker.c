/* SPDX-License-Identifier: MIT */
#include "win_worker.h"

#include "rg_http_util.h"
#include "rg_index_match.h"
#include "win_installed.h"
#include "win_msi.h"

#include "proven/heap.h"

#include <stdio.h>
#include <string.h>

#define RUBRAGET_SELF_UPGRADE_CODE "{8A4F2C1E-6B9D-4E3A-9C7B-2F5E1D8A4C60}"

static void rg_set_status_locked(rg_worker_t *w, const char *msg) {
    snprintf(w->status_line, sizeof(w->status_line), "%s", msg ? msg : "");
}

static void rg_post_update(rg_worker_t *w) {
    if (w->notify_hwnd) {
        PostMessageW(w->notify_hwnd, WM_APP_RG_UPDATE, 0, 0);
    }
}

static bool rg_ends_with_ci(const char *s, const char *suf) {
    if (!s || !suf) return false;
    size_t n = strlen(s), m = strlen(suf);
    return n >= m && _stricmp(s + n - m, suf) == 0;
}

static void rg_extract_filename_from_url(const char *url, char *out, size_t cap) {
    if (!url || !out || cap == 0) return;
    const char *q = strchr(url, '?');
    size_t len = q ? (size_t)(q - url) : strlen(url);
    const char *last = nullptr;
    for (size_t i = 0; i < len; i++) {
        if (url[i] == '/') last = url + i + 1;
    }
    size_t flen = (last && (size_t)(last - url) < len) ? (len - (size_t)(last - url)) : 0;
    if (flen == 0) {
        snprintf(out, cap, "download.bin");
        return;
    }
    if (flen >= cap) flen = cap - 1;
    memcpy(out, last, flen);
    out[flen] = '\0';
}

void rg_worker_sync_rt_locked(rg_worker_t *w) {
    size_t need = w->settings.presets.count;
    if (need > w->rt_cap) {
        size_t ncap = need < 16 ? 16 : need * 2;
        rg_preset_rt_t *nrt = (rg_preset_rt_t *)HeapAlloc(
            GetProcessHeap(), HEAP_ZERO_MEMORY, ncap * sizeof(rg_preset_rt_t));
        if (!nrt) return;
        if (w->rt) {
            memcpy(nrt, w->rt, w->rt_count * sizeof(rg_preset_rt_t));
            HeapFree(GetProcessHeap(), 0, w->rt);
        }
        w->rt = nrt;
        w->rt_cap = ncap;
    }
    if (need > w->rt_count) {
        memset(w->rt + w->rt_count, 0, (need - w->rt_count) * sizeof(rg_preset_rt_t));
    }
    w->rt_count = need;
}

void rg_worker_rescan_installed_locked(rg_worker_t *w) {
    rg_worker_sync_rt_locked(w);
    for (size_t i = 0; i < w->settings.presets.count; i++) {
        const rg_preset_t *p = &w->settings.presets.items[i];
        rg_preset_rt_t *rt = &w->rt[i];
        char ver[64] = { 0 };
        (void)rg_win_detect_installed(
            rg_u8_cstr(&p->upgrade_code),
            rg_u8_cstr(&p->product_name),
            rg_u8_cstr(&p->exe_path),
            ver, (int)sizeof(ver));
        snprintf(rt->installed_ver, sizeof(rt->installed_ver), "%s", ver);
        if (rt->latest_ver[0] != '\0') {
            rt->update_state = rg_version_classify(
                proven_u8str_view_from_cstr(rt->installed_ver),
                proven_u8str_view_from_cstr(rt->latest_ver));
        } else if (rt->installed_ver[0] != '\0') {
            rt->update_state = RG_UPDATE_UNKNOWN;
        } else {
            rt->update_state = RG_UPDATE_UNKNOWN;
        }
    }
}

void rg_worker_save_settings_locked(rg_worker_t *w) {
    proven_u8str_t out = { 0 };
    if (rg_settings_write(&w->settings, false, w->alloc, &out) == PROVEN_OK) {
        (void)rg_win_write_file_atomic(w->paths.settings_path, proven_u8str_as_view(&out));
        proven_u8str_destroy(w->alloc, &out);
    }
}

void rg_worker_save_queue_locked(rg_worker_t *w) {
    proven_u8str_t out = { 0 };
    if (rg_queue_serialize(&w->queue, w->alloc, &out) == PROVEN_OK) {
        (void)rg_win_write_file_atomic(w->paths.queue_path, proven_u8str_as_view(&out));
        proven_u8str_destroy(w->alloc, &out);
    }
}

static void rg_worker_progress_cb(void *user, proven_u64 done, proven_i64 total) {
    rg_worker_t *w = (rg_worker_t *)user;
    EnterCriticalSection(&w->cs);
    for (size_t i = 0; i < w->queue.count; i++) {
        if (w->queue.items[i].state == RG_TASK_RUNNING) {
            w->queue.items[i].bytes_done = done;
            w->queue.items[i].total_bytes = total;
            if (total > 0) {
                unsigned pct = (unsigned)((done * 100u) / (proven_u64)total);
                snprintf(w->status_line, sizeof(w->status_line),
                         "Downloading %s: %u%% (%llu / %lld bytes)",
                         rg_u8_cstr(&w->queue.items[i].filename),
                         pct, (unsigned long long)done, (long long)total);
            } else {
                snprintf(w->status_line, sizeof(w->status_line),
                         "Downloading %s: %llu bytes",
                         rg_u8_cstr(&w->queue.items[i].filename),
                         (unsigned long long)done);
            }
            break;
        }
    }
    LeaveCriticalSection(&w->cs);
    rg_post_update(w);
}

static void rg_check_preset_idx(rg_worker_t *w, size_t idx) {
    char idx_url[1024] = { 0 };
    char pat_url[1024] = { 0 };
    char pname[128] = { 0 };
    char uc[64] = { 0 };
    char prod[128] = { 0 };
    char exep[RG_WIN_PATH_CAP] = { 0 };

    EnterCriticalSection(&w->cs);
    if (idx >= w->settings.presets.count) {
        LeaveCriticalSection(&w->cs);
        return;
    }
    const rg_preset_t *p = &w->settings.presets.items[idx];
    snprintf(pname, sizeof(pname), "%s", rg_u8_cstr(&p->name));
    snprintf(pat_url, sizeof(pat_url), "%s", rg_u8_cstr(&p->url));
    snprintf(idx_url, sizeof(idx_url), "%s", rg_u8_cstr(&p->index));
    snprintf(uc, sizeof(uc), "%s", rg_u8_cstr(&p->upgrade_code));
    snprintf(prod, sizeof(prod), "%s", rg_u8_cstr(&p->product_name));
    snprintf(exep, sizeof(exep), "%s", rg_u8_cstr(&p->exe_path));
    w->rt[idx].checking = true;
    snprintf(w->status_line, sizeof(w->status_line), "Checking %s...", pname);
    LeaveCriticalSection(&w->cs);
    rg_post_update(w);

    char inst_ver[64] = { 0 };
    (void)rg_win_detect_installed(uc, prod, exep, inst_ver, (int)sizeof(inst_ver));

    if (idx_url[0] == '\0') {
        EnterCriticalSection(&w->cs);
        if (idx < w->rt_count) {
            snprintf(w->rt[idx].installed_ver, sizeof(w->rt[idx].installed_ver), "%s", inst_ver);
            w->rt[idx].checking = false;
            w->rt[idx].has_checked = true;
            snprintf(w->rt[idx].status_msg, sizeof(w->rt[idx].status_msg), "No index URL");
        }
        LeaveCriticalSection(&w->cs);
        rg_post_update(w);
        return;
    }

    int status = 0;
    proven_u8str_t body = { 0 }, dw_url = { 0 };
    proven_err_t err = rg_net_fetch_text(
        &w->net,
        proven_u8str_view_from_cstr(idx_url),
        PROVEN_LIT("application/vnd.github+json"),
        2u * 1024u * 1024u,
        &status, &body, &dw_url);

    char l_url[1024] = { 0 }, l_ver[64] = { 0 }, l_fname[256] = { 0 }, l_sha[65] = { 0 };
    char msg[128] = { 0 };
    bool matched = false;

    if (err == PROVEN_OK && status >= 200 && status < 300) {
        rg_index_match_t im = { 0 };
        if (rg_index_find_latest(
                proven_u8str_as_view(&body),
                proven_u8str_view_from_cstr(idx_url),
                proven_u8str_view_from_cstr(pat_url),
                w->alloc, &im) == PROVEN_OK && im.found) {
            matched = true;
            snprintf(l_url, sizeof(l_url), "%s", rg_u8_cstr(&im.url));
            snprintf(l_ver, sizeof(l_ver), "%s", rg_u8_cstr(&im.version));
            rg_extract_filename_from_url(l_url, l_fname, sizeof(l_fname));

            rg_checksum_spec_t cspec = { 0 };
            if (rg_net_extract_github_asset_digest(
                    proven_u8str_as_view(&body), proven_u8str_as_view(&im.url),
                    w->alloc, &cspec) == PROVEN_OK) {
                snprintf(l_sha, sizeof(l_sha), "%s", cspec.hex);
            } else {
                proven_u8str_t sums_url = { 0 };
                if (rg_net_find_sums_url(
                        proven_u8str_as_view(&body), proven_u8str_as_view(&im.url),
                        w->alloc, &sums_url) == PROVEN_OK) {
                    int s_status = 0;
                    proven_u8str_t s_body = { 0 }, s_dw = { 0 };
                    if (rg_net_fetch_text(
                            &w->net, proven_u8str_as_view(&sums_url),
                            (proven_u8str_view_t){ 0 }, 256u * 1024u,
                            &s_status, &s_body, &s_dw) == PROVEN_OK &&
                        s_status >= 200 && s_status < 300) {
                        if (rg_checksum_find_in_sums(
                                proven_u8str_as_view(&s_body),
                                proven_u8str_view_from_cstr(l_fname),
                                &cspec) == PROVEN_OK) {
                            snprintf(l_sha, sizeof(l_sha), "%s", cspec.hex);
                        }
                    }
                    proven_u8str_destroy(w->alloc, &s_body);
                    proven_u8str_destroy(w->alloc, &s_dw);
                    proven_u8str_destroy(w->alloc, &sums_url);
                }
            }
        } else {
            snprintf(msg, sizeof(msg), "No matching .msi asset");
        }
        rg_index_match_destroy(w->alloc, &im);
    } else if (rg_index_is_github_rate_limited(proven_u8str_view_from_cstr(idx_url), status)) {
        snprintf(msg, sizeof(msg), "GitHub API rate limit (%d)", status);
    } else if (err == PROVEN_ERR_UNTRUSTED) {
        snprintf(msg, sizeof(msg), "Blocked TLS / https->http downgrade");
    } else if (status > 0) {
        snprintf(msg, sizeof(msg), "HTTP %d", status);
    } else {
        snprintf(msg, sizeof(msg), "Network/TLS check failed");
    }

    proven_u8str_destroy(w->alloc, &body);
    proven_u8str_destroy(w->alloc, &dw_url);

    EnterCriticalSection(&w->cs);
    if (idx < w->rt_count) {
        rg_preset_rt_t *rt = &w->rt[idx];
        rt->checking = false;
        rt->has_checked = true;
        snprintf(rt->installed_ver, sizeof(rt->installed_ver), "%s", inst_ver);
        if (matched) {
            snprintf(rt->latest_ver, sizeof(rt->latest_ver), "%s", l_ver);
            snprintf(rt->latest_url, sizeof(rt->latest_url), "%s", l_url);
            snprintf(rt->latest_filename, sizeof(rt->latest_filename), "%s", l_fname);
            snprintf(rt->latest_sha256, sizeof(rt->latest_sha256), "%s", l_sha);
            rt->update_state = rg_version_classify(
                proven_u8str_view_from_cstr(inst_ver),
                proven_u8str_view_from_cstr(l_ver));
            rt->selected = (rt->update_state == RG_UPDATE_NEEDED ||
                            rt->update_state == RG_UPDATE_NOT_INSTALLED);
            if (rt->update_state == RG_UPDATE_NEEDED) {
                snprintf(rt->status_msg, sizeof(rt->status_msg), "Update available");
            } else if (rt->update_state == RG_UPDATE_UP_TO_DATE) {
                snprintf(rt->status_msg, sizeof(rt->status_msg), "Up to date");
            } else if (rt->update_state == RG_UPDATE_LOCAL_NEWER) {
                snprintf(rt->status_msg, sizeof(rt->status_msg), "Newer installed");
            } else {
                snprintf(rt->status_msg, sizeof(rt->status_msg), "Ready to install");
            }
        } else {
            rt->update_state = RG_UPDATE_UNKNOWN;
            rt->selected = false;
            snprintf(rt->status_msg, sizeof(rt->status_msg), "%s", msg);
        }
        snprintf(w->status_line, sizeof(w->status_line), "Checked %s: %s", pname, rt->status_msg);
    }
    LeaveCriticalSection(&w->cs);
    rg_post_update(w);
}

static bool rg_worker_trigger_self_update(rg_worker_t *w, HWND hwnd, const char *msi_path, bool basic_ui) {
    bool launched = rg_win_msi_launch_self_update_helper(msi_path, basic_ui, w->paths.exe_path);
    if (!launched) {
        launched = rg_win_msi_install(msi_path, basic_ui, true, nullptr);
    }
    if (launched && hwnd) {
        PostMessageW(hwnd, WM_APP_RG_SELF_UPDATE_EXIT, 0, 0);
        return true;
    }
    return false;
}

static void rg_run_next_download(rg_worker_t *w) {
    proven_u64 item_id = 0;
    char url[1024] = { 0 }, dest[RG_WIN_PATH_CAP] = { 0 }, part[RG_WIN_PATH_CAP] = { 0 };
    char val[256] = { 0 }, chk[160] = { 0 }, allow_orig[256] = { 0 };
    proven_i64 stored_total = -1;
    bool auto_install = false;
    bool basic_ui = true;

    EnterCriticalSection(&w->cs);
    rg_queue_item_t *it = rg_queue_next_pending(&w->queue);
    if (!it) {
        LeaveCriticalSection(&w->cs);
        return;
    }
    it->state = RG_TASK_RUNNING;
    item_id = it->id;
    snprintf(url, sizeof(url), "%s", rg_u8_cstr(&it->url));
    snprintf(dest, sizeof(dest), "%s", rg_u8_cstr(&it->dest_path));
    snprintf(part, sizeof(part), "%s", rg_u8_cstr(&it->part_path));
    snprintf(val, sizeof(val), "%s", rg_u8_cstr(&it->validator));
    snprintf(chk, sizeof(chk), "%s", rg_u8_cstr(&it->expected_checksum));
    snprintf(allow_orig, sizeof(allow_orig), "%s", rg_u8_cstr(&it->allowed_http_origin));
    stored_total = it->total_bytes;
    auto_install = it->auto_install;
    basic_ui = w->settings.options.msi_ui_basic;
    w->cancel_current = false;
    rg_worker_save_queue_locked(w);
    LeaveCriticalSection(&w->cs);
    rg_post_update(w);

    rg_download_req_t req = {
        .url = proven_u8str_view_from_cstr(url),
        .dest_path = proven_u8str_view_from_cstr(dest),
        .part_path = proven_u8str_view_from_cstr(part),
        .validator = proven_u8str_view_from_cstr(val),
        .expected_checksum = proven_u8str_view_from_cstr(chk),
        .allowed_http_origin = proven_u8str_view_from_cstr(allow_orig),
        .stored_total = stored_total,
        .retry_delay_scale_ms = 1000,
        .cancel_flag = &w->cancel_current,
        .progress_cb = rg_worker_progress_cb,
        .progress_user = w,
    };
    rg_download_result_t res = { 0 };
    (void)rg_net_download_file(&w->net, &w->fs, &req, &res);

    bool trigger_install = false;
    bool self_update = false;

    EnterCriticalSection(&w->cs);
    rg_queue_item_t *target = nullptr;
    for (size_t i = 0; i < w->queue.count; i++) {
        if (w->queue.items[i].id == item_id) {
            target = &w->queue.items[i];
            break;
        }
    }
    if (target) {
        target->bytes_done = res.bytes_done;
        target->total_bytes = res.total_bytes;
        if (proven_u8str_as_view(&res.validator).size > 0) {
            proven_u8str_destroy(w->alloc, &target->validator);
            target->validator = proven_u8str_create_from_view(
                w->alloc, proven_u8str_as_view(&res.validator)).value;
        }
        proven_u8str_destroy(w->alloc, &target->error_msg);
        if (proven_u8str_as_view(&res.error_msg).size > 0) {
            target->error_msg = proven_u8str_create_from_view(
                w->alloc, proven_u8str_as_view(&res.error_msg)).value;
        }
        if (res.outcome == RG_DL_OK) {
            target->state = RG_TASK_DONE;
            target->checksum_mismatch = false;
            if (res.computed_sha256[0] != '\0') {
                proven_u8str_destroy(w->alloc, &target->expected_checksum);
                target->expected_checksum = proven_u8str_create_from_view(
                    w->alloc, proven_u8str_view_from_cstr(res.computed_sha256)).value;
            }
            snprintf(w->status_line, sizeof(w->status_line), "Downloaded %s",
                     rg_u8_cstr(&target->filename));
            if (auto_install && rg_ends_with_ci(dest, ".msi")) {
                trigger_install = true;
            }
        } else if (res.outcome == RG_DL_ASK_HTTP) {
            target->state = RG_TASK_ASK_HTTP;
            proven_u8str_destroy(w->alloc, &target->allowed_http_origin);
            target->allowed_http_origin = proven_u8str_create_from_view(
                w->alloc, proven_u8str_as_view(&res.pending_http_url)).value;
            snprintf(w->status_line, sizeof(w->status_line), "HTTPS redirected to HTTP; confirm in Queue");
        } else if (res.outcome == RG_DL_CHECKSUM_MISMATCH) {
            target->state = RG_TASK_FAILED;
            target->checksum_mismatch = true;
            snprintf(w->status_line, sizeof(w->status_line), "Checksum mismatch for %s",
                     rg_u8_cstr(&target->filename));
        } else if (res.outcome == RG_DL_CANCELED) {
            target->state = RG_TASK_CANCELED;
            snprintf(w->status_line, sizeof(w->status_line), "Canceled %s",
                     rg_u8_cstr(&target->filename));
        } else {
            target->state = RG_TASK_FAILED;
            snprintf(w->status_line, sizeof(w->status_line), "Download failed: %s",
                     rg_u8_cstr(&target->error_msg));
        }
        rg_worker_save_queue_locked(w);
    }
    LeaveCriticalSection(&w->cs);
    rg_download_result_destroy(w->alloc, &res);
    rg_post_update(w);

    if (trigger_install) {
        char msi_uc[64] = { 0 }, msi_pn[128] = { 0 }, msi_ver[64] = { 0 }, cur_ver[64] = { 0 };
        bool has_info = rg_win_read_msi_info(dest, msi_uc, 64, msi_pn, 128, msi_ver, 64);
        if (has_info) {
            (void)rg_win_detect_installed(msi_uc, msi_pn, "", cur_ver, 64);
        }
        rg_update_state_t st = has_info
            ? rg_version_classify(proven_u8str_view_from_cstr(cur_ver), proven_u8str_view_from_cstr(msi_ver))
            : RG_UPDATE_NOT_INSTALLED;

        if (st == RG_UPDATE_UP_TO_DATE || st == RG_UPDATE_LOCAL_NEWER) {
            EnterCriticalSection(&w->cs);
            snprintf(w->status_line, sizeof(w->status_line),
                     "Downloaded %s (installed %s already up to date; skipped auto-install)",
                     msi_pn[0] ? msi_pn : dest, cur_ver);
            LeaveCriticalSection(&w->cs);
            rg_post_update(w);
            return;
        }

        self_update = (_stricmp(msi_uc, RUBRAGET_SELF_UPGRADE_CODE) == 0);
        if (self_update) {
            if (rg_worker_trigger_self_update(w, w->notify_hwnd, dest, basic_ui)) {
                return;
            }
            EnterCriticalSection(&w->cs);
            rg_set_status_locked(w, "Failed to launch self-update helper");
            LeaveCriticalSection(&w->cs);
            rg_post_update(w);
            return;
        }
        DWORD exit_code = 0;
        bool launched = rg_win_msi_install(dest, basic_ui, false, &exit_code);
        EnterCriticalSection(&w->cs);
        if (!launched) {
            rg_set_status_locked(w, "Failed to launch msiexec.exe");
        } else {
            rg_set_status_locked(w, rg_win_msi_status_text(exit_code));
            if (exit_code == 0 || exit_code == 3010) {
                rg_worker_rescan_installed_locked(w);
            }
        }
        LeaveCriticalSection(&w->cs);
        rg_post_update(w);
    }
}

static DWORD WINAPI rg_worker_thread_proc(LPVOID param) {
    rg_worker_t *w = (rg_worker_t *)param;
    while (!w->stop_worker) {
        WaitForSingleObject(w->wake_event, INFINITE);
        if (w->stop_worker) break;

        for (;;) {
            if (w->stop_worker) break;

            int one_idx = -1;
            bool do_all = false;
            bool has_dl = false;

            EnterCriticalSection(&w->cs);
            if (w->check_one_idx >= 0) {
                one_idx = w->check_one_idx;
                w->check_one_idx = -1;
            } else if (w->check_all_req) {
                do_all = true;
                w->check_all_req = false;
            } else if (rg_queue_next_pending(&w->queue) != nullptr) {
                has_dl = true;
            }
            LeaveCriticalSection(&w->cs);

            if (one_idx >= 0) {
                rg_check_preset_idx(w, (size_t)one_idx);
                continue;
            }
            if (do_all) {
                size_t total = 0;
                EnterCriticalSection(&w->cs);
                total = w->settings.presets.count;
                LeaveCriticalSection(&w->cs);
                for (size_t i = 0; i < total && !w->stop_worker; i++) {
                    rg_check_preset_idx(w, i);
                }
                EnterCriticalSection(&w->cs);
                size_t updates = 0;
                for (size_t i = 0; i < w->rt_count; i++) {
                    if (w->rt[i].update_state == RG_UPDATE_NEEDED) updates++;
                }
                snprintf(w->status_line, sizeof(w->status_line),
                         "Check complete: %zu update(s) available", updates);
                LeaveCriticalSection(&w->cs);
                rg_post_update(w);
                continue;
            }
            if (has_dl) {
                rg_run_next_download(w);
                continue;
            }
            break;
        }
    }
    return 0;
}

bool rg_worker_init(rg_worker_t *w, HWND notify_hwnd) {
    if (!w) return false;
    memset(w, 0, sizeof(*w));
    InitializeCriticalSection(&w->cs);
    w->alloc = proven_heap_allocator();
    w->notify_hwnd = notify_hwnd;
    w->check_one_idx = -1;
    w->fs = rg_win_net_fs();
    rg_settings_init(&w->settings);
    rg_queue_init(&w->queue);

    if (!rg_win_paths_resolve(&w->paths)) return false;
    if (rg_net_ctx_init(w->alloc, (proven_u8str_view_t){ 0 }, PROVEN_LIT("RubraGet/0.1.0"), &w->net) != PROVEN_OK) {
        return false;
    }

    proven_u8str_t ini_text = { 0 };
    if (rg_win_read_file_all(w->alloc, w->paths.settings_path, &ini_text) == PROVEN_OK) {
        rg_settings_t loaded = { 0 };
        if (rg_settings_parse(proven_u8str_as_view(&ini_text), w->alloc, &loaded) == PROVEN_OK) {
            rg_settings_destroy(w->alloc, &w->settings);
            w->settings = loaded;
        }
        proven_u8str_destroy(w->alloc, &ini_text);
    }

    if (w->settings.options.defaults_version < RG_PRESET_DEFAULTS_VERSION ||
        w->settings.presets.count == 0) {
        rg_preset_list_t merged = { 0 };
        if (rg_preset_merge_defaults(w->alloc, &w->settings.presets, &merged) == PROVEN_OK) {
            rg_preset_list_destroy(w->alloc, &w->settings.presets);
            w->settings.presets = merged;
            w->settings.options.defaults_version = RG_PRESET_DEFAULTS_VERSION;
        }
    }
    if (proven_u8str_as_view(&w->settings.options.download_dir).size == 0) {
        w->settings.options.download_dir = proven_u8str_create_from_view(
            w->alloc, proven_u8str_view_from_cstr(w->paths.download_dir)).value;
    }

    proven_u8str_t q_text = { 0 };
    if (rg_win_read_file_all(w->alloc, w->paths.queue_path, &q_text) == PROVEN_OK) {
        rg_queue_t loaded_q = { 0 };
        if (rg_queue_parse(proven_u8str_as_view(&q_text), w->alloc, &loaded_q) == PROVEN_OK) {
            rg_queue_destroy(w->alloc, &w->queue);
            w->queue = loaded_q;
        }
        proven_u8str_destroy(w->alloc, &q_text);
    }

    rg_worker_rescan_installed_locked(w);
    snprintf(w->status_line, sizeof(w->status_line), "Ready (%s mode)",
             w->paths.portable_mode ? "Portable" : "Installed");
    w->wake_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    return w->wake_event != nullptr;
}

void rg_worker_start(rg_worker_t *w) {
    if (!w || w->thread) return;
    w->thread = CreateThread(nullptr, 0, rg_worker_thread_proc, w, 0, nullptr);
}

void rg_worker_shutdown(rg_worker_t *w) {
    if (!w) return;
    w->stop_worker = true;
    w->cancel_current = true;
    if (w->wake_event) SetEvent(w->wake_event);
    if (w->thread) {
        WaitForSingleObject(w->thread, 5000);
        CloseHandle(w->thread);
        w->thread = nullptr;
    }
    if (w->wake_event) {
        CloseHandle(w->wake_event);
        w->wake_event = nullptr;
    }
    EnterCriticalSection(&w->cs);
    rg_worker_save_settings_locked(w);
    rg_worker_save_queue_locked(w);
    rg_settings_destroy(w->alloc, &w->settings);
    rg_queue_destroy(w->alloc, &w->queue);
    if (w->rt) {
        HeapFree(GetProcessHeap(), 0, w->rt);
        w->rt = nullptr;
        w->rt_count = 0;
        w->rt_cap = 0;
    }
    rg_net_ctx_destroy(&w->net);
    LeaveCriticalSection(&w->cs);
    DeleteCriticalSection(&w->cs);
}

void rg_worker_request_check_all(rg_worker_t *w) {
    EnterCriticalSection(&w->cs);
    w->check_all_req = true;
    LeaveCriticalSection(&w->cs);
    SetEvent(w->wake_event);
}

void rg_worker_request_check_one(rg_worker_t *w, size_t idx) {
    EnterCriticalSection(&w->cs);
    w->check_one_idx = (int)idx;
    LeaveCriticalSection(&w->cs);
    SetEvent(w->wake_event);
}

void rg_worker_enqueue_download(
    rg_worker_t *w,
    const char *url,
    const char *filename,
    const char *checksum,
    bool auto_install) {
    if (!w || !url || url[0] == '\0') return;
    char fname[256] = { 0 };
    if (filename && filename[0] != '\0') snprintf(fname, sizeof(fname), "%s", filename);
    else rg_extract_filename_from_url(url, fname, sizeof(fname));

    EnterCriticalSection(&w->cs);
    const char *dldir = rg_u8_cstr(&w->settings.options.download_dir);
    if (!dldir || dldir[0] == '\0') dldir = w->paths.download_dir;
    (void)rg_win_ensure_dir_utf8(dldir);

    char dest[RG_WIN_PATH_CAP] = { 0 };
    snprintf(dest, sizeof(dest), "%s\\%s", dldir, fname);

    proven_u64 id = 0;
    if (rg_queue_enqueue(
            w->alloc, &w->queue,
            proven_u8str_view_from_cstr(url),
            proven_u8str_view_from_cstr(fname),
            proven_u8str_view_from_cstr(dest),
            proven_u8str_view_from_cstr(checksum ? checksum : ""),
            auto_install, &id) == PROVEN_OK) {
        rg_worker_save_queue_locked(w);
        snprintf(w->status_line, sizeof(w->status_line), "Queued %s", fname);
    }
    LeaveCriticalSection(&w->cs);
    SetEvent(w->wake_event);
    rg_post_update(w);
}

void rg_worker_enqueue_preset_install(rg_worker_t *w, size_t idx, bool force_auto_install) {
    char url[1024] = { 0 }, fname[256] = { 0 }, sha[65] = { 0 };
    bool auto_inst = false;
    EnterCriticalSection(&w->cs);
    if (idx < w->settings.presets.count && idx < w->rt_count && w->rt[idx].latest_url[0] != '\0') {
        const rg_preset_t *p = &w->settings.presets.items[idx];
        const rg_preset_rt_t *rt = &w->rt[idx];
        snprintf(url, sizeof(url), "%s", rt->latest_url);
        snprintf(fname, sizeof(fname), "%s", rt->latest_filename);
        if (rt->latest_sha256[0] != '\0') snprintf(sha, sizeof(sha), "%s", rt->latest_sha256);
        else snprintf(sha, sizeof(sha), "%s", rg_u8_cstr(&p->expected_checksum));
        auto_inst = force_auto_install ||
                    (p->auto_install_override == 1) ||
                    (p->auto_install_override < 0 && w->settings.options.auto_install_msi);
    }
    LeaveCriticalSection(&w->cs);
    if (url[0] != '\0') {
        rg_worker_enqueue_download(w, url, fname, sha, auto_inst);
    }
}

void rg_worker_allow_http_and_retry(rg_worker_t *w, size_t q_idx) {
    EnterCriticalSection(&w->cs);
    if (q_idx < w->queue.count && w->queue.items[q_idx].state == RG_TASK_ASK_HTTP) {
        rg_queue_item_t *it = &w->queue.items[q_idx];
        proven_u8str_t orig = { 0 };
        if (rg_url_origin_string(proven_u8str_as_view(&it->allowed_http_origin), w->alloc, &orig) == PROVEN_OK) {
            proven_u8str_destroy(w->alloc, &it->allowed_http_origin);
            it->allowed_http_origin = orig;
            it->state = RG_TASK_PENDING;
            rg_worker_save_queue_locked(w);
        }
    }
    LeaveCriticalSection(&w->cs);
    SetEvent(w->wake_event);
    rg_post_update(w);
}

void rg_worker_retry_queue_item(rg_worker_t *w, size_t q_idx) {
    EnterCriticalSection(&w->cs);
    if (q_idx < w->queue.count &&
        (w->queue.items[q_idx].state == RG_TASK_FAILED ||
         w->queue.items[q_idx].state == RG_TASK_CANCELED)) {
        w->queue.items[q_idx].state = RG_TASK_PENDING;
        w->queue.items[q_idx].checksum_mismatch = false;
        proven_u8str_destroy(w->alloc, &w->queue.items[q_idx].error_msg);
        rg_worker_save_queue_locked(w);
    }
    LeaveCriticalSection(&w->cs);
    SetEvent(w->wake_event);
    rg_post_update(w);
}

void rg_worker_cancel_queue_item(rg_worker_t *w, size_t q_idx) {
    EnterCriticalSection(&w->cs);
    if (q_idx < w->queue.count) {
        rg_queue_item_t *it = &w->queue.items[q_idx];
        if (it->state == RG_TASK_RUNNING) {
            w->cancel_current = true;
        } else if (it->state == RG_TASK_PENDING || it->state == RG_TASK_ASK_HTTP) {
            it->state = RG_TASK_CANCELED;
            const char *pp = rg_u8_cstr(&it->part_path);
            if (pp[0] != '\0') (void)w->fs.remove_file(w->fs.ctx, pp);
            rg_worker_save_queue_locked(w);
        }
    }
    LeaveCriticalSection(&w->cs);
    rg_post_update(w);
}

void rg_worker_run_manual_msi_install(rg_worker_t *w, HWND owner, const char *msi_path, bool has_chk_warn) {
    if (!w || !msi_path || !rg_ends_with_ci(msi_path, ".msi")) return;

    char uc[64] = { 0 }, pn[128] = { 0 }, new_ver[64] = { 0 }, cur_ver[64] = { 0 };
    bool has_info = rg_win_read_msi_info(msi_path, uc, 64, pn, 128, new_ver, 64);
    if (has_info) {
        (void)rg_win_detect_installed(uc, pn, "", cur_ver, 64);
    }

    char msg_u8[512] = { 0 };
    if (has_chk_warn) {
        snprintf(msg_u8, sizeof(msg_u8),
                 "WARNING: Checksum mismatch was reported for this file.\nInstall %s (%s) anyway?",
                 pn[0] ? pn : msi_path, new_ver[0] ? new_ver : "unknown");
    } else if (cur_ver[0] != '\0' && new_ver[0] != '\0') {
        rg_update_state_t st = rg_version_classify(
            proven_u8str_view_from_cstr(cur_ver),
            proven_u8str_view_from_cstr(new_ver));
        if (st == RG_UPDATE_NEEDED) {
            snprintf(msg_u8, sizeof(msg_u8), "Update %s from installed %s to %s?",
                     pn[0] ? pn : "package", cur_ver, new_ver);
        } else if (st == RG_UPDATE_UP_TO_DATE) {
            snprintf(msg_u8, sizeof(msg_u8), "%s %s is already installed. Reinstall?",
                     pn[0] ? pn : "Package", cur_ver);
        } else {
            snprintf(msg_u8, sizeof(msg_u8), "Installed %s is newer than %s. Install anyway?",
                     cur_ver, new_ver);
        }
    } else {
        snprintf(msg_u8, sizeof(msg_u8), "Install %s %s?",
                 pn[0] ? pn : msi_path, new_ver);
    }

    wchar_t wmsg[512] = { 0 };
    (void)rg_win_utf8_to_wide(msg_u8, wmsg, 512);
    if (MessageBoxW(owner, wmsg, L"RubraGet Installer",
                    MB_YESNO | (has_chk_warn ? MB_ICONWARNING : MB_ICONQUESTION)) != IDYES) {
        return;
    }

    bool basic_ui = true;
    EnterCriticalSection(&w->cs);
    basic_ui = w->settings.options.msi_ui_basic;
    LeaveCriticalSection(&w->cs);

    bool self_update = (_stricmp(uc, RUBRAGET_SELF_UPGRADE_CODE) == 0);
    if (self_update) {
        if (rg_worker_trigger_self_update(w, owner, msi_path, basic_ui)) {
            return;
        }
        EnterCriticalSection(&w->cs);
        rg_set_status_locked(w, "Failed to launch self-update helper");
        LeaveCriticalSection(&w->cs);
        rg_post_update(w);
        return;
    }

    DWORD exit_code = 0;
    bool ok = rg_win_msi_install(msi_path, basic_ui, false, &exit_code);
    EnterCriticalSection(&w->cs);
    if (!ok) {
        rg_set_status_locked(w, "Failed to launch msiexec.exe");
    } else {
        rg_set_status_locked(w, rg_win_msi_status_text(exit_code));
        if (exit_code == 0 || exit_code == 3010) {
            rg_worker_rescan_installed_locked(w);
        }
    }
    LeaveCriticalSection(&w->cs);
    rg_post_update(w);
}

bool rg_worker_request_self_uninstall(rg_worker_t *w, HWND owner) {
    if (!w) return false;
    bool portable = false;
    bool basic_ui = true;
    char exe_p[RG_WIN_PATH_CAP] = { 0 };
    char ini_p[RG_WIN_PATH_CAP] = { 0 };
    char q_p[RG_WIN_PATH_CAP] = { 0 };

    EnterCriticalSection(&w->cs);
    portable = w->paths.portable_mode;
    basic_ui = w->settings.options.msi_ui_basic;
    snprintf(exe_p, sizeof(exe_p), "%s", w->paths.exe_path);
    snprintf(ini_p, sizeof(ini_p), "%s", w->paths.settings_path);
    snprintf(q_p, sizeof(q_p), "%s", w->paths.queue_path);
    LeaveCriticalSection(&w->cs);

    char prod_code[64] = { 0 };
    bool use_msi = !portable && rg_win_find_installed_product_code(
        RUBRAGET_SELF_UPGRADE_CODE, prod_code, (int)sizeof(prod_code));

    const wchar_t *prompt = use_msi
        ? L"Uninstall RubraGet from this computer via Windows Installer?\n"
          L"RubraGet will close while the uninstaller runs."
        : L"Remove this RubraGet executable and its local config/queue files?\n"
          L"RubraGet will exit and remove them automatically.";

    if (MessageBoxW(owner, prompt, L"Uninstall RubraGet", MB_YESNO | MB_ICONWARNING) != IDYES) {
        return false;
    }

    bool ok = use_msi
        ? rg_win_msi_launch_self_uninstall_bat(prod_code, basic_ui, nullptr, nullptr, nullptr)
        : rg_win_msi_launch_self_uninstall_bat(nullptr, basic_ui, exe_p, ini_p, q_p);
    if (ok) {
        PostMessageW(owner, WM_APP_RG_SELF_UPDATE_EXIT, 0, 0);
        return true;
    }

    EnterCriticalSection(&w->cs);
    rg_set_status_locked(w, "Failed to launch self-uninstall script");
    LeaveCriticalSection(&w->cs);
    rg_post_update(w);
    return false;
}
