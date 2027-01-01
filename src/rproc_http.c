/* Nordstjernen — HTTP renderer IPC client (experiment; mirrors rproc.c). */

#define _GNU_SOURCE 1
#include "rproc_http.h"
#include "engine_protocol.h"
#include "ipc_http.h"
#include <cairo.h>

#include "print_setup.h"

#include <glib/gstdio.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#else
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#if !defined(__ANDROID__)
#ifdef __APPLE__
static int
open_fb_temp_file(void)
{
    char *path = g_build_filename(g_get_tmp_dir(), "nshttp-fb-XXXXXX", NULL);
    int fd = g_mkstemp_full(path, O_RDWR | O_CLOEXEC, 0600);
    if (fd >= 0)
        unlink(path);
    g_free(path);
    return fd;
}
#endif

#if defined(__linux__) && !defined(MFD_ALLOW_SEALING)
#define MFD_ALLOW_SEALING 0x0002U
#endif
static int
open_fb_fd(size_t size)
{
    int fd = -1;
#if defined(__linux__)
    fd = memfd_create("nshttp-fb", MFD_CLOEXEC | MFD_ALLOW_SEALING);
#endif
    if (fd < 0) {
        static unsigned counter = 0;
        char name[64];
        snprintf(name, sizeof name, "/nshttp-%d-%u", (int)getpid(),
                 counter++);
        fd = shm_open(name, O_CREAT | O_RDWR | O_EXCL | O_CLOEXEC, 0600);
        if (fd < 0 && errno == EINVAL) {
            fd = shm_open(name, O_CREAT | O_RDWR | O_EXCL, 0600);
            if (fd >= 0) fcntl(fd, F_SETFD, FD_CLOEXEC);
        }
        if (fd >= 0)
            shm_unlink(name);
    }
#ifdef __APPLE__
    if (fd < 0 && (errno == EPERM || errno == EACCES))
        fd = open_fb_temp_file();
#endif
    if (fd < 0) {
        fprintf(stderr, "nordstjernen: renderer framebuffer: %s\n",
                strerror(errno));
        return -1;
    }
    if (ftruncate(fd, (off_t)size) != 0) {
        close(fd);
        return -1;
    }
#if defined(F_ADD_SEALS)
    if (fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL) != 0)
        fprintf(stderr, "nordstjernen: renderer framebuffer is not sealed: %s\n",
                strerror(errno));
#endif
    return fd;
}

static int
child_env_name_allowed(const char *entry)
{
    static const char *const names[] = {
        "HOME", "USER", "LOGNAME", "PATH", "LANG", "LANGUAGE", "TZ", "TERM",
        "TMPDIR", "TMP", "TEMP", "DISPLAY", "WAYLAND_DISPLAY", "XAUTHORITY",
        "http_proxy", "https_proxy", "ftp_proxy", "all_proxy", "no_proxy",
        "HTTP_PROXY", "HTTPS_PROXY", "FTP_PROXY", "ALL_PROXY", "NO_PROXY",
        "LD_LIBRARY_PATH", "LD_PRELOAD", "DRI_PRIME", "vblank_mode",
        "ORC_CODE", "RUST_BACKTRACE", "LOCPATH", "GCONV_PATH", "RES_OPTIONS",
        "LOCALDOMAIN", "HOSTALIASES", "APPDIR", "APPIMAGE", "container",
        "VDPAU_DRIVER", "__CF_USER_TEXT_ENCODING",
    };
    static const char *const prefixes[] = {
        "LC_", "XDG_", "NS_", "FONTCONFIG_", "FC_", "G_", "GLIB_", "GIO_",
        "PANGO_", "MESA_", "LIBGL_", "EGL_", "GBM_", "GALLIUM_", "LP_",
        "ZINK_", "RADV_", "ANV_", "INTEL_", "AMD_", "NOUVEAU_", "__GL",
        "__NV", "__EGL_", "NVIDIA_", "VK_", "WGPU_", "GST_", "LIBVA_", "SDL_",
        "ALSA_", "PULSE_", "PIPEWIRE_", "ASAN_", "UBSAN_", "LSAN_", "TSAN_",
        "MSAN_", "MALLOC_", "GLIBC_", "CURL_", "SSL_", "OPENSSL_", "SNAP",
        "FLATPAK_", "NIX_", "DYLD_",
    };
    const char *eq = strchr(entry, '=');
    if (!eq) return 0;
    size_t len = (size_t)(eq - entry);
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        if (strlen(names[i]) == len && strncmp(entry, names[i], len) == 0)
            return 1;
    for (size_t i = 0; i < sizeof prefixes / sizeof prefixes[0]; i++) {
        size_t plen = strlen(prefixes[i]);
        if (len >= plen && strncmp(entry, prefixes[i], plen) == 0) return 1;
    }
    return 0;
}

char **
ns_rproc_child_environ(void)
{
    char **all = g_get_environ();
    size_t n = 0;
    for (char **e = all; e && *e; e++) {
        if (child_env_name_allowed(*e)) all[n++] = *e;
        else g_free(*e);
    }
    if (all) all[n] = NULL;
    return all;
}

static void
close_inherited_fds(long max_fd)
{
#ifdef SYS_close_range
    if (syscall(SYS_close_range, 4u, ~0u, 0u) == 0)
        return;
#endif
    for (long fd = 4; fd < max_fd; fd++)
        close((int)fd);
}
#endif
#endif

struct ns_rproc_http {
#ifdef _WIN32
    HANDLE         process;
    HANDLE         mapping;
#else
    pid_t          pid;
#endif
    int            inproc;
    int            touch_source;
    int            sock;
    int            wfd;
    http_conn      conn;
    unsigned char *rxbuf;
    size_t         rxcap;
    int            shm;
    unsigned char *map;
    size_t         map_size;
    int            max_w;
    int            max_h;
    int            dpr_milli;
    void          *inproc_conn;
    int            linear_w;
    int            linear_h;
    int            linear_stride;
    char          *opener_token;
    char          *opener_origin;
    int            popups;
    int            webauthn;
    int            reply_owed;
    int            open_timed_out;
    ns_rproc_open_wait_fn open_wait;
    void          *open_wait_data;
    int            out_of_step;
    int            frame_missed;
    http_head      late;
};

#define NS_RPROC_REPLY_TIMEOUT_S 30
#define NS_RPROC_OPEN_TIMEOUT_S  120

static ns_rproc_inproc_attach_fn g_inproc_attach;
static ns_rproc_inproc_print_fn  g_inproc_print;

static ns_rproc_http *spawn_checked(ns_rproc_http *r);

void
ns_rproc_http_set_inproc(ns_rproc_inproc_attach_fn attach)
{
    g_inproc_attach = attach;
}

void
ns_rproc_http_set_inproc_print(ns_rproc_inproc_print_fn print)
{
    g_inproc_print = print;
}

#ifndef _WIN32
static void
wait_child(pid_t pid)
{
    int status;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        ;
}
#endif

#ifndef _WIN32
#if defined(__ANDROID__)
static ns_rproc_http *
spawn_common(const char *renderer_path, int max_width, int max_height, int shm,
             int priv)
{
    (void)renderer_path;
    (void)max_width;
    (void)max_height;
    (void)shm;
    (void)priv;
    return NULL;
}
#else
static ns_rproc_http *
spawn_common(const char *renderer_path, int max_width, int max_height, int shm,
             int priv)
{
    if (!renderer_path || max_width <= 0 || max_height <= 0 ||
        max_width > 32768 || max_height > 32768 ||
        (uint64_t)max_width * (uint64_t)max_height > (uint64_t)SIZE_MAX / 4u)
        return NULL;
    signal(SIGPIPE, SIG_IGN);

    size_t size = (size_t)max_width * (size_t)max_height * 4u;
    unsigned char *rxbuf = NULL;
    unsigned char *map = NULL;
    int mapfd = -1;
    if (shm) {
        mapfd = open_fb_fd(size);
        if (mapfd < 0)
            return NULL;
        map = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, mapfd, 0);
        if (map == MAP_FAILED) {
            close(mapfd);
            return NULL;
        }
    } else {
        rxbuf = malloc(size);
        if (!rxbuf)
            return NULL;
    }

    long max_fd = sysconf(_SC_OPEN_MAX);
    if (max_fd < 0 || max_fd > 65536)
        max_fd = 65536;
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0)
        goto fail;
    fcntl(sv[0], F_SETFD, FD_CLOEXEC);
    char **child_env = ns_rproc_child_environ();
    pid_t pid = child_env ? fork() : -1;
    if (pid < 0) {
        g_strfreev(child_env);
        close(sv[0]);
        close(sv[1]);
        goto fail;
    }
    if (pid == 0) {
        close(sv[0]);
        if (sv[1] != 3) {
            dup2(sv[1], 3);
            close(sv[1]);
        }
        close_inherited_fds(max_fd);
        char wbuf[16], hbuf[16];
        snprintf(wbuf, sizeof wbuf, "%d", max_width);
        snprintf(hbuf, sizeof hbuf, "%d", max_height);
        char *argv[9];
        int ai = 0;
        argv[ai++] = (char *)renderer_path;
        argv[ai++] = wbuf;
        argv[ai++] = hbuf;
        if (shm) argv[ai++] = (char *)"shm";
        if (priv & NS_RPROC_SPAWN_PRIVATE) argv[ai++] = (char *)"private";
        if (priv & NS_RPROC_SPAWN_CAPTURE) argv[ai++] = (char *)"capture";
        if (priv & NS_RPROC_SPAWN_SYSTEM_TEXT)
            argv[ai++] = (char *)"system-text";
        argv[ai] = NULL;
        execve(renderer_path, argv, child_env);
        static const char exec_failed[] =
            "nordstjernen: cannot execute the renderer\n";
        ssize_t ignored = write(2, exec_failed, sizeof exec_failed - 1);
        (void)ignored;
        _exit(127);
    }
    g_strfreev(child_env);
    close(sv[1]);
    if (shm) {
        http_send_fd(sv[0], mapfd);
        close(mapfd);
        mapfd = -1;
    }
    size_t bufsz = size + 65536;
    if (bufsz > 0x7fffffff) bufsz = 0x7fffffff;
    http_set_bufsize(sv[0], (int)bufsz);
    http_set_read_timeout(sv[0], NS_RPROC_REPLY_TIMEOUT_S);

    ns_rproc_http *r = calloc(1, sizeof *r);
    if (!r) {
        close(sv[0]);
        kill(pid, SIGKILL);
        wait_child(pid);
        goto fail;
    }
    r->pid = pid;
    r->sock = sv[0];
    r->wfd = sv[0];
    http_conn_init(&r->conn, sv[0]);
    r->rxbuf = rxbuf;
    r->rxcap = rxbuf ? size : 0;
    r->shm = shm;
    r->map = map;
    r->map_size = size;
    r->max_w = max_width;
    r->max_h = max_height;
    return r;

fail:
    if (map)
        munmap(map, size);
    if (mapfd >= 0)
        close(mapfd);
    free(rxbuf);
    return NULL;
}
#endif

#else

