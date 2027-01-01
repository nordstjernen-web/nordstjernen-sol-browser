/* Nordstjernen — HTTP/JSON renderer server (IPC experiment, pixels in body). */

#define _GNU_SOURCE 1

#include "ipc_http.h"
#include "libnordstjernen.h"
#include "config.h"
#include "security.h"
#include "net.h"
#include "safebrowsing_google.h"
#include "ext.h"
#include "renderer_serve.h"
#include "headless_main.h"
#include "i18n.h"
#include "proc_limits.h"
#include "threaddump.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glib.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#if defined(NS_HAVE_FONTCONFIG)
#include <glib.h>
#include <fontconfig/fontconfig.h>
#endif
#else
#include <signal.h>
#include <sys/mman.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#endif

typedef struct {
    int fd;
    GMainContext *context;
    GMutex lock;
    GCond consumed;
    http_head head;
    char *body;
    gboolean ready;
    gboolean eof;
} RendererInput;

static gpointer
renderer_read(gpointer data)
{
    RendererInput *input = data;
    http_conn c;
    http_conn_init(&c, input->fd);
    for (;;) {
        http_head head = {0};
        char *body = NULL;
        gboolean eof = http_read_head(&c, &head) != 0;
        if (!eof && head.content_length > 0) {
            body = malloc((size_t)head.content_length + 1);
            eof = !body || http_read_body(&c, head.content_length, body) != 0;
            if (!eof)
                body[head.content_length] = '\0';
        }
        gboolean last = eof || strcmp(head.path, "/quit") == 0;
        g_mutex_lock(&input->lock);
        input->head = head;
        input->body = body;
        input->eof = eof;
        input->ready = TRUE;
        g_main_context_wakeup(input->context);
        while (input->ready)
            g_cond_wait(&input->consumed, &input->lock);
        g_mutex_unlock(&input->lock);
        if (last)
            return NULL;
    }
}

static void
renderer_run(ns_renderer_session *session, int ctrl_r)
{
    RendererInput input = { .fd = ctrl_r, .context = g_main_context_default() };
    g_mutex_init(&input.lock);
    g_cond_init(&input.consumed);
    GThread *reader = g_thread_new("ns-renderer-read", renderer_read, &input);
    for (;;) {
        g_mutex_lock(&input.lock);
        if (!input.ready) {
            g_mutex_unlock(&input.lock);
            g_main_context_iteration(input.context, TRUE);
            continue;
        }
        g_mutex_unlock(&input.lock);

        gboolean quit = input.eof ||
            ns_renderer_session_handle(session, &input.head, input.body);
        free(input.body);
        g_mutex_lock(&input.lock);
        input.ready = FALSE;
        g_cond_signal(&input.consumed);
        g_mutex_unlock(&input.lock);
        if (quit)
            break;
        g_main_context_iteration(input.context, FALSE);
    }
    g_thread_join(reader);
    g_cond_clear(&input.consumed);
    g_mutex_clear(&input.lock);
}

#if defined(_WIN32) && defined(NS_HAVE_FONTCONFIG)
static gpointer
renderer_fontconfig_init_thread(gpointer unused)
{
    (void)unused;
    FcInit();
    return NULL;
}

static void
renderer_win32_fontconfig_env(void)
{
    wchar_t wexe[4096];
    DWORD n = GetModuleFileNameW(NULL, wexe, 4096);
    char *dir = NULL;
    if (n > 0 && n < 4096) {
        char *exe = g_utf16_to_utf8((const gunichar2 *)wexe, -1, NULL, NULL, NULL);
        if (exe) {
            dir = g_path_get_dirname(exe);
            g_free(exe);
        }
    }
    if (dir) {
        if (!g_getenv("FONTCONFIG_FILE")) {
            char *conf = g_build_filename(dir, "etc", "fonts", "fonts.conf", NULL);
            if (g_file_test(conf, G_FILE_TEST_EXISTS))
                g_setenv("FONTCONFIG_FILE", conf, TRUE);
            g_free(conf);
        }
        if (!g_getenv("FONTCONFIG_PATH")) {
            char *fonts = g_build_filename(dir, "etc", "fonts", NULL);
            if (g_file_test(fonts, G_FILE_TEST_IS_DIR))
                g_setenv("FONTCONFIG_PATH", fonts, TRUE);
            g_free(fonts);
        }
        g_free(dir);
    }
    if (!g_getenv("PANGOCAIRO_BACKEND"))
        g_setenv("PANGOCAIRO_BACKEND", "fc", TRUE);
#ifdef NS_USE_WEB_TEXT_LIB
    if (!g_getenv("NS_PANGOCAIRO_BACKEND"))
        g_setenv("NS_PANGOCAIRO_BACKEND", "fc", TRUE);
#endif
}

