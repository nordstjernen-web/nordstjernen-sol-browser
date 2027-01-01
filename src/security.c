/* Nordstjernen — refuse privileged startup + Linux Landlock + seccomp sandbox.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#define _GNU_SOURCE 1
#include "security.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "config.h"

#ifndef G_OS_WIN32
#include <errno.h>
#include <fcntl.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#ifdef __linux__
#include <sys/random.h>
#include <linux/landlock.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#ifdef NS_HAVE_SECCOMP
#include <seccomp.h>
#include <sched.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <linux/netlink.h>
#endif
#endif

#if defined(__APPLE__) || defined(__FreeBSD__) || \
    defined(__NetBSD__) || defined(__DragonFly__)
#include <sys/random.h>
#endif

#if defined(__APPLE__) || defined(__linux__)
#include <sys/xattr.h>
#endif

#ifdef __GLIBC__
#include <malloc.h>
#endif

#ifdef G_OS_WIN32
#include <windows.h>
#include <bcrypt.h>
#endif

#if defined(__linux__) || defined(__APPLE__)
static gboolean ns_runtime_dir_writable = TRUE;
static gboolean ns_config_dir_writable = TRUE;
#endif
#ifdef __linux__
static gboolean ns_landlock_scope_abstract_sockets;
#endif

static ns_security_status ns_status = { .landlock_abi = -1 };
#ifdef __APPLE__
static gboolean ns_process_exec_denied;
#endif

void
ns_security_deny_process_exec(void)
{
#ifdef __APPLE__
    ns_process_exec_denied = TRUE;
#endif
}

void
ns_security_landlock_scope_abstract_sockets(void)
{
#ifdef __linux__
    ns_landlock_scope_abstract_sockets = TRUE;
#endif
}

static gboolean ns_capture_devices_allowed = TRUE;

void
ns_security_deny_capture_devices(void)
{
    ns_capture_devices_allowed = FALSE;
}

gboolean
ns_security_capture_devices_allowed(void)
{
    return ns_capture_devices_allowed;
}

void
ns_security_config_dir_read_only(void)
{
#if defined(__linux__) || defined(__APPLE__)
    ns_config_dir_writable = FALSE;
#endif
}

void
ns_security_runtime_dir_read_only(void)
{
#if defined(__linux__) || defined(__APPLE__)
    ns_runtime_dir_writable = FALSE;
#endif
}

gboolean
ns_security_env_flag(const char *name)
{
    const char *v = g_getenv(name);
    if (!v) return FALSE;
    while (*v == ' ' || *v == '\t') v++;
    return *v && g_strcmp0(v, "0") != 0 &&
           g_ascii_strcasecmp(v, "false") != 0 &&
           g_ascii_strcasecmp(v, "no") != 0 &&
           g_ascii_strcasecmp(v, "off") != 0;
}

gboolean
ns_security_csprng_fill(void *buf, gsize len)
{
    if (!buf || len == 0) return TRUE;
#if defined(G_OS_WIN32)
    if (BCryptGenRandom(NULL, (PUCHAR)buf, (ULONG)len,
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0)
        return TRUE;
#elif defined(__linux__)
    gsize off = 0;
    while (off < len) {
        ssize_t n = getrandom((char *)buf + off, len - off, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        off += (gsize)n;
    }
    if (off == len) return TRUE;
#elif defined(__APPLE__) || defined(__FreeBSD__) || \
      defined(__NetBSD__) || defined(__DragonFly__)
    gsize off = 0;
    while (off < len) {
        gsize take = len - off;
        if (take > 256) take = 256;
        if (getentropy((char *)buf + off, take) != 0) break;
        off += take;
    }
    if (off == len) return TRUE;
#endif
#ifndef G_OS_WIN32
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return FALSE;
    gsize got = 0;
    while (got < len) {
        ssize_t n = read(fd, (char *)buf + got, len - got);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            break;
        }
        got += (gsize)n;
    }
    close(fd);
    return got == len;
#else
    return FALSE;
#endif
}

static gboolean
ns_sri_digest_equal_b64(GChecksumType type,
                        const char *want_b64, gsize want_len,
                        const void *body, gsize body_len)
{
    GChecksum *cs = g_checksum_new(type);
    g_checksum_update(cs, (const guchar *)body, (gssize)body_len);
    guint8 raw[64];
    gsize  raw_len = sizeof raw;
    g_checksum_get_digest(cs, raw, &raw_len);
    g_checksum_free(cs);
    g_autofree char *got = g_base64_encode(raw, raw_len);
    if (!got) return FALSE;
    gsize got_len = strlen(got);
    if (got_len != want_len) return FALSE;
    return memcmp(got, want_b64, want_len) == 0;
}

gboolean
ns_security_sri_check(const char *integrity_attr,
                      const void *body, gsize body_len)
{
    if (!integrity_attr || !*integrity_attr) return TRUE;
    if (!body && body_len) return FALSE;

    int strongest = 0;
    g_auto(GStrv) tokens = g_strsplit_set(integrity_attr, " \t\r\n", -1);
    for (int i = 0; tokens[i]; i++) {
        const char *t = tokens[i];
        if (g_str_has_prefix(t, "sha256-") && strongest < 256) strongest = 256;
        else if (g_str_has_prefix(t, "sha384-") && strongest < 384) strongest = 384;
        else if (g_str_has_prefix(t, "sha512-") && strongest < 512) strongest = 512;
    }
    if (strongest == 0) return TRUE;

    GChecksumType ctype = G_CHECKSUM_SHA256;
    const char *prefix = "sha256-";
    if (strongest == 384) { ctype = G_CHECKSUM_SHA384; prefix = "sha384-"; }
    else if (strongest == 512) { ctype = G_CHECKSUM_SHA512; prefix = "sha512-"; }
    gsize prefix_len = strlen(prefix);

    for (int i = 0; tokens[i]; i++) {
        const char *t = tokens[i];
        if (!g_str_has_prefix(t, prefix)) continue;
        const char *b64 = t + prefix_len;
        const char *qmark = strchr(b64, '?');
        gsize b64_len = qmark ? (gsize)(qmark - b64) : strlen(b64);
        if (b64_len == 0) continue;
        if (ns_sri_digest_equal_b64(ctype, b64, b64_len, body, body_len))
            return TRUE;
    }
    return FALSE;
}

#ifdef NS_HAVE_SECCOMP
#define NS_SECCOMP_FILTER_ARGS 1
#endif
#if defined(NS_HAVE_SECCOMP) && (defined(__x86_64__) || defined(__aarch64__) || \
    (defined(__riscv) && __riscv_xlen == 64) || defined(__loongarch__))
#define NS_SECCOMP_CLONE_FLAGS_ARG0 1
#endif

#ifdef NS_SECCOMP_FILTER_ARGS
static gboolean ns_seccomp_unix_sockets = TRUE;
static gboolean ns_seccomp_sysv_ipc_denied;
static gboolean ns_seccomp_exec_memory_denied;
static gboolean ns_seccomp_memfd_denied;
static gboolean ns_seccomp_inotify_xattr_denied;
#endif

void
ns_security_seccomp_deny_exec_memory(void)
{
#ifdef NS_SECCOMP_FILTER_ARGS
    ns_seccomp_exec_memory_denied = TRUE;
#endif
}

void
ns_security_seccomp_deny_memfd(void)
{
#ifdef NS_SECCOMP_FILTER_ARGS
    ns_seccomp_memfd_denied = TRUE;
#endif
}

void
ns_security_seccomp_deny_inotify_xattr(void)
{
#ifdef NS_SECCOMP_FILTER_ARGS
    ns_seccomp_inotify_xattr_denied = TRUE;
#endif
}

void
ns_security_seccomp_deny_sysv_ipc(void)
{
#ifdef NS_SECCOMP_FILTER_ARGS
    ns_seccomp_sysv_ipc_denied = TRUE;
#endif
}

void
ns_security_seccomp_deny_unix_sockets(void)
{
#ifdef NS_SECCOMP_FILTER_ARGS
    ns_seccomp_unix_sockets = FALSE;
#endif
}

static GPtrArray *ns_extra_writable_dirs = NULL;
static GPtrArray *ns_extra_exec_dirs = NULL;
#ifdef __linux__
static gboolean ns_gpu_devices_allowed = FALSE;
#endif

void
ns_security_allow_gpu_devices(void)
{
#ifdef __linux__
    ns_gpu_devices_allowed = TRUE;
#endif
}

void
ns_security_add_writable_dir(const char *dir)
{
    if (!dir || !*dir) return;
    if (!ns_extra_writable_dirs)
        ns_extra_writable_dirs = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(ns_extra_writable_dirs, g_strdup(dir));
}

void
ns_security_add_exec_dir(const char *dir)
{
    if (!dir || !*dir) return;
    if (!ns_extra_exec_dirs)
        ns_extra_exec_dirs = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(ns_extra_exec_dirs, g_strdup(dir));
}

#ifdef __linux__

#ifndef LANDLOCK_ACCESS_FS_REFER
#define LANDLOCK_ACCESS_FS_REFER (1ULL << 13)
#endif

#ifndef LANDLOCK_ACCESS_FS_TRUNCATE
#define LANDLOCK_ACCESS_FS_TRUNCATE (1ULL << 14)
#endif

#ifndef LANDLOCK_RESTRICT_SELF_TSYNC
#define LANDLOCK_RESTRICT_SELF_TSYNC (1U << 3)
#endif

static int
ns_security_thread_count(void)
{
    GDir *d = g_dir_open("/proc/self/task", 0, NULL);
    if (!d) return 0;
    int n = 0;
    while (g_dir_read_name(d)) n++;
    g_dir_close(d);
    return n;
}

#ifndef LANDLOCK_CREATE_RULESET_VERSION
#define LANDLOCK_CREATE_RULESET_VERSION (1U << 0)
#endif
#ifndef LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET
#define LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET (1ULL << 0)
#endif
#ifndef LANDLOCK_SCOPE_SIGNAL
#define LANDLOCK_SCOPE_SIGNAL (1ULL << 1)
#endif

struct ns_landlock_ruleset_attr {
    guint64 handled_access_fs;
    guint64 handled_access_net;
    guint64 scoped;
};

static int
landlock_create_ruleset_(const void *attr, size_t size, guint32 flags)
{
    return (int)syscall(SYS_landlock_create_ruleset, attr, size, flags);
}

static int
landlock_add_rule_(int ruleset_fd, enum landlock_rule_type type,
                   const void *rule_attr, guint32 flags)
{
    return (int)syscall(SYS_landlock_add_rule, ruleset_fd, type,
                        rule_attr, flags);
}

static int
landlock_restrict_self_(int ruleset_fd, guint32 flags)
{
    return (int)syscall(SYS_landlock_restrict_self, ruleset_fd, flags);
}

static void
add_path_fd(int rfd, guint64 allowed, int pfd)
{
    struct landlock_path_beneath_attr pb = {
        .allowed_access = allowed,
        .parent_fd      = pfd,
    };
    (void)landlock_add_rule_(rfd, LANDLOCK_RULE_PATH_BENEATH, &pb, 0);
    close(pfd);
}

static void
add_owned_dir(int rfd, guint64 allowed, const char *path)
{
    int pfd = open(path, O_PATH | O_NOFOLLOW | O_DIRECTORY | O_CLOEXEC);
    if (pfd >= 0) add_path_fd(rfd, allowed, pfd);
}

static void
add_path_rw(int rfd, guint64 allowed, const char *path)
{
    if (!path) return;
    int pfd = open(path, O_PATH | O_CLOEXEC);
    if (pfd >= 0) add_path_fd(rfd, allowed, pfd);
}

static void
add_regular_file_read(int rfd, const char *path)
{
    int pfd = open(path, O_PATH | O_CLOEXEC);
    if (pfd < 0) return;
    struct stat st;
    if (fstat(pfd, &st) == 0 && S_ISREG(st.st_mode)) {
        struct landlock_path_beneath_attr pb = {
            .allowed_access = LANDLOCK_ACCESS_FS_READ_FILE,
            .parent_fd      = pfd,
        };
        (void)landlock_add_rule_(rfd, LANDLOCK_RULE_PATH_BENEATH, &pb, 0);
    }
    close(pfd);
}

static void
add_gpu_devices(int rfd, guint64 fs_read)
{
    guint64 fs_dev = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE;
    add_path_rw(rfd, fs_read | LANDLOCK_ACCESS_FS_WRITE_FILE, "/dev/dri");
    GDir *dev = g_dir_open("/dev", 0, NULL);
    if (!dev) return;
    const char *name;
    while ((name = g_dir_read_name(dev))) {
        if (!g_str_has_prefix(name, "nvidia")) continue;
        g_autofree char *path = g_build_filename("/dev", name, NULL);
        gboolean is_dir = g_file_test(path, G_FILE_TEST_IS_DIR);
        add_path_rw(rfd, is_dir ? fs_read | LANDLOCK_ACCESS_FS_WRITE_FILE : fs_dev,
                    path);
    }
    g_dir_close(dev);
}

static int
ns_security_landlock_abi(void)
{
    int abi = landlock_create_ruleset_(NULL, 0, LANDLOCK_CREATE_RULESET_VERSION);
    return abi > 0 ? abi : -1;
}

#ifndef __ANDROID__
static gboolean
ns_landlock_errno_means_missing(int err)
{
    return err == ENOSYS || err == EOPNOTSUPP;
}

static void
ns_landlock_refusal_message(int err)
{
    if (!ns_landlock_errno_means_missing(err)) {
        g_printerr("nordstjernen: refusing to run: the Landlock filesystem "
                   "sandbox could not be enforced: %s.\n", g_strerror(err));
        return;
    }
    g_printerr("nordstjernen: refusing to run: the Landlock filesystem "
               "sandbox is missing and NS_REQUIRE_SANDBOX is set.\n");
}

static void
ns_landlock_missing_warning(int err)
{
    g_printerr(
        "nordstjernen: warning: the Landlock filesystem sandbox is %s.\n"
        "  Web content runs without filesystem confinement; the seccomp\n"
        "  syscall filter still applies. Landlock needs Linux 5.13 or newer.\n"
        "  %s\n"
        "  The active security modules are listed in /sys/kernel/security/lsm.\n",
        err == EOPNOTSUPP ? "disabled in this kernel"
                          : "not supported by this kernel",
        err == EOPNOTSUPP
            ? "Add \"landlock\" to the lsm= kernel boot parameter."
            : "Use a kernel built with CONFIG_SECURITY_LANDLOCK=y and with\n"
              "  \"landlock\" in its lsm= boot parameter.");
}
#endif

gboolean
ns_security_require_landlock(void)
{
#ifdef __ANDROID__
    return TRUE;
#else
    if (ns_security_env_flag("NS_NO_SANDBOX")) {
        g_warning("nordstjernen: NS_NO_SANDBOX is set; running without the "
                  "Landlock filesystem sandbox");
        return TRUE;
    }
    if (ns_security_landlock_abi() > 0) return TRUE;
    int err = errno;
    if (!ns_landlock_errno_means_missing(err) ||
        ns_security_env_flag("NS_REQUIRE_SANDBOX")) {
        ns_landlock_refusal_message(err);
        return FALSE;
    }
    ns_status.landlock_missing = TRUE;
    ns_landlock_missing_warning(err);
    return TRUE;
#endif
}

gboolean
ns_security_landlock_missing(void)
{
    return ns_status.landlock_missing;
}

static void
add_user_subdirs(int rfd, guint64 access, const char *root,
                 const char *const *subdirs)
{
    for (gsize i = 0; subdirs[i]; i++) {
        g_autofree char *p = g_build_filename(root, subdirs[i], NULL);
        if (g_file_test(p, G_FILE_TEST_EXISTS))
            add_path_rw(rfd, access, p);
    }
}

static void
add_user_dirs(int rfd, guint64 fs_read)
{
    static const char *const home_subdirs[] = { ".fonts", NULL };
    add_user_subdirs(rfd, fs_read, g_get_home_dir(), home_subdirs);
    if (ns_config_dir_writable) {
        add_path_rw(rfd, fs_read, g_get_user_config_dir());
        add_path_rw(rfd, fs_read, g_get_user_data_dir());
        add_path_rw(rfd, fs_read, g_get_user_cache_dir());
        return;
    }
    static const char *const config_subdirs[] = {
        "fontconfig", "vulkan", "enchant", "gstreamer-1.0", NULL,
    };
    static const char *const data_subdirs[] = {
        "fonts", "vulkan", "gstreamer-1.0", "mime", "hunspell", "myspell",
        "enchant", "nordstjernen-extensions", NULL,
    };
    static const char *const cache_subdirs[] = {
        "fontconfig", "mesa_shader_cache", "mesa_shader_cache_db",
        "gstreamer-1.0", "nvidia", "radv_builtin_shaders", NULL,
    };
    add_user_subdirs(rfd, fs_read, g_get_user_config_dir(), config_subdirs);
    add_user_subdirs(rfd, fs_read, g_get_user_data_dir(), data_subdirs);
    add_user_subdirs(rfd, fs_read, g_get_user_cache_dir(), cache_subdirs);
}

static void
add_extension_roots(int rfd, guint64 fs_read)
{
    const char *env = g_getenv("NS_EXTENSIONS_DIR");
    if (!env || !*env) return;
    gchar **roots = g_strsplit(env, G_SEARCHPATH_SEPARATOR_S, -1);
    for (gchar **r = roots; *r; r++) {
        if (!**r) continue;
        if (g_file_test(*r, G_FILE_TEST_IS_DIR))
            add_path_rw(rfd, fs_read, *r);
        else
            add_regular_file_read(rfd, *r);
    }
    g_strfreev(roots);
}

static void
ns_seccomp_filter_missing(const char *what)
{
#ifdef __ANDROID__
    (void)what;
#else
    if (ns_security_env_flag("NS_ALLOW_NO_SECCOMP")) {
        g_warning("seccomp: %s; continuing without a syscall filter because "
                  "NS_ALLOW_NO_SECCOMP is set", what);
        return;
    }
    g_printerr("nordstjernen: %s, so this process would run untrusted "
               "content without a syscall filter. Refusing to continue; set "
               "NS_ALLOW_NO_SECCOMP=1 to run without it.\n", what);
    _exit(70);
#endif
}

static void
ns_sandbox_require_or_die(const char *what)
{
    if (!ns_security_env_flag("NS_REQUIRE_SANDBOX"))
        return;
    g_printerr("nordstjernen: %s, but NS_REQUIRE_SANDBOX is set — refusing to "
               "run untrusted content unconfined.\n", what);
    _exit(70);
}

static void
ns_landlock_unavailable(const char *what, int err)
{
#ifndef __ANDROID__
    if (ns_landlock_errno_means_missing(err) &&
        !ns_security_env_flag("NS_REQUIRE_SANDBOX")) {
        ns_status.landlock_missing = TRUE;
        g_info("landlock: %s; continuing without filesystem confinement", what);
        return;
    }
    ns_landlock_refusal_message(err);
    _exit(78);
#else
    (void)err;
    ns_sandbox_require_or_die(what);
#endif
}

void
ns_security_sandbox_init(const char *self_exe)
{
    if (ns_security_env_flag("NS_NO_SANDBOX")) {
        ns_status.sandbox_disabled = TRUE;
        return;
    }

    guint64 fs_read =
        LANDLOCK_ACCESS_FS_READ_FILE |
        LANDLOCK_ACCESS_FS_READ_DIR;
    guint64 fs_write =
        LANDLOCK_ACCESS_FS_WRITE_FILE |
        LANDLOCK_ACCESS_FS_MAKE_REG |
        LANDLOCK_ACCESS_FS_MAKE_DIR |
        LANDLOCK_ACCESS_FS_REMOVE_FILE |
        LANDLOCK_ACCESS_FS_REMOVE_DIR |
        LANDLOCK_ACCESS_FS_MAKE_SYM |
        LANDLOCK_ACCESS_FS_MAKE_FIFO |
        LANDLOCK_ACCESS_FS_MAKE_SOCK |
        LANDLOCK_ACCESS_FS_MAKE_CHAR |
        LANDLOCK_ACCESS_FS_MAKE_BLOCK |
        LANDLOCK_ACCESS_FS_REFER;
    int abi = landlock_create_ruleset_(NULL, 0, LANDLOCK_CREATE_RULESET_VERSION);
    ns_status.landlock_abi = abi > 0 ? abi : -1;
    if (abi < 2)
        fs_write &= ~LANDLOCK_ACCESS_FS_REFER;
    if (abi >= 3)
        fs_write |= LANDLOCK_ACCESS_FS_TRUNCATE;
    guint64 fs_exec = LANDLOCK_ACCESS_FS_EXECUTE;
    guint64 fs_rw   = fs_read | fs_write;
    guint64 fs_all  = fs_read | fs_write | fs_exec;

    struct ns_landlock_ruleset_attr attr = { .handled_access_fs = fs_all };
    if (abi >= 6) {
        attr.scoped = LANDLOCK_SCOPE_SIGNAL;
        g_setenv("IBUS_USE_PORTAL", "1", FALSE);
        if (ns_landlock_scope_abstract_sockets)
            attr.scoped |= LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET;
    }
    int rfd = landlock_create_ruleset_(&attr, sizeof(attr), 0);
    if (rfd < 0) {
        int err = errno;
        if (err != ENOSYS && err != EOPNOTSUPP)
            g_info("landlock: create_ruleset failed: %s", g_strerror(err));
        ns_landlock_unavailable("Landlock filesystem sandbox is unavailable",
                                err);
        return;
    }
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) {
        g_info("landlock: PR_SET_NO_NEW_PRIVS failed: %s", g_strerror(errno));
    }

    /* On NixOS and Guix every library, font and configuration file lives
     * in the store, and /etc, /run/current-system and the user profile
     * hold only symlinks into it.  Landlock grants what a path resolves
     * to, so without the store fontconfig finds no fonts and GTK no
     * modules.  The store is read-only and world-readable by design. */
    static const char *const system_exec_dirs[] = {
        "/usr", "/usr/local", "/lib", "/lib64",
        "/nix/store", "/gnu/store", NULL,
    };
    static const char *const system_read_dirs[] = {
        "/etc", "/var/lib/ca-certificates", "/var/cache/fontconfig",
        "/proc", "/sys",
        "/dev/shm", "/dev/dri",
        "/tmp/.X11-unix", "/tmp/.ICE-unix",
        NULL,
    };
    add_path_rw(rfd, LANDLOCK_ACCESS_FS_READ_FILE, "/dev/urandom");
    add_path_rw(rfd, LANDLOCK_ACCESS_FS_READ_FILE |
                     LANDLOCK_ACCESS_FS_WRITE_FILE |
                     (fs_write & LANDLOCK_ACCESS_FS_TRUNCATE), "/dev/null");
    for (gsize i = 0; system_exec_dirs[i]; i++)
        add_path_rw(rfd, fs_read | fs_exec, system_exec_dirs[i]);
    for (gsize i = 0; system_read_dirs[i]; i++)
        add_path_rw(rfd, fs_read, system_read_dirs[i]);
    add_regular_file_read(rfd, "/etc/resolv.conf");
    static const char *const content_process_run_dirs[] = {
        "/run/systemd/resolve", "/run/NetworkManager", "/run/resolvconf",
        "/run/connman", "/run/udev", "/run/opengl-driver",
        "/run/opengl-driver-32", "/run/current-system", "/run/host", NULL,
    };
    if (ns_config_dir_writable)
        add_path_rw(rfd, fs_read, "/run");
    else
        for (gsize i = 0; content_process_run_dirs[i]; i++)
            add_path_rw(rfd, fs_read, content_process_run_dirs[i]);

    guint64 fs_dev = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE;
    for (int vi = 0; ns_capture_devices_allowed && vi < 64; vi++) {
        char vdev[32];
        g_snprintf(vdev, sizeof vdev, "/dev/video%d", vi);
        if (g_file_test(vdev, G_FILE_TEST_EXISTS))
            add_path_rw(rfd, fs_dev, vdev);
    }
    if (ns_gpu_devices_allowed)
        add_gpu_devices(rfd, fs_read);
    if (ns_capture_devices_allowed &&
        g_file_test("/dev/snd", G_FILE_TEST_IS_DIR))
        add_path_rw(rfd, fs_read | LANDLOCK_ACCESS_FS_WRITE_FILE, "/dev/snd");

    const char *xauth = g_getenv("XAUTHORITY");
    if (xauth && *xauth)
        add_path_rw(rfd, LANDLOCK_ACCESS_FS_READ_FILE, xauth);

    static const char *const ca_bundle_envs[] = {
        "CURL_CA_BUNDLE", "SSL_CERT_FILE", NULL,
    };
    for (gsize i = 0; ca_bundle_envs[i]; i++) {
        const char *bundle = g_getenv(ca_bundle_envs[i]);
        if (bundle && *bundle && g_path_is_absolute(bundle))
            add_regular_file_read(rfd, bundle);
    }

    const char *home = g_get_home_dir();

    add_user_dirs(rfd, fs_read);
    add_extension_roots(rfd, fs_read);
    add_path_rw(rfd, ns_runtime_dir_writable ? fs_rw : fs_read,
                g_get_user_runtime_dir());

    char *ns_cfg_root =
        g_build_filename(g_get_user_config_dir(), "nordstjernen", NULL);
    g_mkdir_with_parents(ns_cfg_root, 0700);
    chmod(ns_cfg_root, 0700);
    add_path_rw(rfd, ns_config_dir_writable ? fs_rw : fs_read, ns_cfg_root);
    if (!ns_config_dir_writable) {
        g_autofree char *cookies =
            g_build_filename(ns_cfg_root, "cookies", NULL);
        g_mkdir_with_parents(cookies, 0700);
        add_owned_dir(rfd, fs_rw, cookies);
    }
    g_free(ns_cfg_root);

    char *ns_data_root =
        g_build_filename(g_get_user_data_dir(), "nordstjernen", NULL);
    g_mkdir_with_parents(ns_data_root, 0700);
    chmod(ns_data_root, 0700);
    add_path_rw(rfd, fs_rw, ns_data_root);
    g_free(ns_data_root);

    if (ns_runtime_dir_writable) {
        char *ns_state_root =
            g_build_filename(g_get_user_state_dir(), "nordstjernen", NULL);
        g_mkdir_with_parents(ns_state_root, 0700);
        chmod(ns_state_root, 0700);
        add_path_rw(rfd, fs_rw, ns_state_root);
        g_free(ns_state_root);
    }

    char *ns_cache_top =
        g_build_filename(g_get_user_cache_dir(), "nordstjernen", NULL);
    g_mkdir_with_parents(ns_cache_top, 0700);
    chmod(ns_cache_top, 0700);
    add_path_rw(rfd, fs_rw, ns_cache_top);
    g_free(ns_cache_top);

    {
        const char *dl = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
        char *dl_dir = NULL;
        if (dl && *dl)
            dl_dir = g_strdup(dl);
        else if (home)
            dl_dir = g_build_filename(home, "Downloads", NULL);
        gsize home_len = home ? strlen(home) : 0;
        if (dl_dir && ns_runtime_dir_writable && home_len > 1 &&
            g_str_has_prefix(dl_dir, home) &&
            dl_dir[home_len] == G_DIR_SEPARATOR && dl_dir[home_len + 1]) {
            g_mkdir_with_parents(dl_dir, 0700);
            if (g_file_test(dl_dir, G_FILE_TEST_IS_DIR))
                add_path_rw(rfd, fs_rw, dl_dir);
        }
        g_free(dl_dir);
    }

    static const char *const home_ro_subdirs[] = {
        ".fonts", ".fontconfig", ".icons", ".themes", NULL,
    };
    for (gsize i = 0; home_ro_subdirs[i]; i++) {
        g_autofree char *p = g_build_filename(home, home_ro_subdirs[i], NULL);
        add_path_rw(rfd, fs_read, p);
    }

    if (self_exe) {
        g_autofree char *exe_dir = g_path_get_dirname(self_exe);
        add_path_rw(rfd, fs_read | fs_exec, exe_dir);
        const char *const dev_data_rel[] = {
            "../data",
            "../../data",
            "../../../data",
            "../share/nordstjernen",
            NULL,
        };
        for (gsize i = 0; dev_data_rel[i]; i++) {
            g_autofree char *p = g_build_filename(exe_dir, dev_data_rel[i], NULL);
            if (g_file_test(p, G_FILE_TEST_IS_DIR))
                add_path_rw(rfd, fs_read, p);
        }
        const char *const prefix_lib_rel[] = {
            "../lib",
            "../lib64",
            NULL,
        };
        for (gsize i = 0; prefix_lib_rel[i]; i++) {
            g_autofree char *p = g_build_filename(exe_dir, prefix_lib_rel[i], NULL);
            if (g_file_test(p, G_FILE_TEST_IS_DIR))
                add_path_rw(rfd, fs_read | fs_exec, p);
        }
        const char *const dev_root_markers[] = {
            "../meson.build",
            "../../meson.build",
            "../../../meson.build",
            NULL,
        };
        for (gsize i = 0; dev_root_markers[i]; i++) {
            g_autofree char *marker =
                g_build_filename(exe_dir, dev_root_markers[i], NULL);
            if (g_file_test(marker, G_FILE_TEST_IS_REGULAR)) {
                g_autofree char *root = g_path_get_dirname(marker);
                add_path_rw(rfd, fs_read, root);
                break;
            }
        }
    }

    if (ns_extra_writable_dirs) {
        for (guint i = 0; i < ns_extra_writable_dirs->len; i++) {
            const char *p = g_ptr_array_index(ns_extra_writable_dirs, i);
            add_path_rw(rfd, fs_rw, p);
        }
    }

    if (ns_extra_exec_dirs) {
        for (guint i = 0; i < ns_extra_exec_dirs->len; i++) {
            const char *p = g_ptr_array_index(ns_extra_exec_dirs, i);
            add_path_rw(rfd, fs_read | fs_exec, p);
        }
    }

    int restricted = landlock_restrict_self_(rfd, LANDLOCK_RESTRICT_SELF_TSYNC);
    ns_status.landlock_all_threads = restricted == 0;
    if (restricted != 0) {
        restricted = landlock_restrict_self_(rfd, 0);
        if (restricted == 0 && ns_security_thread_count() > 1)
            g_info("landlock: kernel lacks TSYNC; %d threads that predate the "
                   "sandbox are not filesystem-confined",
                   ns_security_thread_count() - 1);
        else if (restricted == 0)
            ns_status.landlock_all_threads = TRUE;
    }
    ns_status.landlock_enforced = restricted == 0;
    if (restricted != 0) {
        int err = errno;
        g_info("landlock: restrict_self failed: %s", g_strerror(err));
        ns_landlock_unavailable("Landlock enforcement (restrict_self) failed",
                                err);
    }
    close(rfd);
}

