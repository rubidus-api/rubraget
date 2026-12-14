/* SPDX-License-Identifier: MIT */
#include "win_ui.h"

#include "rg_http_util.h"
#include "rg_preset.h"
#include "rg_settings.h"
#include "rg_template.h"
#include "slit_gui.h"
#include "win_paths.h"
#include "win_worker.h"

#include <stdio.h>
#include <string.h>

enum {
    ID_TAB_QUEUE = 1,
    ID_TAB_PRESETS = 2,
    ID_TAB_SETTINGS = 3,
    ID_BTN_CLOSE = 10,

    /* Queue & URL tab */
    ID_URL_EDIT = 100,
    ID_CHK_INPUT = 101,
    ID_BTN_DOWNLOAD = 102,
    ID_BTN_SAVE_PRESET = 103,
    ID_CHK_AUTO_MSI = 104,
    ID_BTN_Q_SEL_ALL = 105,
    ID_BTN_Q_DEL_SEL = 106,
    ID_BTN_OPEN_DL = 107,
    ID_TOK_BASE = 200, /* +0..15 */

    /* Presets tab */
    ID_BTN_CHECK_ALL = 300,
    ID_BTN_UPD_SEL = 301,
    ID_BTN_ADD_REPO = 302,
    ID_BTN_P_SEL_ALL = 303,
    ID_BTN_P_DEL_SEL = 304,

    /* Preset Add/Edit form */
    ID_ED_P_NAME = 310,
    ID_ED_P_URL = 311,
    ID_BTN_P_EXPAND = 312,
    ID_ED_P_INDEX = 313,
    ID_ED_P_CHK = 314,
    ID_ED_P_UC = 315,
    ID_ED_P_PROD = 316,
    ID_BTN_P_SAVE = 317,
    ID_BTN_P_CANCEL = 318,

    /* Settings tab */
    ID_ED_SET_DL = 400,
    ID_CHK_SET_AUTO = 401,
    ID_CHK_SET_BASIC_UI = 402,
    ID_BTN_SET_SAVE = 403,
    ID_BTN_EXPORT_FILE = 404,
    ID_BTN_EXPORT_CLIP = 405,
    ID_BTN_IMPORT_FILE = 406,
    ID_BTN_IMPORT_CLIP = 407,
    ID_BTN_SELF_UNINSTALL = 408,

    /* Per-row actions (base + row index * 16) */
    ID_Q_ROW_BASE = 1000,
    ID_P_ROW_BASE = 5000,
};

typedef struct {
    rg_worker_t worker;
    slit_gui_win *gui;
    HWND hwnd;
    int active_tab;

    /* Queue & URL tab buffers */
    wchar_t url_w[1024];
    wchar_t tok_w[RG_TEMPLATE_MAX_TOKENS][128];
    rg_template_tokens_t tokens;
    wchar_t resolved_w[1024];
    wchar_t chk_w[192];
    bool auto_install_url;

    /* Preset form state */
    bool editing_preset;
    int edit_idx; /* -1 for new */
    wchar_t ed_name[128];
    wchar_t ed_url[1024];
    wchar_t ed_index[1024];
    wchar_t ed_chk[192];
    wchar_t ed_uc[64];
    wchar_t ed_prod[128];

    /* Settings tab buffers */
    wchar_t set_dl_dir[RG_WIN_PATH_CAP];
    bool set_auto_msi;
    bool set_basic_ui;
} rg_ui_state_t;

static rg_ui_state_t g_ui = { 0 };

static void rg_recompute_template(rg_ui_state_t *ui) {
    char u8[1024] = { 0 };
    (void)rg_win_utf8_to_wide("", ui->resolved_w, 1);
    (void)rg_win_wide_to_utf8(ui->url_w, u8, sizeof(u8));
    proven_u8str_view_t tmpl = proven_u8str_view_from_cstr(u8);
    (void)rg_template_extract(tmpl, &ui->tokens);

    rg_template_binding_t b[RG_TEMPLATE_MAX_TOKENS] = { 0 };
    char t_u8[RG_TEMPLATE_MAX_TOKENS][128] = { 0 };
    for (proven_size_t i = 0; i < ui->tokens.count; i++) {
        (void)rg_win_wide_to_utf8(ui->tok_w[i], t_u8[i], sizeof(t_u8[i]));
        b[i].name = proven_u8str_view_from_cstr(ui->tokens.names[i]);
        b[i].value = proven_u8str_view_from_cstr(t_u8[i]);
    }
    proven_u8str_t res = { 0 };
    if (rg_template_resolve(tmpl, b, ui->tokens.count, ui->worker.alloc, &res) == PROVEN_OK) {
        (void)rg_win_utf8_to_wide(rg_u8_cstr(&res), ui->resolved_w, 1024);
        proven_u8str_destroy(ui->worker.alloc, &res);
    } else {
        wcscpy(ui->resolved_w, ui->url_w);
    }
}

static void rg_put_wtext(slit_gui_win *w, const char *u8, int style, int width) {
    wchar_t buf[512] = { 0 };
    (void)rg_win_utf8_to_wide(u8 ? u8 : "", buf, 512);
    slit_gui_put(w, &(slit_gui_box){
        .text = buf, .len = -1, .style = style, .width = width,
    });
}

static void rg_put_row_btn(slit_gui_win *w, int id, const wchar_t *label, unsigned flags) {
    slit_gui_put(w, &(slit_gui_box){
        .id = id, .text = label, .len = -1, .behaviour = SLIT_GUI_B_PRESS, .flags = flags,
    });
}

static void rg_put_edit(slit_gui_win *w, int id, wchar_t *buf, int cap, int width) {
    slit_gui_put(w, &(slit_gui_box){
        .id = id, .behaviour = SLIT_GUI_B_EDIT, .buf = buf, .cap = cap, .width = width,
    });
}

