/* Nordstjernen — application entry point: process bootstrap, headless render
 * driver dispatch, and the out-of-process (IPC) GTK browser shell. */

#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef G_OS_WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#else
#include <glib-unix.h>
#endif

#ifdef __APPLE__
#include <CoreGraphics/CoreGraphics.h>
#include <OpenGL/OpenGL.h>
#include <mach-o/dyld.h>
#endif

#ifdef NS_HAVE_WAYLAND_CLIENT
#include <wayland-client.h>
#endif

#if defined(G_OS_WIN32) && defined(NS_HAVE_FONTCONFIG)
#include <fontconfig/fontconfig.h>
#endif

#ifdef NS_USE_WEB_TEXT_LIB
#include <web-text-lib/ns-pango-cache.h>
#endif

#include "config.h"
#include "debuglog.h"
#ifdef __linux__
#include "glprobe.h"
#endif
#include "history.h"
#include "i18n.h"
#include "agentproc.h"
#include "mcp.h"
#include "proc_limits.h"
#include "procview.h"
#include "webdriver.h"
#include "procwindow.h"
#include "remotectl.h"
#include "security.h"
#include "threaddump.h"
#include "version.h"

static char *g_self_exe;

const char *
ns_app_self_exe(void)
{
    return g_self_exe;
}

static void
init_self_exe(const char *argv0)
{
#ifdef __linux__
    char *resolved = g_file_read_link("/proc/self/exe", NULL);
    if (resolved) { g_self_exe = resolved; return; }
#endif
#ifdef __APPLE__
    {
        uint32_t size = 0;
        _NSGetExecutablePath(NULL, &size);
        if (size > 0 && size <= 32768) {
            char *raw = g_malloc(size);
            if (_NSGetExecutablePath(raw, &size) == 0) {
                char *real = realpath(raw, NULL);
                if (real) {
                    g_self_exe = g_strdup(real);
                    free(real);
                } else {
                    g_self_exe = g_strdup(raw);
                }
            }
            g_free(raw);
            if (g_self_exe) return;
        }
    }
#endif
#ifdef G_OS_WIN32
    {
        DWORD cap = MAX_PATH;
        wchar_t *buf = g_new(wchar_t, cap);
        DWORD n = GetModuleFileNameW(NULL, buf, cap);
        while (n >= cap && cap < 32768) {
            cap *= 2;
            buf = g_renew(wchar_t, buf, cap);
            n = GetModuleFileNameW(NULL, buf, cap);
        }
        if (n > 0 && n < cap)
            g_self_exe = g_utf16_to_utf8((gunichar2 *)buf, -1, NULL, NULL, NULL);
        g_free(buf);
        if (g_self_exe) return;
    }
#endif
    if (argv0) {
        if (g_path_is_absolute(argv0))
            g_self_exe = g_strdup(argv0);
        else
            g_self_exe = g_find_program_in_path(argv0);
        if (!g_self_exe) g_self_exe = g_strdup(argv0);
    }
}

static GLogWriterOutput
ns_log_writer(GLogLevelFlags log_level,
              const GLogField *fields, gsize n_fields,
              gpointer user_data)
{
    (void)user_data;
    const char *captured = NULL;
    const char *captured_domain = NULL;
    for (gsize i = 0; i < n_fields; i++) {
        if (g_strcmp0(fields[i].key, "MESSAGE") == 0 && fields[i].value) {
            const char *m = fields[i].value;
            captured = m;
            if (strstr(m, "win32 session dbus binary not found") ||
                strstr(m, "but sizes must be >= 0") ||
                strstr(m, "Baselines must be inside the widget size") ||
                strstr(m, "without a current allocation") ||
                strstr(m, "No IM module matching GTK_IM_MODULE="))
                return G_LOG_WRITER_HANDLED;
        }
        if (g_strcmp0(fields[i].key, "GLIB_DOMAIN") == 0 && fields[i].value)
            captured_domain = fields[i].value;
    }
    if (captured) {
        ns_dlog_level lvl = NS_DLOG_INFO;
        if (log_level & (G_LOG_LEVEL_ERROR | G_LOG_LEVEL_CRITICAL))
            lvl = NS_DLOG_ERROR;
        else if (log_level & G_LOG_LEVEL_WARNING)
            lvl = NS_DLOG_WARN;
        ns_debug_log_emit(lvl, captured_domain ? captured_domain : "glib",
                          "%s", captured);
    }
    return g_log_writer_default(log_level, fields, n_fields, user_data);
}