#ifdef NS_HAVE_SECCOMP
static const char *const ns_seccomp_allowed_names[] = {
    "access",
    "arch_prctl",
    "bind",
    "brk",
    "capget",
    "chdir",
    "chmod",
    "clock_getres",
    "clock_getres_time64",
    "clock_gettime",
    "clock_gettime64",
    "clock_nanosleep",
    "clock_nanosleep_time64",
    "close",
    "close_range",
    "connect",
    "copy_file_range",
    "creat",
    "dup",
    "dup2",
    "dup3",
    "epoll_create",
    "epoll_create1",
    "epoll_ctl",
    "epoll_pwait",
    "epoll_pwait2",
    "epoll_wait",
    "eventfd",
    "eventfd2",
    "exit",
    "exit_group",
    "faccessat",
    "faccessat2",
    "fadvise64",
    "fadvise64_64",
    "fallocate",
    "fchdir",
    "fchmod",
    "fchmodat",
    "fcntl",
    "fcntl64",
    "fdatasync",
    "flock",
    "fstat",
    "fstat64",
    "fstatat64",
    "fstatfs",
    "fstatfs64",
    "fsync",
    "ftruncate",
    "ftruncate64",
    "futex",
    "futex_time64",
    "futex_waitv",
    "futimesat",
    "getcpu",
    "getcwd",
    "getdents",
    "getdents64",
    "getegid",
    "getegid32",
    "geteuid",
    "geteuid32",
    "getgid",
    "getgid32",
    "getgroups",
    "getgroups32",
    "getitimer",
    "getpeername",
    "getpgid",
    "getpgrp",
    "getpid",
    "getppid",
    "getpriority",
    "getrandom",
    "getresgid",
    "getresgid32",
    "getresuid",
    "getresuid32",
    "getrlimit",
    "get_robust_list",
    "getrusage",
    "getsid",
    "getsockname",
    "getsockopt",
    "gettid",
    "gettimeofday",
    "getuid",
    "getuid32",
    "getxattr",
    "inotify_add_watch",
    "inotify_init",
    "inotify_init1",
    "inotify_rm_watch",
    "ioctl",
    "lgetxattr",
    "link",
    "linkat",
    "listxattr",
    "_llseek",
    "llistxattr",
    "lseek",
    "lstat",
    "lstat64",
    "madvise",
    "mbind",
    "membarrier",
    "memfd_create",
    "memfd_secret",
    "mincore",
    "mkdir",
    "mkdirat",
    "mlock",
    "mlock2",
    "mlockall",
    "mmap",
    "mmap2",
    "mprotect",
    "mremap",
    "msync",
    "munlock",
    "munlockall",
    "munmap",
    "nanosleep",
    "newfstatat",
    "open",
    "openat",
    "openat2",
    "pause",
    "pidfd_open",
    "pipe",
    "pipe2",
    "pkey_alloc",
    "pkey_free",
    "pkey_mprotect",
    "poll",
    "ppoll",
    "ppoll_time64",
    "prctl",
    "pread64",
    "preadv",
    "preadv2",
    "pselect6",
    "pselect6_time64",
    "pwrite64",
    "pwritev",
    "pwritev2",
    "read",
    "readahead",
    "readlink",
    "readlinkat",
    "readv",
    "recv",
    "recvfrom",
    "recvmmsg",
    "recvmmsg_time64",
    "recvmsg",
    "remap_file_pages",
    "rename",
    "renameat",
    "renameat2",
    "restart_syscall",
    "rmdir",
    "rseq",
    "rt_sigaction",
    "rt_sigpending",
    "rt_sigprocmask",
    "rt_sigreturn",
    "rt_sigsuspend",
    "rt_sigtimedwait",
    "rt_sigtimedwait_time64",
    "sched_getaffinity",
    "sched_getattr",
    "sched_getparam",
    "sched_get_priority_max",
    "sched_get_priority_min",
    "sched_getscheduler",
    "sched_rr_get_interval",
    "sched_yield",
    "select",
    "semctl",
    "semget",
    "semop",
    "semtimedop",
    "send",
    "sendfile",
    "sendfile64",
    "sendmmsg",
    "sendmsg",
    "sendto",
    "setitimer",
    "setpgid",
    "setrlimit",
    "set_robust_list",
    "setsid",
    "setsockopt",
    "set_tid_address",
    "shmat",
    "shmctl",
    "shmdt",
    "shmget",
    "shutdown",
    "sigaltstack",
    "signalfd",
    "signalfd4",
    "socketpair",
    "splice",
    "stat",
    "stat64",
    "statfs",
    "statfs64",
    "statx",
    "symlink",
    "symlinkat",
    "sync",
    "sync_file_range",
    "syncfs",
    "sysinfo",
    "tee",
    "time",
    "timer_create",
    "timer_delete",
    "timer_getoverrun",
    "timer_gettime",
    "timer_gettime64",
    "timer_settime",
    "timer_settime64",
    "timerfd_create",
    "timerfd_gettime",
    "timerfd_gettime64",
    "timerfd_settime",
    "timerfd_settime64",
    "times",
    "truncate",
    "truncate64",
    "umask",
    "uname",
    "unlink",
    "unlinkat",
    "utime",
    "utimensat",
    "utimensat_time64",
    "utimes",
    "wait4",
    "waitid",
    "waitpid",
    "write",
    "writev",
};