static void rg_describe_queue_tab(slit_gui_win *w, rg_ui_state_t *ui) {
    slit_gui_text(w, L"URL / Template", SLIT_GUI_HEADING);
    rg_put_edit(w, ID_URL_EDIT, ui->url_w, 1024, 620);
    slit_gui_break(w);

    for (proven_size_t i = 0; i < ui->tokens.count; i++) {
        wchar_t lbl[80] = { 0 };
        wchar_t wname[64] = { 0 };
        (void)rg_win_utf8_to_wide(ui->tokens.names[i], wname, 64);
        _snwprintf(lbl, 80, L"{%ls}", wname);
        slit_gui_text(w, lbl, SLIT_GUI_KEY);
        slit_gui_edit(w, ID_TOK_BASE + (int)i, ui->tok_w[i], 128, 0);
    }
    if (ui->tokens.count > 0) {
        slit_gui_break(w);
        slit_gui_text(w, L"Resolved", SLIT_GUI_MUTED);
        slit_gui_text(w, ui->resolved_w, SLIT_GUI_NORMAL);
        slit_gui_break(w);
    }

    slit_gui_text(w, L"Checksum", SLIT_GUI_MUTED);
    rg_put_edit(w, ID_CHK_INPUT, ui->chk_w, 192, 480);
    slit_gui_break(w);

    slit_gui_button(w, ID_BTN_DOWNLOAD, L"Download", SLIT_GUI_DEFAULT);
    slit_gui_button(w, ID_BTN_SAVE_PRESET, L"Save Preset", 0);
    slit_gui_check(w, ID_CHK_AUTO_MSI, L"Auto-install .msi", ui->auto_install_url);
    slit_gui_break(w);

    slit_gui_text(w, L"Download Queue", SLIT_GUI_HEADING);
    slit_gui_fill(w);
    slit_gui_button(w, ID_BTN_Q_SEL_ALL, L"Select All", 0);
    slit_gui_button(w, ID_BTN_Q_DEL_SEL, L"Del Selected", 0);
    slit_gui_button(w, ID_BTN_OPEN_DL, L"Open Folder", 0);
    slit_gui_break(w);

    EnterCriticalSection(&ui->worker.cs);
    if (ui->worker.queue.count == 0) {
        slit_gui_text(w, L"Queue is empty.", SLIT_GUI_MUTED);
        slit_gui_break(w);
    } else {
        for (size_t i = 0; i < ui->worker.queue.count; i++) {
            const rg_queue_item_t *it = &ui->worker.queue.items[i];
            int base = ID_Q_ROW_BASE + (int)(i * 16);
            wchar_t wfname[256] = { 0 };
            (void)rg_win_utf8_to_wide(rg_u8_cstr(&it->filename), wfname, 256);
            slit_gui_put(w, &(slit_gui_box){
                .id = base + 0, .text = wfname, .len = -1,
                .behaviour = SLIT_GUI_B_TOGGLE, .value = it->selected ? 1 : 0, .width = 220,
            });

            char st_txt[128] = { 0 };
            int st_style = SLIT_GUI_MUTED;
            if (it->state == RG_TASK_PENDING) {
                snprintf(st_txt, sizeof(st_txt), "Pending");
            } else if (it->state == RG_TASK_RUNNING) {
                if (it->total_bytes > 0) {
                    unsigned pct = (unsigned)((it->bytes_done * 100u) / (proven_u64)it->total_bytes);
                    snprintf(st_txt, sizeof(st_txt), "Downloading %u%%", pct);
                } else {
                    snprintf(st_txt, sizeof(st_txt), "Downloading %llu B", (unsigned long long)it->bytes_done);
                }
                st_style = SLIT_GUI_NORMAL | SLIT_GUI_BOLD;
            } else if (it->state == RG_TASK_ASK_HTTP) {
                snprintf(st_txt, sizeof(st_txt), "https -> http!");
                st_style = SLIT_GUI_ERROR | SLIT_GUI_BOLD;
            } else if (it->state == RG_TASK_DONE) {
                snprintf(st_txt, sizeof(st_txt), "Done (%llu B)", (unsigned long long)it->bytes_done);
                st_style = SLIT_GUI_NORMAL;
            } else if (it->state == RG_TASK_CANCELED) {
                snprintf(st_txt, sizeof(st_txt), "Canceled");
            } else {
                const char *emsg = rg_u8_cstr(&it->error_msg);
                snprintf(st_txt, sizeof(st_txt), "%s", emsg[0] ? emsg : "Failed");
                st_style = SLIT_GUI_ERROR;
            }
            rg_put_wtext(w, st_txt, st_style, 160);

            if (it->state == RG_TASK_ASK_HTTP) {
                rg_put_row_btn(w, base + 1, L"Allow HTTP", SLIT_GUI_DEFAULT);
            }
            if (it->state == RG_TASK_RUNNING || it->state == RG_TASK_PENDING || it->state == RG_TASK_ASK_HTTP) {
                rg_put_row_btn(w, base + 2, L"Cancel", 0);
            }
            if (it->state == RG_TASK_FAILED || it->state == RG_TASK_CANCELED) {
                rg_put_row_btn(w, base + 3, L"Retry", 0);
            }
            if (it->state == RG_TASK_DONE) {
                const char *dp = rg_u8_cstr(&it->dest_path);
                size_t dn = strlen(dp);
                if (dn >= 4 && _stricmp(dp + dn - 4, ".msi") == 0) {
                    rg_put_row_btn(w, base + 4, L"Install", SLIT_GUI_DEFAULT);
                }
                if (rg_u8_cstr(&it->expected_checksum)[0] != '\0') {
                    rg_put_row_btn(w, base + 5, L"Copy SHA", 0);
                }
            }
            rg_put_row_btn(w, base + 6, L"Del", 0);
            slit_gui_break(w);
        }
    }
    LeaveCriticalSection(&ui->worker.cs);
}

