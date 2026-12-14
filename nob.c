/* SPDX-License-Identifier: MIT */
/*
 * RubraGet build driver. Bootstrap once with `cc nob.c -o nob`; it rebuilds itself after.
 *
 *   ./nob build  [-target linux|windows] [-cc <compiler>]   build libraries, tests, and (on windows) rubraget.exe
 *   ./nob test   [-target linux|windows] [-cc <compiler>]   build with ASan+UBSan and run tests on Linux; cross-build on Windows
 *   ./nob clean                                             remove build/
 *
 * Output: build/<target>[-san]/ holds libproven.a, libcore.a, rubraget-tests[.exe],
 * and (on windows) rubraget.exe. `-target windows` cross-compiles with mingw-w64.
 */
#define NOB_IMPLEMENTATION
#define NOB_STRIP_PREFIX
#include "vendor/proven/nob.h"

#include <stdlib.h>
#include <string.h>

static const char *proven_dirs[] = {
    "vendor/proven/src/proven", "vendor/proven/platform",
    "vendor/proven/crypto/src", "vendor/proven/crypto/platform",
    "vendor/proven/codec/src", "vendor/proven/codec/platform",
    "vendor/proven/net/src", "vendor/proven/net/platform",
};

static const char *include_dirs[] = {
    "-Ivendor/proven/include", "-Ivendor/proven/platform",
    "-Ivendor/proven/crypto/include", "-Ivendor/proven/crypto/platform",
    "-Ivendor/proven/codec/include", "-Ivendor/proven/codec/platform",
    "-Ivendor/proven/net/include", "-Ivendor/proven/net/platform",
    "-Ivendor/slit/src",
    "-Isrc/core", "-Isrc/win",
};

typedef struct {
    const char *name;        /* linux | windows */
    const char *cc;
    const char *ar;
    const char *windres;
    bool windows;
    bool sanitize;
    const char *out;         /* build/<name>[-san] */
} Target;

static void common_flags(Cmd *cmd, const Target *t) {
    cmd_append(cmd, t->cc, "-std=c23", "-Wall", "-Wextra", "-Werror", "-g");
    if (t->sanitize) {
        cmd_append(cmd, "-O1", "-fsanitize=address,undefined",
                   "-fno-omit-frame-pointer", "-fno-sanitize-recover=all");
    } else {
        cmd_append(cmd, "-O2");
    }
    if (t->windows) {
        cmd_append(cmd, "-D_WIN32_WINNT=0x0A00", "-DUNICODE", "-D_UNICODE");
    } else {
        cmd_append(cmd, "-D_DEFAULT_SOURCE", "-D_POSIX_C_SOURCE=200809L");
    }
    for (size_t i = 0; i < ARRAY_LEN(include_dirs); ++i) {
        cmd_append(cmd, include_dirs[i]);
    }
}

static bool ends_with(const char *s, const char *suffix) {
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && strcmp(s + n - m, suffix) == 0;
}

static void headers_of(const char *dir, File_Paths *deps) {
    File_Paths names = { 0 };
    if (!read_entire_dir(dir, &names)) return;
    for (size_t i = 0; i < names.count; ++i) {
        if (ends_with(names.items[i], ".h")) {
            da_append(deps, temp_sprintf("%s/%s", dir, names.items[i]));
        }
    }
}

static bool compile_dirs(
    const Target *t,
    const char **dirs,
    size_t n,
    const char *objdir,
    File_Paths extra_deps,
    File_Paths *objs) {
    if (!mkdir_if_not_exists(objdir)) return false;
    Procs procs = { 0 };
    Cmd cmd = { 0 };
    for (size_t d = 0; d < n; ++d) {
        File_Paths names = { 0 };
        if (!read_entire_dir(dirs[d], &names)) return false;
        for (size_t i = 0; i < names.count; ++i) {
            if (!ends_with(names.items[i], ".c")) continue;
            const char *src = temp_sprintf("%s/%s", dirs[d], names.items[i]);
            char *flat = temp_strdup(dirs[d]);
            for (char *p = flat; *p; ++p) {
                if (*p == '/') *p = '_';
            }
            const char *obj = temp_sprintf("%s/%s_%s.o", objdir, flat, names.items[i]);
            da_append(objs, obj);
            File_Paths deps = { 0 };
            da_append(&deps, src);
            for (size_t k = 0; k < extra_deps.count; ++k) {
                da_append(&deps, extra_deps.items[k]);
            }
            int rebuild = nob_needs_rebuild(obj, deps.items, deps.count);
            if (rebuild < 0) return false;
            if (rebuild == 0) continue;
            common_flags(&cmd, t);
            cmd_append(&cmd, "-c", src, "-o", obj);
            if (!cmd_run(&cmd, .async = &procs)) return false;
        }
    }
    return procs_wait(procs);
}