#ifdef G_OS_WIN32

__declspec(dllimport) HRESULT __stdcall
SetCurrentProcessExplicitAppUserModelID(PCWSTR AppID);

static void
ns_win32_set_app_id(void)
{
    (void)SetCurrentProcessExplicitAppUserModelID(L"Nordstjernen.Browser");
}

static void
ns_win32_use_fontconfig_backend(const char *dir)
{
#ifdef NS_HAVE_FONTCONFIG
    if (dir && !g_getenv("FONTCONFIG_FILE")) {
        char *conf = g_build_filename(dir, "etc", "fonts", "fonts.conf", NULL);
        if (g_file_test(conf, G_FILE_TEST_EXISTS))
            g_setenv("FONTCONFIG_FILE", conf, TRUE);
        g_free(conf);
    }
    if (dir && !g_getenv("FONTCONFIG_PATH")) {
        char *fonts = g_build_filename(dir, "etc", "fonts", NULL);
        if (g_file_test(fonts, G_FILE_TEST_IS_DIR))
            g_setenv("FONTCONFIG_PATH", fonts, TRUE);
        g_free(fonts);
    }
    if (!g_getenv("PANGOCAIRO_BACKEND"))
        g_setenv("PANGOCAIRO_BACKEND", "fc", TRUE);
#ifdef NS_USE_WEB_TEXT_LIB
    if (!g_getenv("NS_PANGOCAIRO_BACKEND"))
        g_setenv("NS_PANGOCAIRO_BACKEND", "fc", TRUE);
#endif
    FcInit();
#endif
}

static void
ns_win32_anchor_gtk_data(void)
{
    if (!g_self_exe) {
        ns_win32_use_fontconfig_backend(NULL);
        return;
    }
    char *dir = g_path_get_dirname(g_self_exe);
    if (!dir) {
        ns_win32_use_fontconfig_backend(NULL);
        return;
    }
    ns_win32_use_fontconfig_backend(dir);
    char *share_dir = g_build_filename(dir, "share", NULL);
    if (g_file_test(share_dir, G_FILE_TEST_IS_DIR)) {
        if (!g_getenv("GTK_DATA_PREFIX")) g_setenv("GTK_DATA_PREFIX", dir, TRUE);
        if (!g_getenv("GTK_EXE_PREFIX"))  g_setenv("GTK_EXE_PREFIX",  dir, TRUE);
        if (!g_getenv("XDG_DATA_DIRS"))   g_setenv("XDG_DATA_DIRS", share_dir, TRUE);
    }
    g_free(share_dir);
    if (!g_getenv("GDK_PIXBUF_MODULE_FILE")) {
        char *loaders = g_build_filename(dir,
            "lib", "gdk-pixbuf-2.0", "2.10.0", "loaders.cache", NULL);
        if (g_file_test(loaders, G_FILE_TEST_EXISTS))
            g_setenv("GDK_PIXBUF_MODULE_FILE", loaders, TRUE);
        g_free(loaders);
    }
    {
        char *ca = g_build_filename(dir,
            "etc", "ssl", "certs", "ca-bundle.crt", NULL);
        if (g_file_test(ca, G_FILE_TEST_EXISTS)) {
            if (!g_getenv("CURL_CA_BUNDLE")) g_setenv("CURL_CA_BUNDLE", ca, TRUE);
            if (!g_getenv("SSL_CERT_FILE"))  g_setenv("SSL_CERT_FILE",  ca, TRUE);
        }
        g_free(ca);
    }
    g_free(dir);
}