static void rg_describe_presets_tab(slit_gui_win *w, rg_ui_state_t *ui) {
    if (ui->editing_preset) {
        slit_gui_text(w, ui->edit_idx < 0 ? L"Add Preset / GitHub Repo" : L"Edit Preset", SLIT_GUI_HEADING);
        slit_gui_break(w);
        slit_gui_text(w, L"Name", SLIT_GUI_NORMAL);
        rg_put_edit(w, ID_ED_P_NAME, ui->ed_name, 128, 240);
        slit_gui_break(w);
        slit_gui_text(w, L"URL / Repo", SLIT_GUI_NORMAL);
        rg_put_edit(w, ID_ED_P_URL, ui->ed_url, 1024, 520);
        slit_gui_button(w, ID_BTN_P_EXPAND, L"Expand GitHub", 0);
        slit_gui_break(w);
        slit_gui_text(w, L"Index Page", SLIT_GUI_NORMAL);
        rg_put_edit(w, ID_ED_P_INDEX, ui->ed_index, 1024, 620);
        slit_gui_break(w);
        slit_gui_text(w, L"Checksum", SLIT_GUI_NORMAL);
        rg_put_edit(w, ID_ED_P_CHK, ui->ed_chk, 192, 480);
        slit_gui_break(w);
        slit_gui_text(w, L"UpgradeCode", SLIT_GUI_MUTED);
        rg_put_edit(w, ID_ED_P_UC, ui->ed_uc, 64, 300);
        slit_gui_text(w, L"Product", SLIT_GUI_MUTED);
        rg_put_edit(w, ID_ED_P_PROD, ui->ed_prod, 128, 200);
        slit_gui_break(w);
        slit_gui_button(w, ID_BTN_P_SAVE, L"Save", SLIT_GUI_DEFAULT);
        slit_gui_button(w, ID_BTN_P_CANCEL, L"Cancel", SLIT_GUI_CANCEL);
        slit_gui_break(w);
        return;
    }

    EnterCriticalSection(&ui->worker.cs);
    size_t n_updates = 0, n_installed = 0;
    for (size_t i = 0; i < ui->worker.rt_count; i++) {
        if (ui->worker.rt[i].installed_ver[0] != '\0') n_installed++;
        if (ui->worker.rt[i].update_state == RG_UPDATE_NEEDED) n_updates++;
    }
    char banner[128];
    snprintf(banner, sizeof(banner), "Installed: %zu / %zu  |  Updates available: %zu",
             n_installed, ui->worker.settings.presets.count, n_updates);
    rg_put_wtext(w, banner, n_updates > 0 ? (SLIT_GUI_HEADING | SLIT_GUI_BOLD) : SLIT_GUI_HEADING, 0);
    slit_gui_break(w);

    slit_gui_button(w, ID_BTN_CHECK_ALL, L"Check All", SLIT_GUI_DEFAULT);
    slit_gui_button(w, ID_BTN_UPD_SEL, L"Update / Install Selected", 0);
    slit_gui_button(w, ID_BTN_ADD_REPO, L"Add Repo", 0);
    slit_gui_button(w, ID_BTN_P_SEL_ALL, L"Select All", 0);
    slit_gui_button(w, ID_BTN_P_DEL_SEL, L"Del Selected", 0);
    slit_gui_break(w);

    for (size_t i = 0; i < ui->worker.settings.presets.count; i++) {
        const rg_preset_t *p = &ui->worker.settings.presets.items[i];
        const rg_preset_rt_t *rt = &ui->worker.rt[i];
        int base = ID_P_ROW_BASE + (int)(i * 16);

        wchar_t wname[128] = { 0 };
        (void)rg_win_utf8_to_wide(rg_u8_cstr(&p->name), wname, 128);
        slit_gui_put(w, &(slit_gui_box){
            .id = base + 0, .text = wname, .len = -1,
            .behaviour = SLIT_GUI_B_TOGGLE, .value = rt->selected ? 1 : 0, .width = 115,
        });

        char vbuf[140] = { 0 };
        int vstyle = SLIT_GUI_MUTED;
        if (rt->checking) {
            snprintf(vbuf, sizeof(vbuf), "Checking...");
        } else if (rt->update_state == RG_UPDATE_NEEDED) {
            snprintf(vbuf, sizeof(vbuf), "%s -> %s (Update)", rt->installed_ver, rt->latest_ver);
            vstyle = SLIT_GUI_NORMAL | SLIT_GUI_BOLD;
        } else if (rt->update_state == RG_UPDATE_UP_TO_DATE) {
            snprintf(vbuf, sizeof(vbuf), "%s (Up to date)", rt->installed_ver);
        } else if (rt->update_state == RG_UPDATE_LOCAL_NEWER) {
            snprintf(vbuf, sizeof(vbuf), "%s > %s (Newer)", rt->installed_ver, rt->latest_ver);
        } else if (rt->update_state == RG_UPDATE_NOT_INSTALLED) {
            snprintf(vbuf, sizeof(vbuf), "Not installed (latest %s)", rt->latest_ver);
            vstyle = SLIT_GUI_NORMAL;
        } else if (rt->installed_ver[0] != '\0') {
            snprintf(vbuf, sizeof(vbuf), "Installed %s", rt->installed_ver);
        } else if (rt->status_msg[0] != '\0') {
            snprintf(vbuf, sizeof(vbuf), "%s", rt->status_msg);
        } else {
            snprintf(vbuf, sizeof(vbuf), "Not checked");
        }
        rg_put_wtext(w, vbuf, vstyle, 210);

        rg_put_row_btn(w, base + 1, L"Use", 0);
        rg_put_row_btn(w, base + 2, L"Check", 0);
        if (rt->latest_url[0] != '\0') {
            const wchar_t *act_lbl = (rt->update_state == RG_UPDATE_NEEDED) ? L"Update" : L"Install";
            rg_put_row_btn(w, base + 3, act_lbl,
                           rt->update_state == RG_UPDATE_NEEDED ? SLIT_GUI_DEFAULT : 0);
        }
        rg_put_row_btn(w, base + 4, L"Edit", 0);
        if (i > 0) rg_put_row_btn(w, base + 5, L"Up", 0);
        if (i + 1 < ui->worker.settings.presets.count) rg_put_row_btn(w, base + 6, L"Dn", 0);
        rg_put_row_btn(w, base + 7, L"Del", 0);
        slit_gui_break(w);
    }
    LeaveCriticalSection(&ui->worker.cs);
}

