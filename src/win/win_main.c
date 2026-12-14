/* SPDX-License-Identifier: MIT */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <stdlib.h>
#include <string.h>

#include "win_msi.h"
#include "win_ui.h"

static void rg_enable_dpi_awareness(void) {
    typedef BOOL (WINAPI *rg_set_dpi_ctx_fn)(DPI_AWARENESS_CONTEXT);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32 != nullptr) {
        FARPROC fp = GetProcAddress(user32, "SetProcessDpiAwarenessContext");
        if (fp != nullptr) {
            rg_set_dpi_ctx_fn fn = nullptr;
            memcpy(&fn, &fp, sizeof(fn));
            if (fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) return;
        }
    }
    (void)SetProcessDPIAware();
}

int WINAPI wWinMain(
    HINSTANCE hInstance,
    HINSTANCE hPrevInstance,
    PWSTR lpCmdLine,
    int nCmdShow) {
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;

    (void)SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);

    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv != nullptr) {
        if (argc >= 5 && wcscmp(argv[1], L"--self-update") == 0) {
            DWORD parent_pid = (DWORD)wcstoul(argv[2], nullptr, 10);
            bool basic_ui = (wcscmp(argv[3], L"1") == 0);
            const wchar_t *msi_w = argv[4];
            const wchar_t *relaunch_w = (argc >= 6) ? argv[5] : nullptr;
            int rc = rg_win_msi_run_self_update_helper(parent_pid, basic_ui, msi_w, relaunch_w);
            LocalFree(argv);
            return rc;
        }
        LocalFree(argv);
    }

    rg_win_msi_cleanup_updater_helper();
    rg_enable_dpi_awareness();
    HRESULT co_hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    int rc = rg_win_app_run(hInstance);
    if (SUCCEEDED(co_hr)) {
        CoUninitialize();
    }
    return rc;
}