static gboolean
ns_seccomp_is_sysv_ipc_call(const char *name)
{
    static const char *const calls[] = {
        "semctl", "semget", "semop", "semtimedop",
        "shmat", "shmctl", "shmdt", "shmget",
        "msgctl", "msgget", "msgrcv", "msgsnd", "ipc",
    };
    for (gsize i = 0; i < G_N_ELEMENTS(calls); i++)
        if (strcmp(name, calls[i]) == 0) return TRUE;
    return FALSE;
}

static gboolean
ns_seccomp_is_exec_memory_call(const char *name)
{
    static const char *const calls[] = {
        "mmap", "mmap2", "mprotect", "pkey_mprotect", "remap_file_pages",
    };
    for (gsize i = 0; i < G_N_ELEMENTS(calls); i++)
        if (strcmp(name, calls[i]) == 0) return TRUE;
    return FALSE;
}

static gboolean
ns_seccomp_is_inotify_xattr_call(const char *name)
{
    static const char *const calls[] = {
        "inotify_add_watch", "inotify_init", "inotify_init1",
        "inotify_rm_watch", "getxattr", "lgetxattr", "listxattr",
        "llistxattr",
    };
    for (gsize i = 0; i < G_N_ELEMENTS(calls); i++)
        if (strcmp(name, calls[i]) == 0) return TRUE;
    return FALSE;
}