static void rg_describe_settings_tab(slit_gui_win *w, rg_ui_state_t *ui) {
    slit_gui_text(w, L"Paths & Storage", SLIT_GUI_HEADING);
    slit_gui_break(w);

    EnterCriticalSection(&ui->worker.cs);
    char mode_txt[RG_WIN_PATH_CAP + 32];
    snprintf(mode_txt, sizeof(mode_txt), "%s: %s",
             ui->worker.paths.portable_mode ? "Portable" : "Installed",
             ui->worker.paths.settings_path);
    rg_put_wtext(w, mode_txt, SLIT_GUI_MUTED, 0);
    LeaveCriticalSection(&ui->worker.cs);
    slit_gui_break(w);

    slit_gui_text(w, L"Download Folder", SLIT_GUI_NORMAL);
    rg_put_edit(w, ID_ED_SET_DL, ui->set_dl_dir, RG_WIN_PATH_CAP, 480);
    slit_gui_break(w);

    slit_gui_check(w, ID_CHK_SET_AUTO, L"Auto-install .msi after verified download", ui->set_auto_msi);
    slit_gui_break(w);
    slit_gui_check(w, ID_CHK_SET_BASIC_UI, L"Show basic MSI progress UI (/qb; uncheck for full wizard)", ui->set_basic_ui);
    slit_gui_break(w);
    slit_gui_text(w, L"TLS certificate and hostname verification: always enabled (R4.1).", SLIT_GUI_MUTED);
    slit_gui_break(w);

    slit_gui_button(w, ID_BTN_SET_SAVE, L"Save Settings", SLIT_GUI_DEFAULT);
    slit_gui_break(w);

    slit_gui_text(w, L"Import / Export (INI/TOML)", SLIT_GUI_HEADING);
    slit_gui_break(w);
    slit_gui_button(w, ID_BTN_EXPORT_FILE, L"Export File...", 0);
    slit_gui_button(w, ID_BTN_EXPORT_CLIP, L"Copy Export", 0);
    slit_gui_button(w, ID_BTN_IMPORT_FILE, L"Import File...", 0);
    slit_gui_button(w, ID_BTN_IMPORT_CLIP, L"Import Clipboard", 0);
    slit_gui_break(w);

    slit_gui_text(w, L"Maintenance", SLIT_GUI_HEADING);
    slit_gui_break(w);
    slit_gui_button(w, ID_BTN_SELF_UNINSTALL, L"Uninstall RubraGet...", 0);
    slit_gui_break(w);
}

static void rg_describe_all(slit_gui_win *w, void *user) {
    rg_ui_state_t *ui = (rg_ui_state_t *)user;
    slit_gui_tab(w, ID_TAB_QUEUE, 1, L"Queue & URL", ui->active_tab == 0);
    slit_gui_tab(w, ID_TAB_PRESETS, 1, L"Presets", ui->active_tab == 1);
    slit_gui_tab(w, ID_TAB_SETTINGS, 1, L"Settings", ui->active_tab == 2);
    slit_gui_fill(w);
    slit_gui_button(w, ID_BTN_CLOSE, L"Close", SLIT_GUI_CANCEL);
    slit_gui_break(w);

    if (ui->active_tab == 0) rg_describe_queue_tab(w, ui);
    else if (ui->active_tab == 1) rg_describe_presets_tab(w, ui);
    else rg_describe_settings_tab(w, ui);
}

static void rg_sync_settings_buffers(rg_ui_state_t *ui) {
    EnterCriticalSection(&ui->worker.cs);
    (void)rg_win_utf8_to_wide(
        rg_u8_cstr(&ui->worker.settings.options.download_dir),
        ui->set_dl_dir, RG_WIN_PATH_CAP);
    ui->set_auto_msi = ui->worker.settings.options.auto_install_msi;
    ui->set_basic_ui = ui->worker.settings.options.msi_ui_basic;
    ui->auto_install_url = ui->worker.settings.options.auto_install_msi;
    LeaveCriticalSection(&ui->worker.cs);
}

static void rg_begin_preset_edit(rg_ui_state_t *ui, int idx) {
    ui->editing_preset = true;
    ui->edit_idx = idx;
    ui->ed_name[0] = L'\0';
    ui->ed_url[0] = L'\0';
    ui->ed_index[0] = L'\0';
    ui->ed_chk[0] = L'\0';
    ui->ed_uc[0] = L'\0';
    ui->ed_prod[0] = L'\0';
    if (idx >= 0) {
        EnterCriticalSection(&ui->worker.cs);
        if ((size_t)idx < ui->worker.settings.presets.count) {
            const rg_preset_t *p = &ui->worker.settings.presets.items[idx];
            (void)rg_win_utf8_to_wide(rg_u8_cstr(&p->name), ui->ed_name, 128);
            (void)rg_win_utf8_to_wide(rg_u8_cstr(&p->url), ui->ed_url, 1024);
            (void)rg_win_utf8_to_wide(rg_u8_cstr(&p->index), ui->ed_index, 1024);
            (void)rg_win_utf8_to_wide(rg_u8_cstr(&p->expected_checksum), ui->ed_chk, 192);
            (void)rg_win_utf8_to_wide(rg_u8_cstr(&p->upgrade_code), ui->ed_uc, 64);
            (void)rg_win_utf8_to_wide(rg_u8_cstr(&p->product_name), ui->ed_prod, 128);
        }
        LeaveCriticalSection(&ui->worker.cs);
    }
}