static void
renderer_win32_fontconfig(void)
{
    renderer_win32_fontconfig_env();
    FcInit();
}

static GThread *
renderer_win32_fontconfig_start(void)
{
    renderer_win32_fontconfig_env();
    GThread *t = g_thread_try_new("ns-fc-init", renderer_fontconfig_init_thread,
                                  NULL, NULL);
    if (!t)
        FcInit();
    return t;
}
#endif

#ifdef __APPLE__
static gpointer
renderer_parent_death_thread(gpointer unused)
{
    (void)unused;
    while (getppid() != 1)
        g_usleep(G_USEC_PER_SEC);
    _exit(0);
    return NULL;
}

static void
renderer_watch_parent_death(void)
{
    g_thread_unref(g_thread_new("nd-rparent", renderer_parent_death_thread,
                                NULL));
}
#endif

static int
renderer_selftest(const char *url)
{
    if (ns_browser_init() != 0) return 1;
    ns_browser *b = ns_browser_open_viewport(url, 1280, 720.0, 25000);
    if (!b) return 1;
    size_t stride = 1280 * 4;
    unsigned char *fb = malloc(stride * 720);
    if (!fb) { ns_browser_close(b); return 1; }
    for (int frame = 0; frame < 600; frame++) {
        ns_browser_tick(b, 8);
        int rr = ns_browser_render_argb32(b, 0, 0, 1280, 720, 1.0, fb,
                                          (int)stride);
        if (frame == 0)
            fprintf(stderr, "[selftest] first render rc=%d\n", rr);
        g_usleep(16000);
    }
    free(fb);
    ns_browser_close(b);
    return 0;
}

int
main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "--selftest") == 0)
        return renderer_selftest(argv[2]);
    if (argc >= 2 && strcmp(argv[1], NS_PROC_HEADLESS_FLAG) == 0) {
#if defined(_WIN32) && defined(NS_HAVE_FONTCONFIG)
        renderer_win32_fontconfig();
#endif
        argv[1] = argv[0];
        return ns_headless_main(argc - 1, argv + 1);
    }
    if (ns_security_env_flag("NS_CONFIG_VIA_PARENT")) {
        ns_config_defer_saves(TRUE);
        ns_security_config_dir_read_only();
    }
    if (argc < 3)
        return 2;

#if defined(_WIN32) && defined(NS_HAVE_FONTCONFIG)
    GThread *fontconfig_init = renderer_win32_fontconfig_start();
#endif
    int max_w = atoi(argv[1]);
    int max_h = atoi(argv[2]);
    if (max_w <= 0 || max_h <= 0 || max_w > 32768 || max_h > 32768)
        return 2;

#ifdef __linux__
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (getppid() == 1)
        return 0;
#elif defined(__APPLE__)
    if (getppid() == 1)
        return 0;
    renderer_watch_parent_death();
