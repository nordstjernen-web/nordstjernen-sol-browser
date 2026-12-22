/* Nordstjernen — shell-side install, removal and switching of browser plug-ins. */

#include "plugins.h"

#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <glib/gstdio.h>

#include "config.h"
#include "i18n.h"

#define PLUGIN_DISABLED_SUFFIX ".disabled"
#define PLUGIN_NAME_MAX 120
#define PLUGIN_SESSION_ENV "NS_EXT_SESSION"
#define PLUGIN_PACKAGE_MAX (256 * 1024 * 1024)

#ifndef O_BINARY
#define O_BINARY 0
#endif

typedef struct {
    char *op;
    char *name;
    char *copy;
    char *digest;
    NsProcView *view;
} PluginRequest;

static char *
plugins_root(void)
{
    g_autofree char *leaf = g_strconcat(NS_APP_DIR_NAME, "-extensions", NULL);
    return g_build_filename(g_get_user_data_dir(), leaf, NULL);
}

static char *
plugins_staging_dir(void)
{
    return g_build_filename(g_get_user_cache_dir(), NS_APP_DIR_NAME,
                            "plugin-staging", NULL);
}

static char *
plugins_pending_dir(void)
{
    g_autofree char *root = plugins_root();
    return g_build_filename(root, ".pending", NULL);
}

static void plugin_remove_tree(const char *path);

static void
plugins_begin_session(void)
{
    static gsize once;
    if (!g_once_init_enter(&once)) return;
    g_autofree char *sessions = g_build_filename(
        g_get_user_cache_dir(), NS_APP_DIR_NAME, "ext-session", NULL);
    plugin_remove_tree(sessions);
    g_autofree char *pending = plugins_pending_dir();
    plugin_remove_tree(pending);
    g_autofree char *id = g_strdup_printf(
        "%08x%08x", g_random_int(), g_random_int());
    g_setenv(PLUGIN_SESSION_ENV, id, TRUE);
    g_once_init_leave(&once, 1);
}

void
ns_plugins_ensure_root(void)
{
    g_autofree char *root = plugins_root();
    g_mkdir_with_parents(root, 0700);
    plugins_begin_session();
}

gboolean
ns_plugins_any_enabled(void)
{
    g_autofree char *root = plugins_root();
    GDir *d = g_dir_open(root, 0, NULL);
    if (!d) return FALSE;
    gboolean found = FALSE;
    const char *name;
    while (!found && (name = g_dir_read_name(d)))
        found = name[0] != '.' &&
                !g_str_has_suffix(name, PLUGIN_DISABLED_SUFFIX);
    g_dir_close(d);
    return found;
}

static gboolean
plugin_name_ok(const char *name)
{
    return name && *name && name[0] != '.' &&
           strlen(name) < PLUGIN_NAME_MAX && !strpbrk(name, "/\\:");
}

static gboolean
plugin_is_package_name(const char *name)
{
    static const char *const suffixes[] = { ".xpi", ".crx", ".zip" };
    gsize len = strlen(name);
    for (guint i = 0; i < G_N_ELEMENTS(suffixes); i++) {
        gsize n = strlen(suffixes[i]);
        if (len > n && g_ascii_strcasecmp(name + len - n, suffixes[i]) == 0)
            return TRUE;
    }
    return FALSE;
}

static void
plugin_request_free(PluginRequest *r)
{
    if (r->copy) g_unlink(r->copy);
    ns_proc_view_unref(r->view);
    g_free(r->op);
    g_free(r->name);
    g_free(r->copy);
    g_free(r->digest);
    g_free(r);
}

static void
plugin_remove_tree(const char *path)
{
    if (g_file_test(path, G_FILE_TEST_IS_DIR) &&
        !g_file_test(path, G_FILE_TEST_IS_SYMLINK)) {
        GDir *d = g_dir_open(path, 0, NULL);
        const char *name;
        while (d && (name = g_dir_read_name(d))) {
            g_autofree char *child = g_build_filename(path, name, NULL);
            plugin_remove_tree(child);
        }
        if (d) g_dir_close(d);
        g_rmdir(path);
        return;
    }
    g_unlink(path);
}

static void
plugin_remove(const char *name)
{
    g_autofree char *root = plugins_root();
    g_autofree char *path = g_build_filename(root, name, NULL);
    plugin_remove_tree(path);
}