static void rg_save_preset_edit(rg_ui_state_t *ui) {
    char name[128], url[1024], index[1024], chk[192], uc[64], prod[128];
    (void)rg_win_wide_to_utf8(ui->ed_name, name, sizeof(name));
    (void)rg_win_wide_to_utf8(ui->ed_url, url, sizeof(url));
    (void)rg_win_wide_to_utf8(ui->ed_index, index, sizeof(index));
    (void)rg_win_wide_to_utf8(ui->ed_chk, chk, sizeof(chk));
    (void)rg_win_wide_to_utf8(ui->ed_uc, uc, sizeof(uc));
    (void)rg_win_wide_to_utf8(ui->ed_prod, prod, sizeof(prod));
    if (url[0] == '\0') return;

    rg_preset_t np = { 0 };
    rg_preset_init(&np);
    proven_allocator_t alloc = ui->worker.alloc;
    np.name = proven_u8str_create_from_view(alloc, proven_u8str_view_from_cstr(name)).value;
    np.url = proven_u8str_create_from_view(alloc, proven_u8str_view_from_cstr(url)).value;
    np.index = proven_u8str_create_from_view(alloc, proven_u8str_view_from_cstr(index)).value;
    np.expected_checksum = proven_u8str_create_from_view(alloc, proven_u8str_view_from_cstr(chk)).value;
    np.upgrade_code = proven_u8str_create_from_view(alloc, proven_u8str_view_from_cstr(uc)).value;
    np.product_name = proven_u8str_create_from_view(alloc, proven_u8str_view_from_cstr(prod)).value;

    EnterCriticalSection(&ui->worker.cs);
    if (ui->edit_idx >= 0 && (size_t)ui->edit_idx < ui->worker.settings.presets.count) {
        rg_preset_t *old = &ui->worker.settings.presets.items[ui->edit_idx];
        np.last_size = old->last_size;
        np.last_downloaded_at = old->last_downloaded_at;
        np.auto_install_override = old->auto_install_override;
        np.is_builtin = old->is_builtin;
        rg_preset_destroy(alloc, old);
        *old = np;
    } else {
        (void)rg_preset_list_push_copy(alloc, &ui->worker.settings.presets, &np);
        rg_preset_destroy(alloc, &np);
    }
    rg_worker_rescan_installed_locked(&ui->worker);
    rg_worker_save_settings_locked(&ui->worker);
    LeaveCriticalSection(&ui->worker.cs);
    ui->editing_preset = false;
}

static void rg_handle_import_text(rg_ui_state_t *ui, proven_u8str_view_t text) {
    rg_settings_t imp = { 0 };
    if (rg_settings_parse(text, ui->worker.alloc, &imp) != PROVEN_OK) return;

    proven_size_t added = 0, updated = 0;
    EnterCriticalSection(&ui->worker.cs);
    if (rg_settings_merge_import(ui->worker.alloc, &ui->worker.settings, &imp, &added, &updated) == PROVEN_OK) {
        rg_worker_rescan_installed_locked(&ui->worker);
        rg_worker_save_settings_locked(&ui->worker);
        snprintf(ui->worker.status_line, sizeof(ui->worker.status_line),
                 "Imported settings: %zu added, %zu updated (%zu warning(s))",
                 added, updated, imp.complaint_count);
    }
    LeaveCriticalSection(&ui->worker.cs);
    rg_settings_destroy(ui->worker.alloc, &imp);
    rg_sync_settings_buffers(ui);
}

static void rg_refresh_status(rg_ui_state_t *ui) {
    wchar_t wstat[256] = { 0 };
    EnterCriticalSection(&ui->worker.cs);
    (void)rg_win_utf8_to_wide(ui->worker.status_line, wstat, 256);
    LeaveCriticalSection(&ui->worker.cs);
    slit_gui_set_status(ui->gui, wstat);
}