static gboolean
ns_seccomp_is_memfd_call(const char *name)
{
    return strcmp(name, "memfd_create") == 0 ||
           strcmp(name, "memfd_secret") == 0;
}

static void
ns_seccomp_add_memory_rules(scmp_filter_ctx ctx)
{
#ifdef __i386__
    static const char *const mmaps[] = { "mmap2" };
#else
    static const char *const mmaps[] = { "mmap", "mmap2" };
#endif
    for (gsize i = 0; i < G_N_ELEMENTS(mmaps); i++) {
        int nr = seccomp_syscall_resolve_name(mmaps[i]);
        if (nr == __NR_SCMP_ERROR) continue;
        (void)seccomp_rule_add(ctx, SCMP_ACT_ALLOW, nr, 1,
                               SCMP_A2(SCMP_CMP_MASKED_EQ, PROT_EXEC, 0));
        (void)seccomp_rule_add(ctx, SCMP_ACT_ALLOW, nr, 2,
                               SCMP_A2(SCMP_CMP_MASKED_EQ, PROT_WRITE, 0),
                               SCMP_A3(SCMP_CMP_MASKED_EQ, MAP_ANONYMOUS, 0));
    }
    static const char *const protects[] = { "mprotect", "pkey_mprotect" };
    for (gsize i = 0; i < G_N_ELEMENTS(protects); i++) {
        int nr = seccomp_syscall_resolve_name(protects[i]);
        if (nr == __NR_SCMP_ERROR) continue;
        (void)seccomp_rule_add(ctx, SCMP_ACT_ALLOW, nr, 1,
                               SCMP_A2(SCMP_CMP_MASKED_EQ, PROT_EXEC, 0));
    }
}

