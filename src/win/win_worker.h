/* SPDX-License-Identifier: MIT */
#ifndef RUBRAGET_WIN_WORKER_H
#define RUBRAGET_WIN_WORKER_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "rg_net.h"
#include "rg_preset.h"
#include "rg_queue.h"
#include "rg_settings.h"
#include "rg_version.h"
#include "win_paths.h"

#define WM_APP_RG_UPDATE (WM_APP + 1)
#define WM_APP_RG_SELF_UPDATE_EXIT (WM_APP + 2)

typedef struct {
    bool selected;
    bool checking;
    bool has_checked;
    rg_update_state_t update_state;
    char installed_ver[64];
    char latest_ver[64];
    char latest_url[1024];
    char latest_filename[256];
    char latest_sha256[65];
    char status_msg[128];
} rg_preset_rt_t;

typedef struct {
    CRITICAL_SECTION cs;
    proven_allocator_t alloc;
    rg_win_paths_t paths;
    rg_settings_t settings;
    rg_queue_t queue;
    rg_preset_rt_t *rt;
    size_t rt_count;
    size_t rt_cap;
    rg_net_ctx_t net;
    rg_net_fs_t fs;
    HWND notify_hwnd;
    HANDLE thread;
    HANDLE wake_event;
    volatile bool stop_worker;
    volatile bool cancel_current;
    bool check_all_req;
    int check_one_idx;
    char status_line[256];
} rg_worker_t;

bool rg_worker_init(rg_worker_t *w, HWND notify_hwnd);
void rg_worker_start(rg_worker_t *w);
void rg_worker_shutdown(rg_worker_t *w);

void rg_worker_rescan_installed_locked(rg_worker_t *w);
void rg_worker_sync_rt_locked(rg_worker_t *w);
void rg_worker_save_settings_locked(rg_worker_t *w);
void rg_worker_save_queue_locked(rg_worker_t *w);

void rg_worker_request_check_all(rg_worker_t *w);
void rg_worker_request_check_one(rg_worker_t *w, size_t idx);
void rg_worker_enqueue_download(
    rg_worker_t *w,
    const char *url,
    const char *filename,
    const char *checksum,
    bool auto_install);
void rg_worker_enqueue_preset_install(rg_worker_t *w, size_t idx, bool force_auto_install);
void rg_worker_allow_http_and_retry(rg_worker_t *w, size_t q_idx);
void rg_worker_retry_queue_item(rg_worker_t *w, size_t q_idx);
void rg_worker_cancel_queue_item(rg_worker_t *w, size_t q_idx);
void rg_worker_run_manual_msi_install(rg_worker_t *w, HWND owner, const char *msi_path, bool has_chk_warn);
bool rg_worker_request_self_uninstall(rg_worker_t *w, HWND owner);

#endif /* RUBRAGET_WIN_WORKER_H */