static gboolean
ns_win32_args_need_console(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (!argv[i]) continue;
        if (g_strcmp0(argv[i], "--headless")     == 0 ||
            g_strcmp0(argv[i], "--print-config") == 0 ||
            g_strcmp0(argv[i], "--version")      == 0 ||
            g_strcmp0(argv[i], "--help")         == 0 ||
            g_strcmp0(argv[i], "--wpt")          == 0 ||
            g_strcmp0(argv[i], "--wpt-batch")    == 0 ||
            g_str_has_prefix(argv[i], "--dump=") ||
            g_str_has_prefix(argv[i], "--export=") ||
            g_str_has_prefix(argv[i], "--url=")  ||
            g_str_has_prefix(argv[i], "--viewport=") ||
            g_str_has_prefix(argv[i], "--eval=") ||
            g_str_has_prefix(argv[i], "--inspect=") ||
            g_str_has_prefix(argv[i], "--inspect-at=") ||
            g_str_has_prefix(argv[i], "--wpt-timeout-ms=") ||
            g_str_has_prefix(argv[i], "--settle-ms="))
            return TRUE;
    }
    return FALSE;
}

static gboolean
ns_win32_fd_is_bound(int fd)
{
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    return h != NULL && h != INVALID_HANDLE_VALUE;
}

static void
ns_win32_attach_parent_console(void)
{
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) return;
    FILE *fp;
    if (!ns_win32_fd_is_bound(_fileno(stdout)))
        (void)freopen_s(&fp, "CONOUT$", "w", stdout);
    if (!ns_win32_fd_is_bound(_fileno(stderr)))
        (void)freopen_s(&fp, "CONOUT$", "w", stderr);
    if (!ns_win32_fd_is_bound(_fileno(stdin)))
        (void)freopen_s(&fp, "CONIN$",  "r", stdin);
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
}
#endif

#ifdef __APPLE__
static void
ns_macos_anchor_gtk_data(void)
{
    if (!g_self_exe) return;
    char *macos_dir = g_path_get_dirname(g_self_exe);
    if (!macos_dir) return;
    char *contents = g_path_get_dirname(macos_dir);
    g_free(macos_dir);
    if (!contents) return;
    char *res = g_build_filename(contents, "Resources", NULL);
    g_free(contents);

    char *schemas = g_build_filename(res, "share", "glib-2.0", "schemas", NULL);
    if (g_file_test(schemas, G_FILE_TEST_IS_DIR) &&
        !g_getenv("GSETTINGS_SCHEMA_DIR"))
        g_setenv("GSETTINGS_SCHEMA_DIR", schemas, TRUE);
    g_free(schemas);

    char *loaders = g_build_filename(res, "lib", "gdk-pixbuf-2.0",
                                     "2.10.0", "loaders", NULL);
    char *cache = g_build_filename(res, "lib", "gdk-pixbuf-2.0",
                                   "2.10.0", "loaders.cache", NULL);
    if (g_file_test(cache, G_FILE_TEST_EXISTS)) {
        if (!g_getenv("GDK_PIXBUF_MODULE_FILE"))
            g_setenv("GDK_PIXBUF_MODULE_FILE", cache, TRUE);
        if (!g_getenv("GDK_PIXBUF_MODULEDIR"))
            g_setenv("GDK_PIXBUF_MODULEDIR", loaders, TRUE);
    }
    g_free(cache);
    g_free(loaders);

    char *ca = g_build_filename(res, "etc", "ssl", "certs",
                                "ca-bundle.crt", NULL);
    if (g_file_test(ca, G_FILE_TEST_EXISTS)) {
        if (!g_getenv("CURL_CA_BUNDLE")) g_setenv("CURL_CA_BUNDLE", ca, TRUE);
        if (!g_getenv("SSL_CERT_FILE"))  g_setenv("SSL_CERT_FILE",  ca, TRUE);
    }
    g_free(ca);

    char *fonts = g_build_filename(res, "etc", "fonts", NULL);
    char *fonts_conf = g_build_filename(fonts, "fonts.conf", NULL);
    if (g_file_test(fonts_conf, G_FILE_TEST_EXISTS)) {
        if (!g_getenv("FONTCONFIG_FILE"))
            g_setenv("FONTCONFIG_FILE", fonts_conf, TRUE);
        if (!g_getenv("FONTCONFIG_PATH"))
            g_setenv("FONTCONFIG_PATH", fonts, TRUE);
    }
    g_free(fonts_conf);
    g_free(fonts);

    g_free(res);
}
#endif