static void
plugin_switch(const char *name, gboolean enable)
{
    gboolean disabled = g_str_has_suffix(name, PLUGIN_DISABLED_SUFFIX);
    if (enable != disabled) return;
    g_autofree char *root = plugins_root();
    g_autofree char *target = enable
        ? g_strndup(name, strlen(name) - strlen(PLUGIN_DISABLED_SUFFIX))
        : g_strconcat(name, PLUGIN_DISABLED_SUFFIX, NULL);
    if (!plugin_name_ok(target)) return;
    g_autofree char *from = g_build_filename(root, name, NULL);
    g_autofree char *to = g_build_filename(root, target, NULL);
    if (!g_file_test(to, G_FILE_TEST_EXISTS))
        g_rename(from, to);
}

static gboolean
plugin_install_file(GFile *source, const char *name, gboolean move)
{
    if (!plugin_name_ok(name) || !plugin_is_package_name(name)) return FALSE;
    g_autofree char *root = plugins_root();
    if (g_mkdir_with_parents(root, 0700) != 0) return FALSE;
    g_autofree char *dest_path = g_build_filename(root, name, NULL);
    g_autofree char *off_path =
        g_strconcat(dest_path, PLUGIN_DISABLED_SUFFIX, NULL);
    g_unlink(off_path);
    GFile *dest = g_file_new_for_path(dest_path);
    gboolean ok = move
        ? g_file_move(source, dest, G_FILE_COPY_OVERWRITE, NULL, NULL, NULL,
                      NULL)
        : g_file_copy(source, dest, G_FILE_COPY_OVERWRITE, NULL, NULL, NULL,
                      NULL);
    g_object_unref(dest);
    return ok;
}

#ifdef G_OS_UNIX
static int
plugin_open_staging_dir(void)
{
    g_autofree char *dir = plugins_staging_dir();
    return open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}
#endif

static int
plugin_open_staged(const char *name)
{
#ifdef G_OS_UNIX
    int dfd = plugin_open_staging_dir();
    if (dfd < 0) return -1;
    int fd = openat(dfd, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    close(dfd);
    return fd;
#else
    g_autofree char *dir = plugins_staging_dir();
    g_autofree char *path = g_build_filename(dir, name, NULL);
    return g_open(path, O_RDONLY | O_BINARY, 0);
#endif
}

static gboolean
plugin_copy_fd(int in, int out, GChecksum *sum)
{
    guint8 buf[65536];
    gsize total = 0;
    for (;;) {
        gssize n = read(in, buf, sizeof buf);
        if (n == 0) return TRUE;
        if (n < 0) return FALSE;
        total += (gsize)n;
        if (total > PLUGIN_PACKAGE_MAX) return FALSE;
        for (gssize off = 0; off < n;) {
            gssize w = write(out, buf + off, (size_t)(n - off));
            if (w <= 0) return FALSE;
            off += w;
        }
        g_checksum_update(sum, buf, n);
    }
}

static gboolean
plugin_take_staged(PluginRequest *r)
{
    int in = plugin_open_staged(r->name);
    if (in < 0) return FALSE;
    struct stat st;
    if (fstat(in, &st) != 0 || !S_ISREG(st.st_mode)) {
        close(in);
        return FALSE;
    }
    g_autofree char *pending = plugins_pending_dir();
    if (g_mkdir_with_parents(pending, 0700) != 0) {
        close(in);
        return FALSE;
    }
    g_autofree char *leaf = g_strdup_printf("%08x%08x", g_random_int(),
                                            g_random_int());
    char *copy = g_build_filename(pending, leaf, NULL);
    int out = g_open(copy, O_WRONLY | O_CREAT | O_EXCL | O_BINARY, 0600);
    if (out < 0) {
        close(in);
        g_free(copy);
        return FALSE;
    }
    GChecksum *sum = g_checksum_new(G_CHECKSUM_SHA256);
    gboolean ok = plugin_copy_fd(in, out, sum);
    close(in);
    if (close(out) != 0) ok = FALSE;
    if (ok) {
        r->copy = copy;
        r->digest = g_strdup(g_checksum_get_string(sum));
    } else {
        g_unlink(copy);
        g_free(copy);
    }
    g_checksum_free(sum);
    return ok;
}

static void
plugin_discard_staged(const char *name)
{
#ifdef G_OS_UNIX
    int dfd = plugin_open_staging_dir();
    if (dfd < 0) return;
    unlinkat(dfd, name, 0);
    close(dfd);
#else
    g_autofree char *dir = plugins_staging_dir();
    g_autofree char *path = g_build_filename(dir, name, NULL);
    g_unlink(path);
#endif
}

static void
plugin_install_copy(PluginRequest *r)
{
    GFile *source = g_file_new_for_path(r->copy);
    if (plugin_install_file(source, r->name, TRUE))
        g_clear_pointer(&r->copy, g_free);
    g_object_unref(source);
}

static void
on_plugin_confirmed(GObject *src, GAsyncResult *res, gpointer data)
{
    PluginRequest *r = data;
    gboolean yes =
        gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(src), res, NULL) == 1;
    if (g_str_equal(r->op, "remove")) {
        if (yes) plugin_remove(r->name);
    } else if (g_str_equal(r->op, "enable")) {
        if (yes) plugin_switch(r->name, TRUE);
    } else if (yes) {
        plugin_install_copy(r);
    }
    if (r->copy) ns_proc_view_reload_settings(r->view);
    plugin_request_free(r);
}