static bool rg_on_event(slit_gui_win *w, const slit_gui_event *e, void *user) {
    (void)w;
    rg_ui_state_t *ui = (rg_ui_state_t *)user;
    if (e->id == ID_TAB_QUEUE || e->id == ID_TAB_PRESETS || e->id == ID_TAB_SETTINGS) {
        ui->active_tab = e->id - ID_TAB_QUEUE;
        ui->editing_preset = false;
        return true;
    }
    if (e->id == ID_BTN_CLOSE) {
        PostMessageW(ui->hwnd, WM_CLOSE, 0, 0);
        return false;
    }

    /* Queue & URL events */
    if (e->id == ID_URL_EDIT || (e->id >= ID_TOK_BASE && e->id < ID_TOK_BASE + (int)RG_TEMPLATE_MAX_TOKENS)) {
        rg_recompute_template(ui);
        return true;
    }
    if (e->id == ID_CHK_AUTO_MSI) {
        ui->auto_install_url = (e->value != 0);
        return false;
    }
    if (e->id == ID_BTN_DOWNLOAD) {
        rg_recompute_template(ui);
        char url[1024], chk[192];
        (void)rg_win_wide_to_utf8(ui->resolved_w, url, sizeof(url));
        (void)rg_win_wide_to_utf8(ui->chk_w, chk, sizeof(chk));
        if (url[0] != '\0') {
            rg_worker_enqueue_download(&ui->worker, url, "", chk, ui->auto_install_url);
        }
        return true;
    }
    if (e->id == ID_BTN_SAVE_PRESET) {
        char url[1024], chk[192];
        (void)rg_win_wide_to_utf8(ui->url_w, url, sizeof(url));
        (void)rg_win_wide_to_utf8(ui->chk_w, chk, sizeof(chk));
        if (url[0] != '\0') {
            rg_begin_preset_edit(ui, -1);
            (void)rg_win_utf8_to_wide(url, ui->ed_url, 1024);
            (void)rg_win_utf8_to_wide(chk, ui->ed_chk, 192);
            ui->active_tab = 1;
        }
        return true;
    }
    if (e->id == ID_BTN_Q_SEL_ALL) {
        EnterCriticalSection(&ui->worker.cs);
        bool any_unselected = false;
        for (size_t i = 0; i < ui->worker.queue.count; i++) {
            if (!ui->worker.queue.items[i].selected) any_unselected = true;
        }
        for (size_t i = 0; i < ui->worker.queue.count; i++) {
            ui->worker.queue.items[i].selected = any_unselected;
        }
        LeaveCriticalSection(&ui->worker.cs);
        return true;
    }
    if (e->id == ID_BTN_Q_DEL_SEL) {
        EnterCriticalSection(&ui->worker.cs);
        for (size_t i = 0; i < ui->worker.queue.count; i++) {
            if (ui->worker.queue.items[i].selected && ui->worker.queue.items[i].state != RG_TASK_RUNNING) {
                const char *pp = rg_u8_cstr(&ui->worker.queue.items[i].part_path);
                if (pp[0] != '\0') (void)ui->worker.fs.remove_file(ui->worker.fs.ctx, pp);
            } else if (ui->worker.queue.items[i].state == RG_TASK_RUNNING) {
                ui->worker.queue.items[i].selected = false;
            }
        }
        (void)rg_queue_remove_selected(ui->worker.alloc, &ui->worker.queue);
        rg_worker_save_queue_locked(&ui->worker);
        LeaveCriticalSection(&ui->worker.cs);
        return true;
    }
    if (e->id == ID_BTN_OPEN_DL) {
        char dldir[RG_WIN_PATH_CAP] = { 0 };
        EnterCriticalSection(&ui->worker.cs);
        snprintf(dldir, sizeof(dldir), "%s", rg_u8_cstr(&ui->worker.settings.options.download_dir));
        LeaveCriticalSection(&ui->worker.cs);
        rg_win_open_folder(ui->hwnd, dldir);
        return false;
    }

    /* Queue row actions */
    if (e->id >= ID_Q_ROW_BASE && e->id < ID_P_ROW_BASE) {
        size_t idx = (size_t)((e->id - ID_Q_ROW_BASE) / 16);
        int act = (e->id - ID_Q_ROW_BASE) % 16;
        if (act == 0) {
            EnterCriticalSection(&ui->worker.cs);
            if (idx < ui->worker.queue.count) ui->worker.queue.items[idx].selected = (e->value != 0);
            LeaveCriticalSection(&ui->worker.cs);
            return false;
        }
        if (act == 1) { rg_worker_allow_http_and_retry(&ui->worker, idx); return true; }
        if (act == 2) { rg_worker_cancel_queue_item(&ui->worker, idx); return true; }
        if (act == 3) { rg_worker_retry_queue_item(&ui->worker, idx); return true; }
        if (act == 4) {
            char mpath[RG_WIN_PATH_CAP] = { 0 };
            bool mismatch = false;
            EnterCriticalSection(&ui->worker.cs);
            if (idx < ui->worker.queue.count) {
                snprintf(mpath, sizeof(mpath), "%s", rg_u8_cstr(&ui->worker.queue.items[idx].dest_path));
                mismatch = ui->worker.queue.items[idx].checksum_mismatch;
            }
            LeaveCriticalSection(&ui->worker.cs);
            if (mpath[0] != '\0') rg_worker_run_manual_msi_install(&ui->worker, ui->hwnd, mpath, mismatch);
            return true;
        }
        if (act == 5) {
            EnterCriticalSection(&ui->worker.cs);
            if (idx < ui->worker.queue.count) {
                (void)rg_win_clipboard_set(ui->hwnd, proven_u8str_as_view(&ui->worker.queue.items[idx].expected_checksum));
                snprintf(ui->worker.status_line, sizeof(ui->worker.status_line), "SHA-256 copied to clipboard");
            }
            LeaveCriticalSection(&ui->worker.cs);
            rg_refresh_status(ui);
            return false;
        }
        if (act == 6) {
            EnterCriticalSection(&ui->worker.cs);
            if (idx < ui->worker.queue.count && ui->worker.queue.items[idx].state != RG_TASK_RUNNING) {
                const char *pp = rg_u8_cstr(&ui->worker.queue.items[idx].part_path);
                if (pp[0] != '\0') (void)ui->worker.fs.remove_file(ui->worker.fs.ctx, pp);
                (void)rg_queue_remove_at(ui->worker.alloc, &ui->worker.queue, idx);
                rg_worker_save_queue_locked(&ui->worker);
            }
            LeaveCriticalSection(&ui->worker.cs);
            return true;
        }
    }

    /* Presets tab events */
    if (e->id == ID_BTN_CHECK_ALL) { rg_worker_request_check_all(&ui->worker); return true; }
    if (e->id == ID_BTN_UPD_SEL) {
        size_t n = 0;
        EnterCriticalSection(&ui->worker.cs);
        n = ui->worker.rt_count;
        LeaveCriticalSection(&ui->worker.cs);
        for (size_t i = 0; i < n; i++) {
            bool sel = false;
            EnterCriticalSection(&ui->worker.cs);
            if (i < ui->worker.rt_count) sel = ui->worker.rt[i].selected;
            LeaveCriticalSection(&ui->worker.cs);
            if (sel) rg_worker_enqueue_preset_install(&ui->worker, i, true);
        }
        return true;
    }
    if (e->id == ID_BTN_ADD_REPO) { rg_begin_preset_edit(ui, -1); return true; }
    if (e->id == ID_BTN_P_SEL_ALL) {
        EnterCriticalSection(&ui->worker.cs);
        bool any_unsel = false;
        for (size_t i = 0; i < ui->worker.rt_count; i++) if (!ui->worker.rt[i].selected) any_unsel = true;
        for (size_t i = 0; i < ui->worker.rt_count; i++) ui->worker.rt[i].selected = any_unsel;
        LeaveCriticalSection(&ui->worker.cs);
        return true;
    }
    if (e->id == ID_BTN_P_DEL_SEL) {
        EnterCriticalSection(&ui->worker.cs);
        size_t wpos = 0;
        for (size_t r = 0; r < ui->worker.settings.presets.count; r++) {
            if (r < ui->worker.rt_count && ui->worker.rt[r].selected) {
                rg_preset_destroy(ui->worker.alloc, &ui->worker.settings.presets.items[r]);
            } else {
                if (wpos != r) {
                    ui->worker.settings.presets.items[wpos] = ui->worker.settings.presets.items[r];
                    ui->worker.rt[wpos] = ui->worker.rt[r];
                }
                wpos++;
            }
        }
        ui->worker.settings.presets.count = wpos;
        ui->worker.rt_count = wpos;
        rg_worker_save_settings_locked(&ui->worker);
        LeaveCriticalSection(&ui->worker.cs);
        return true;
    }
    if (e->id == ID_BTN_P_EXPAND) {
        char raw[1024] = { 0 };
        (void)rg_win_wide_to_utf8(ui->ed_url, raw, sizeof(raw));
        proven_u8str_t en = { 0 }, eu = { 0 }, ei = { 0 };
        if (rg_preset_expand_github_repo(
                proven_u8str_view_from_cstr(raw), ui->worker.alloc, &en, &eu, &ei) == PROVEN_OK) {
            if (ui->ed_name[0] == L'\0') {
                (void)rg_win_utf8_to_wide(rg_u8_cstr(&en), ui->ed_name, 128);
            }
            (void)rg_win_utf8_to_wide(rg_u8_cstr(&eu), ui->ed_url, 1024);
            (void)rg_win_utf8_to_wide(rg_u8_cstr(&ei), ui->ed_index, 1024);
            if (ui->ed_prod[0] == L'\0') {
                (void)rg_win_utf8_to_wide(rg_u8_cstr(&en), ui->ed_prod, 128);
            }
            proven_u8str_destroy(ui->worker.alloc, &en);
            proven_u8str_destroy(ui->worker.alloc, &eu);
            proven_u8str_destroy(ui->worker.alloc, &ei);
        }
        return true;
    }
    if (e->id == ID_BTN_P_SAVE) { rg_save_preset_edit(ui); return true; }
    if (e->id == ID_BTN_P_CANCEL) { ui->editing_preset = false; return true; }

    if (e->id >= ID_P_ROW_BASE) {
        size_t idx = (size_t)((e->id - ID_P_ROW_BASE) / 16);
        int act = (e->id - ID_P_ROW_BASE) % 16;
        if (act == 0) {
            EnterCriticalSection(&ui->worker.cs);
            if (idx < ui->worker.rt_count) ui->worker.rt[idx].selected = (e->value != 0);
            LeaveCriticalSection(&ui->worker.cs);
            return false;
        }
        if (act == 1) { /* Use */
            EnterCriticalSection(&ui->worker.cs);
            if (idx < ui->worker.settings.presets.count) {
                const rg_preset_t *p = &ui->worker.settings.presets.items[idx];
                (void)rg_win_utf8_to_wide(rg_u8_cstr(&p->url), ui->url_w, 1024);
                (void)rg_win_utf8_to_wide(rg_u8_cstr(&p->expected_checksum), ui->chk_w, 192);
                const char *known_v = (idx < ui->worker.rt_count && ui->worker.rt[idx].latest_ver[0] != '\0')
                    ? ui->worker.rt[idx].latest_ver : rg_u8_cstr(&p->last_version);
                (void)rg_win_utf8_to_wide(known_v, ui->tok_w[0], 128);
            }
            LeaveCriticalSection(&ui->worker.cs);
            rg_recompute_template(ui);
            ui->active_tab = 0;
            return true;
        }
        if (act == 2) { rg_worker_request_check_one(&ui->worker, idx); return true; }
        if (act == 3) { rg_worker_enqueue_preset_install(&ui->worker, idx, true); return true; }
        if (act == 4) { rg_begin_preset_edit(ui, (int)idx); return true; }
        if (act == 5 || act == 6) {
            EnterCriticalSection(&ui->worker.cs);
            size_t cnt = ui->worker.settings.presets.count;
            size_t swap_i = (act == 5 && idx > 0) ? idx - 1 : (act == 6 && idx + 1 < cnt ? idx + 1 : idx);
            if (swap_i != idx) {
                rg_preset_t tp = ui->worker.settings.presets.items[idx];
                ui->worker.settings.presets.items[idx] = ui->worker.settings.presets.items[swap_i];
                ui->worker.settings.presets.items[swap_i] = tp;
                rg_preset_rt_t tr = ui->worker.rt[idx];
                ui->worker.rt[idx] = ui->worker.rt[swap_i];
                ui->worker.rt[swap_i] = tr;
                rg_worker_save_settings_locked(&ui->worker);
            }
            LeaveCriticalSection(&ui->worker.cs);
            return true;
        }
        if (act == 7) {
            EnterCriticalSection(&ui->worker.cs);
            if (idx < ui->worker.settings.presets.count) {
                rg_preset_destroy(ui->worker.alloc, &ui->worker.settings.presets.items[idx]);
                for (size_t k = idx; k + 1 < ui->worker.settings.presets.count; k++) {
                    ui->worker.settings.presets.items[k] = ui->worker.settings.presets.items[k + 1];
                    ui->worker.rt[k] = ui->worker.rt[k + 1];
                }
                ui->worker.settings.presets.count--;
                ui->worker.rt_count--;
                rg_worker_save_settings_locked(&ui->worker);
            }
            LeaveCriticalSection(&ui->worker.cs);
            return true;
        }
    }

    /* Settings tab events */
    if (e->id == ID_CHK_SET_AUTO) { ui->set_auto_msi = (e->value != 0); return false; }
    if (e->id == ID_CHK_SET_BASIC_UI) { ui->set_basic_ui = (e->value != 0); return false; }
    if (e->id == ID_BTN_SET_SAVE) {
        char dldir[RG_WIN_PATH_CAP] = { 0 };
        (void)rg_win_wide_to_utf8(ui->set_dl_dir, dldir, sizeof(dldir));
        EnterCriticalSection(&ui->worker.cs);
        if (dldir[0] != '\0') {
            proven_u8str_destroy(ui->worker.alloc, &ui->worker.settings.options.download_dir);
            ui->worker.settings.options.download_dir = proven_u8str_create_from_view(
                ui->worker.alloc, proven_u8str_view_from_cstr(dldir)).value;
            (void)rg_win_ensure_dir_utf8(dldir);
        }
        ui->worker.settings.options.auto_install_msi = ui->set_auto_msi;
        ui->worker.settings.options.msi_ui_basic = ui->set_basic_ui;
        rg_worker_save_settings_locked(&ui->worker);
        snprintf(ui->worker.status_line, sizeof(ui->worker.status_line), "Settings saved");
        LeaveCriticalSection(&ui->worker.cs);
        rg_refresh_status(ui);
        return false;
    }
    if (e->id == ID_BTN_EXPORT_FILE || e->id == ID_BTN_EXPORT_CLIP) {
        proven_u8str_t exp = { 0 };
        EnterCriticalSection(&ui->worker.cs);
        proven_err_t err = rg_settings_write(&ui->worker.settings, true, ui->worker.alloc, &exp);
        LeaveCriticalSection(&ui->worker.cs);
        if (err == PROVEN_OK) {
            if (e->id == ID_BTN_EXPORT_CLIP) {
                (void)rg_win_clipboard_set(ui->hwnd, proven_u8str_as_view(&exp));
                EnterCriticalSection(&ui->worker.cs);
                snprintf(ui->worker.status_line, sizeof(ui->worker.status_line), "Settings copied to clipboard");
                LeaveCriticalSection(&ui->worker.cs);
            } else {
                char out_path[RG_WIN_PATH_CAP] = { 0 };
                if (rg_win_pick_save_ini(ui->hwnd, "rubraget-settings.ini", out_path, sizeof(out_path))) {
                    (void)rg_win_write_file_atomic(out_path, proven_u8str_as_view(&exp));
                    EnterCriticalSection(&ui->worker.cs);
                    snprintf(ui->worker.status_line, sizeof(ui->worker.status_line), "Settings exported");
                    LeaveCriticalSection(&ui->worker.cs);
                }
            }
            proven_u8str_destroy(ui->worker.alloc, &exp);
            rg_refresh_status(ui);
        }
        return false;
    }
    if (e->id == ID_BTN_IMPORT_FILE) {
        char in_path[RG_WIN_PATH_CAP] = { 0 };
        if (rg_win_pick_open_ini(ui->hwnd, in_path, sizeof(in_path))) {
            proven_u8str_t txt = { 0 };
            if (rg_win_read_file_all(ui->worker.alloc, in_path, &txt) == PROVEN_OK) {
                rg_handle_import_text(ui, proven_u8str_as_view(&txt));
                proven_u8str_destroy(ui->worker.alloc, &txt);
            }
        }
        rg_refresh_status(ui);
        return true;
    }
    if (e->id == ID_BTN_IMPORT_CLIP) {
        proven_u8str_t txt = { 0 };
        if (rg_win_clipboard_get(ui->hwnd, ui->worker.alloc, &txt) == PROVEN_OK) {
            rg_handle_import_text(ui, proven_u8str_as_view(&txt));
            proven_u8str_destroy(ui->worker.alloc, &txt);
        }
        rg_refresh_status(ui);
        return true;
    }
    if (e->id == ID_BTN_SELF_UNINSTALL) {
        (void)rg_worker_request_self_uninstall(&ui->worker, ui->hwnd);
        return true;
    }

    return false;
}