#ifdef __linux__
static gboolean
ns_linux_has_gpu_render_node(void)
{
    GDir *dir = g_dir_open("/dev/dri", 0, NULL);
    if (!dir) return FALSE;
    const char *name;
    gboolean found = FALSE;
    while ((name = g_dir_read_name(dir))) {
        if (g_str_has_prefix(name, "renderD") || g_str_has_prefix(name, "card")) {
            found = TRUE;
            break;
        }
    }
    g_dir_close(dir);
    return found;
}
#endif

#ifdef __APPLE__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static gboolean
ns_macos_has_only_software_gl(void)
{
    CGOpenGLDisplayMask mask = CGDisplayIDToOpenGLDisplayMask(CGMainDisplayID());
    if (!mask) return FALSE;
    CGLRendererInfoObj info;
    GLint count = 0;
    if (CGLQueryRendererInfo(mask, &info, &count) != kCGLNoError)
        return FALSE;
    gboolean software_only = count > 0;
    for (GLint i = 0; i < count; i++) {
        GLint accelerated;
        if (CGLDescribeRenderer(info, i, kCGLRPAccelerated, &accelerated) !=
            kCGLNoError || accelerated) {
            software_only = FALSE;
            break;
        }
    }
    CGLDestroyRendererInfo(info);
    return software_only;
}
#pragma clang diagnostic pop
#endif

static void
ns_apply_gsk_renderer(const char *pref)
{
    if (g_getenv("GSK_RENDERER")) return;
    if (!pref || !*pref ||
        g_ascii_strcasecmp(pref, "auto")    == 0 ||
        g_ascii_strcasecmp(pref, "default") == 0 ||
        g_ascii_strcasecmp(pref, "system")  == 0) {
#ifdef __linux__
        if (!ns_linux_has_gpu_render_node()) {
            g_setenv("GSK_RENDERER", "cairo", TRUE);
            g_message("no GPU detected; using the software (cairo) renderer");
        } else if (ns_gl_probe_toolkit_gl() == NS_GL_TOOLKIT_INCAPABLE) {
            g_setenv("GSK_RENDERER", "cairo", TRUE);
            const char *disabled = g_getenv("GDK_DISABLE");
            char *with_gl = disabled && *disabled
                ? g_strconcat(disabled, ",gl", NULL) : g_strdup("gl");
            g_setenv("GDK_DISABLE", with_gl, TRUE);
            g_free(with_gl);
            g_message("the GPU offers neither OpenGL ES 3.0 nor OpenGL 3.3; "
                      "using the software (cairo) renderer");
        }
#elif defined(__APPLE__)
        if (ns_macos_has_only_software_gl()) {
            g_setenv("GSK_RENDERER", "cairo", TRUE);
            g_message("no accelerated OpenGL renderer; using the software (cairo) renderer");
        }
#endif
        return;
    }
    static const char *const known[] = {
        "gl", "ngl", "opengl", "vulkan", "cairo", "help",
    };
    for (gsize i = 0; i < G_N_ELEMENTS(known); i++) {
        if (g_ascii_strcasecmp(pref, known[i]) == 0) {
            g_setenv("GSK_RENDERER", known[i], TRUE);
            return;
        }
    }
    g_warning("ignoring unknown gsk_renderer '%s' "
              "(expected one of: auto, gl, ngl, vulkan, cairo)", pref);
}

#if defined(NS_HAVE_WAYLAND_CLIENT) && defined(GDK_WINDOWING_WAYLAND) && \
    defined(GDK_WINDOWING_X11)
static void
note_linux_dmabuf_global(void *data, struct wl_registry *registry,
                         uint32_t name, const char *interface,
                         uint32_t version)
{
    (void)registry;
    (void)name;
    if (strcmp(interface, "zwp_linux_dmabuf_v1") == 0)
        *(uint32_t *)data = version;
}

static void
ignore_global_remove(void *data, struct wl_registry *registry, uint32_t name)
{
    (void)data;
    (void)registry;
    (void)name;
}