static char *
win_dirname_dup(const char *path)
{
    if (!path || !*path)
        return NULL;
    const char *slash = strrchr(path, '\\');
    const char *alt = strrchr(path, '/');
    if (!slash || (alt && alt > slash))
        slash = alt;
    if (!slash)
        return NULL;
    size_t n = (size_t)(slash - path);
    if (n == 0)
        n = 1;
    if (n == 2 && path[1] == ':')
        n = 3;
    char *dir = malloc(n + 1);
    if (!dir)
        return NULL;
    memcpy(dir, path, n);
    dir[n] = '\0';
    return dir;
}

static ns_rproc_http *
spawn_common(const char *renderer_path, int max_width, int max_height, int shm,
             int priv)
{
    if (!renderer_path || max_width <= 0 || max_height <= 0 ||
        max_width > 32768 || max_height > 32768 ||
        (uint64_t)max_width * (uint64_t)max_height > (uint64_t)SIZE_MAX / 4u)
        return NULL;
    size_t size = (size_t)max_width * (size_t)max_height * 4u;

    HANDLE mapping = NULL;
    HANDLE child_mapping = NULL;
    HANDLE child_err = NULL;
    LPPROC_THREAD_ATTRIBUTE_LIST attrs = NULL;
    unsigned char *map = NULL;
    unsigned char *rxbuf = NULL;
    if (shm) {
        mapping = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL,
                                     PAGE_READWRITE | SEC_RESERVE,
                                     (DWORD)((uint64_t)size >> 32),
                                     (DWORD)(size & 0xffffffffu), NULL);
        if (!mapping)
            return NULL;
        map = MapViewOfFile(mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0,
                            size);
        if (!map) {
            CloseHandle(mapping);
            return NULL;
        }
    } else {
        rxbuf = malloc(size);
        if (!rxbuf)
            return NULL;
    }

    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE child_in = NULL, parent_in = NULL, parent_out = NULL,
           child_out = NULL;
    if (!CreatePipe(&child_in, &parent_in, &sa, 0) ||
        !SetHandleInformation(parent_in, HANDLE_FLAG_INHERIT, 0) ||
        !CreatePipe(&parent_out, &child_out, &sa, 0) ||
        !SetHandleInformation(parent_out, HANDLE_FLAG_INHERIT, 0))
        goto winfail;

    if (shm &&
        !DuplicateHandle(GetCurrentProcess(), mapping, GetCurrentProcess(),
                         &child_mapping, 0, TRUE, DUPLICATE_SAME_ACCESS))
        goto winfail;
    HANDLE parent_err = GetStdHandle(STD_ERROR_HANDLE);
    if (parent_err && parent_err != INVALID_HANDLE_VALUE &&
        !DuplicateHandle(GetCurrentProcess(), parent_err, GetCurrentProcess(),
                         &child_err, 0, TRUE, DUPLICATE_SAME_ACCESS))
        child_err = NULL;

    char cmd[1024];
    const char *priv_arg = (priv & NS_RPROC_SPAWN_PRIVATE) ? " private" : "";
    int cmd_len;
    if (shm)
        cmd_len = snprintf(cmd, sizeof cmd, "\"%s\" %d %d shm %llu%s",
                           renderer_path, max_width, max_height,
                           (unsigned long long)(uintptr_t)child_mapping,
                           priv_arg);
    else
        cmd_len = snprintf(cmd, sizeof cmd, "\"%s\" %d %d%s", renderer_path,
                           max_width, max_height, priv_arg);
    if (cmd_len < 0 || (size_t)cmd_len >= sizeof cmd)
        goto winfail;

    HANDLE inherit[4];
    DWORD inherit_count = 0;
    inherit[inherit_count++] = child_in;
    inherit[inherit_count++] = child_out;
    if (child_err)
        inherit[inherit_count++] = child_err;
    if (child_mapping)
        inherit[inherit_count++] = child_mapping;
    SIZE_T attrs_size = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &attrs_size);
    attrs = malloc(attrs_size);
    if (!attrs || !InitializeProcThreadAttributeList(attrs, 1, 0, &attrs_size)) {
        free(attrs);
        attrs = NULL;
        goto winfail;
    }
    if (!UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                   inherit, inherit_count * sizeof inherit[0],
                                   NULL, NULL))
        goto winfail;

    STARTUPINFOEXA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si);
    memset(&pi, 0, sizeof pi);
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = child_in;
    si.StartupInfo.hStdOutput = child_out;
    si.StartupInfo.hStdError = child_err;
    si.lpAttributeList = attrs;
    char *workdir = win_dirname_dup(renderer_path);
    BOOL ok = CreateProcessA(renderer_path, cmd, NULL, NULL, TRUE,
                             CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT,
                             NULL, workdir, &si.StartupInfo, &pi);
    free(workdir);
    DeleteProcThreadAttributeList(attrs);
    free(attrs);
    attrs = NULL;
    CloseHandle(child_in);
    CloseHandle(child_out);
    if (child_err) CloseHandle(child_err);
    if (child_mapping) CloseHandle(child_mapping);
    if (!ok)
        goto winfail2;
    CloseHandle(pi.hThread);

    ns_rproc_http *r = calloc(1, sizeof *r);
    if (!r) {
        CloseHandle(parent_in);
        CloseHandle(parent_out);
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hProcess);
        goto winfail_nomap;
    }
    r->process = pi.hProcess;
    r->mapping = mapping;
    r->wfd = _open_osfhandle((intptr_t)parent_in, _O_BINARY);
    r->sock = _open_osfhandle((intptr_t)parent_out, _O_BINARY);
    http_conn_init(&r->conn, r->sock);
    r->rxbuf = rxbuf;
    r->rxcap = rxbuf ? size : 0;
    r->shm = shm;
    r->map = map;
    r->map_size = size;
    r->max_w = max_width;
    r->max_h = max_height;
    return r;

winfail2:
    if (parent_in)
        CloseHandle(parent_in);
    if (parent_out)
        CloseHandle(parent_out);
    goto winfail_nomap;
winfail:
    if (attrs) {
        DeleteProcThreadAttributeList(attrs);
        free(attrs);
    }
    if (child_err) CloseHandle(child_err);
    if (child_mapping) CloseHandle(child_mapping);
    if (child_in) CloseHandle(child_in);
    if (parent_in) CloseHandle(parent_in);
    if (parent_out) CloseHandle(parent_out);
    if (child_out) CloseHandle(child_out);
winfail_nomap:
    if (map)
        UnmapViewOfFile(map);
    if (mapping)
        CloseHandle(mapping);
    free(rxbuf);
    return NULL;
}

#endif

static ns_rproc_http *
spawn_inproc(int max_width, int max_height)
{
    if (max_width <= 0 || max_height <= 0 ||
        max_width > 32768 || max_height > 32768 ||
        (uint64_t)max_width * (uint64_t)max_height > (uint64_t)SIZE_MAX / 4u)
        return NULL;
    size_t size = (size_t)max_width * (size_t)max_height * 4u;
    unsigned char *fb = g_atomic_rc_box_alloc0(size);
    ns_rproc_http *r = calloc(1, sizeof *r);
    if (!r) {
        g_atomic_rc_box_release(fb);
        return NULL;
    }

#ifdef _WIN32
    int req[2] = { -1, -1 }, resp[2] = { -1, -1 };
    if (_pipe(req, 1 << 20, _O_BINARY) != 0) {
        free(r);
        g_atomic_rc_box_release(fb);
        return NULL;
    }
    if (_pipe(resp, 1 << 20, _O_BINARY) != 0) {
        _close(req[0]);
        _close(req[1]);
        free(r);
        g_atomic_rc_box_release(fb);
        return NULL;
    }
    void *conn = g_inproc_attach(req[0], resp[1], fb, max_width, max_height);
    if (!conn) {
        _close(req[0]);
        _close(req[1]);
        _close(resp[0]);
        _close(resp[1]);
        free(r);
        g_atomic_rc_box_release(fb);
        return NULL;
    }
    int client_r = resp[0], client_w = req[1];
#else
    signal(SIGPIPE, SIG_IGN);
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
        free(r);
        g_atomic_rc_box_release(fb);
        return NULL;
    }
    http_set_bufsize(sv[0], 1 << 20);
    http_set_bufsize(sv[1], 1 << 20);
    void *conn = g_inproc_attach(sv[1], sv[1], fb, max_width, max_height);
    if (!conn) {
        close(sv[0]);
        close(sv[1]);
        free(r);
        g_atomic_rc_box_release(fb);
        return NULL;
    }
    int client_r = sv[0], client_w = sv[0];
#endif

#ifndef _WIN32
    r->pid = -1;
#endif
    r->inproc = 1;
    r->inproc_conn = conn;
    r->sock = client_r;
    r->wfd = client_w;
    http_conn_init(&r->conn, client_r);
    r->shm = 1;
    r->map = fb;
    r->map_size = size;
    r->max_w = max_width;
    r->max_h = max_height;
    return r;
}

ns_rproc_http *
ns_rproc_http_spawn(const char *renderer_path, int max_width, int max_height)
{
    if (g_inproc_attach)
        return spawn_checked(spawn_inproc(max_width, max_height));
    return spawn_checked(spawn_common(renderer_path, max_width, max_height,
                                      0, 0));
}

ns_rproc_http *
ns_rproc_http_spawn_shm(const char *renderer_path, int max_width,
                        int max_height)
{
    if (g_inproc_attach)
        return spawn_checked(spawn_inproc(max_width, max_height));
    return spawn_checked(spawn_common(renderer_path, max_width, max_height,
                                      1, 0));
}

ns_rproc_http *
ns_rproc_http_spawn_shm_ex(const char *renderer_path, int max_width,
                           int max_height, int private_mode)
{
    return ns_rproc_http_spawn_shm_flags(
        renderer_path, max_width, max_height,
        private_mode ? NS_RPROC_SPAWN_PRIVATE : 0);
}

ns_rproc_http *
ns_rproc_http_spawn_shm_flags(const char *renderer_path, int max_width,
                              int max_height, int flags)
{
    if (g_inproc_attach)
        return spawn_checked(spawn_inproc(max_width, max_height));
    return spawn_checked(spawn_common(renderer_path, max_width, max_height,
                                      1, flags));
}

void
ns_rproc_http_set_device_pixel_ratio(ns_rproc_http *r, double dpr)
{
    if (r && isfinite(dpr) && dpr > 0) {
        double clamped = CLAMP(dpr, 0.25, 40.0);
        r->dpr_milli = (int)(clamped * 1000.0 + 0.5);
    }
}

static int
device_pixel_ratio_milli(const ns_rproc_http *r)
{
    return r->dpr_milli > 0 ? r->dpr_milli : 1000;
}

int
ns_rproc_http_open(ns_rproc_http *r, const char *url, int viewport_width,
                   int viewport_height, int settle_ms, ns_rproc_http_page *out)
{
    return ns_rproc_http_open_ex(r, url, viewport_width, viewport_height,
                                 settle_ms, 0, 1, out);
}

static void
head_adopt_text(char *dst, char *late, size_t cap)
{
    if (!*dst && *late)
        memcpy(dst, late, cap);
    *late = '\0';
}