static void
ns_seccomp_add_own_scheduling_rules(scmp_filter_ctx ctx, scmp_datum_t self_pid)
{
    static const char *const by_pid[] = {
        "sched_setaffinity", "sched_setattr", "sched_setparam",
        "sched_setscheduler",
    };
    const scmp_datum_t own_ids[] = { 0, self_pid };
    for (gsize i = 0; i < G_N_ELEMENTS(by_pid); i++) {
        int nr = seccomp_syscall_resolve_name(by_pid[i]);
        if (nr == __NR_SCMP_ERROR) continue;
        for (gsize k = 0; k < G_N_ELEMENTS(own_ids); k++)
            (void)seccomp_rule_add(ctx, SCMP_ACT_ALLOW, nr, 1,
                                   SCMP_A0(SCMP_CMP_EQ, own_ids[k], 0));
    }
    for (gsize k = 0; k < G_N_ELEMENTS(own_ids); k++)
        (void)seccomp_rule_add(ctx, SCMP_ACT_ALLOW, SCMP_SYS(setpriority), 2,
                               SCMP_A0(SCMP_CMP_EQ, PRIO_PROCESS, 0),
                               SCMP_A1(SCMP_CMP_EQ, own_ids[k], 0));
}

static void
ns_seccomp_add_process_rules(scmp_filter_ctx ctx)
{
#ifdef NS_SECCOMP_CLONE_FLAGS_ARG0
    const scmp_datum_t new_namespaces =
        CLONE_NEWNS | CLONE_NEWCGROUP | CLONE_NEWUTS | CLONE_NEWIPC |
        CLONE_NEWUSER | CLONE_NEWPID | CLONE_NEWNET;
    (void)seccomp_rule_add(ctx, SCMP_ACT_ALLOW, SCMP_SYS(clone), 1,
                           SCMP_A0(SCMP_CMP_MASKED_EQ, new_namespaces, 0));
#else
    (void)seccomp_rule_add(ctx, SCMP_ACT_ALLOW, SCMP_SYS(clone), 0);
#endif
    int clone3_nr = seccomp_syscall_resolve_name("clone3");
    if (clone3_nr != __NR_SCMP_ERROR)
        (void)seccomp_rule_add(ctx, SCMP_ACT_ERRNO(ENOSYS), clone3_nr, 0);
    static const int domains[] = { AF_UNIX, AF_INET, AF_INET6, AF_NETLINK };
    for (gsize i = 0; i < G_N_ELEMENTS(domains); i++) {
        if (domains[i] == AF_UNIX && !ns_seccomp_unix_sockets) continue;
        if (domains[i] == AF_NETLINK) {
            (void)seccomp_rule_add(ctx, SCMP_ACT_ALLOW, SCMP_SYS(socket), 2,
                                   SCMP_A0(SCMP_CMP_EQ, AF_NETLINK, 0),
                                   SCMP_A2(SCMP_CMP_EQ, NETLINK_ROUTE, 0));
            continue;
        }
        (void)seccomp_rule_add(ctx, SCMP_ACT_ALLOW, SCMP_SYS(socket), 1,
                               SCMP_A0(SCMP_CMP_EQ,
                                       (scmp_datum_t)domains[i], 0));
    }
    const scmp_datum_t self_pid = (scmp_datum_t)getpid();
    (void)seccomp_rule_add(ctx, SCMP_ACT_ALLOW, SCMP_SYS(kill), 1,
                           SCMP_A0(SCMP_CMP_EQ, self_pid, 0));
    (void)seccomp_rule_add(ctx, SCMP_ACT_ALLOW, SCMP_SYS(tgkill), 1,
                           SCMP_A0(SCMP_CMP_EQ, self_pid, 0));
    static const char *const own_process_only[] = {
        "rt_sigqueueinfo", "rt_tgsigqueueinfo", "prlimit64",
    };
    for (gsize i = 0; i < G_N_ELEMENTS(own_process_only); i++) {
        int nr = seccomp_syscall_resolve_name(own_process_only[i]);
        if (nr == __NR_SCMP_ERROR) continue;
        (void)seccomp_rule_add(ctx, SCMP_ACT_ALLOW, nr, 1,
                               SCMP_A0(SCMP_CMP_EQ, self_pid, 0));
    }
    (void)seccomp_rule_add(ctx, SCMP_ACT_ALLOW, SCMP_SYS(prlimit64), 1,
                           SCMP_A0(SCMP_CMP_EQ, 0, 0));
    ns_seccomp_add_own_scheduling_rules(ctx, self_pid);
}

