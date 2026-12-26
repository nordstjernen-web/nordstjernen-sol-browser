/* Nordstjernen: the window that lists what the agent read, did and was refused, from the log on this device. */

#include "agentactivity.h"

#include <string.h>

#include "agentsession.h"
#include "agentsteps.h"
#include "i18n.h"
#include "icons.h"
#include "uiscale.h"

#define ACTIVITY_ROWS_MAX 400

static const struct {
    const char *step;
    const char *tool;
    const char *text;
} step_words[] = {
    { "readPage",    "read_page",     "Read the page" },
    { "pageText",    "get_page_text", "Read the page" },
    { "find",        "find",          "Looked for an element" },
    { "highlight",   "highlight",     "Marked the passages in the page" },
    { "screenshot",  "screenshot",    "Looked at the page" },
    { "console",     "screenshot",    "Read the console" },
    { "click",       "click",         "Clicked" },
    { "hover",       "hover",         "Pointed at an element" },
    { "scroll",      "scroll",        "Scrolled" },
    { "text",        "type",          "Typed" },
    { "typing",      "type",          "Typed" },
    { "key",         "key",           "Pressed a key" },
    { "setValue",    "form_input",    "Filled in a field" },
    { "form_input",  "form_input",    "Filled in a field" },
    { "run",         "javascript",    "Ran a script" },
    { "eval",        "javascript",    "Ran a script" },
    { "navigate",    "navigate",      "Opened a page" },
    { "tab_new",     "tabs_create",   "Opened a tab" },
    { "tab_select",  "tab_select",    "Switched tab" },
    { "tab_close",   "tabs_close",    "Closed a tab" },
};

static char *
entry_text(const char *what, const char *detail, const char **icon)
{
    gboolean script = !strcmp(detail, "script");
    *icon = "nordstjernen-agent-check-symbolic";
    if (!strcmp(what, "allowed"))
        return g_strdup(script ? ns_i18n("You let a script run")
                               : ns_i18n("You allowed the agent"));
    if (!strcmp(what, "always"))
        return g_strdup(script ? ns_i18n("You allowed scripts for the chat")
                               : ns_i18n("You always allow the agent"));
    if (!strcmp(what, "denied")) {
        *icon = "nordstjernen-agent-block-symbolic";
        return g_strdup(script ? ns_i18n("You stopped a script")
                               : ns_i18n("You did not allow the agent"));
    }
    const char *text = detail;
    for (gsize i = 0; i < G_N_ELEMENTS(step_words); i++) {
        if (strcmp(step_words[i].step, detail) != 0)
            continue;
        text = ns_i18n(step_words[i].text);
        *icon = ns_agent_step_icon(step_words[i].tool);
    }
    if (strcmp(what, "refused") != 0)
        return g_strdup(text);
    *icon = "nordstjernen-agent-block-symbolic";
    return ns_agent_filled(ns_i18n("Refused: %s"), text);
}

static GtkWidget *
cell(const char *text, const char *css_class)
{
    GtkWidget *l = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(l), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
    gtk_widget_add_css_class(l, css_class);
    return l;
}

static void
list_add(GtkWidget *list, GtkWidget *child, const char *css_class)
{
    GtkWidget *row = gtk_list_box_row_new();
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
    gtk_list_box_row_set_selectable(GTK_LIST_BOX_ROW(row), FALSE);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), child);
    if (css_class)
        gtk_widget_add_css_class(row, css_class);
    gtk_list_box_append(GTK_LIST_BOX(list), row);
}

static void
list_add_day(GtkWidget *list, const char *day)
{
    int y = 0, m = 0, d = 0;
    char *text = NULL;
    if (sscanf(day, "%d-%d-%d", &y, &m, &d) == 3) {
        GDateTime *when = g_date_time_new_local(y, m, d, 0, 0, 0);
        text = when ? g_date_time_format(when, "%x") : NULL;
        g_clear_pointer(&when, g_date_time_unref);
    }
    GtkWidget *label = gtk_label_new(text ? text : day);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    list_add(list, label, "ns-day");
    g_free(text);
}