static void
head_adopt_late_events(ns_rproc_http *r, http_head *head)
{
    http_head *late = &r->late;
    head_adopt_text(head->x_nav, late->x_nav, sizeof head->x_nav);
    head_adopt_text(head->x_webgl, late->x_webgl, sizeof head->x_webgl);
    head_adopt_text(head->x_camera, late->x_camera, sizeof head->x_camera);
    head_adopt_text(head->x_capability, late->x_capability,
                    sizeof head->x_capability);
    head_adopt_text(head->x_download, late->x_download,
                    sizeof head->x_download);
    head_adopt_text(head->x_config, late->x_config, sizeof head->x_config);
    head_adopt_text(head->x_audio, late->x_audio, sizeof head->x_audio);
    head_adopt_text(head->x_window_action, late->x_window_action,
                    sizeof head->x_window_action);
    head_adopt_text(head->x_plugin, late->x_plugin, sizeof head->x_plugin);
    head->x_popup |= late->x_popup;
    head->x_webauthn |= late->x_webauthn;
    head->x_history_clear |= late->x_history_clear;
    late->x_popup = late->x_webauthn = late->x_history_clear = 0;
}

static int
reply_read_head(ns_rproc_http *r, http_head *head)
{
    r->conn.received = 0;
    if (http_read_head(&r->conn, head) == 0)
        return 0;
    if (r->conn.timed_out && r->conn.received == 0)
        r->reply_owed = 1;
    else
        r->out_of_step = 1;
    return -1;
}

static int
reply_read_body(ns_rproc_http *r, long n, void *dst)
{
    if (http_read_body(&r->conn, n, dst) == 0)
        return 0;
    r->out_of_step = 1;
    return -1;
}

static void
reply_skip_body(ns_rproc_http *r, const http_head *head)
{
    if (http_skip_body(&r->conn, head->content_length) != 0)
        r->out_of_step = 1;
}

static int
reply_drain_late(ns_rproc_http *r)
{
    if (!r->reply_owed)
        return 0;
    http_head *head = malloc(sizeof *head);
    if (!head)
        return -1;
    int rc = reply_read_head(r, head);
    if (rc == 0) {
        r->reply_owed = 0;
        reply_skip_body(r, head);
        head_adopt_late_events(r, head);
        r->late = *head;
        r->frame_missed = 1;
    }
    free(head);
    return rc == 0 && !r->out_of_step ? 0 : -1;
}

static int
request_send(ns_rproc_http *r, const char *path, const char *json, size_t n)
{
    if (r->out_of_step || reply_drain_late(r) != 0)
        return -1;
    return http_write_request(r->wfd, "POST", path, "application/json", json,
                              n);
}

void
ns_rproc_http_set_open_wait(ns_rproc_http *r, ns_rproc_open_wait_fn wait,
                            void *data)
{
    if (!r)
        return;
    r->open_wait = wait;
    r->open_wait_data = data;
}

int
ns_rproc_http_open_timed_out(const ns_rproc_http *r)
{
    return r && r->open_timed_out;
}

static int
open_read_head(ns_rproc_http *r, http_head *head)
{
    int waited_s = 0;
    while (reply_read_head(r, head) != 0) {
        if (!r->reply_owed)
            return -1;
        waited_s += NS_RPROC_REPLY_TIMEOUT_S;
        if (waited_s >= NS_RPROC_OPEN_TIMEOUT_S ||
            (r->open_wait && !r->open_wait(r->open_wait_data))) {
            r->open_timed_out = 1;
            return -1;
        }
        r->reply_owed = 0;
    }
    return 0;
}

static int
rproc_open(ns_rproc_http *r, const char *url, const char *html,
           int viewport_width, int viewport_height, int settle_ms, int history,
           int user_activated, int reload, ns_rproc_http_page *out)
{
    if (!r || !url || !out)
        return -1;
    memset(out, 0, sizeof *out);
    r->open_timed_out = 0;
    char *ue = json_escape(url);
    if (!ue)
        return -1;
    char *te = json_escape(r->opener_token ? r->opener_token : "");
    char *oe = json_escape(r->opener_origin ? r->opener_origin : "");
    char *he = html ? json_escape(html) : NULL;
    char *json = NULL;
    int dpr = device_pixel_ratio_milli(r);
    int jn = asprintf(&json,
                      "{\"url\":\"%s\",\"width\":%d,\"height\":%d,"
                      "\"settle_ms\":%d,\"history\":%d,"
                      "\"user_activated\":%d,\"reload\":%d,"
                      "\"dpr\":%d.%03d,\"popups\":%d,\"webauthn\":%d,"
                      "\"opener_token\":\"%s\",\"opener_origin\":\"%s\"%s%s%s}",
                      ue, viewport_width, viewport_height, settle_ms,
                      history ? 1 : 0, user_activated ? 1 : 0,
                      reload ? 1 : 0, dpr / 1000, dpr % 1000, r->popups,
                      r->webauthn,
                      te ? te : "", oe ? oe : "",
                      he ? ",\"html\":\"" : "", he ? he : "",
                      he ? "\"" : "");
    free(ue);
    free(te);
    free(oe);
    free(he);
    if (jn < 0)
        return -1;
    int rc = request_send(r, "/open", json, (size_t)jn);
    free(json);
    if (rc != 0)
        return -1;

    http_head head;
    if (open_read_head(r, &head) != 0)
        return -1;
    if (head.content_length < 0 || head.content_length > NS_HTTP_MAX_REPLY) {
        reply_skip_body(r, &head);
        return -1;
    }
    char *body = malloc((size_t)head.content_length + 1);
    if (!body) {
        reply_skip_body(r, &head);
        return -1;
    }
    if (head.content_length &&
        reply_read_body(r, head.content_length, body) != 0) {
        free(body);
        return -1;
    }
    body[head.content_length] = '\0';

    long ok = 0, pw = 0, ph = 0;
    json_get_long(body, "ok", &ok);
    json_get_long(body, "page_width", &pw);
    json_get_long(body, "page_height", &ph);
    out->ok = ok != 0;
    out->page_width = (int)pw;
    out->page_height = (int)ph;
    out->title = json_get_str(body, "title");
    out->url = json_get_str(body, "url");
    out->nav = json_get_str(body, "nav");
    if (out->nav && !*out->nav) {
        free(out->nav);
        out->nav = NULL;
    }
    long sec = 0;
    json_get_long(body, "security", &sec);
    out->security = (int)sec;
    out->remote_ip = json_get_str(body, "ip");
    if (out->remote_ip && !*out->remote_ip) {
        free(out->remote_ip);
        out->remote_ip = NULL;
    }
    out->handoff = json_get_str(body, "handoff");
    if (out->handoff && !*out->handoff) {
        free(out->handoff);
        out->handoff = NULL;
    }
    free(body);
    return 0;
}

int
ns_rproc_http_open_ex(ns_rproc_http *r, const char *url, int viewport_width,
                      int viewport_height, int settle_ms, int history,
                      int user_activated, ns_rproc_http_page *out)
{
    return rproc_open(r, url, NULL, viewport_width, viewport_height, settle_ms,
                      history, user_activated, 0, out);
}

int
ns_rproc_http_open_html(ns_rproc_http *r, const char *url, const char *html,
                        int viewport_width, int viewport_height, int settle_ms,
                        int history, int user_activated,
                        ns_rproc_http_page *out)
{
    return rproc_open(r, url, html, viewport_width, viewport_height, settle_ms,
                      history, user_activated, 0, out);
}

int
ns_rproc_http_reload(ns_rproc_http *r, const char *url, int viewport_width,
                     int viewport_height, int settle_ms,
                     ns_rproc_http_page *out)
{
    return rproc_open(r, url, NULL, viewport_width, viewport_height, settle_ms,
                      0,
                      1, 1, out);
}

int
ns_rproc_http_render(ns_rproc_http *r, int width, int height, int scroll_x,
                     int scroll_y, double scale, int caret_active,
                     ns_rproc_http_frame *out)
{
    return ns_rproc_http_render_wheel(r, width, height, scroll_x, scroll_y,
                                      scale, caret_active, NULL, out);
}

static int
render_request_json(const ns_rproc_http *r, char *json, size_t cap, int width,
                    int height, int scroll_x, int scroll_y, double scale,
                    int caret_active, const ns_rproc_http_wheel *wheel)
{
    int scale_milli = (int)(scale * 1000.0 + 0.5);
    int dpr = device_pixel_ratio_milli(r);
    int n = snprintf(json, cap,
                     "{\"width\":%d,\"height\":%d,\"scroll_x\":%d,"
                     "\"scroll_y\":%d,\"scale\":%d.%03d,\"caret\":%d,"
                     "\"dpr\":%d.%03d",
                     width, height, scroll_x, scroll_y,
                     scale_milli / 1000, scale_milli % 1000,
                     caret_active ? 1 : 0, dpr / 1000, dpr % 1000);
    if (n < 0 || (size_t)n >= cap)
        return -1;
    int jn = n;
    if (wheel && (wheel->dx || wheel->dy)) {
        n = snprintf(json + jn, cap - (size_t)jn,
                     ",\"wheel_x\":%d,\"wheel_y\":%d,"
                     "\"wheel_dx\":%d,\"wheel_dy\":%d,"
                     "\"wheel_viewport\":%d",
                     wheel->x, wheel->y, wheel->dx, wheel->dy,
                     wheel->viewport ? 1 : 0);
        if (n < 0 || (size_t)n >= cap - (size_t)jn)
            return -1;
        jn += n;
    }
    if (wheel && wheel->ev) {
        n = snprintf(json + jn, cap - (size_t)jn,
                     ",\"wev\":1,\"wev_x\":%d,\"wev_y\":%d,"
                     "\"wev_dx\":%d,\"wev_dy\":%d,\"wev_mods\":%d",
                     wheel->ev_x, wheel->ev_y, wheel->ev_dx, wheel->ev_dy,
                     wheel->ev_mods);
        if (n < 0 || (size_t)n >= cap - (size_t)jn)
            return -1;
        jn += n;
    }
    n = snprintf(json + jn, cap - (size_t)jn, "}");
    if (n < 0 || (size_t)n >= cap - (size_t)jn)
        return -1;
    return jn + n;
}

static char *
head_field_dup(const char *v)
{
    return v[0] ? strdup(v) : NULL;
}

static void
frame_fill_from_head(ns_rproc_http_frame *out, const http_head *head)
{
    out->ok = 1;
    out->animating = (head->x_anim & 1) != 0;
    out->wake_ms = head->x_wake > 0 ? (int)head->x_wake : 0;
    out->caret_blinking = (head->x_anim & 2) != 0;
    out->wheel_snapped = (head->x_anim & 4) != 0;
    out->wheel_answered = (head->x_anim & 8) != 0;
    out->wheel_prevented = (head->x_anim & 16) != 0;
    out->page_w = (int)head->x_page_w;
    out->page_h = (int)head->x_page_h;
    out->scroll_y = (int)head->x_scroll_y;
    out->scroll_x = (int)head->x_scroll_x;
    out->render_rc = (int)head->x_render_rc;
    out->nav = head_field_dup(head->x_nav);
    out->webgl = head_field_dup(head->x_webgl);
    out->camera = head_field_dup(head->x_camera);
    out->capability = head_field_dup(head->x_capability);
    out->download = head_field_dup(head->x_download);
    out->config = head_field_dup(head->x_config);
    out->audio = head_field_dup(head->x_audio);
    out->window_action = head_field_dup(head->x_window_action);
    out->plugin = head_field_dup(head->x_plugin);
    out->popup = head->x_popup != 0;
    out->webauthn = head->x_webauthn != 0;
    out->history_clear = head->x_history_clear != 0;
    out->pointer_lock = head->x_pointer_lock != 0;
    out->caret_x = head->x_caret[0];
    out->caret_y = head->x_caret[1];
    out->caret_h = head->x_caret[2];
    out->caret_secret = head->x_caret[3];
    out->session_gen = head->x_session_gen;
    out->clipboard = head->x_clipboard > 0;
}