#endif

    int shm_mode = argc > 3 && strcmp(argv[3], "shm") == 0;
    int stdio_mode = argc > 3 && strcmp(argv[3], "stdio") == 0;
    size_t fb_size = (size_t)max_w * (size_t)max_h * 4u;
    unsigned char *fb;
    int ctrl_r, ctrl_w;

    if (stdio_mode) {
#ifdef _WIN32
        _setmode(0, _O_BINARY);
        _setmode(1, _O_BINARY);
#else
        signal(SIGPIPE, SIG_IGN);
#endif
        ctrl_r = 0;
        ctrl_w = 1;
        fb = malloc(fb_size);
        if (!fb)
            return 2;
    } else {
#ifdef _WIN32
    HANDLE proc = GetCurrentProcess();
    HANDLE ipc_in = NULL, ipc_out = NULL;
    if (!DuplicateHandle(proc, GetStdHandle(STD_INPUT_HANDLE), proc, &ipc_in, 0,
                         FALSE, DUPLICATE_SAME_ACCESS) ||
        !DuplicateHandle(proc, GetStdHandle(STD_OUTPUT_HANDLE), proc, &ipc_out,
                         0, FALSE, DUPLICATE_SAME_ACCESS))
        return 2;
    HANDLE nul_in = CreateFileA("NUL", GENERIC_READ,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                OPEN_EXISTING, 0, NULL);
    HANDLE nul_out = CreateFileA("NUL", GENERIC_WRITE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                 OPEN_EXISTING, 0, NULL);
    if (nul_in != INVALID_HANDLE_VALUE)
        SetStdHandle(STD_INPUT_HANDLE, nul_in);
    if (nul_out != INVALID_HANDLE_VALUE)
        SetStdHandle(STD_OUTPUT_HANDLE, nul_out);
    FILE *redir_in = freopen("NUL", "r", stdin);
    FILE *redir_out = freopen("NUL", "w", stdout);
    (void)redir_in;
    (void)redir_out;
    ctrl_r = _open_osfhandle((intptr_t)ipc_in, _O_BINARY);
    ctrl_w = _open_osfhandle((intptr_t)ipc_out, _O_BINARY);
    if (ctrl_r < 0 || ctrl_w < 0)
        return 2;
    HANDLE shm_handle = NULL;
    if (shm_mode) {
        if (argc < 5)
            return 2;
        shm_handle = (HANDLE)(uintptr_t)_strtoui64(argv[4], NULL, 10);
        fb = MapViewOfFile(shm_handle, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0,
                           fb_size);
        if (!fb)
            return 2;
    } else {
        fb = malloc(fb_size);
        if (!fb)
            return 2;
    }
#else
    signal(SIGPIPE, SIG_IGN);
    ctrl_r = 3;
    ctrl_w = 3;
    if (shm_mode) {
        int fd = http_recv_fd(ctrl_r);
        if (fd < 0)
            return 2;
        fb = mmap(NULL, fb_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
        if (fb == MAP_FAILED)
            return 2;
    } else {
        fb = malloc(fb_size);
        if (!fb)
            return 2;
    }
#endif
    }

    gboolean capture = FALSE;
    gboolean system_text = FALSE;
    for (int i = 3; i < argc; i++) {
        if (strcmp(argv[i], "private") == 0)
            g_setenv("NS_PRIVATE", "1", TRUE);
        else if (strcmp(argv[i], "capture") == 0)
            capture = TRUE;
        else if (strcmp(argv[i], "system-text") == 0)
            system_text = TRUE;
    }
#ifdef __linux__
    if (!capture)
        ns_security_deny_capture_devices();
#else
    (void)capture;
#endif

    ns_config_init();
    ns_i18n_init(argv[0]);
    ns_browser_sandbox(argv[0]);
    ns_browser_set_system_text_antialias(system_text);
    if (ns_browser_init() != 0) {
        if (!shm_mode)
            free(fb);
#ifdef _WIN32
        else
            UnmapViewOfFile(fb);
#else
        else
            munmap(fb, fb_size);
#endif
        return 2;
    }
    const char *scheme = g_getenv("NS_COLOR_SCHEME");
    if (scheme && *scheme)
        ns_browser_set_color_scheme(g_str_equal(scheme, "dark"));
    ns_browser_set_reduced_motion(ns_security_env_flag("NS_REDUCED_MOTION"));
    ns_ext_preload();
    ns_thread_dump_install_signal("nordstjernen-renderer");

    size_t bufsz = fb_size + 65536;
    if (bufsz > 0x7fffffff) bufsz = 0x7fffffff;
    http_set_bufsize(ctrl_r, (int)bufsz);
    http_set_bufsize(ctrl_w, (int)bufsz);

    ns_renderer_session *session =
        ns_renderer_session_new(ctrl_w, fb, max_w, max_h, shm_mode);
    if (!session)
        return 2;

#if defined(_WIN32) && defined(NS_HAVE_FONTCONFIG)
    if (fontconfig_init)
        g_thread_join(fontconfig_init);
#endif

    renderer_run(session, ctrl_r);

    ns_renderer_session_free(session);
    ns_browser_shutdown();
    if (!ns_net_idle() || !ns_sbg_stop()) {
        fflush(NULL);
        _exit(0);
    }
    if (!shm_mode)
        free(fb);
#ifdef _WIN32
    else
        UnmapViewOfFile(fb);
#else
    else
        munmap(fb, fb_size);
#endif
    return 0;
}