static bool archive(const Target *t, const char *lib, File_Paths objs) {
    if (nob_needs_rebuild(lib, objs.items, objs.count) == 0) return true;
    Cmd cmd = { 0 };
    cmd_append(&cmd, t->ar, "rcs", lib);
    for (size_t i = 0; i < objs.count; ++i) {
        cmd_append(&cmd, objs.items[i]);
    }
    if (file_exists(lib) == 1) delete_file(lib);
    return cmd_run(&cmd);
}

static bool build(const Target *t, const char **test_exe_out) {
    if (!mkdir_if_not_exists("build") || !mkdir_if_not_exists(t->out)) return false;

    File_Paths proven_objs = { 0 }, no_deps = { 0 };
    if (!compile_dirs(t, proven_dirs, ARRAY_LEN(proven_dirs),
                      temp_sprintf("%s/proven", t->out), no_deps, &proven_objs)) {
        return false;
    }
    const char *libproven = temp_sprintf("%s/libproven.a", t->out);
    if (!archive(t, libproven, proven_objs)) return false;

    File_Paths core_deps = { 0 }, core_objs = { 0 };
    headers_of("src/core", &core_deps);
    const char *core_dirs[] = { "src/core" };
    if (!compile_dirs(t, core_dirs, ARRAY_LEN(core_dirs),
                      temp_sprintf("%s/core", t->out), core_deps, &core_objs)) {
        return false;
    }
    const char *libcore = temp_sprintf("%s/libcore.a", t->out);
    if (!archive(t, libcore, core_objs)) return false;

    File_Paths test_deps = { 0 }, test_objs = { 0 };
    headers_of("src/core", &test_deps);
    headers_of("tests", &test_deps);
    const char *test_dirs[] = { "tests" };
    if (!compile_dirs(t, test_dirs, 1,
                      temp_sprintf("%s/tests", t->out), test_deps, &test_objs)) {
        return false;
    }

    const char *test_exe = temp_sprintf("%s/rubraget-tests%s", t->out, t->windows ? ".exe" : "");
    File_Paths test_link_deps = { 0 };
    for (size_t i = 0; i < test_objs.count; ++i) {
        da_append(&test_link_deps, test_objs.items[i]);
    }
    da_append(&test_link_deps, libcore);
    da_append(&test_link_deps, libproven);
    if (nob_needs_rebuild(test_exe, test_link_deps.items, test_link_deps.count) != 0) {
        Cmd cmd = { 0 };
        cmd_append(&cmd, t->cc, "-g");
        if (t->sanitize) cmd_append(&cmd, "-fsanitize=address,undefined");
        cmd_append(&cmd, "-o", test_exe);
        for (size_t i = 0; i < test_objs.count; ++i) cmd_append(&cmd, test_objs.items[i]);
        cmd_append(&cmd, libcore, libproven);
        if (t->windows) {
            cmd_append(&cmd, "-static", "-lwinpthread", "-lbcrypt", "-lws2_32", "-lcrypt32");
        } else {
            cmd_append(&cmd, "-pthread", "-ldl", "-lm");
        }
        if (!cmd_run(&cmd)) return false;
    }
    if (test_exe_out) *test_exe_out = test_exe;

    if (t->windows) {
        File_Paths slit_deps = { 0 }, slit_objs = { 0 };
        da_append(&slit_deps, "vendor/slit/src/slit_gui.h");
        headers_of("vendor/slit/src/core", &slit_deps);
        const char *slit_dirs[] = { "vendor/slit/src/core" };
        if (!compile_dirs(t, slit_dirs, 1,
                          temp_sprintf("%s/slit", t->out), slit_deps, &slit_objs)) {
            return false;
        }
        const char *libslit = temp_sprintf("%s/libslit.a", t->out);
        if (!archive(t, libslit, slit_objs)) return false;

        File_Paths win_deps = { 0 }, win_objs = { 0 };
        headers_of("src/core", &win_deps);
        headers_of("src/win", &win_deps);
        da_append(&win_deps, "vendor/slit/src/slit_gui.h");
        const char *win_dirs[] = { "src/win" };
        if (!compile_dirs(t, win_dirs, 1,
                          temp_sprintf("%s/win", t->out), win_deps, &win_objs)) {
            return false;
        }
        if (file_exists("src/win/rubraget.rc") == 1 && t->windres) {
            const char *rc_file = "src/win/rubraget.rc";
            const char *res_obj = temp_sprintf("%s/win/rubraget_res.o", t->out);
            File_Paths rc_deps = { 0 };
            da_append(&rc_deps, rc_file);
            if (file_exists("src/win/rubraget.ico") == 1) {
                da_append(&rc_deps, "src/win/rubraget.ico");
            }
            if (nob_needs_rebuild(res_obj, rc_deps.items, rc_deps.count) != 0) {
                Cmd cmd = { 0 };
                cmd_append(&cmd, t->windres, "-I", "src/win", "-O", "coff",
                           rc_file, "-o", res_obj);
                if (!cmd_run(&cmd)) return false;
            }
            da_append(&win_objs, res_obj);
        }
        const char *app_exe = temp_sprintf("%s/rubraget.exe", t->out);
        File_Paths app_link_deps = { 0 };
        for (size_t i = 0; i < win_objs.count; ++i) {
            da_append(&app_link_deps, win_objs.items[i]);
        }
        da_append(&app_link_deps, libslit);
        da_append(&app_link_deps, libcore);
        da_append(&app_link_deps, libproven);
        if (nob_needs_rebuild(app_exe, app_link_deps.items, app_link_deps.count) != 0) {
            Cmd cmd = { 0 };
            cmd_append(&cmd, t->cc, "-g", "-mwindows", "-municode", "-static", "-o", app_exe);
            for (size_t i = 0; i < win_objs.count; ++i) cmd_append(&cmd, win_objs.items[i]);
            cmd_append(&cmd, libslit, libcore, libproven);
            cmd_append(&cmd, "-lgdi32", "-luser32", "-ladvapi32", "-lshell32",
                       "-lcomdlg32", "-lole32", "-lmsi", "-lversion",
                       "-lwinpthread", "-lbcrypt", "-lws2_32", "-lcrypt32");
            if (!cmd_run(&cmd)) return false;
        }
    }

    return true;
}