static int
frame_geometry_fits(const ns_rproc_http *r, const http_head *head, int width,
                    int height)
{
    return head->x_w >= 1 && head->x_w <= r->max_w && head->x_w <= width &&
           head->x_h >= 1 && head->x_h <= r->max_h && head->x_h <= height &&
           head->x_stride >= head->x_w * 4 &&
           head->x_stride <= (long)r->max_w * 4;
}

static int
frame_head_fits(const ns_rproc_http *r, const http_head *head, int width,
                int height)
{
    if (!frame_geometry_fits(r, head, width, height))
        return 0;
    return r->shm || (uint64_t)head->content_length >=
                     (uint64_t)head->x_stride * (uint64_t)head->x_h;
}

int
ns_rproc_shm_commit(unsigned char *at, size_t len)
{
#ifdef _WIN32
    MEMORY_BASIC_INFORMATION mbi;
    if (!at || len == 0)
        return 0;
    if (VirtualQuery(at, &mbi, sizeof mbi) == 0)
        return -1;
    size_t span = (size_t)((unsigned char *)mbi.BaseAddress + mbi.RegionSize -
                           at);
    if (mbi.State == MEM_COMMIT && span >= len)
        return 0;
    if (mbi.Type != MEM_MAPPED)
        return -1;
    return VirtualAlloc(at, len, MEM_COMMIT, PAGE_READWRITE) ? 0 : -1;
#else
    (void)at;
    (void)len;
    return 0;
#endif
}

static int
shm_frame_readable(const ns_rproc_http *r, const http_head *head)
{
    return !r->shm ||
           ns_rproc_shm_commit(r->map, (size_t)head->x_stride *
                                           (size_t)head->x_h) == 0;
}

static void
shm_note_linear_frame(ns_rproc_http *r, const ns_rproc_http_frame *out)
{
    if (!r->shm)
        return;
    r->linear_w = out->width;
    r->linear_h = out->height;
    r->linear_stride = out->stride;
}

static void
shm_attach_unchanged_frame(const ns_rproc_http *r, const http_head *head,
                           ns_rproc_http_frame *out)
{
    if (!r->shm || r->linear_w <= 0 || head->x_w != r->linear_w ||
        head->x_h != r->linear_h)
        return;
    out->width = r->linear_w;
    out->height = r->linear_h;
    out->stride = r->linear_stride;
    out->pixels = r->map;
}

static int
render_read_head(ns_rproc_http *r, http_head *head)
{
    if (reply_read_head(r, head) != 0)
        return -1;
    head_adopt_late_events(r, head);
    return 0;
}

static int
render_read_reply(ns_rproc_http *r, http_head *head)
{
    if (render_read_head(r, head) != 0)
        return -1;
    if (head->content_length < 0 ||
        (head->content_length > 0 &&
         (!r->rxbuf || (size_t)head->content_length > r->rxcap))) {
        reply_skip_body(r, head);
        return -1;
    }
    if (head->content_length &&
        reply_read_body(r, head->content_length, r->rxbuf) != 0)
        return -1;
    return 0;
}

int
ns_rproc_http_render_wheel(ns_rproc_http *r, int width, int height,
                           int scroll_x, int scroll_y, double scale,
                           int caret_active, const ns_rproc_http_wheel *wheel,
                           ns_rproc_http_frame *out)
{
    if (!r || !out)
        return -1;
    memset(out, 0, sizeof *out);
    out->scroll_y = out->scroll_x = -1;
    if (width > r->max_w)
        width = r->max_w;
    if (height > r->max_h)
        height = r->max_h;
    if (!isfinite(scale) || scale <= 0 || scale > 1000.0)
        scale = 1.0;
    char json[512];
    int jn = render_request_json(r, json, sizeof json, width, height,
                                 scroll_x, scroll_y, scale, caret_active,
                                 wheel);
    if (jn < 0 || (size_t)jn >= sizeof json)
        return -1;
    if (request_send(r, "/render", json, (size_t)jn) != 0)
        return -1;

    http_head head;
    if (render_read_reply(r, &head) != 0)
        return -1;
    if (head.x_unchanged > 0) {
        frame_fill_from_head(out, &head);
        shm_attach_unchanged_frame(r, &head, out);
        out->unchanged = !(r->frame_missed && out->pixels);
        r->frame_missed = 0;
        return 0;
    }
    if (!frame_head_fits(r, &head, width, height) ||
        !shm_frame_readable(r, &head))
        return -1;
    frame_fill_from_head(out, &head);
    out->width = (int)head.x_w;
    out->height = (int)head.x_h;
    out->stride = (int)head.x_stride;
    out->pixels = r->shm ? r->map : r->rxbuf;
    r->frame_missed = 0;
    shm_note_linear_frame(r, out);
    return 0;
}

static int
tiles_request_json(char *json, size_t cap, int jn,
                   const ns_rproc_http_tiles_req *t)
{
    if (jn <= 0 || (size_t)jn >= cap) return -1;
    jn--;
    int add = snprintf(json + jn, cap - (size_t)jn,
                       ",\"tiles\":1,\"tile_h\":%d,\"want_y0\":%d,"
                       "\"want_y1\":%d,\"gen\":%d,\"vp_held\":%d,"
                       "\"fill\":%d,\"have\":\"%s\",\"hold\":\"%s\","
                       "\"vheld\":\"%s\"}",
                       t->tile_h, t->want_y0, t->want_y1, t->gen, t->vp_held,
                       t->fill,
                       t->have ? t->have : "", t->hold ? t->hold : "",
                       t->vheld ? t->vheld : "");
    if (add < 0 || (size_t)add >= cap - (size_t)jn) return -1;
    return jn + add;
}

static int
tiles_read_body(ns_rproc_http *r, const http_head *head, int width,
                int height, ns_rproc_http_frame *out)
{
    if (head->content_length <= 0 ||
        head->content_length > NS_HTTP_MAX_REPLY) {
        reply_skip_body(r, head);
        return -1;
    }
    if (!frame_geometry_fits(r, head, width, height)) {
        reply_skip_body(r, head);
        return -1;
    }
    char *desc = malloc((size_t)head->content_length + 1);
    if (!desc) {
        reply_skip_body(r, head);
        return -1;
    }
    if (reply_read_body(r, head->content_length, desc) != 0) {
        free(desc);
        return -1;
    }
    desc[head->content_length] = '\0';
    frame_fill_from_head(out, head);
    out->tiles = desc;
    out->width = (int)head->x_w;
    out->height = (int)head->x_h;
    out->stride = (int)head->x_stride;
    out->pixels = r->map;
    r->linear_w = 0;
    return 0;
}

static int
tiles_read_frame(ns_rproc_http *r, const http_head *head, int width,
                 int height, ns_rproc_http_frame *out)
{
    if (head->content_length < 0)
        return -1;
    if (head->content_length > 0) {
        reply_skip_body(r, head);
        return -1;
    }
    if (head->x_unchanged > 0) {
        frame_fill_from_head(out, head);
        out->unchanged = 1;
        return 0;
    }
    if (!frame_head_fits(r, head, width, height) ||
        !shm_frame_readable(r, head))
        return -1;
    frame_fill_from_head(out, head);
    out->width = (int)head->x_w;
    out->height = (int)head->x_h;
    out->stride = (int)head->x_stride;
    out->pixels = r->map;
    shm_note_linear_frame(r, out);
    return 0;
}

int
ns_rproc_http_render_tiles(ns_rproc_http *r, int width, int height,
                           int scroll_x, int scroll_y, double scale,
                           int caret_active, const ns_rproc_http_wheel *wheel,
                           const ns_rproc_http_tiles_req *tiles,
                           ns_rproc_http_frame *out)
{
    if (!r || !out || !tiles || !r->shm)
        return ns_rproc_http_render_wheel(r, width, height, scroll_x,
                                          scroll_y, scale, caret_active,
                                          wheel, out);
    memset(out, 0, sizeof *out);
    out->scroll_y = out->scroll_x = -1;
    width = MIN(width, r->max_w);
    height = MIN(height, r->max_h);
    if (!isfinite(scale) || scale <= 0 || scale > 1000.0)
        scale = 1.0;
    char json[8192];
    int jn = render_request_json(r, json, sizeof json, width, height,
                                 scroll_x, scroll_y, scale, caret_active,
                                 wheel);
    jn = tiles_request_json(json, sizeof json, jn, tiles);
    if (jn < 0 ||
        request_send(r, "/render", json, (size_t)jn) != 0)
        return -1;
    http_head head;
    if (render_read_head(r, &head) != 0)
        return -1;
    if (head.x_tiles > 0)
        return tiles_read_body(r, &head, width, height, out);
    return tiles_read_frame(r, &head, width, height, out);
}

size_t
ns_rproc_http_map_size(const ns_rproc_http *r)
{
    return r && r->shm ? (size_t)r->max_w * (size_t)r->max_h * 4u : 0;
}

static char *
request_capped(ns_rproc_http *r, const char *path, const char *json_body,
               long max_reply)
{
    if (request_send(r, path, json_body,
                     json_body ? strlen(json_body) : 0) != 0)
        return NULL;
    http_head head;
    if (reply_read_head(r, &head) != 0)
        return NULL;
    if (head.content_length < 0 || head.content_length > max_reply) {
        reply_skip_body(r, &head);
        return NULL;
    }
    char *body = malloc((size_t)head.content_length + 1);
    if (!body) {
        reply_skip_body(r, &head);
        return NULL;
    }
    if (head.content_length &&
        reply_read_body(r, head.content_length, body) != 0) {
        free(body);
        return NULL;
    }
    body[head.content_length] = '\0';
    return body;
}

static char *
request(ns_rproc_http *r, const char *path, const char *json_body)
{
    return request_capped(r, path, json_body, NS_HTTP_MAX_REPLY);
}

static int
request_ok(ns_rproc_http *r, const char *path, char *json)
{
    char *body = json ? request(r, path, json) : NULL;
    free(json);
    int ok = body != NULL;
    free(body);
    return ok ? 0 : -1;
}

static int
resolve_permission(ns_rproc_http *r, const char *path, const char *origin,
                   int allow)
{
    if (!r || !origin)
        return -1;
    char *oe = json_escape(origin);
    char *json = NULL;
    if (asprintf(&json, "{\"origin\":\"%s\",\"allow\":%d}",
                 oe ? oe : "", allow ? 1 : 0) < 0)
        json = NULL;
    free(oe);
    return request_ok(r, path, json);
}

static int
ns_rproc_http_hello(ns_rproc_http *r, ns_rproc_http_engine *out)
{
    if (!r || !out) return -1;
    memset(out, 0, sizeof *out);
    char *body = request(r, NS_ENGINE_PROTOCOL_HELLO, "{}");
    if (!body) return -1;
    long protocol = 0;
    json_get_long(body, "protocol", &protocol);
    char *engine = json_get_str(body, "engine");
    char *version = json_get_str(body, "version");
    out->protocol = (int)protocol;
    snprintf(out->engine, sizeof out->engine, "%s", engine ? engine : "");
    snprintf(out->version, sizeof out->version, "%s", version ? version : "");
    free(engine);
    free(version);
    free(body);
    return 0;
}

