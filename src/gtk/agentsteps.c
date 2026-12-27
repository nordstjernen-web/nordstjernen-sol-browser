/* Nordstjernen: the list of steps the agent took between two answers, folded once the turn is over. */

#include "agentsteps.h"

#include <string.h>

#include "agentfx.h"
#include "i18n.h"
#include "icons.h"
#include "procview.h"
#include "uiscale.h"

#define STEPS_TEXT_SHOWN 48
#define STEPS_WHY_SHOWN  160
#define STEPS_FOLD_FROM  3

typedef struct {
    GtkWidget *row;
    GtkWidget *mark;
    GtkWidget *icon;
    GtkWidget *live;
    GtkWidget *label;
    GtkWidget *why;
    GtkWidget *time;
    RjValue   *input;
    gint64     started_us;
    gboolean   done;
} Step;

struct NsAgentSteps {
    GtkWidget  *root;
    GtkWidget  *list;
    GtkWidget  *reveal;
    GHashTable *steps;
    gint64      started_us;
    gint64      ended_us;
};

static void
step_free(gpointer data)
{
    Step *step = data;
    rj_free(step->input);
    g_free(step);
}

NsAgentSteps *
ns_agent_steps_new(void)
{
    NsAgentSteps *s = g_new0(NsAgentSteps, 1);
    s->steps = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, step_free);
    s->started_us = s->ended_us = g_get_monotonic_time();
    s->root = g_object_ref_sink(gtk_box_new(GTK_ORIENTATION_VERTICAL, 0));
    s->list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    s->reveal = gtk_revealer_new();
    gtk_revealer_set_reveal_child(GTK_REVEALER(s->reveal), TRUE);
    gtk_revealer_set_child(GTK_REVEALER(s->reveal), s->list);
    gtk_box_append(GTK_BOX(s->root), s->reveal);
    return s;
}

void
ns_agent_steps_free(NsAgentSteps *s)
{
    if (!s)
        return;
    g_hash_table_unref(s->steps);
    g_object_unref(s->root);
    g_free(s);
}

GtkWidget *
ns_agent_steps_widget(NsAgentSteps *s)
{
    return s->root;
}

gboolean
ns_agent_steps_has(NsAgentSteps *s, const char *call_id)
{
    return g_hash_table_contains(s->steps, call_id);
}

gboolean
ns_agent_steps_live(NsAgentSteps *s)
{
    GHashTableIter it;
    gpointer value;
    g_hash_table_iter_init(&it, s->steps);
    while (g_hash_table_iter_next(&it, NULL, &value))
        if (!((Step *)value)->done)
            return TRUE;
    return FALSE;
}

char *
ns_agent_shorten(const char *text, glong max_chars)
{
    if (g_utf8_strlen(text, -1) <= max_chars)
        return g_strdup(text);
    char *cut = g_utf8_substring(text, 0, max_chars);
    char *out = g_strconcat(cut, "\u2026", NULL);
    g_free(cut);
    return out;
}

char *
ns_agent_filled(const char *pattern, const char *value)
{
    const char *slot = strstr(pattern, "%s");
    if (!slot)
        return g_strdup(pattern);
    return g_strdup_printf("%.*s%s%s", (int)(slot - pattern), pattern, value,
                           slot + 2);
}

static char *
quoted(const char *verb, const char *text)
{
    char *shown = ns_agent_shorten(text, STEPS_TEXT_SHOWN);
    char *out = g_strdup_printf("%s \u201c%s\u201d", verb, shown);
    g_free(shown);
    return out;
}

static char *
target_name(const char *output, const char *prefix)
{
    const char *line = output ? strstr(output, prefix) : NULL;
    if (!line)
        return NULL;
    line += strlen(prefix);
    const char *quote = strchr(line, '"');
    const char *eol = strchr(line, '\n');
    if (!quote || (eol && quote > eol)) {
        gsize n = strcspn(line, " \n[");
        return n ? g_strndup(line, n) : NULL;
    }
    GString *name = g_string_new(NULL);
    for (const char *c = quote + 1; *c && *c != '"' && *c != '\n'; c++) {
        if (*c == '\\' && c[1])
            c++;
        g_string_append_c(name, *c);
    }
    return g_string_free(name, name->len == 0);
}

static char *
url_host_label(const char *url)
{
    char *host = url ? ns_proc_url_host(url) : NULL;
    if (host && *host)
        return host;
    g_free(host);
    return url ? ns_agent_shorten(url, STEPS_TEXT_SHOWN) : NULL;
}