static uint32_t
wayland_linux_dmabuf_version(void)
{
    static const struct wl_registry_listener listener = {
        note_linux_dmabuf_global,
        ignore_global_remove,
    };
    struct wl_display *display = wl_display_connect(NULL);
    if (!display) return 0;
    uint32_t version = 0;
    struct wl_registry *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &listener, &version);
    wl_display_roundtrip(display);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    return version;
}
#endif

static void
ns_avoid_gtk_linux_dmabuf_v6_crash(void)
{
#if defined(NS_HAVE_WAYLAND_CLIENT) && defined(GDK_WINDOWING_WAYLAND) && \
    defined(GDK_WINDOWING_X11)
    if (gtk_get_major_version() != 4 || gtk_get_minor_version() < 15 ||
        gtk_get_minor_version() >= 20)
        return;
    if (g_getenv("GDK_BACKEND") || g_getenv("WAYLAND_SOCKET") ||
        !g_getenv("WAYLAND_DISPLAY") || !g_getenv("DISPLAY"))
        return;
    uint32_t version = wayland_linux_dmabuf_version();
    if (version < 6) return;
    gdk_set_allowed_backends("x11");
    g_message("GTK %u.%u crashes on linux-dmabuf v%u from this Wayland "
              "compositor (fixed in GTK 4.20); using X11 through XWayland",
              gtk_get_major_version(), gtk_get_minor_version(), version);
#endif
}

static gboolean
ns_proc_mode_wanted(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (g_strcmp0(a, "--headless") == 0 ||
            g_strcmp0(a, "--print-config") == 0 ||
            g_strcmp0(a, "--wpt") == 0 ||
            g_strcmp0(a, "--wpt-batch") == 0 ||
            g_str_has_prefix(a, "--dump=") ||
            g_str_has_prefix(a, "--export=") ||
            g_str_has_prefix(a, "--eval=") ||
            g_str_has_prefix(a, "--inspect=") ||
            g_str_has_prefix(a, "--inspect-at=") ||
            g_str_has_prefix(a, "--act="))
            return FALSE;
    }
    return TRUE;
}

static gboolean
ns_print_config_wanted(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)
        if (g_strcmp0(argv[i], "--print-config") == 0)
            return TRUE;
    return FALSE;
}

static int
ns_run_headless_host(int argc, char **argv)
{
    char *renderer = ns_proc_renderer_path();
    GPtrArray *args = g_ptr_array_new();
    g_ptr_array_add(args, renderer);
    g_ptr_array_add(args, (gpointer)NS_PROC_HEADLESS_FLAG);
    for (int i = 1; i < argc; i++)
        g_ptr_array_add(args, argv[i]);
    g_ptr_array_add(args, NULL);
    fflush(NULL);
    GError *err = NULL;
    GSubprocess *proc = g_subprocess_newv(
        (const char *const *)args->pdata, G_SUBPROCESS_FLAGS_STDIN_INHERIT,
        &err);
    int rc = 1;
    if (proc && g_subprocess_wait(proc, NULL, &err))
        rc = g_subprocess_get_if_exited(proc)
             ? g_subprocess_get_exit_status(proc) : 1;
    if (err) {
        g_printerr("nordstjernen: could not run %s: %s\n", renderer,
                   err->message);
        g_error_free(err);
    }
    g_clear_object(&proc);
    g_ptr_array_free(args, TRUE);
    g_free(renderer);
    return rc;
}

static gboolean
ns_parse_dimension(const char *text, int *out)
{
    char *end = NULL;
    gint64 n = g_ascii_strtoll(text, &end, 10);
    if (end == text || n <= 0 || n >= 100000) return FALSE;
    *out = (int)n;
    return *end == '\0' || *end == 'x' || *end == 'X';
}