static int
ns_seccomp_deny_signal_owner_fcntl(scmp_filter_ctx ctx)
{
    static const int commands[] = { F_SETOWN, F_SETOWN_EX, F_SETSIG };
    static const char *const calls[] = { "fcntl", "fcntl64" };
    int rc = 0;
    for (gsize c = 0; rc == 0 && c < G_N_ELEMENTS(calls); c++) {
        int nr = seccomp_syscall_resolve_name(calls[c]);
        if (nr == __NR_SCMP_ERROR || nr < 0) continue;
        for (gsize i = 0; rc == 0 && i < G_N_ELEMENTS(commands); i++)
            rc = seccomp_rule_add(ctx, SCMP_ACT_ERRNO(EPERM), nr, 1,
                                  SCMP_A1(SCMP_CMP_MASKED_EQ, 0xFFFFFFFFu,
                                          (scmp_datum_t)commands[i]));
    }
    return rc;
}

static int
ns_seccomp_deny_tty_injection(void)
{
    scmp_filter_ctx ctx = seccomp_init(SCMP_ACT_ALLOW);
    if (!ctx) return -ENOMEM;
    (void)seccomp_attr_set(ctx, SCMP_FLTATR_CTL_TSYNC, 1);
    static const unsigned long denied[] = { TIOCSTI, TIOCLINUX };
    int rc = 0;
    for (gsize i = 0; rc == 0 && i < G_N_ELEMENTS(denied); i++)
        rc = seccomp_rule_add(ctx, SCMP_ACT_ERRNO(EPERM), SCMP_SYS(ioctl), 1,
                              SCMP_A1(SCMP_CMP_MASKED_EQ, 0xFFFFFFFFu,
                                      (scmp_datum_t)denied[i]));
    if (rc == 0)
        rc = ns_seccomp_deny_signal_owner_fcntl(ctx);
    if (rc == 0)
        rc = seccomp_load(ctx);
    seccomp_release(ctx);
    return rc;
}
#endif

#ifdef NS_HAVE_SECCOMP
static gboolean
ns_seccomp_call_denied(const char *name)
{
    return (ns_seccomp_exec_memory_denied &&
            ns_seccomp_is_exec_memory_call(name)) ||
           (ns_seccomp_sysv_ipc_denied && ns_seccomp_is_sysv_ipc_call(name)) ||
           (ns_seccomp_memfd_denied && ns_seccomp_is_memfd_call(name)) ||
           (ns_seccomp_inotify_xattr_denied &&
            ns_seccomp_is_inotify_xattr_call(name));
}

static void
ns_seccomp_add_allowed_calls(scmp_filter_ctx ctx)
{
    for (size_t i = 0; i < G_N_ELEMENTS(ns_seccomp_allowed_names); i++) {
        const char *name = ns_seccomp_allowed_names[i];
        if (ns_seccomp_call_denied(name)) continue;
        int nr = seccomp_syscall_resolve_name(name);
        if (nr == __NR_SCMP_ERROR) continue;
        (void)seccomp_rule_add(ctx, SCMP_ACT_ALLOW, nr, 0);
    }
    if (ns_seccomp_exec_memory_denied)
        ns_seccomp_add_memory_rules(ctx);
}
#endif

void
ns_security_seccomp_init(void)
{
    if (ns_security_env_flag("NS_NO_SANDBOX")) return;
    if (ns_security_env_flag("NS_NO_SECCOMP")) {
        ns_status.seccomp_disabled = TRUE;
        return;
    }

#ifdef NS_HAVE_SECCOMP
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) {
        g_info("seccomp: PR_SET_NO_NEW_PRIVS failed: %s", g_strerror(errno));
        ns_sandbox_require_or_die("seccomp prerequisite (no_new_privs) failed");
        ns_seccomp_filter_missing("the seccomp prerequisite (no_new_privs) failed");
        return;
    }

    int tty_rc = ns_seccomp_deny_tty_injection();
    if (tty_rc != 0) {
        g_warning("seccomp: terminal-injection filter failed to load: %s",
                  g_strerror(-tty_rc));
        ns_sandbox_require_or_die("seccomp terminal-injection filter failed to load");
        ns_seccomp_filter_missing("the seccomp terminal-injection filter failed to load");
    }

    scmp_filter_ctx ctx = seccomp_init(SCMP_ACT_ERRNO(EPERM));
    if (!ctx) {
        g_info("seccomp: seccomp_init failed");
        ns_sandbox_require_or_die("seccomp syscall filter could not be created");
        ns_seccomp_filter_missing("the seccomp syscall filter could not be created");
        return;
    }
    (void)seccomp_attr_set(ctx, SCMP_FLTATR_CTL_TSYNC, 1);

    ns_seccomp_add_allowed_calls(ctx);
    ns_seccomp_add_process_rules(ctx);

    int rc = seccomp_load(ctx);
    if (rc != 0) {
        g_warning("seccomp: load failed, process is NOT syscall-sandboxed: %s",
                  g_strerror(-rc));
        ns_sandbox_require_or_die("seccomp syscall filter failed to load");
        ns_seccomp_filter_missing("the seccomp syscall filter failed to load");
    }
    seccomp_release(ctx);
#endif
}

#elif defined(NS_APP_STORE)

#include <Security/Security.h>
#include <stdlib.h>
#include <sys/resource.h>

static gboolean
ns_app_sandbox_entitled(void)
{
    SecTaskRef task = SecTaskCreateFromSelf(kCFAllocatorDefault);
    if (!task) return FALSE;
    CFTypeRef value = SecTaskCopyValueForEntitlement(
        task, CFSTR("com.apple.security.app-sandbox"), NULL);
    gboolean entitled = value && CFGetTypeID(value) == CFBooleanGetTypeID() &&
                        CFBooleanGetValue(value);
    if (value) CFRelease(value);
    CFRelease(task);
    return entitled;
}