static ns_rproc_http *
spawn_checked(ns_rproc_http *r)
{
    if (!r) return NULL;
    ns_rproc_http_engine info;
    if (ns_rproc_http_hello(r, &info) != 0) {
        fprintf(stderr, "nordstjernen: the renderer did not answer the "
                        "engine protocol handshake\n");
        ns_rproc_http_close(r);
        return NULL;
    }
    if (info.protocol != NS_ENGINE_PROTOCOL_VERSION) {
        fprintf(stderr, "nordstjernen: renderer %s %s speaks engine protocol "
                        "%d but this shell needs %d\n",
                info.engine, info.version, info.protocol,
                NS_ENGINE_PROTOCOL_VERSION);
        ns_rproc_http_close(r);
        return NULL;
    }
    return r;
}

int
ns_rproc_http_tick_page(ns_rproc_http *r, ns_rproc_http_tick *out)
{
    if (!r || !out) return -1;
    memset(out, 0, sizeof *out);
    char *body = request(r, "/tick", "{}");
    if (!body) return -1;
    long ok = 0, changed = 0, animating = 0, wake_ms = 0, page_w = 0,
         page_h = 0;
    json_get_long(body, "ok", &ok);
    json_get_long(body, "changed", &changed);
    json_get_long(body, "animating", &animating);
    json_get_long(body, "wake_ms", &wake_ms);
    json_get_long(body, "page_width", &page_w);
    json_get_long(body, "page_height", &page_h);
    out->ok = ok != 0;
    out->changed = changed != 0;
    out->animating = animating != 0;
    out->wake_ms = wake_ms > 0 && wake_ms <= G_MAXINT ? (int)wake_ms : 0;
    out->page_w = (int)page_w;
    out->page_h = (int)page_h;
    out->nav = json_get_str(body, "nav");
    out->webgl = json_get_str(body, "webgl");
    out->camera = json_get_str(body, "camera");
    out->capability = json_get_str(body, "capability");
    out->download = json_get_str(body, "download");
    out->config = json_get_str(body, "config");
    out->audio = json_get_str(body, "audio");
    out->window_action = json_get_str(body, "window_action");
    out->plugin = json_get_str(body, "plugin");
    long popup = 0, pointer_lock = 0, webauthn = 0;
    json_get_long(body, "popup", &popup);
    json_get_long(body, "webauthn", &webauthn);
    out->webauthn = webauthn != 0;
    json_get_long(body, "pointer_lock", &pointer_lock);
    out->popup = popup != 0;
    out->pointer_lock = pointer_lock != 0;
    long session_gen = 0;
    json_get_long(body, "session_gen", &session_gen);
    out->session_gen = session_gen > 0 ? (unsigned long)session_gen : 0;
    long history_clear = 0;
    json_get_long(body, "history_clear", &history_clear);
    out->history_clear = history_clear != 0;
    out->title = json_get_str(body, "title");
    out->url = json_get_str(body, "url");
    long url_pushed = 0;
    json_get_long(body, "url_pushed", &url_pushed);
    out->url_pushed = url_pushed != 0;
    free(body);
    return 0;
}

void
ns_rproc_http_tick_clear(ns_rproc_http_tick *out)
{
    if (!out) return;
    free(out->nav);
    free(out->webgl);
    free(out->camera);
    free(out->capability);
    free(out->download);
    free(out->config);
    free(out->audio);
    free(out->window_action);
    free(out->plugin);
    free(out->title);
    free(out->url);
    memset(out, 0, sizeof *out);
}

static char *
request_xy_str(ns_rproc_http *r, const char *path, int x, int y, int extra_key,
               int extra_val, const char *result_key)
{
    char json[160];
    if (extra_key)
        snprintf(json, sizeof json, "{\"x\":%d,\"y\":%d,\"%s\":%d}", x, y,
                 extra_key == 1 ? "mods" : "kind", extra_val);
    else
        snprintf(json, sizeof json, "{\"x\":%d,\"y\":%d}", x, y);
    char *body = request(r, path, json);
    if (!body)
        return NULL;
    char *res = json_get_str(body, result_key);
    free(body);
    return res;
}

char *
ns_rproc_http_link_at(ns_rproc_http *r, int x, int y)
{
    return r ? request_xy_str(r, "/link", x, y, 0, 0, "href") : NULL;
}

char *
ns_rproc_http_link_cursor_at(ns_rproc_http *r, int x, int y, char **out_cursor)
{
    if (out_cursor)
        *out_cursor = NULL;
    if (!r)
        return NULL;
    char json[160];
    snprintf(json, sizeof json, "{\"x\":%d,\"y\":%d}", x, y);
    char *body = request(r, "/link", json);
    if (!body)
        return NULL;
    char *href = json_get_str(body, "href");
    if (out_cursor) {
        char *cursor = json_get_str(body, "cursor");
        if (cursor && !*cursor) {
            free(cursor);
            cursor = NULL;
        }
        *out_cursor = cursor;
    }
    free(body);
    return href;
}

char *
ns_rproc_http_clipboard(ns_rproc_http *r)
{
    return r ? request(r, "/clipboard", "{}") : NULL;
}

char *
ns_rproc_http_click(ns_rproc_http *r, int x, int y, int mods)
{
    return r ? request_xy_str(r, "/click", x, y, 1, mods, "href") : NULL;
}

char *
ns_rproc_http_press(ns_rproc_http *r, int x, int y, int mods, int button,
                    int clicks)
{
    if (!r)
        return NULL;
    char json[128];
    snprintf(json, sizeof json,
             "{\"x\":%d,\"y\":%d,\"mods\":%d,\"button\":%d,\"clicks\":%d,"
             "\"touch\":%d}",
             x, y, mods, button, clicks, r->touch_source);
    char *body = request(r, "/click", json);
    if (!body)
        return NULL;
    char *href = json_get_str(body, "href");
    free(body);
    return href;
}

char *
ns_rproc_http_select(ns_rproc_http *r, int kind, int x, int y)
{
    return r ? request_xy_str(r, "/select", x, y, 2, kind, "href") : NULL;
}

char *
ns_rproc_http_key_full(ns_rproc_http *r, int kind, const char *key,
                       const char *code, int keycode, int mods,
                       int *out_prevented)
{
    if (out_prevented) *out_prevented = 0;
    if (!r)
        return NULL;
    char *ke = json_escape(key ? key : "");
    char *ce = json_escape(code ? code : "");
    char *json = NULL;
    if (asprintf(&json,
                 "{\"kind\":%d,\"key\":\"%s\",\"code\":\"%s\","
                 "\"keycode\":%d,\"mods\":%d}",
                 kind, ke ? ke : "", ce ? ce : "", keycode, mods) < 0)
        json = NULL;
    free(ke);
    free(ce);
    char *body = json ? request(r, "/key", json) : NULL;
    free(json);
    if (!body)
        return NULL;
    char *href = json_get_str(body, "href");
    long prevented = 0;
    json_get_long(body, "prevented", &prevented);
    if (out_prevented) *out_prevented = prevented != 0;
    free(body);
    return href;
}

char *
ns_rproc_http_key(ns_rproc_http *r, int kind, const char *key,
                  const char *code, int keycode, int mods)
{
    return ns_rproc_http_key_full(r, kind, key, code, keycode, mods, NULL);
}

char *
ns_rproc_http_release_full(ns_rproc_http *r, int *out_changed)
{
    if (out_changed) *out_changed = 0;
    if (!r)
        return NULL;
    char *body = request(r, "/release", "{}");
    if (!body)
        return NULL;
    long changed = 0;
    json_get_long(body, "changed", &changed);
    char *href = json_get_str(body, "href");
    free(body);
    if (out_changed) *out_changed = changed != 0 ? 1 : 0;
    return href;
}

char *
ns_rproc_http_release_button(ns_rproc_http *r, int x, int y, int button,
                             int clicks, int *out_changed, int *out_newtab,
                             char **out_initiator)
{
    if (out_initiator) *out_initiator = NULL;
    if (out_changed) *out_changed = 0;
    if (out_newtab) *out_newtab = 0;
    if (!r)
        return NULL;
    char json[112];
    snprintf(json, sizeof json,
             "{\"x\":%d,\"y\":%d,\"button\":%d,\"clicks\":%d,\"touch\":%d}",
             x, y, button, clicks, r->touch_source);
    char *body = request(r, "/release", json);
    if (!body)
        return NULL;
    long changed = 0, newtab = 0;
    json_get_long(body, "changed", &changed);
    json_get_long(body, "newtab", &newtab);
    char *href = json_get_str(body, "href");
    if (out_initiator && newtab) *out_initiator = json_get_str(body, "initiator");
    free(body);
    if (out_changed) *out_changed = changed != 0 ? 1 : 0;
    if (out_newtab) *out_newtab = newtab != 0 ? 1 : 0;
    return href;
}

int
ns_rproc_http_focused_editable(ns_rproc_http *r)
{
    if (!r)
        return 0;
    char *body = request(r, "/focused-editable", "{}");
    if (!body)
        return 0;
    long active = 0;
    json_get_long(body, "active", &active);
    free(body);
    return active != 0 ? 1 : 0;
}

char *
ns_rproc_http_focused_editable_value(ns_rproc_http *r, size_t *out_caret,
                                     size_t *out_anchor)
{
    if (out_caret)
        *out_caret = 0;
    if (out_anchor)
        *out_anchor = 0;
    if (!r)
        return NULL;
    char *body = request(r, "/focused-editable-state", "{}");
    if (!body)
        return NULL;
    long active = 0, caret = 0, anchor = 0;
    json_get_long(body, "active", &active);
    json_get_long(body, "caret", &caret);
    json_get_long(body, "anchor", &anchor);
    char *value = active != 0 ? json_get_str(body, "value") : NULL;
    free(body);
    if (!value && active != 0)
        value = strdup("");
    if (out_caret && caret > 0)
        *out_caret = (size_t)caret;
    if (out_anchor && anchor > 0)
        *out_anchor = (size_t)anchor;
    return active != 0 ? value : NULL;
}

int
ns_rproc_http_set_focused_editable_selection(ns_rproc_http *r, size_t caret,
                                             size_t anchor)
{
    if (!r)
        return 0;
    char json[96];
    int n = snprintf(json, sizeof json, "{\"caret\":%zu,\"anchor\":%zu}",
                     caret, anchor);
    if (n < 0 || (size_t)n >= sizeof json)
        return 0;
    char *body = request(r, "/focused-editable-selection", json);
    if (!body)
        return 0;
    long ok = 0;
    json_get_long(body, "ok", &ok);
    free(body);
    return ok != 0 ? 1 : 0;
}

int
ns_rproc_http_hover_locked(ns_rproc_http *r, int x, int y, int mods,
                           int buttons, int dx, int dy)
{
    if (!r)
        return -1;
    char json[160];
    snprintf(json, sizeof json,
             "{\"x\":%d,\"y\":%d,\"mods\":%d,\"buttons\":%d,"
             "\"locked\":1,\"dx\":%d,\"dy\":%d}",
             x, y, mods, buttons, dx, dy);
    char *body = request(r, "/hover", json);
    if (!body)
        return -1;
    long changed = 0, animating = 0;
    json_get_long(body, "changed", &changed);
    json_get_long(body, "animating", &animating);
    free(body);
    return changed ? 1 : animating ? 2 : 0;
}