static LRESULT CALLBACK rg_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_ui.gui) {
        LRESULT out = 0;
        if (slit_gui_handle_msg(g_ui.gui, hwnd, msg, wp, lp, &out)) {
            return out;
        }
    }
    switch (msg) {
    case WM_APP_RG_UPDATE:
        if (g_ui.gui) {
            slit_gui_invalidate(g_ui.gui);
            rg_refresh_status(&g_ui);
        }
        return 0;
    case WM_APP_RG_SELF_UPDATE_EXIT:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (g_ui.gui) {
            (void)slit_gui_detach(g_ui.gui);
            g_ui.gui = nullptr;
        }
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

int rg_win_app_run(HINSTANCE hInstance) {
    WNDCLASSEXW wc = {
        .cbSize = sizeof(wc),
        .lpfnWndProc = rg_wnd_proc,
        .hInstance = hInstance,
        .hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(1)),
        .hCursor = LoadCursorW(nullptr, IDC_ARROW),
        .lpszClassName = L"RubraGetMainWindow",
    };
    if (!RegisterClassExW(&wc)) return 1;

    UINT dpi = GetDpiForSystem();
    int w_px = MulDiv(880, (int)dpi, 96);
    int h_px = MulDiv(540, (int)dpi, 96);
    RECT wr = { 0, 0, w_px, h_px };
    AdjustWindowRectExForDpi(&wr, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);

    HWND hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"RubraGet",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT,
        wr.right - wr.left, wr.bottom - wr.top,
        nullptr, nullptr, hInstance, nullptr);
    if (!hwnd) return 1;

    memset(&g_ui, 0, sizeof(g_ui));
    g_ui.hwnd = hwnd;
    g_ui.active_tab = 1; /* Start on Presets so Rubra series & installed versions are immediately visible */
    if (!rg_worker_init(&g_ui.worker, hwnd)) {
        DestroyWindow(hwnd);
        return 1;
    }
    rg_sync_settings_buffers(&g_ui);

    slit_gui_desc desc = {
        .kind = SLIT_GUI_PANEL,
        .title = L"RubraGet",
        .describe = rg_describe_all,
        .on_event = rg_on_event,
        .user = &g_ui,
        .flags = SLIT_GUI_UNICODE_GLYPHS | SLIT_GUI_COMPACT,
        .width_dip = 880,
        .height_dip = 540,
        .max_boxes = 512,
        .text_units = 16384,
    };
    if (slit_gui_attach(hwnd, &desc, &g_ui.gui) != SLIT_GUI_OK) {
        rg_worker_shutdown(&g_ui.worker);
        DestroyWindow(hwnd);
        return 1;
    }

    rg_refresh_status(&g_ui);
    ShowWindow(hwnd, SW_SHOWDEFAULT);
    UpdateWindow(hwnd);
    rg_worker_start(&g_ui.worker);

    int rc = slit_gui_run();
    rg_worker_shutdown(&g_ui.worker);
    return rc;
}