static void
list_add_entry(GtkWidget *list, char **part)
{
    const char *icon = NULL;
    char *text = entry_text(part[1], part[2], &icon);
    char *time = g_strndup(part[0] + 11, 5);
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, ns_ui_px(10));
    GtkWidget *what = cell(text, "ns-agent-activity-what");
    gtk_widget_set_hexpand(what, TRUE);
    gtk_box_append(GTK_BOX(row), cell(time, "ns-agent-activity-time"));
    gtk_box_append(GTK_BOX(row), ns_icon_image_new(icon));
    gtk_box_append(GTK_BOX(row), what);
    const char *host = strstr(part[3], "://");
    gtk_box_append(GTK_BOX(row), cell(host ? host + 3 : part[3],
                                      "ns-agent-activity-site"));
    list_add(list, row, strcmp(part[1], "refused") ? NULL : "ns-refused");
    g_free(time);
    g_free(text);
}

static void
list_fill(GtkWidget *list)
{
    gtk_list_box_remove_all(GTK_LIST_BOX(list));
    char *path = ns_agent_log_path();
    char *text = NULL;
    g_file_get_contents(path, &text, NULL, NULL);
    char *valid = g_utf8_make_valid(text ? text : "", -1);
    char **lines = g_strsplit(valid, "\n", -1);
    char *day = NULL;
    int shown = 0;
    for (int i = (int)g_strv_length(lines) - 1;
         i >= 0 && shown < ACTIVITY_ROWS_MAX; i--) {
        char **part = g_strsplit(lines[i], "\t", 4);
        if (g_strv_length(part) == 4 && strlen(part[0]) == 19 &&
            strcmp(part[1], "waiting") != 0) {
            char *row_day = g_strndup(part[0], 10);
            if (g_strcmp0(row_day, day) != 0)
                list_add_day(list, row_day);
            g_free(day);
            day = row_day;
            list_add_entry(list, part);
            shown++;
        }
        g_strfreev(part);
    }
    g_free(day);
    g_strfreev(lines);
    g_free(valid);
    g_free(text);
    g_free(path);
}

static void
on_clear(GtkButton *b, gpointer data)
{
    (void)b;
    char *path = ns_agent_log_path();
    g_file_set_contents_full(path, "", 0, G_FILE_SET_CONTENTS_CONSISTENT, 0600,
                             NULL);
    g_free(path);
    list_fill(data);
}

void
ns_agent_activity_show(GtkWindow *parent)
{
    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), ns_i18n("Agent activity"));
    gtk_window_set_default_size(GTK_WINDOW(win), ns_ui_px(620), ns_ui_px(560));
    if (parent) {
        gtk_window_set_transient_for(GTK_WINDOW(win), parent);
        gtk_window_set_destroy_with_parent(GTK_WINDOW(win), TRUE);
        if (gtk_widget_has_css_class(GTK_WIDGET(parent), "ns-dark"))
            gtk_widget_add_css_class(win, "ns-dark");
    }
    GtkWidget *list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(list), GTK_SELECTION_NONE);
    GtkWidget *empty = gtk_label_new(
        ns_i18n("Nothing yet. Every page the agent reads and every step it "
                "takes is listed here."));
    gtk_label_set_wrap(GTK_LABEL(empty), TRUE);
    gtk_widget_add_css_class(empty, "ns-agent-activity-empty");
    gtk_list_box_set_placeholder(GTK_LIST_BOX(list), empty);
    list_fill(list);
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list);
    GtkWidget *note = gtk_label_new(
        ns_i18n("Kept on this device. The browser does not send it anywhere."));
    gtk_label_set_xalign(GTK_LABEL(note), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(note), TRUE);
    gtk_widget_set_hexpand(note, TRUE);
    GtkWidget *clear = gtk_button_new_with_label(ns_i18n("Clear the log"));
    g_signal_connect(clear, "clicked", G_CALLBACK(on_clear), list);
    GtkWidget *foot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, ns_ui_px(12));
    gtk_widget_add_css_class(foot, "ns-agent-activity-foot");
    gtk_box_append(GTK_BOX(foot), note);
    gtk_box_append(GTK_BOX(foot), clear);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "ns-agent-activity");
    gtk_box_append(GTK_BOX(box), scroll);
    gtk_box_append(GTK_BOX(box), foot);
    gtk_window_set_child(GTK_WINDOW(win), box);
    gtk_window_present(GTK_WINDOW(win));
}