static char *
step_text(const char *tool, gboolean done, const RjValue *input,
          const char *output)
{
    if (!strcmp(tool, "highlight"))
        return g_strdup(done ? ns_i18n("Marked the passages in the page")
                             : ns_i18n("Marking the passages"));
    const char *verb = NULL;
    char *object = NULL;
    if (!strcmp(tool, "navigate") || !strcmp(tool, "tabs_create")) {
        const char *url = rj_get_str(input, "url");
        if (url && !g_ascii_strcasecmp(url, "back"))
            return g_strdup(ns_i18n("Went back"));
        if (url && !g_ascii_strcasecmp(url, "forward"))
            return g_strdup(ns_i18n("Went forward"));
        verb = done ? ns_i18n("Opened") : ns_i18n("Opening");
        object = url_host_label(url);
        if (!object)
            return g_strdup(done ? ns_i18n("Opened a tab")
                                 : ns_i18n("Opening a tab"));
        char *out = g_strdup_printf("%s %s", verb, object);
        g_free(object);
        return out;
    }
    if (!strcmp(tool, "read_page") || !strcmp(tool, "get_page_text"))
        return g_strdup(done ? ns_i18n("Read the page")
                             : ns_i18n("Reading the page"));
    if (!strcmp(tool, "screenshot"))
        return g_strdup(done ? ns_i18n("Looked at the page")
                             : ns_i18n("Looking at the page"));
    if (!strcmp(tool, "find")) {
        const char *query = rj_get_str(input, "query");
        if (!query || strpbrk(query, "#.[>=:"))
            return g_strdup(done ? ns_i18n("Looked for an element")
                                 : ns_i18n("Looking for an element"));
        return quoted(done ? ns_i18n("Looked for") : ns_i18n("Looking for"),
                      query);
    }
    if (!strcmp(tool, "click") || !strcmp(tool, "double_click") ||
        !strcmp(tool, "hover")) {
        gboolean hover = !strcmp(tool, "hover");
        verb = hover ? (done ? ns_i18n("Pointed at") : ns_i18n("Pointing"))
                     : (done ? ns_i18n("Clicked") : ns_i18n("Clicking"));
        object = done ? target_name(output, "Target: ") : NULL;
        char *out = object ? quoted(verb, object) : g_strdup(verb);
        g_free(object);
        return out;
    }
    if (!strcmp(tool, "type")) {
        const char *text = rj_get_str(input, "text");
        verb = done ? ns_i18n("Typed") : ns_i18n("Typing");
        return text ? quoted(verb, text) : g_strdup(verb);
    }
    if (!strcmp(tool, "key")) {
        const char *keys = rj_get_str(input, "keys");
        verb = done ? ns_i18n("Pressed") : ns_i18n("Pressing");
        return keys ? g_strdup_printf("%s %s", verb, keys) : g_strdup(verb);
    }
    if (!strcmp(tool, "form_input")) {
        object = done ? target_name(output, "Set ") : NULL;
        verb = done ? ns_i18n("Filled in") : ns_i18n("Filling in a field");
        char *out = object ? quoted(verb, object)
                           : g_strdup(done ? ns_i18n("Filled in a field") : verb);
        g_free(object);
        return out;
    }
    if (!strcmp(tool, "scroll"))
        return g_strdup(done ? ns_i18n("Scrolled") : ns_i18n("Scrolling"));
    if (!strcmp(tool, "javascript"))
        return g_strdup(done ? ns_i18n("Ran a script")
                             : ns_i18n("Running a script"));
    if (!strcmp(tool, "reload"))
        return g_strdup(done ? ns_i18n("Reloaded the page")
                             : ns_i18n("Reloading the page"));
    if (!strcmp(tool, "wait"))
        return g_strdup(done ? ns_i18n("Waited") : ns_i18n("Waiting"));
    if (!strcmp(tool, "tabs_list"))
        return g_strdup(ns_i18n("Checked the tabs"));
    if (!strcmp(tool, "tabs_close"))
        return g_strdup(ns_i18n("Closed a tab"));
    if (!strcmp(tool, "tab_select"))
        return g_strdup(ns_i18n("Switched tab"));
    return g_strdup(tool);
}