static int
ns_run_webdriver_if_wanted(int argc, char **argv)
{
    ns_webdriver_opts opts = {
        .port = -1,
        .settle_ms = 200,
    };
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (g_strcmp0(a, "--webdriver") == 0) {
            opts.port = NS_WEBDRIVER_DEFAULT_PORT;
        } else if (g_str_has_prefix(a, "--webdriver=")) {
            char *end = NULL;
            gint64 n = g_ascii_strtoll(a + 12, &end, 10);
            if (end == a + 12 || *end != '\0' || n < 0 || n > 65535) {
                g_printerr("nordstjernen: --webdriver wants a port 0-65535, "
                           "got '%s'\n", a + 12);
                return 2;
            }
            opts.port = (int)n;
        } else if (g_str_has_prefix(a, "--viewport=")) {
            const char *spec = a + 11;
            if (ns_parse_dimension(spec, &opts.viewport_width)) {
                const char *x = strpbrk(spec, "xX");
                if (x) ns_parse_dimension(x + 1, &opts.viewport_height);
            }
        } else if (g_str_has_prefix(a, "--settle-ms=")) {
            char *end = NULL;
            gint64 n = g_ascii_strtoll(a + 12, &end, 10);
            if (end != a + 12 && *end == '\0' && n >= 0 && n < 600000)
                opts.settle_ms = (int)n;
        } else if (g_strcmp0(a, "--debug") == 0 || g_str_has_prefix(a, "--debug=")) {
            opts.log = TRUE;
        }
    }
    if (opts.port < 0) return -1;
    g_setenv("NS_CONFIG_VIA_PARENT", "1", TRUE);
    return ns_webdriver_run(&opts);
}

static int
ns_run_mcp(int argc, char **argv)
{
    NsMcpOptions options = { 0 };
    for (int i = 1; i < argc; i++) {
        if (g_strcmp0(argv[i], "--headless") == 0) {
            options.headless = TRUE;
        } else if (g_str_has_prefix(argv[i], "--viewport=")) {
            const char *spec = argv[i] + 11;
            const char *x = strpbrk(spec, "xX");
            if (ns_parse_dimension(spec, &options.viewport_width) && x)
                ns_parse_dimension(x + 1, &options.viewport_height);
        }
    }
    if (options.headless)
        g_setenv("NS_CONFIG_VIA_PARENT", "1", TRUE);
    return ns_mcp_run(g_self_exe, &options);
}

static void
ns_start_agent_if_wanted(int argc, char **argv)
{
    gboolean wanted = FALSE;
    for (int i = 1; i < argc; i++)
        wanted = wanted || g_strcmp0(argv[i], NS_AGENT_ENABLE_FLAG) == 0;
    if (!wanted)
        return;
#ifdef NS_HAVE_AGENT
    const ns_config *cfg = ns_config_get();
    if (cfg && cfg->private_mode)
        g_printerr("nordstjernen: " NS_AGENT_ENABLE_FLAG " ignored "
                   "(the agent stays out of private mode)\n");
    else
        ns_agent_broker_start(g_self_exe);
#else
    g_printerr("nordstjernen: " NS_AGENT_ENABLE_FLAG " ignored "
               "(built without the agent panel)\n");
#endif
}

static gboolean
ns_single_process_wanted(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)
        if (g_strcmp0(argv[i], "--single-process") == 0)
            return TRUE;
    const char *env = g_getenv(NS_PROC_SINGLE_PROCESS_ENV);
    return env && *env && g_strcmp0(env, "0") != 0;
}

static int
ns_print_version_or_help(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (g_strcmp0(argv[i], "--version") == 0) {
            printf("Nordstjernen Web Browser %s\n", NS_VERSION);
            return 0;
        }
        if (g_strcmp0(argv[i], "--help") == 0 || g_strcmp0(argv[i], "-h") == 0) {
            fputs("Usage: nordstjernen [OPTION...] [URL]\n"
                  "\n"
                  "  --private              open a private window\n"
                  "  --kiosk                open a window with no browser controls\n"
                  "  --window-size=WxH      initial window size\n"
                  "  --single-process       one tab and one renderer process\n"
                  "  --proxy=URL            send traffic through this proxy\n"
                  "  --enable-webgpu        allow WebGPU even when Settings turns it off\n"
                  "  --enable-agent         offer the agent panel, which works with your own\n"
                  "                         Claude Code or Codex (off without this option)\n"
                  "  --remote-control       let the MCP server drive this window\n"
                  "  --mcp                  run the MCP server over stdio\n"
                  "  --mcp --headless       the same, without a window and with an\n"
                  "                         empty private profile\n"
                  "  --webdriver[=PORT]     serve W3C WebDriver on 127.0.0.1 (port 4444)\n"
                  "  --print-config         print the effective configuration and exit\n"
                  "  --headless             load URL without a window\n"
                  "  --dump=text|dom|layout|png:FILE|pdf:FILE|print:FILE\n"
                  "                         what a headless run writes (default text)\n"
                  "                         pdf: one page as tall as the document\n"
                  "                         print: paged PDF, A4 unless @page says otherwise\n"
                  "  --export=pdf:FILE      save the page as a paged PDF with links\n"
                  "                         (A4 unless @page says otherwise)\n"
                  "  --eval=SCRIPT          headless: run SCRIPT in the page, print its result\n"
                  "  --viewport=W[xH]       headless viewport size (default 1000 wide;\n"
                  "                         print: the sheet's content width)\n"
                  "  --version              print the version and exit\n"
                  "  --help                 print this help and exit\n",
                  stdout);
            return 0;
        }
    }
    return -1;
}