static int usage(void) {
    fprintf(stderr, "usage: ./nob build|test|clean [-target linux|windows] [-cc <compiler>]\n");
    return 1;
}

int main(int argc, char **argv) {
    GO_REBUILD_URSELF(argc, argv);

    shift(argv, argc);
    if (argc == 0) return usage();
    const char *command = shift(argv, argc);

    Target t = { .name = "linux", .cc = "cc", .ar = "ar" };
    const char *cc = NULL;
    while (argc > 0) {
        const char *a = shift(argv, argc);
        if (strcmp(a, "-target") == 0 && argc > 0) {
            t.name = shift(argv, argc);
        } else if (strcmp(a, "-cc") == 0 && argc > 0) {
            cc = shift(argv, argc);
        } else {
            return usage();
        }
    }

    if (strcmp(t.name, "windows") == 0) {
        t.windows = true;
        t.cc = "x86_64-w64-mingw32-gcc";
        t.ar = "x86_64-w64-mingw32-ar";
        const char *wr = getenv("RUBRAGET_WINDRES");
        t.windres = (wr && *wr) ? wr : "x86_64-w64-mingw32-windres";
    } else if (strcmp(t.name, "linux") != 0) {
        return usage();
    }
    if (cc) t.cc = cc;

    if (strcmp(command, "clean") == 0) {
        Cmd cmd = { 0 };
        cmd_append(&cmd, "rm", "-rf", "build");
        return cmd_run(&cmd) ? 0 : 1;
    }
    if (strcmp(command, "build") == 0) {
        t.out = temp_sprintf("build/%s", t.name);
        return build(&t, NULL) ? 0 : 1;
    }
    if (strcmp(command, "test") == 0) {
        if (t.windows) {
            t.out = temp_sprintf("build/%s", t.name);
            const char *test_exe = NULL;
            if (!build(&t, &test_exe)) return 1;
            nob_log(INFO, "built %s: run it on Windows; a cross-build is not a Windows result", test_exe);
            return 0;
        }
        t.sanitize = true;
        t.out = temp_sprintf("build/%s-san", t.name);
        const char *test_exe = NULL;
        if (!build(&t, &test_exe)) return 1;
        Cmd cmd = { 0 };
        cmd_append(&cmd, test_exe);
        return cmd_run(&cmd) ? 0 : 1;
    }
    return usage();
}