const char *
ns_agent_step_icon(const char *tool)
{
    static const struct { const char *tool; const char *icon; } icons[] = {
        { "navigate",      "nordstjernen-globe-symbolic" },
        { "tabs_create",   "nordstjernen-globe-symbolic" },
        { "reload",        "nordstjernen-reload-symbolic" },
        { "read_page",     "nordstjernen-agent-read-symbolic" },
        { "get_page_text", "nordstjernen-agent-read-symbolic" },
        { "screenshot",    "nordstjernen-agent-look-symbolic" },
        { "find",          "nordstjernen-agent-find-symbolic" },
        { "highlight",     "nordstjernen-agent-mark-symbolic" },
        { "click",         "nordstjernen-agent-click-symbolic" },
        { "double_click",  "nordstjernen-agent-click-symbolic" },
        { "hover",         "nordstjernen-agent-click-symbolic" },
        { "type",          "nordstjernen-agent-type-symbolic" },
        { "key",           "nordstjernen-agent-type-symbolic" },
        { "form_input",    "nordstjernen-agent-fill-symbolic" },
        { "scroll",        "nordstjernen-agent-scroll-symbolic" },
        { "javascript",    "nordstjernen-agent-script-symbolic" },
        { "wait",          "nordstjernen-agent-wait-symbolic" },
        { "tabs_list",     "nordstjernen-agent-tabs-symbolic" },
        { "tabs_close",    "nordstjernen-agent-tabs-symbolic" },
        { "tab_select",    "nordstjernen-agent-tabs-symbolic" },
    };
    for (gsize i = 0; i < G_N_ELEMENTS(icons); i++)
        if (!strcmp(tool, icons[i].tool))
            return icons[i].icon;
    return "nordstjernen-agent-symbolic";
}

static GtkWidget *
step_label(const char *css_class)
{
    GtkWidget *l = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(l), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 24);
    gtk_widget_set_hexpand(l, TRUE);
    gtk_widget_add_css_class(l, css_class);
    return l;
}