static void
ns_add_gtk_cache_writable_dir(void)
{
    g_autofree char *dir =
        g_build_filename(g_get_user_cache_dir(), "gtk-4.0", NULL);
    if (g_mkdir_with_parents(dir, 0700) == 0)
        ns_security_add_writable_dir(dir);
}

static gboolean
ns_private_mode_wanted(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)
        if (g_strcmp0(argv[i], "--private") == 0)
            return TRUE;
    return FALSE;
}

static int
ns_run_proc_gui(int argc, char **argv, const char *url,
                const char *gsk_renderer_override, gboolean private_mode)
{
    (void)argc; (void)argv;
    const ns_config *cfg = ns_config_get();
    ns_apply_gsk_renderer(gsk_renderer_override ? gsk_renderer_override
                          : (cfg ? cfg->gsk_renderer : NULL));
    ns_avoid_gtk_linux_dmabuf_v6_crash();
    const char *start = url;
    if (!start || !*start)
        start = (cfg && cfg->home_url && *cfg->home_url) ? cfg->home_url
                                                         : "about:start";
    char *file_url = NULL;
    if (!strstr(start, "://") && !g_str_has_prefix(start, "about:") &&
        !g_str_has_prefix(start, "data:") &&
        g_file_test(start, G_FILE_TEST_EXISTS)) {
        char *abs_path = g_canonicalize_filename(start, NULL);
        file_url = g_filename_to_uri(abs_path, NULL, NULL);
        g_free(abs_path);
        if (file_url) start = file_url;
    }
    int status = ns_procapp_run(start, private_mode);
    g_free(file_url);
    g_free(g_self_exe);
    g_self_exe = NULL;
    ns_config_shutdown();
    return status;
}

