/* Nordstjernen — shell-side install, removal and switching of browser plug-ins. */

#include "plugins.h"

#include <string.h>

#include <glib/gstdio.h>

#include "config.h"
#include "i18n.h"

#define PLUGIN_DISABLED_SUFFIX ".disabled"
#define PLUGIN_NAME_MAX 120
#define PLUGIN_SESSION_ENV "NS_EXT_SESSION"

typedef struct {
    char *op;
    char *name;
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

static void plugin_remove_tree(const char *path);

static void
plugins_begin_session(void)
{
    static gsize once;
    if (!g_once_init_enter(&once)) return;
    g_autofree char *sessions = g_build_filename(
        g_get_user_cache_dir(), NS_APP_DIR_NAME, "ext-session", NULL);
    plugin_remove_tree(sessions);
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
    g_free(r->op);
    g_free(r->name);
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

static void
plugin_install_staged(const char *name)
{
    g_autofree char *dir = plugins_staging_dir();
    g_autofree char *path = g_build_filename(dir, name, NULL);
    GFile *source = g_file_new_for_path(path);
    plugin_install_file(source, name, TRUE);
    g_object_unref(source);
}

static void
plugin_discard_staged(const char *name)
{
    g_autofree char *dir = plugins_staging_dir();
    g_autofree char *path = g_build_filename(dir, name, NULL);
    g_unlink(path);
}

static void
on_plugin_confirmed(GObject *src, GAsyncResult *res, gpointer data)
{
    PluginRequest *r = data;
    gboolean yes =
        gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(src), res, NULL) == 1;
    if (g_str_equal(r->op, "remove")) {
        if (yes) plugin_remove(r->name);
    } else if (yes) {
        plugin_install_staged(r->name);
    } else {
        plugin_discard_staged(r->name);
    }
    plugin_request_free(r);
}

static void
plugin_confirm(GtkWindow *parent, PluginRequest *r)
{
    gboolean removing = g_str_equal(r->op, "remove");
    GtkAlertDialog *dialog = gtk_alert_dialog_new(
        "%s", removing ? ns_i18n("Remove this plug-in?")
                       : ns_i18n("Install this plug-in?"));
    g_autofree char *detail = g_strconcat(
        r->name, "\n\n",
        removing
            ? ns_i18n("Its files are deleted from this computer.")
            : ns_i18n("A plug-in can read and change the pages you visit. "
                      "It becomes active in newly opened tabs."),
        NULL);
    gtk_alert_dialog_set_detail(dialog, detail);
    const char *buttons[] = {
        ns_i18n("Cancel"),
        removing ? ns_i18n("Remove") : ns_i18n("Install"),
        NULL
    };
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
    gtk_file_dialog_set_title(dialog, ns_i18n("Install plug-in from file"));
    GtkFileFilter *filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, ns_i18n("Plug-in packages"));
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
ns_plugins_handle_request(GtkWindow *parent, const char *request)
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
    if (g_str_equal(op, "enable") || g_str_equal(op, "disable")) {
        plugin_switch(name, g_str_equal(op, "enable"));
    } else if (g_str_equal(op, "remove") ||
               (g_str_equal(op, "staged") && plugin_is_package_name(name))) {
        PluginRequest *r = g_new0(PluginRequest, 1);
        r->op = g_strdup(op);
        r->name = g_strdup(name);
        plugin_confirm(parent, r);
    }
}