void
ns_security_sandbox_init(const char *self_exe)
{
    (void)self_exe;
    if (ns_security_env_flag("NS_NO_SANDBOX")) {
        ns_status.sandbox_disabled = TRUE;
        return;
    }
    if (!ns_app_sandbox_entitled()) {
        g_critical("sandbox: this App Store build is not signed with the "
                   "App Sandbox entitlement, refusing to run unconfined");
        _exit(78);
    }
    ns_status.app_sandbox = TRUE;
    if (ns_process_exec_denied) {
        const struct rlimit no_children = { 0, 0 };
        if (setrlimit(RLIMIT_NPROC, &no_children) != 0)
            g_warning("sandbox: could not forbid child processes: %s",
                      g_strerror(errno));
    }
}

void
ns_security_seccomp_init(void)
{
}

#elif defined(__APPLE__)

#include <limits.h>
#include <sandbox.h>
#include <stdlib.h>

static void
sb_append_subpath(GString *prof, const char *dir)
{
    if (!dir || !*dir)
        return;
    char resolved[PATH_MAX];
    const char *use = realpath(dir, resolved) ? resolved : dir;
    g_string_append(prof, "  (subpath \"");
    for (const char *c = use; *c; c++) {
        if (*c == '"' || *c == '\\')
            g_string_append_c(prof, '\\');
        g_string_append_c(prof, *c);
    }
    g_string_append(prof, "\")\n");
}

static void
sb_append_own_dir(GString *prof, const char *base)
{
    char *dir = g_build_filename(base, "nordstjernen", NULL);
    g_mkdir_with_parents(dir, 0700);
    sb_append_subpath(prof, dir);
    g_free(dir);
}

static gboolean
sb_same_dir(const char *a, const char *b)
{
    char ra[PATH_MAX], rb[PATH_MAX];
    if (!a || !b) return FALSE;
    return strcmp(realpath(a, ra) ? ra : a, realpath(b, rb) ? rb : b) == 0;
}

static void
sb_append_runtime_dir(GString *prof)
{
    const char *runtime = g_getenv("XDG_RUNTIME_DIR");
    if (runtime && g_path_is_absolute(runtime) &&
        !sb_same_dir(runtime, g_get_user_cache_dir()) &&
        !sb_same_dir(runtime, g_get_home_dir()))
        sb_append_subpath(prof, runtime);
}

static gboolean
sb_downloads_dir_ok(const char *dir)
{
    char home[PATH_MAX], real[PATH_MAX];
    if (!dir || !g_get_home_dir() || !realpath(g_get_home_dir(), home))
        return FALSE;
    if (!realpath(dir, real)) return TRUE;
    gsize n = strlen(home);
    if (strncmp(real, home, n) != 0 || (real[n] && real[n] != '/'))
        return TRUE;
    return real[n] && real[n + 1] && !strstr(real + n, "/.") &&
           g_ascii_strncasecmp(real + n, "/Library", 8) != 0;
}

static gboolean
sb_dir_holds_home(const char *dir)
{
    char home[PATH_MAX], real[PATH_MAX];
    if (!g_get_home_dir() || !realpath(g_get_home_dir(), home) ||
        !realpath(dir, real))
        return TRUE;
    gsize n = strlen(real);
    while (n > 1 && real[n - 1] == '/') n--;
    return n == 1 || (strncmp(home, real, n) == 0 &&
                      (home[n] == '\0' || home[n] == '/'));
}

static void
sb_append_program_dir(GString *prof, const char *self_exe)
{
    if (!self_exe || !g_path_is_absolute(self_exe)) return;
    g_autofree char *dir = g_path_get_dirname(self_exe);
    g_autofree char *root = g_path_get_dirname(dir);
    if (!sb_dir_holds_home(root))
        sb_append_subpath(prof, root);
    else if (!sb_dir_holds_home(dir))
        sb_append_subpath(prof, dir);
}

static void
sb_append_home_reads(GString *prof, const char *self_exe)
{
    static const char *const home_dirs[] = {
        "Library/Fonts", "Library/Spelling", "Library/Keyboard Layouts",
        ".fonts", ".fontconfig",
    };
    static const char *const config_dirs[] = { "fontconfig", "enchant" };
    const char *home = g_get_home_dir();

    g_string_append(prof,
        "(deny file-read-data\n"
        "  (subpath \"/Users\")\n"
        "  (subpath \"/Volumes\")\n"
        "  (subpath \"/Network\")\n");
    sb_append_subpath(prof, home);
    g_string_append(prof, ")\n(allow file-read-data\n");
    sb_append_own_dir(prof, g_get_user_config_dir());
    sb_append_own_dir(prof, g_get_user_data_dir());
    sb_append_own_dir(prof, g_get_user_cache_dir());
    sb_append_program_dir(prof, self_exe);
    for (gsize i = 0; home && i < G_N_ELEMENTS(home_dirs); i++) {
        g_autofree char *dir = g_build_filename(home, home_dirs[i], NULL);
        sb_append_subpath(prof, dir);
    }
    for (gsize i = 0; i < G_N_ELEMENTS(config_dirs); i++) {
        g_autofree char *dir = g_build_filename(g_get_user_config_dir(),
                                                config_dirs[i], NULL);
        sb_append_subpath(prof, dir);
    }
    g_autofree char *fonts = g_build_filename(g_get_user_data_dir(), "fonts",
                                              NULL);
    sb_append_subpath(prof, fonts);
    g_autofree char *font_cache = g_build_filename(g_get_user_cache_dir(),
                                                   "fontconfig", NULL);
    sb_append_subpath(prof, font_cache);
    for (guint i = 0; ns_extra_writable_dirs &&
                      i < ns_extra_writable_dirs->len; i++)
        sb_append_subpath(prof, g_ptr_array_index(ns_extra_writable_dirs, i));
    g_string_append(prof, ")\n");
}

static void
sb_append_service_denials(GString *prof)
{
    static const char *const services[] = {
        "com.apple.SecurityServer",
        "com.apple.securityd.xpc",
        "com.apple.pasteboard.1",
        "com.apple.lsd.open",
        "com.apple.lsd.openurl",
        "com.apple.lsd.modifydb",
        "com.apple.coreservices.launchservicesd",
        "com.apple.coreservices.appleevents",
        "com.apple.usernoted.client",
        "com.apple.nsurlsessiond",
        "com.apple.AddressBook.ContactsAccountsService",
        "com.apple.CalendarAgent.database",
    };
    g_string_append(prof, "(deny mach-lookup\n");
    for (gsize i = 0; i < G_N_ELEMENTS(services); i++)
        g_string_append_printf(prof, "  (global-name \"%s\")\n", services[i]);
    g_string_append(prof, ")\n");
}

int sandbox_check(pid_t pid, const char *operation, int type, ...);