int
ns_rproc_http_hover_buttons(ns_rproc_http *r, int x, int y, int mods,
                            int buttons, char **out_href, char **out_cursor)
{
    if (out_href)
        *out_href = NULL;
    if (out_cursor)
        *out_cursor = NULL;
    if (!r)
        return -1;
    char json[96];
    snprintf(json, sizeof json,
             "{\"x\":%d,\"y\":%d,\"mods\":%d,\"buttons\":%d}", x, y,
             mods, buttons);
    char *body = request(r, "/hover", json);
    if (!body)
        return -1;
    long changed = 0, animating = 0;
    json_get_long(body, "changed", &changed);
    json_get_long(body, "animating", &animating);
    if (out_href) {
        char *href = json_get_str(body, "href");
        if (href && !*href) {
            free(href);
            href = NULL;
        }
        *out_href = href;
    }
    if (out_cursor) {
        char *cursor = json_get_str(body, "cursor");
        if (cursor && !*cursor) {
            free(cursor);
            cursor = NULL;
        }
        *out_cursor = cursor;
    }
    free(body);
    return changed != 0 ? 1 : animating != 0 ? 2 : 0;
}

long
ns_rproc_http_download_start(ns_rproc_http *r, const char *url)
{
    if (!r || !url)
        return 0;
    char *ue = json_escape(url);
    char *json = NULL;
    if (asprintf(&json, "{\"url\":\"%s\"}", ue ? ue : "") < 0)
        json = NULL;
    free(ue);
    char *body = json ? request(r, "/download-start", json) : NULL;
    free(json);
    if (!body)
        return 0;
    long id = 0;
    json_get_long(body, "id", &id);
    free(body);
    return id;
}

void
ns_rproc_http_set_opener(ns_rproc_http *r, const char *token,
                         const char *origin)
{
    if (!r) return;
    r->popups = 1;
    free(r->opener_token);
    free(r->opener_origin);
    r->opener_token = token && *token ? strdup(token) : NULL;
    r->opener_origin = origin && *origin ? strdup(origin) : NULL;
}

char *
ns_rproc_http_popup_poll(ns_rproc_http *r)
{
    if (!r)
        return NULL;
    return request(r, "/popup-poll", "{}");
}

int
ns_rproc_http_popup_deliver(ns_rproc_http *r, const char *json)
{
    if (!r || !json)
        return -1;
    char *body = request(r, "/popup-deliver", json);
    if (!body)
        return -1;
    free(body);
    return 0;
}

void
ns_rproc_http_set_webauthn_support(ns_rproc_http *r, int flags)
{
    if (r) r->webauthn = flags;
}

char *
ns_rproc_http_webauthn_poll(ns_rproc_http *r)
{
    if (!r)
        return NULL;
    return request(r, "/webauthn-poll", "{}");
}

int
ns_rproc_http_webauthn_deliver(ns_rproc_http *r, const char *json)
{
    if (!r || !json)
        return -1;
    char *body = request(r, "/webauthn-deliver", json);
    if (!body)
        return -1;
    free(body);
    return 0;
}

char *
ns_rproc_http_download_poll(ns_rproc_http *r, long id)
{
    if (!r || id <= 0)
        return NULL;
    char json[48];
    snprintf(json, sizeof json, "{\"id\":%ld}", id);
    return request(r, "/download-poll", json);
}

int
ns_rproc_http_download_cancel(ns_rproc_http *r, long id)
{
    if (!r || id <= 0)
        return 0;
    char json[48];
    snprintf(json, sizeof json, "{\"id\":%ld}", id);
    char *body = request(r, "/download-cancel", json);
    if (!body)
        return 0;
    free(body);
    return 1;
}

int
ns_rproc_http_scroll(ns_rproc_http *r, int x, int y, int dx, int dy)
{
    if (!r)
        return 0;
    char json[80];
    snprintf(json, sizeof json, "{\"x\":%d,\"y\":%d,\"dx\":%d,\"dy\":%d}",
             x, y, dx, dy);
    char *body = request(r, "/scroll", json);
    if (!body)
        return 0;
    long consumed = 0;
    json_get_long(body, "consumed", &consumed);
    free(body);
    return consumed != 0 ? 1 : 0;
}

int
ns_rproc_http_scrollbar(ns_rproc_http *r, int kind, int x, int y)
{
    if (!r)
        return 0;
    const char *path = kind == 0 ? "/scrollbar-press"
                     : kind == 1 ? "/scrollbar-drag"
                                 : "/scrollbar-release";
    char json[48];
    snprintf(json, sizeof json, "{\"x\":%d,\"y\":%d}", x, y);
    char *body = request(r, path, json);
    if (!body)
        return 0;
    long hit = 0;
    json_get_long(body, "hit", &hit);
    free(body);
    return hit != 0 ? 1 : 0;
}

int
ns_rproc_http_find(ns_rproc_http *r, const char *query, int case_sensitive,
                   int direction, int from_y, int *out_total, int *out_current,
                   int *out_scroll_y)
{
    if (out_total) *out_total = 0;
    if (out_current) *out_current = 0;
    if (out_scroll_y) *out_scroll_y = 0;
    if (!r)
        return -1;
    char *qe = json_escape(query ? query : "");
    char *json = NULL;
    if (asprintf(&json,
                 "{\"query\":\"%s\",\"case_sensitive\":%d,\"direction\":%d,"
                 "\"from_y\":%d}",
                 qe ? qe : "", case_sensitive ? 1 : 0, direction, from_y) < 0)
        json = NULL;
    free(qe);
    char *body = json ? request(r, "/find", json) : NULL;
    free(json);
    if (!body)
        return -1;
    long total = 0, current = 0, scroll_y = 0;
    json_get_long(body, "total", &total);
    json_get_long(body, "current", &current);
    json_get_long(body, "scroll_y", &scroll_y);
    free(body);
    if (out_total) *out_total = (int)total;
    if (out_current) *out_current = (int)current;
    if (out_scroll_y) *out_scroll_y = (int)scroll_y;
    return 0;
}

int
ns_rproc_http_drop_files(ns_rproc_http *r, int x, int y,
                         const char *const *paths, int n_paths)
{
    if (!r || !paths || n_paths <= 0)
        return 0;
    size_t total = 1;
    for (int i = 0; i < n_paths; i++) {
        size_t len = paths[i] ? strlen(paths[i]) : 0;
        if (len > SIZE_MAX - total - 1)
            return 0;
        total += len + 1;
    }
    char *joined = malloc(total);
    if (!joined)
        return 0;
    char *dst = joined;
    for (int i = 0; i < n_paths; i++) {
        if (i)
            *dst++ = '\n';
        if (paths[i]) {
            size_t len = strlen(paths[i]);
            memcpy(dst, paths[i], len);
            dst += len;
        }
    }
    *dst = '\0';
    char *pe = json_escape(joined);
    free(joined);
    char *json = NULL;
    if (asprintf(&json, "{\"x\":%d,\"y\":%d,\"paths\":\"%s\"}", x, y,
                 pe ? pe : "") < 0)
        json = NULL;
    free(pe);
    char *body = json ? request(r, "/dropfiles", json) : NULL;
    free(json);
    if (!body)
        return 0;
    long changed = 0;
    json_get_long(body, "changed", &changed);
    free(body);
    return (int)changed;
}

int
ns_rproc_http_set_viewport(ns_rproc_http *r, int width, int height,
                           ns_rproc_http_page *out)
{
    if (out)
        memset(out, 0, sizeof *out);
    if (!r)
        return -1;
    char json[96];
    int dpr = device_pixel_ratio_milli(r);
    snprintf(json, sizeof json, "{\"width\":%d,\"height\":%d,\"dpr\":%d.%03d}",
             width, height, dpr / 1000, dpr % 1000);
    char *body = request(r, "/viewport", json);
    if (!body)
        return -1;
    long ok = 0, pw = 0, ph = 0;
    json_get_long(body, "ok", &ok);
    json_get_long(body, "page_width", &pw);
    json_get_long(body, "page_height", &ph);
    free(body);
    if (out) {
        out->ok = ok != 0;
        out->page_width = (int)pw;
        out->page_height = (int)ph;
    }
    return ok ? 0 : -1;
}

int
ns_rproc_http_resolve_webgl(ns_rproc_http *r, const char *origin, int allow)
{
    return resolve_permission(r, "/webgl", origin, allow);
}

int
ns_rproc_http_set_page_hidden(ns_rproc_http *r, int hidden)
{
    if (!r)
        return -1;
    return request_ok(r, "/visibility",
                      strdup(hidden ? "{\"hidden\":1}" : "{\"hidden\":0}"));
}

int
ns_rproc_http_set_media_preferences(ns_rproc_http *r, int dark,
                                    int reduce_motion)
{
    if (!r)
        return -1;
    char *json = NULL;
    if (asprintf(&json, "{\"dark\":%d,\"reduce_motion\":%d}", dark ? 1 : 0,
                 reduce_motion ? 1 : 0) < 0)
        json = NULL;
    return request_ok(r, "/colorscheme", json);
}

int
ns_rproc_http_audio_event(ns_rproc_http *r, const char *line)
{
    if (!r || !line)
        return -1;
    char *le = json_escape(line);
    char *json = NULL;
    if (!le || asprintf(&json, "{\"line\":\"%s\"}", le) < 0)
        json = NULL;
    free(le);
    return request_ok(r, "/audio-event", json);
}

int
ns_rproc_http_resolve_capability(ns_rproc_http *r, const char *kind,
                                 const char *origin, int allow)
{
    if (!r || !kind || !origin)
        return -1;
    char *ke = json_escape(kind);
    char *oe = json_escape(origin);
    char *json = NULL;
    if (asprintf(&json, "{\"kind\":\"%s\",\"origin\":\"%s\",\"allow\":%d}",
                 ke ? ke : "", oe ? oe : "", allow ? 1 : 0) < 0)
        json = NULL;
    free(ke);
    free(oe);
    return request_ok(r, "/capability", json);
}

int
ns_rproc_http_resolve_camera(ns_rproc_http *r, const char *origin, int allow)
{
    return resolve_permission(r, "/camera", origin, allow);
}

int
ns_rproc_http_clear_cache(ns_rproc_http *r)
{
    if (!r)
        return -1;
    return request_ok(r, "/clear-cache", strdup("{}"));
}

char *
ns_rproc_http_carry_get(ns_rproc_http *r)
{
    if (!r)
        return NULL;
    return request_capped(r, "/carry", "{\"op\":\"get\"}", NS_HTTP_MAX_BODY);
}

int
ns_rproc_http_carry_set(ns_rproc_http *r, const char *data)
{
    if (!r || !data)
        return -1;
    char *de = json_escape(data);
    char *json = NULL;
    if (!de || asprintf(&json, "{\"op\":\"set\",\"data\":\"%s\"}", de) < 0)
        json = NULL;
    free(de);
    return request_ok(r, "/carry", json);
}