int
main(int argc, char **argv)
{
#ifdef G_OS_WIN32
    if (ns_win32_args_need_console(argc, argv))
        ns_win32_attach_parent_console();
#endif
    int info_rc = ns_print_version_or_help(argc, argv);
    if (info_rc >= 0) return info_rc;
    if (!ns_security_refuse_root()) return 77;
    if (!ns_security_require_landlock()) return 78;
    init_self_exe(argc > 0 ? argv[0] : NULL);
    for (int i = 1; i < argc; i++)
        if (g_strcmp0(argv[i], NS_AGENT_BROKER_FLAG) == 0)
            return ns_agent_broker_main(g_self_exe);
    ns_i18n_init(g_self_exe);
    if (ns_private_mode_wanted(argc, argv))
        g_setenv("NS_PRIVATE", "1", TRUE);
    ns_config_init();
    for (int i = 1; i < argc; i++) {
        if (g_strcmp0(argv[i], "--mcp") == 0) {
            int rc = ns_run_mcp(argc, argv);
            ns_config_shutdown();
            return rc;
        }
    }
    for (int i = 1; i < argc; i++) {
        if (g_strcmp0(argv[i], "--enable-webgpu") == 0) {
#ifdef ND_HAVE_WEBGPU
            g_setenv("NS_WEBGPU_ALLOW", "1", TRUE);
#else
            g_printerr("nordstjernen: --enable-webgpu ignored "
                       "(built without WebGPU support)\n");
#endif
        }
    }

#ifdef G_OS_WIN32
    ns_win32_anchor_gtk_data();
#endif
#ifdef __APPLE__
    ns_macos_anchor_gtk_data();
#endif
    int webdriver_rc = ns_run_webdriver_if_wanted(argc, argv);
    if (webdriver_rc >= 0) {
        g_free(g_self_exe);
        g_self_exe = NULL;
        ns_config_shutdown();
        return webdriver_rc;
    }
    gboolean proc_mode = ns_proc_mode_wanted(argc, argv);
    if (!proc_mode && !ns_print_config_wanted(argc, argv)) {
        int rc = ns_run_headless_host(argc, argv);
        g_free(g_self_exe);
        g_self_exe = NULL;
        ns_config_shutdown();
        return rc;
    }

    if (proc_mode) {
        const char *appimage = g_getenv("APPIMAGE");
        g_setenv("NS_CONFIG_VIA_PARENT", "1", TRUE);
        if (g_self_exe)
            g_setenv("NS_BROWSER_EXE",
                     appimage && *appimage ? appimage : g_self_exe, TRUE);
    }
    ns_security_win32_mitigations_init(proc_mode);
    ns_add_gtk_cache_writable_dir();

    gboolean single_process = proc_mode &&
                              ns_single_process_wanted(argc, argv);
    if (single_process)
        ns_proc_single_tab_enable();

    if (proc_mode) {
        ns_start_agent_if_wanted(argc, argv);
        ns_security_add_writable_dir("/dev/shm");
        char *rpath = ns_proc_renderer_path();
        if (rpath) {
            char *rdir = g_path_get_dirname(rpath);
            if (rdir) {
                ns_security_add_exec_dir(rdir);
                g_free(rdir);
            }
            g_free(rpath);
        }
        ns_security_allow_gpu_devices();
        ns_security_sandbox_init(g_self_exe);
    } else {
        ns_security_sandbox_init(g_self_exe);
    }
    ns_thread_dump_install_signal("nordstjernen");
    ns_debug_log_init();
    g_log_set_writer_func(ns_log_writer, NULL, NULL);
#ifdef G_OS_WIN32
    ns_win32_set_app_id();
#endif

    const char *gsk_renderer_override = NULL;
    gboolean private_window = FALSE;
    const char *startup_url = NULL;
    for (int i = 1; i < argc; i++) {
        if (g_str_has_prefix(argv[i], "--proxy=")) {
            const char *pxy = argv[i] + 8;
            if (*pxy) {
                g_setenv("NS_HTTP_PROXY", pxy, TRUE);
                g_setenv("NS_HTTPS_PROXY", pxy, TRUE);
            }
        } else if (g_str_has_prefix(argv[i], "--gsk-renderer=")) {
            gsk_renderer_override = argv[i] + 15;
        } else if (g_strcmp0(argv[i], "--private") == 0) {
            private_window = TRUE;
        } else if (g_strcmp0(argv[i], "--kiosk") == 0) {
            ns_procapp_set_chromeless(TRUE);
        } else if (g_strcmp0(argv[i], "--remote-control") == 0) {
            ns_remote_control_request();
        } else if (g_str_has_prefix(argv[i], "--window-size=")) {
            char *end = NULL;
            gint64 w = g_ascii_strtoll(argv[i] + 14, &end, 10);
            if (end != argv[i] + 14 && (*end == 'x' || *end == 'X') &&
                w > 0 && w < 100000) {
                const char *hs = end + 1;
                gint64 h = g_ascii_strtoll(hs, &end, 10);
                if (end != hs && *end == '\0' && h > 0 && h < 100000)
                    ns_procapp_set_window_size((int)w, (int)h);
            }
        } else if (g_strcmp0(argv[i], "--print-config") == 0) {
            char *dump = ns_config_dump();
            fputs(dump, stdout);
            g_free(dump);
            ns_config_shutdown();
            return 0;
        } else if (g_str_has_prefix(argv[i], "--url=")) {
            startup_url = argv[i] + 6;
        } else if (argv[i][0] != '-' && !startup_url) {
            startup_url = argv[i];
        }
    }

    if (proc_mode)
        return ns_run_proc_gui(argc, argv, startup_url, gsk_renderer_override,
                               private_window);
    ns_config_shutdown();
    return 0;
}