void
ns_security_sandbox_init(const char *self_exe)
{
    if (ns_security_env_flag("NS_NO_SANDBOX")) {
        ns_status.sandbox_disabled = TRUE;
        return;
    }

    GString *prof = g_string_new(
        "(version 1)\n"
        "(allow default)\n"
        "(deny file-write*)\n"
        "(allow file-write*\n"
        "  (subpath \"/private/var/folders\")\n"
        "  (subpath \"/private/tmp\")\n"
        "  (subpath \"/tmp\")\n"
        "  (subpath \"/dev\")\n");

    if (ns_runtime_dir_writable)
        sb_append_runtime_dir(prof);

    if (ns_config_dir_writable) {
        sb_append_own_dir(prof, g_get_user_config_dir());
    } else {
        const char *cfg_root = g_get_user_config_dir();
        if (cfg_root && *cfg_root) {
            char *cookies_dir =
                g_build_filename(cfg_root, "nordstjernen", "cookies", NULL);
            g_mkdir_with_parents(cookies_dir, 0700);
            sb_append_subpath(prof, cookies_dir);
            g_free(cookies_dir);
        }
    }
    sb_append_own_dir(prof, g_get_user_data_dir());
    sb_append_own_dir(prof, g_get_user_cache_dir());
    if (ns_runtime_dir_writable) {
        sb_append_own_dir(prof, g_get_user_state_dir());
        const char *dl = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
        if (sb_downloads_dir_ok(dl))
            sb_append_subpath(prof, dl);
        else
            g_info("sandbox: not granting the download directory %s",
                   dl ? dl : "(none)");
    }

    if (ns_extra_writable_dirs) {
        for (guint i = 0; i < ns_extra_writable_dirs->len; i++)
            sb_append_subpath(prof,
                              g_ptr_array_index(ns_extra_writable_dirs, i));
    }

    g_string_append(prof, ")\n");

    if (ns_process_exec_denied) {
        sb_append_home_reads(prof, self_exe);
        sb_append_service_denials(prof);
    }

    if (!ns_runtime_dir_writable) {
        const char *state_root = g_get_user_state_dir();
        if (state_root && *state_root) {
            g_string_append(prof, "(deny file-read*\n");
            sb_append_own_dir(prof, state_root);
            g_string_append(prof, ")\n");
        }
    }

    if (ns_process_exec_denied)
        g_string_append(prof,
            "(deny process-exec*)\n"
            "(deny appleevent-send)\n");
    gsize known_rules = prof->len;
    if (ns_process_exec_denied)
        g_string_append(prof,
            "(deny process-fork)\n"
            "(deny user-preference-write)\n");

    char *err = NULL;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    int rc = sandbox_init(prof->str, 0, &err);
    if (rc != 0 && prof->len > known_rules &&
        sandbox_check(getpid(), NULL, 0) != 1) {
        g_warning("sandbox: macOS Seatbelt refused the process rules: %s",
                  err ? err : "unknown error");
        if (err)
            sandbox_free_error(err);
        err = NULL;
        g_string_truncate(prof, known_rules);
        rc = sandbox_init(prof->str, 0, &err);
    }
#pragma clang diagnostic pop
    if (rc != 0 && sandbox_check(getpid(), NULL, 0) == 1) {
        g_warning("sandbox: macOS Seatbelt init failed (%s); running under "
                  "the Seatbelt profile inherited from the parent process",
                  err ? err : "unknown error");
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        if (err)
            sandbox_free_error(err);
#pragma clang diagnostic pop
        ns_status.seatbelt_inherited = TRUE;
    } else if (rc != 0) {
        g_critical("sandbox: macOS Seatbelt init failed, refusing to run "
                   "unconfined: %s", err ? err : "unknown error");
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        if (err)
            sandbox_free_error(err);
#pragma clang diagnostic pop
        g_string_free(prof, TRUE);
        _exit(78);
    } else {
        ns_status.seatbelt_enforced = TRUE;
        g_info("sandbox: macOS Seatbelt confinement active");
    }
    g_string_free(prof, TRUE);
}

void
ns_security_seccomp_init(void)
{
}

#else

void
ns_security_sandbox_init(const char *self_exe)
{
    (void)self_exe;
}

void
ns_security_seccomp_init(void)
{
}

#endif

#ifndef __linux__
gboolean
ns_security_require_landlock(void)
{
    return TRUE;
}

gboolean
ns_security_landlock_missing(void)
{
    return FALSE;
}
#endif

#ifdef G_OS_WIN32

typedef BOOL (WINAPI *ns_smp_fn)(PROCESS_MITIGATION_POLICY policy,
                                 PVOID buffer, SIZE_T length);

#define NS_ASLR_FORCE_RELOCATE_IMAGES        0x02u
#define NS_STRICT_HANDLE_RAISE_AND_LOCK      0x03u
#define NS_EXTENSION_POINTS_DISABLE          0x01u
#define NS_IMAGE_LOAD_NO_REMOTE_OR_LOW_IL    0x07u
#define NS_CHILD_PROCESS_NO_CREATION         0x01u

static void
ns_win32_apply_mitigation(ns_smp_fn fn, PROCESS_MITIGATION_POLICY policy,
                          DWORD flags)
{
    if (!fn) return;
    DWORD m = flags;
    (void)fn(policy, &m, sizeof m);
}

static void
ns_win32_raise_timer_resolution(void)
{
    typedef UINT (WINAPI *ns_time_begin_period_fn)(UINT);
    HMODULE winmm = LoadLibraryW(L"winmm.dll");
    if (!winmm) return;
    ns_time_begin_period_fn begin_period = (ns_time_begin_period_fn)(void *)
        GetProcAddress(winmm, "timeBeginPeriod");
    if (begin_period) begin_period(1);
}

void
ns_security_win32_mitigations_init(gboolean allow_child_processes)
{
    ns_win32_raise_timer_resolution();
    if (ns_security_env_flag("NS_NO_WIN32_MITIGATIONS")) return;

    HMODULE k = GetModuleHandleW(L"kernel32.dll");
    if (!k) return;
    ns_smp_fn fn = (ns_smp_fn)(void *)GetProcAddress(k, "SetProcessMitigationPolicy");
    if (!fn) return;

    ns_status.win32_mitigations = TRUE;
    ns_status.win32_child_processes_blocked = !allow_child_processes;
    ns_win32_apply_mitigation(fn, ProcessASLRPolicy,
                              NS_ASLR_FORCE_RELOCATE_IMAGES);
    ns_win32_apply_mitigation(fn, ProcessStrictHandleCheckPolicy,
                              NS_STRICT_HANDLE_RAISE_AND_LOCK);
    ns_win32_apply_mitigation(fn, ProcessExtensionPointDisablePolicy,
                              NS_EXTENSION_POINTS_DISABLE);
    ns_win32_apply_mitigation(fn, ProcessImageLoadPolicy,
                              NS_IMAGE_LOAD_NO_REMOTE_OR_LOW_IL);
    if (!allow_child_processes)
        ns_win32_apply_mitigation(fn, ProcessChildProcessPolicy,
                                  NS_CHILD_PROCESS_NO_CREATION);
}

#else

void
ns_security_win32_mitigations_init(gboolean allow_child_processes)
{
    (void)allow_child_processes;
}

#endif

static gboolean
ns_security_origin_url_is_clean(const char *url)
{
    if (!url || (!g_str_has_prefix(url, "http://") &&
                 !g_str_has_prefix(url, "https://")))
        return FALSE;
    for (const unsigned char *p = (const unsigned char *)url; *p; p++)
        if (*p < 0x20 || *p == 0x7f)
            return FALSE;
    return TRUE;
}

void
ns_security_mark_download_origin(const char *path, const char *url)
{
    if (!path || !*path)
        return;
    if (!ns_security_origin_url_is_clean(url))
        url = NULL;
#if defined(__APPLE__)
    (void)url;
    char value[96];
    g_snprintf(value, sizeof value, "0001;%08x;Nordstjernen;",
               (unsigned)(g_get_real_time() / G_USEC_PER_SEC));
    setxattr(path, "com.apple.quarantine", value, strlen(value), 0, 0);
#elif defined(__linux__)
    if (url && *url)
        setxattr(path, "user.xdg.origin.url", url, strlen(url), 0);
#elif defined(G_OS_WIN32)
    char *stream = g_strconcat(path, ":Zone.Identifier", NULL);
    wchar_t *wstream = (wchar_t *)g_utf8_to_utf16(stream, -1, NULL, NULL, NULL);
    if (wstream) {
        HANDLE h = CreateFileW(wstream, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            GString *zone = g_string_new("[ZoneTransfer]\r\nZoneId=3\r\n");
            if (url && *url) {
                g_string_append_printf(zone, "HostUrl=%s\r\n", url);
                g_string_append_printf(zone, "ReferrerUrl=%s\r\n", url);
            }
            DWORD wrote = 0;
            WriteFile(h, zone->str, (DWORD)zone->len, &wrote, NULL);
            CloseHandle(h);
            g_string_free(zone, TRUE);
        }
        g_free(wstream);
    }
    g_free(stream);
#else
    (void)url;
#endif
}

void
ns_security_harden_allocator(void)
{
#ifdef __GLIBC__
    mallopt(M_PERTURB, 0xAA);
    ns_status.allocator_hardened = TRUE;
#endif
}

#ifdef __linux__
static int
ns_proc_status_field(const char *contents, const char *key)
{
    const char *line = strstr(contents, key);
    while (line && line != contents && line[-1] != '\n')
        line = strstr(line + 1, key);
    if (!line) return -1;
    return (int)g_ascii_strtoll(line + strlen(key), NULL, 10);
}
#endif

void
ns_security_get_status(ns_security_status *out)
{
    *out = ns_status;
#ifdef __linux__
    char *contents = NULL;
    if (g_file_get_contents("/proc/self/status", &contents, NULL, NULL)) {
        out->seccomp_enforced = ns_proc_status_field(contents, "Seccomp:") == 2;
        out->no_new_privs = ns_proc_status_field(contents, "NoNewPrivs:") == 1;
        g_free(contents);
    }
    if (out->landlock_abi < 0)
        out->landlock_abi = ns_security_landlock_abi();
#endif
}