int
ns_rproc_http_set_initiator(ns_rproc_http *r, const char *url,
                            const char *initiator)
{
    if (!r || !url || !initiator || !*initiator || strpbrk(url, "\r\n") ||
        strpbrk(initiator, "\r\n"))
        return -1;
    char *carry = NULL;
    if (asprintf(&carry, "%s\n%s\n\n\n\n%s\n", initiator, url, initiator) < 0)
        return -1;
    int rc = ns_rproc_http_carry_set(r, carry);
    free(carry);
    return rc;
}

char *
ns_rproc_http_session_storage_get(ns_rproc_http *r)
{
    if (!r)
        return NULL;
    return request(r, "/session-storage", "{\"op\":\"get\"}");
}

int
ns_rproc_http_session_storage_set(ns_rproc_http *r, const char *data)
{
    if (!r || !data)
        return -1;
    char *de = json_escape(data);
    char *json = NULL;
    if (!de || asprintf(&json, "{\"op\":\"set\",\"data\":\"%s\"}", de) < 0)
        json = NULL;
    free(de);
    return request_ok(r, "/session-storage", json);
}

int
ns_rproc_http_set_permissions(ns_rproc_http *r, const char *entries,
                              int replace)
{
    if (!r || !entries)
        return -1;
    char *ee = json_escape(entries);
    char *json = NULL;
    if (!ee || asprintf(&json, "{\"entries\":\"%s\",\"replace\":%d}", ee,
                        replace ? 1 : 0) < 0)
        json = NULL;
    free(ee);
    return request_ok(r, "/permission", json);
}

static char *
text_request(ns_rproc_http *r, const char *path, const char *key, const char *value)
{
    if (!r)
        return NULL;
    char *escaped = json_escape(value ? value : "");
    char *json = NULL;
    if (asprintf(&json, "{\"%s\":\"%s\"}", key, escaped ? escaped : "") < 0)
        json = NULL;
    free(escaped);
    char *body = json ? request(r, path, json) : NULL;
    free(json);
    if (!body)
        return NULL;
    char *text = json_get_str(body, "text");
    free(body);
    return text;
}

char *
ns_rproc_http_eval(ns_rproc_http *r, const char *src)
{
    return text_request(r, "/eval", "src", src);
}

char *
ns_rproc_http_extension_action(ns_rproc_http *r, const char *ext_id)
{
    return text_request(r, "/ext-action", "id", ext_id);
}

char *
ns_rproc_http_remote_call(ns_rproc_http *r, const char *call)
{
    return text_request(r, "/remote-call", "request", call);
}

char *
ns_rproc_http_webdriver(ns_rproc_http *r, const char *request)
{
    return text_request(r, "/webdriver", "request", request);
}

char *
ns_rproc_http_cookies(ns_rproc_http *r)
{
    return r ? request(r, "/cookies", "{\"op\":\"list\"}") : NULL;
}

int
ns_rproc_http_cookie_set(ns_rproc_http *r, const char *set_cookie)
{
    if (!r || !set_cookie)
        return 0;
    char *escaped = json_escape(set_cookie);
    char *json = NULL;
    if (asprintf(&json, "{\"op\":\"set\",\"cookie\":\"%s\"}",
                 escaped ? escaped : "") < 0)
        json = NULL;
    free(escaped);
    char *body = json ? request(r, "/cookies", json) : NULL;
    free(json);
    long ok = 0;
    if (body)
        json_get_long(body, "ok", &ok);
    free(body);
    return ok != 0;
}

static unsigned char *
binary_request(ns_rproc_http *r, const char *path, const char *json,
               size_t *out_len, http_head *out_head)
{
    *out_len = 0;
    if (!r || request_send(r, path, json, json ? strlen(json) : 0) != 0)
        return NULL;
    if (reply_read_head(r, out_head) != 0)
        return NULL;
    if (out_head->content_length < 0 ||
        out_head->content_length > NS_HTTP_MAX_REPLY) {
        reply_skip_body(r, out_head);
        return NULL;
    }
    if (out_head->content_length == 0)
        return NULL;
    unsigned char *body = malloc((size_t)out_head->content_length);
    if (!body) {
        reply_skip_body(r, out_head);
        return NULL;
    }
    if (reply_read_body(r, out_head->content_length, body) != 0) {
        free(body);
        return NULL;
    }
    *out_len = (size_t)out_head->content_length;
    return body;
}

unsigned char *
ns_rproc_http_screenshot(ns_rproc_http *r, double x, double y, double width,
                         double height, double scale, size_t *out_len,
                         int *out_w, int *out_h)
{
    char json[256];
    snprintf(json, sizeof json,
             "{\"x\":%.3f,\"y\":%.3f,\"width\":%.3f,\"height\":%.3f,"
             "\"scale\":%.3f}", x, y, width, height, scale);
    http_head head;
    unsigned char *png = binary_request(r, "/screenshot", json, out_len, &head);
    if (out_w) *out_w = png ? (int)head.x_w : 0;
    if (out_h) *out_h = png ? (int)head.x_h : 0;
    return png;
}

unsigned char *
ns_rproc_http_pdf(ns_rproc_http *r, const char *options_json, size_t *out_len)
{
    http_head head;
    return binary_request(r, "/pdf", options_json ? options_json : "{}",
                          out_len, &head);
}

void
ns_rproc_http_frame_clear(ns_rproc_http_frame *out)
{
    if (!out)
        return;
    free(out->nav);
    free(out->webgl);
    free(out->camera);
    free(out->capability);
    free(out->download);
    free(out->config);
    free(out->audio);
    free(out->window_action);
    free(out->plugin);
    free(out->tiles);
    memset(out, 0, sizeof *out);
}

char *
ns_rproc_http_dump(ns_rproc_http *r, const char *kind)
{
    if (!r || !kind)
        return NULL;
    char *ke = json_escape(kind);
    char *json = NULL;
    if (asprintf(&json, "{\"kind\":\"%s\"}", ke ? ke : "") < 0)
        json = NULL;
    free(ke);
    char *body = json ? request(r, "/dump", json) : NULL;
    free(json);
    if (!body)
        return NULL;
    char *text = json_get_str(body, "text");
    free(body);
    return text;
}

char *
ns_rproc_http_console_poll(ns_rproc_http *r)
{
    if (!r)
        return NULL;
    char *body = request(r, "/console", "{}");
    if (!body)
        return NULL;
    char *text = json_get_str(body, "text");
    free(body);
    return text;
}

char *
ns_rproc_http_media_at(ns_rproc_http *r, int x, int y, int *out_is_video,
                       int *out_stream)
{
    if (out_is_video) *out_is_video = 0;
    if (out_stream) *out_stream = 0;
    if (!r)
        return NULL;
    char json[48];
    snprintf(json, sizeof json, "{\"x\":%d,\"y\":%d}", x, y);
    char *body = request(r, "/media", json);
    if (!body)
        return NULL;
    long iv = 0, st = 0;
    json_get_long(body, "is_video", &iv);
    json_get_long(body, "stream", &st);
    if (out_is_video) *out_is_video = (int)iv;
    if (out_stream) *out_stream = (int)st;
    char *url = json_get_str(body, "url");
    free(body);
    if (url && !*url) {
        free(url);
        url = NULL;
    }
    return url;
}

int
ns_rproc_http_touch(ns_rproc_http *r, int phase, int id, int x, int y)
{
    if (!r)
        return 0;
    char json[96];
    snprintf(json, sizeof json,
             "{\"phase\":%d,\"id\":%d,\"x\":%d,\"y\":%d}", phase, id, x, y);
    char *body = request(r, "/touch", json);
    if (!body)
        return 0;
    long prevented = 0;
    json_get_long(body, "prevented", &prevented);
    free(body);
    return prevented != 0;
}

void
ns_rproc_http_set_touch_source(ns_rproc_http *r, int touch)
{
    if (r)
        r->touch_source = touch != 0;
}

void
ns_rproc_http_contextmenu(ns_rproc_http *r, int x, int y, int *out_prevented,
                          int *out_edit)
{
    if (out_prevented) *out_prevented = 0;
    if (out_edit) *out_edit = 0;
    if (!r)
        return;
    char json[48];
    snprintf(json, sizeof json, "{\"x\":%d,\"y\":%d}", x, y);
    char *body = request(r, "/contextmenu", json);
    if (!body)
        return;
    long pv = 0, edit = 0;
    json_get_long(body, "prevented", &pv);
    json_get_long(body, "edit", &edit);
    if (out_prevented) *out_prevented = (int)pv;
    if (out_edit) *out_edit = (int)edit;
    free(body);
}

int
ns_rproc_http_export(ns_rproc_http *r, const char *path)
{
    if (!r || !path)
        return -1;
    char *pe = json_escape(path);
    char *json = NULL;
    if (pe && asprintf(&json, "{\"path\":\"%s\"}", pe) < 0)
        json = NULL;
    free(pe);
    char *body = json ? request(r, "/export", json) : NULL;
    free(json);
    if (!body)
        return -1;
    long ok = -1;
    json_get_long(body, "ok", &ok);
    free(body);
    return ok == 0 ? 0 : -1;
}

#define NS_PRINT_MAX_SHEETS 2000
#define NS_PRINT_MAX_SIDE   30000
#define NS_PRINT_MAX_BYTES  (1024.0 * 1024.0 * 1024.0)

static cairo_surface_t *
print_sheet_load(const char *path, double width, double height)
{
    if (!(width >= 1) || !(height >= 1) || width > NS_PRINT_MAX_SIDE ||
        height > NS_PRINT_MAX_SIDE || width * height * 4.0 > NS_PRINT_MAX_BYTES)
        return NULL;
    int w = (int)width, h = (int)height;
    size_t row = (size_t)w * 4u;
#ifdef _WIN32
    int fd = g_open(path, O_RDONLY | O_BINARY, 0);
#else
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
#endif
    if (fd < 0)
        return NULL;
    struct stat st;
    FILE *f = NULL;
    if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) &&
        (guint64)st.st_size == (guint64)row * (guint64)h)
        f = fdopen(fd, "rb");
    if (!f) {
        close(fd);
        return NULL;
    }
    cairo_surface_t *img = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
    gboolean ok = cairo_surface_status(img) == CAIRO_STATUS_SUCCESS;
    if (ok) {
        unsigned char *data = cairo_image_surface_get_data(img);
        size_t stride = (size_t)cairo_image_surface_get_stride(img);
        for (int y = 0; ok && y < h; y++)
            ok = fread(data + (size_t)y * stride, 1, row, f) == row;
        cairo_surface_mark_dirty(img);
    }
    fclose(f);
    if (!ok) {
        cairo_surface_destroy(img);
        return NULL;
    }
    return img;
}