static void
plugin_confirm(GtkWindow *parent, PluginRequest *r)
{
    gboolean removing = g_str_equal(r->op, "remove");
    gboolean enabling = g_str_equal(r->op, "enable");
    const char *title = removing   ? ns_i18n("Remove this plug-in?")
                        : enabling ? ns_i18n("Turn on this plug-in?")
                                   : ns_i18n("Install this plug-in?");
    const char *accept = removing   ? ns_i18n("Remove")
                         : enabling ? ns_i18n("Turn On")
                                    : ns_i18n("Install");
    g_autofree char *shown = enabling
        ? g_strndup(r->name, strlen(r->name) - strlen(PLUGIN_DISABLED_SUFFIX))
        : g_strdup(r->name);
    GtkAlertDialog *dialog = gtk_alert_dialog_new("%s", title);
    g_autofree char *detail = g_strconcat(
        shown, "\n\n",
        removing
            ? ns_i18n("Its files are deleted from this computer.")
            : ns_i18n("A plug-in can read and change the pages you visit. "
                      "It becomes active in newly opened tabs."),
        r->digest ? "\n\nSHA-256: " : NULL, r->digest, NULL);
    gtk_alert_dialog_set_detail(dialog, detail);
    const char *buttons[] = { ns_i18n("Cancel"), accept, NULL };
    gtk_alert_dialog_set_buttons(dialog, buttons);
    gtk_alert_dialog_set_cancel_button(dialog, 0);
    gtk_alert_dialog_set_default_button(dialog, 0);
    gtk_alert_dialog_set_modal(dialog, TRUE);
    gtk_alert_dialog_choose(dialog, parent, NULL, on_plugin_confirmed, r);
    g_object_unref(dialog);
}

static void
on_plugin_file_chosen(GObject *src, GAsyncResult *res, gpointer data)
{
    (void)data;
    GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(src), res, NULL);
    if (!file) return;
    g_autofree char *name = g_file_get_basename(file);
    if (name) plugin_install_file(file, name, FALSE);
    g_object_unref(file);
}

static void
plugin_choose_file(GtkWindow *parent)
{
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, ns_i18n("Install"));
    GtkFileFilter *filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, ns_i18n("Plug-ins"));
    gtk_file_filter_add_suffix(filter, "xpi");
    gtk_file_filter_add_suffix(filter, "crx");
    gtk_file_filter_add_suffix(filter, "zip");
    GListStore *filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
    g_list_store_append(filters, filter);
    gtk_file_dialog_set_filters(dialog, G_LIST_MODEL(filters));
    gtk_file_dialog_set_default_filter(dialog, filter);
    gtk_file_dialog_set_modal(dialog, TRUE);
    gtk_file_dialog_open(dialog, parent, NULL, on_plugin_file_chosen, NULL);
    g_object_unref(filters);
    g_object_unref(filter);
    g_object_unref(dialog);
}

void
ns_plugins_handle_request(GtkWindow *parent, NsProcView *view,
                          const char *request)
{
    if (!request || !*request) return;
    const char *space = strchr(request, ' ');
    g_autofree char *op = space ? g_strndup(request, (gsize)(space - request))
                                : g_strdup(request);
    g_autofree char *name =
        space ? g_uri_unescape_string(space + 1, NULL) : NULL;
    if (g_str_equal(op, "choose")) {
        plugin_choose_file(parent);
        return;
    }
    if (!plugin_name_ok(name)) return;
    if (g_str_equal(op, "disable")) {
        plugin_switch(name, FALSE);
    } else if ((g_str_equal(op, "enable") &&
                g_str_has_suffix(name, PLUGIN_DISABLED_SUFFIX)) ||
               g_str_equal(op, "remove") ||
               (g_str_equal(op, "staged") && plugin_is_package_name(name))) {
        PluginRequest *r = g_new0(PluginRequest, 1);
        r->op = g_strdup(op);
        r->name = g_strdup(name);
        r->view = ns_proc_view_ref(view);
        if (g_str_equal(op, "staged")) {
            gboolean taken = plugin_take_staged(r);
            plugin_discard_staged(name);
            if (!taken) {
                ns_proc_view_reload_settings(view);
                plugin_request_free(r);
                return;
            }
        }
        plugin_confirm(parent, r);
    }
}