static Step *
step_new(NsAgentSteps *s, const char *call_id, const char *tool)
{
    Step *step = g_new0(Step, 1);
    step->started_us = g_get_monotonic_time();
    step->row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(step->row, "ns-agent-step-row");
    gtk_widget_add_css_class(step->row, "ns-agent-in");
    step->mark = ns_agent_mark_new(NS_AGENT_MARK_RING, ns_ui_px(13));
    gtk_widget_add_css_class(step->mark, "ns-agent-glyph");
    gtk_widget_add_css_class(step->mark, "ns-busy");
    gtk_widget_set_valign(step->mark, GTK_ALIGN_CENTER);
    step->icon = ns_icon_image_new(ns_agent_step_icon(tool));
    gtk_widget_add_css_class(step->icon, "ns-agent-glyph");
    gtk_widget_set_valign(step->icon, GTK_ALIGN_CENTER);
    gtk_widget_set_visible(step->icon, FALSE);
    step->live = ns_agent_shimmer_new("");
    gtk_widget_set_hexpand(step->live, TRUE);
    gtk_widget_set_valign(step->live, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(step->live, "ns-agent-step");
    gtk_widget_add_css_class(step->live, "ns-live");
    GtkWidget *words = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_valign(words, GTK_ALIGN_CENTER);
    step->label = step_label("ns-agent-step");
    step->why = step_label("ns-agent-why");
    gtk_label_set_ellipsize(GTK_LABEL(step->why), PANGO_ELLIPSIZE_NONE);
    gtk_label_set_wrap(GTK_LABEL(step->why), TRUE);
    gtk_widget_set_margin_bottom(step->why, ns_ui_px(4));
    gtk_widget_set_visible(step->label, FALSE);
    gtk_widget_set_visible(step->why, FALSE);
    gtk_box_append(GTK_BOX(words), step->label);
    gtk_box_append(GTK_BOX(words), step->why);
    step->time = gtk_label_new("");
    gtk_widget_add_css_class(step->time, "ns-agent-time");
    GtkWidget *parts[] = { step->mark, step->icon, step->live, words,
                           step->time };
    for (gsize i = 0; i < G_N_ELEMENTS(parts); i++)
        gtk_box_append(GTK_BOX(step->row), parts[i]);
    gtk_box_append(GTK_BOX(s->list), step->row);
    g_hash_table_insert(s->steps, g_strdup(call_id), step);
    return step;
}

static void
step_settle(NsAgentSteps *s, Step *step)
{
    if (step->done)
        return;
    step->done = TRUE;
    s->ended_us = g_get_monotonic_time();
    gtk_widget_set_visible(step->mark, FALSE);
    gtk_widget_set_visible(step->live, FALSE);
    gtk_widget_set_visible(step->icon, TRUE);
    gtk_widget_set_visible(step->label, TRUE);
    gint64 secs = (s->ended_us - step->started_us + G_USEC_PER_SEC / 2) /
                  G_USEC_PER_SEC;
    if (secs < 1)
        return;
    char *text = g_strdup_printf("%" G_GINT64_FORMAT " s", secs);
    gtk_label_set_text(GTK_LABEL(step->time), text);
    g_free(text);
}

static void
step_show_failure(Step *step, const char *output)
{
    ns_icon_image_set(GTK_IMAGE(step->icon), "nordstjernen-warning-symbolic");
    gtk_widget_add_css_class(step->row, "ns-failed");
    gtk_widget_set_valign(step->icon, GTK_ALIGN_START);
    gtk_widget_set_margin_top(step->icon, ns_ui_px(5));
    if (!output || !*output)
        return;
    if (g_str_has_prefix(output, "Error: "))
        output += strlen("Error: ");
    char *line = g_strndup(output, strcspn(output, "\n"));
    char *why = strstr(line, "password or payment field")
        ? g_strdup(ns_i18n("Password and payment fields are left to you."))
        : ns_agent_shorten(line, STEPS_WHY_SHOWN);
    gtk_label_set_text(GTK_LABEL(step->why), why);
    gtk_widget_set_visible(step->why, TRUE);
    g_free(why);
    g_free(line);
}

char *
ns_agent_steps_update(NsAgentSteps *s, const char *call_id, const char *tool,
                      NsAgentChatToolState state, const RjValue *input,
                      const char *output)
{
    Step *step = g_hash_table_lookup(s->steps, call_id);
    if (!step)
        step = step_new(s, call_id, tool);
    if (step->done)
        return NULL;
    if (input && input->type == RJ_OBJ && input->keys->len > 0) {
        rj_free(step->input);
        step->input = rj_copy(input);
    }
    gboolean failed = state == NS_AGENT_CHAT_TOOL_FAILED;
    char *text = step_text(tool, state == NS_AGENT_CHAT_TOOL_DONE,
                           failed && !strcmp(tool, "type") ? NULL : step->input,
                           failed ? NULL : output);
    if (failed) {
        char *not_done = ns_agent_filled(ns_i18n("Not done: %s"), text);
        g_free(text);
        text = not_done;
    }
    gtk_label_set_text(GTK_LABEL(step->label), text);
    ns_agent_shimmer_set_text(step->live, text);
    if (state == NS_AGENT_CHAT_TOOL_PENDING)
        return text;
    g_free(text);
    step_settle(s, step);
    if (failed)
        step_show_failure(step, output);
    return NULL;
}

void
ns_agent_steps_settle(NsAgentSteps *s)
{
    GHashTableIter it;
    gpointer value;
    g_hash_table_iter_init(&it, s->steps);
    while (g_hash_table_iter_next(&it, NULL, &value))
        step_settle(s, value);
}

static void
on_fold_clicked(GtkButton *b, gpointer data)
{
    GtkRevealer *reveal = GTK_REVEALER(data);
    gboolean open = !gtk_revealer_get_reveal_child(reveal);
    gtk_revealer_set_reveal_child(reveal, open);
    gtk_accessible_update_state(GTK_ACCESSIBLE(b), GTK_ACCESSIBLE_STATE_EXPANDED,
                                open, -1);
}

void
ns_agent_steps_fold(NsAgentSteps *s)
{
    guint n = g_hash_table_size(s->steps);
    if (n < STEPS_FOLD_FROM)
        return;
    gint64 secs = (s->ended_us - s->started_us + G_USEC_PER_SEC / 2) /
                  G_USEC_PER_SEC;
    char *count = g_strdup_printf("%u", n);
    char *title = ns_agent_filled(ns_i18n("%s steps"), count);
    char *text = secs > 0
        ? g_strdup_printf("%s, %" G_GINT64_FORMAT " s", title, secs)
        : g_strdup(title);
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 7);
    gtk_box_append(GTK_BOX(row), gtk_label_new(text));
    gtk_box_append(GTK_BOX(row),
                   ns_icon_image_new("nordstjernen-agent-chevron-symbolic"));
    GtkWidget *fold = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(fold), row);
    gtk_widget_add_css_class(fold, "ns-agent-fold");
    gtk_widget_set_halign(fold, GTK_ALIGN_START);
    gtk_accessible_update_state(GTK_ACCESSIBLE(fold),
                                GTK_ACCESSIBLE_STATE_EXPANDED, FALSE, -1);
    g_signal_connect(fold, "clicked", G_CALLBACK(on_fold_clicked), s->reveal);
    gtk_box_prepend(GTK_BOX(s->root), fold);
    gtk_revealer_set_reveal_child(GTK_REVEALER(s->reveal), FALSE);
    g_free(text);
    g_free(title);
    g_free(count);
}