GPtrArray *
ns_rproc_http_print(ns_rproc_http *r, ns_print_setup *out_setup,
                    double *out_scale)
{
    if (!r || !out_setup)
        return NULL;
    if (out_scale)
        *out_scale = 1.0;
    if (r->inproc_conn && g_inproc_print)
        return g_inproc_print(r->inproc_conn, out_setup);

    static int counter;
    char *prefix = g_strdup_printf("%s/nordstjernen-print-%" G_GINT64_FORMAT
                                   "-%d", g_get_user_runtime_dir(),
                                   g_get_monotonic_time(), ++counter);
    char *pe = json_escape(prefix);
    char *json = NULL;
    if (pe && asprintf(&json, "{\"prefix\":\"%s\",\"scale\":%.6f}", pe,
                       NS_PRINT_RASTER_SCALE) < 0)
        json = NULL;
    free(pe);
    char *body = json ? request(r, "/print", json) : NULL;
    free(json);
    if (!body) {
        g_free(prefix);
        return NULL;
    }

    long pages = 0;
    double scale = NS_PRINT_RASTER_SCALE;
    ns_print_setup_default(out_setup);
    json_get_long(body, "pages", &pages);
    json_get_double(body, "scale", &scale);
    json_get_double(body, "width", &out_setup->width);
    json_get_double(body, "height", &out_setup->height);
    json_get_double(body, "mt", &out_setup->margin_top);
    json_get_double(body, "mr", &out_setup->margin_right);
    json_get_double(body, "mb", &out_setup->margin_bottom);
    json_get_double(body, "ml", &out_setup->margin_left);
    free(body);

    double sheet_w = ceil(out_setup->width * scale);
    double sheet_h = ceil(out_setup->height * scale);
    GPtrArray *sheets = g_ptr_array_new();
    for (long i = 0; i < pages && i < NS_PRINT_MAX_SHEETS; i++) {
        char *path = g_strdup_printf("%s-%ld.raw", prefix, i);
        cairo_surface_t *img = print_sheet_load(path, sheet_w, sheet_h);
        g_remove(path);
        g_free(path);
        if (!img)
            break;
        g_ptr_array_add(sheets, img);
    }
    g_free(prefix);

    if (sheets->len == 0) {
        g_ptr_array_free(sheets, TRUE);
        return NULL;
    }
    if (out_scale && scale > 0)
        *out_scale = scale;
    return sheets;
}

unsigned char *
ns_rproc_http_favicon(ns_rproc_http *r, int *out_w, int *out_h, int *out_stride)
{
    *out_w = 0;
    *out_h = 0;
    *out_stride = 0;
    if (!r)
        return NULL;
    if (request_send(r, "/favicon", "", 0) != 0)
        return NULL;
    http_head head;
    if (reply_read_head(r, &head) != 0)
        return NULL;
    if (head.content_length <= 0 || head.content_length > NS_HTTP_MAX_REPLY) {
        reply_skip_body(r, &head);
        return NULL;
    }
    unsigned char *body = malloc((size_t)head.content_length);
    if (!body) {
        reply_skip_body(r, &head);
        return NULL;
    }
    if (reply_read_body(r, head.content_length, body) != 0) {
        free(body);
        return NULL;
    }
    if (head.x_w < 1 || head.x_w > 1024 || head.x_h < 1 || head.x_h > 1024 ||
        head.x_stride < head.x_w * 4 || head.x_stride > (long)1024 * 4 ||
        (uint64_t)head.x_stride * (uint64_t)head.x_h >
            (uint64_t)head.content_length) {
        free(body);
        return NULL;
    }
    *out_w = (int)head.x_w;
    *out_h = (int)head.x_h;
    *out_stride = (int)head.x_stride;
    return body;
}

void
ns_rproc_http_page_clear(ns_rproc_http_page *out)
{
    if (!out)
        return;
    free(out->title);
    free(out->url);
    free(out->nav);
    free(out->remote_ip);
    free(out->handoff);
    out->title = NULL;
    out->url = NULL;
    out->nav = NULL;
    out->remote_ip = NULL;
    out->handoff = NULL;
}

void
ns_rproc_http_interrupt(ns_rproc_http *r)
{
    if (!r)
        return;
#ifdef _WIN32
    HANDLE h = (HANDLE)_get_osfhandle(r->sock);
    if (h != INVALID_HANDLE_VALUE)
        CancelIoEx(h, NULL);
#else
    shutdown(r->sock, SHUT_RDWR);
#endif
}

int
ns_rproc_http_pid(ns_rproc_http *r)
{
    if (!r)
        return -1;
#ifdef _WIN32
    return r->process ? (int)GetProcessId(r->process) : -1;
#else
    return (int)r->pid;
#endif
}

void
ns_rproc_http_terminate(ns_rproc_http *r)
{
    if (!r)
        return;
    if (r->inproc) {
        ns_rproc_http_interrupt(r);
        return;
    }
#ifdef _WIN32
    if (r->process)
        TerminateProcess(r->process, 1);
#else
    if (r->pid > 0)
        kill(r->pid, SIGKILL);
#endif
}

int
ns_rproc_self_pid(void)
{
#ifdef _WIN32
    return (int)GetCurrentProcessId();
#else
    return (int)getpid();
#endif
}

int
ns_rproc_http_proc_info(int pid, char *state, int state_sz, long *rss_kb)
{
    if (state && state_sz > 0)
        snprintf(state, (size_t)state_sz, "%s", "running");
    if (rss_kb)
        *rss_kb = -1;
    if (pid <= 0)
        return 0;
#if defined(__linux__)
    char path[64];
    snprintf(path, sizeof path, "/proc/%d/stat", pid);
    FILE *f = fopen(path, "r");
    if (!f) {
        if (state && state_sz > 0)
            snprintf(state, (size_t)state_sz, "%s", "terminated");
        return 0;
    }
    char buf[512];
    if (fgets(buf, sizeof buf, f)) {
        char *rp = strrchr(buf, ')');
        if (rp && rp[1] == ' ' && rp[2] && state && state_sz > 0) {
            const char *s = "running";
            switch (rp[2]) {
            case 'R': s = "running";    break;
            case 'S': case 'D': s = "sleeping"; break;
            case 'T': case 't': s = "stopped";  break;
            case 'Z': case 'X': s = "terminated"; break;
            default:  s = "running";    break;
            }
            snprintf(state, (size_t)state_sz, "%s", s);
        }
    }
    fclose(f);
    snprintf(path, sizeof path, "/proc/%d/statm", pid);
    f = fopen(path, "r");
    if (f) {
        long total = 0, resident = 0;
        if (fscanf(f, "%ld %ld", &total, &resident) == 2 && rss_kb) {
            long pg = sysconf(_SC_PAGESIZE);
            *rss_kb = resident * (pg > 0 ? pg / 1024 : 4);
        }
        fclose(f);
    }
    return 1;
#elif defined(_WIN32)
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    if (!h) {
        if (state && state_sz > 0)
            snprintf(state, (size_t)state_sz, "%s", "terminated");
        return 0;
    }
    DWORD code = 0;
    int alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    if (rss_kb) {
        PROCESS_MEMORY_COUNTERS pmc;
        if (GetProcessMemoryInfo(h, &pmc, sizeof pmc))
            *rss_kb = (long)(pmc.WorkingSetSize / 1024);
    }
    CloseHandle(h);
    if (!alive && state && state_sz > 0)
        snprintf(state, (size_t)state_sz, "%s", "terminated");
    return alive;
#else
    if (kill((pid_t)pid, 0) != 0) {
        if (state && state_sz > 0)
            snprintf(state, (size_t)state_sz, "%s", "terminated");
        return 0;
    }
    return 1;
#endif
}

double
ns_rproc_http_proc_cpu(int pid)
{
    if (pid <= 0) return -1.0;
#if defined(_WIN32)
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    if (!h) return -1.0;
    FILETIME cre, ex, ker, usr;
    double sec = -1.0;
    if (GetProcessTimes(h, &cre, &ex, &ker, &usr)) {
        ULONGLONG k = ((ULONGLONG)ker.dwHighDateTime << 32) | ker.dwLowDateTime;
        ULONGLONG u = ((ULONGLONG)usr.dwHighDateTime << 32) | usr.dwLowDateTime;
        sec = (double)(k + u) / 1e7;
    }
    CloseHandle(h);
    return sec;
#elif defined(__linux__)
    char path[64];
    snprintf(path, sizeof path, "/proc/%d/stat", pid);
    FILE *f = fopen(path, "r");
    if (!f) return -1.0;
    char buf[1024];
    double sec = -1.0;
    if (fgets(buf, sizeof buf, f)) {
        char *rp = strrchr(buf, ')');
        if (rp && rp[1]) {
            long tick = sysconf(_SC_CLK_TCK);
            if (tick <= 0) tick = 100;
            long utime = 0, stime = 0;
            int idx = 0;
            for (char *tok = strtok(rp + 2, " "); tok;
                 tok = strtok(NULL, " "), idx++) {
                if (idx == 11) utime = atol(tok);
                else if (idx == 12) { stime = atol(tok); break; }
            }
            sec = (double)(utime + stime) / (double)tick;
        }
    }
    fclose(f);
    return sec;
#else
    return -1.0;
#endif
}

int
ns_rproc_http_proc_threads(int pid)
{
    if (pid <= 0) return -1;
#if defined(__linux__)
    char path[64];
    snprintf(path, sizeof path, "/proc/%d/stat", pid);
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char buf[1024];
    int threads = -1;
    if (fgets(buf, sizeof buf, f)) {
        char *rp = strrchr(buf, ')');
        if (rp && rp[1]) {
            int idx = 0;
            for (char *tok = strtok(rp + 2, " "); tok;
                 tok = strtok(NULL, " "), idx++) {
                if (idx == 17) { threads = atoi(tok); break; }
            }
        }
    }
    fclose(f);
    return threads;
#elif defined(_WIN32)
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return -1;
    THREADENTRY32 te;
    te.dwSize = sizeof te;
    int n = 0;
    if (Thread32First(snap, &te)) {
        do {
            if (te.th32OwnerProcessID == (DWORD)pid) n++;
        } while (Thread32Next(snap, &te));
    }
    CloseHandle(snap);
    return n;
#else
    return -1;
#endif
}

unsigned char *
ns_rproc_http_fb_acquire(unsigned char *fb)
{
    return fb ? g_atomic_rc_box_acquire(fb) : NULL;
}

void
ns_rproc_http_fb_release(unsigned char *fb)
{
    if (fb)
        g_atomic_rc_box_release(fb);
}

void
ns_rproc_http_close(ns_rproc_http *r)
{
    if (!r)
        return;
    http_write_request(r->wfd, "POST", "/quit", "text/plain", NULL, 0);
    if (r->inproc) {
#ifdef _WIN32
        _close(r->wfd);
        _close(r->sock);
#else
        shutdown(r->sock, SHUT_RDWR);
        close(r->sock);
#endif
        free(r->rxbuf);
        g_atomic_rc_box_release(r->map);
        free(r->opener_token);
        free(r->opener_origin);
        free(r);
        return;
    }
#ifdef _WIN32
    _close(r->wfd);
    WaitForSingleObject(r->process, 2000);
    TerminateProcess(r->process, 0);
    CloseHandle(r->process);
    _close(r->sock);
    if (r->map)
        UnmapViewOfFile(r->map);
    if (r->mapping)
        CloseHandle(r->mapping);
#else
    shutdown(r->sock, SHUT_WR);
    int reaped = 0;
    for (int i = 0; i < 200; i++) {
        pid_t w = waitpid(r->pid, NULL, WNOHANG);
        if (w == r->pid || (w < 0 && errno != EINTR)) {
            reaped = 1;
            break;
        }
        if (w == 0)
            usleep(10000);
    }
    if (!reaped) {
        kill(r->pid, SIGKILL);
        wait_child(r->pid);
    }
    close(r->sock);
    if (r->map)
        munmap(r->map, r->map_size);
#endif
    free(r->rxbuf);
    free(r->opener_token);
    free(r->opener_origin);
    free(r);
}
