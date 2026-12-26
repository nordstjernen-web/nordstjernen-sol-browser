/* Nordstjernen: shows an answer of the agent, written in Markdown, as native widgets while it arrives. */

#include "agentanswer.h"

#include <string.h>

#include "i18n.h"
#include "icons.h"
#include "uiscale.h"

#define ANSWER_CODE_OPEN  "<span font_family=\"monospace\" size=\"92%\">"
#define ANSWER_CODE_CLOSE "</span>"
#define ANSWER_COPIED_MS  1500

typedef enum {
    BLOCK_TEXT,
    BLOCK_HEADING,
    BLOCK_ITEM,
    BLOCK_QUOTE,
    BLOCK_CODE,
    BLOCK_TABLE,
    BLOCK_RULE
} BlockKind;

typedef struct {
    BlockKind  kind;
    GString   *text;
    char      *marker;
    int        indent;
    GtkWidget *widget;
    GtkWidget *label;
} Block;

typedef struct {
    GPtrArray    *blocks;
    NsAgentOpenFn open;
    gpointer      user_data;
} Answer;

static void
block_free(gpointer data)
{
    Block *b = data;
    g_string_free(b->text, TRUE);
    g_free(b->marker);
    g_free(b);
}

static void
answer_free(gpointer data)
{
    Answer *a = data;
    g_ptr_array_unref(a->blocks);
    g_free(a);
}

GtkWidget *
ns_agent_label(const char *text, const char *css_class)
{
    GtkWidget *l = gtk_label_new(text);
    gtk_label_set_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(l), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_xalign(GTK_LABEL(l), 0.0f);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 24);
    gtk_label_set_selectable(GTK_LABEL(l), TRUE);
    gtk_widget_set_can_focus(l, FALSE);
    gtk_widget_add_css_class(l, css_class);
    return l;
}

static gboolean
copy_button_rest(gpointer data)
{
    ns_icon_button_set(GTK_BUTTON(data), "nordstjernen-agent-copy-symbolic");
    return G_SOURCE_REMOVE;
}

static void
on_copy_clicked(GtkButton *b, gpointer data)
{
    (void)data;
    gdk_clipboard_set_text(gtk_widget_get_clipboard(GTK_WIDGET(b)),
                           g_object_get_data(G_OBJECT(b), "ns-copy-text"));
    ns_icon_button_set(b, "nordstjernen-agent-check-symbolic");
    g_timeout_add_full(G_PRIORITY_DEFAULT, ANSWER_COPIED_MS, copy_button_rest,
                       g_object_ref(b), g_object_unref);
}

GtkWidget *
ns_agent_copy_button(const char *text, const char *tooltip)
{
    GtkWidget *b = ns_icon_button_new("nordstjernen-agent-copy-symbolic");
    gtk_widget_add_css_class(b, "ns-agent-icon");
    gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(b, tooltip);
    gtk_accessible_update_property(GTK_ACCESSIBLE(b),
                                   GTK_ACCESSIBLE_PROPERTY_LABEL, tooltip, -1);
    g_object_set_data_full(G_OBJECT(b), "ns-copy-text", g_strdup(text), g_free);
    g_signal_connect(b, "clicked", G_CALLBACK(on_copy_clicked), NULL);
    return b;
}

static const char *
link_end(const char *s, const char *end, const char **label_end)
{
    const char *bracket = memchr(s, ']', (gsize)(end - s));
    if (!bracket || bracket + 1 >= end || bracket[1] != '(')
        return NULL;
    *label_end = bracket;
    return memchr(bracket, ')', (gsize)(end - bracket));
}

static char *
inline_markup(const char *s)
{
    GString *out = g_string_new(NULL);
    const char *end = s + strlen(s);
    gboolean bold = FALSE, italic = FALSE, code = FALSE;
    for (const char *c = s; c < end; c++) {
        const char *label_end = NULL;
        const char *close = !code && *c == '[' ? link_end(c, end, &label_end)
                                               : NULL;
        if (*c == '`') {
            g_string_append(out, code ? ANSWER_CODE_CLOSE : ANSWER_CODE_OPEN);
            code = !code;
        } else if (!code && *c == '*' && c[1] == '*') {
            g_string_append(out, bold ? "</b>" : "<b>");
            bold = !bold;
            c++;
        } else if (!code && *c == '*' && (italic || (c[1] && c[1] != ' '))) {
            g_string_append(out, italic ? "</i>" : "<i>");
            italic = !italic;
        } else if (close) {
            char *label = g_markup_escape_text(c + 1, label_end - c - 1);
            char *href = g_markup_escape_text(label_end + 2,
                                              close - label_end - 2);
            g_string_append_printf(out, "<a href=\"%s\">%s</a>", href, label);
            g_free(label);
            g_free(href);
            c = close;
        } else if (*c == '&') {
            g_string_append(out, "&amp;");
        } else if (*c == '<') {
            g_string_append(out, "&lt;");
        } else if (*c == '>') {
            g_string_append(out, "&gt;");
        } else {
            g_string_append_c(out, *c);
        }
    }
    if (code)
        g_string_append(out, ANSWER_CODE_CLOSE);
    if (italic)
        g_string_append(out, "</i>");
    if (bold)
        g_string_append(out, "</b>");
    return g_string_free(out, FALSE);
}

static gboolean
markup_parses(const char *markup)
{
    GString *probe = g_string_new(markup);
    g_string_replace(probe, "<a href=", "<span lang=", 0);
    g_string_replace(probe, "</a>", "</span>", 0);
    gboolean ok = pango_parse_markup(probe->str, -1, 0, NULL, NULL, NULL, NULL);
    g_string_free(probe, TRUE);
    return ok;
}

static void
label_set_inline(GtkWidget *label, const char *text)
{
    char *markup = inline_markup(text);
    if (markup_parses(markup))
        gtk_label_set_markup(GTK_LABEL(label), markup);
    else
        gtk_label_set_text(GTK_LABEL(label), text);
    g_free(markup);
}

static gboolean
on_link(GtkLabel *label, const char *uri, gpointer data)
{
    (void)label;
    Answer *a = data;
    if (g_str_has_prefix(uri, "http://") || g_str_has_prefix(uri, "https://"))
        a->open(uri, a->user_data);
    return TRUE;
}

static Block *
block_add(GPtrArray *blocks, BlockKind kind, const char *text)
{
    Block *b = g_new0(Block, 1);
    b->kind = kind;
    b->text = g_string_new(text);
    g_ptr_array_add(blocks, b);
    return b;
}

static gsize
item_marker(const char *p)
{
    if ((*p == '-' || *p == '*' || *p == '+') && p[1] == ' ')
        return 1;
    gsize digits = strspn(p, "0123456789");
    if (digits > 0 && digits < 4 && (p[digits] == '.' || p[digits] == ')') &&
        p[digits + 1] == ' ')
        return digits + 1;
    return 0;
}

static gboolean
is_rule(const char *p)
{
    return strlen(p) >= 3 && (strspn(p, "-") == strlen(p) ||
                              strspn(p, "*") == strlen(p));
}

static gboolean
is_table_divider(const char *line)
{
    return line && strchr(line, '-') && strchr(line, '|') &&
           strspn(line, " |:-") == strlen(line);
}

static GPtrArray *
parse_blocks(const char *markdown)
{
    GPtrArray *blocks = g_ptr_array_new_with_free_func(block_free);
    char **lines = g_strsplit(markdown, "\n", -1);
    Block *open = NULL;
    gboolean fenced = FALSE;
    for (int i = 0; lines[i]; i++) {
        char *line = g_strchomp(lines[i]);
        const char *p = line + strspn(line, " ");
        gsize marker = item_marker(p);
        if (g_str_has_prefix(p, "```")) {
            fenced = !fenced;
            open = fenced ? block_add(blocks, BLOCK_CODE, NULL) : NULL;
            if (open)
                open->marker = g_strdup(p + 3);
        } else if (fenced) {
            if (open->text->len)
                g_string_append_c(open->text, '\n');
            g_string_append(open->text, line);
        } else if (!*p) {
            open = NULL;
        } else if (open && open->kind == BLOCK_TABLE && *p == '|') {
            g_string_append_printf(open->text, "\n%s", p);
        } else if (*p == '|' && is_table_divider(lines[i + 1])) {
            open = block_add(blocks, BLOCK_TABLE, p);
        } else if (*p == '#' && p[strspn(p, "#")] == ' ') {
            block_add(blocks, BLOCK_HEADING, p + strspn(p, "# "));
            open = NULL;
        } else if (is_rule(p)) {
            block_add(blocks, BLOCK_RULE, NULL);
            open = NULL;
        } else if (marker) {
            open = block_add(blocks, BLOCK_ITEM, p + marker + 1);
            open->marker = marker == 1 ? g_strdup("\u2022")
                                       : g_strndup(p, marker);
            open->indent = MIN((int)(p - line) / 2, 3);
        } else if (*p == '>') {
            const char *quoted = p + strspn(p, "> ");
            if (open && open->kind == BLOCK_QUOTE)
                g_string_append_printf(open->text, " %s", quoted);
            else
                open = block_add(blocks, BLOCK_QUOTE, quoted);
        } else if (open && open->kind != BLOCK_TABLE) {
            g_string_append_printf(open->text, "%s%s",
                                   open->kind == BLOCK_TEXT ? "\n" : " ", p);
        } else {
            open = block_add(blocks, BLOCK_TEXT, p);
        }
    }
    g_strfreev(lines);
    return blocks;
}

static GtkWidget *
rich_label(Answer *a, const char *text, const char *css_class)
{
    GtkWidget *label = ns_agent_label("", css_class);
    label_set_inline(label, text);
    g_signal_connect(label, "activate-link", G_CALLBACK(on_link), a);
    gtk_widget_set_hexpand(label, TRUE);
    return label;
}

static GtkWidget *
sideways_scroller(GtkWidget *child)
{
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_NEVER);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), child);
    return scroll;
}

static GtkWidget *
code_widget(Block *b)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "ns-agent-code");
    gtk_widget_set_overflow(box, GTK_OVERFLOW_HIDDEN);
    GtkWidget *head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(head, "ns-agent-code-head");
    GtkWidget *name = gtk_label_new(b->marker && *b->marker ? b->marker
                                                            : ns_i18n("Code"));
    gtk_label_set_xalign(GTK_LABEL(name), 0.0f);
    gtk_widget_set_hexpand(name, TRUE);
    gtk_box_append(GTK_BOX(head), name);
    gtk_box_append(GTK_BOX(head),
                   ns_agent_copy_button(b->text->str, ns_i18n("Copy code")));
    b->label = gtk_label_new(b->text->str);
    gtk_label_set_xalign(GTK_LABEL(b->label), 0.0f);
    gtk_label_set_selectable(GTK_LABEL(b->label), TRUE);
    gtk_widget_set_can_focus(b->label, FALSE);
    gtk_widget_add_css_class(b->label, "ns-agent-code-text");
    gtk_box_append(GTK_BOX(box), head);
    gtk_box_append(GTK_BOX(box), sideways_scroller(b->label));
    return box;
}

static GtkWidget *
table_widget(Answer *a, Block *b)
{
    GtkWidget *grid = gtk_grid_new();
    gtk_widget_add_css_class(grid, "ns-agent-table");
    char **rows = g_strsplit(b->text->str, "\n", -1);
    int at = 0;
    for (int r = 0; rows[r]; r++) {
        char *row = g_strstrip(rows[r]);
        if (is_table_divider(row))
            continue;
        gsize len = strlen(row);
        if (len > 1 && row[len - 1] == '|')
            row[len - 1] = '\0';
        char **cells = g_strsplit(*row == '|' ? row + 1 : row, "|", -1);
        for (int c = 0; cells[c]; c++) {
            GtkWidget *cell = rich_label(a, g_strstrip(cells[c]),
                                         "ns-agent-cell");
            gtk_label_set_max_width_chars(GTK_LABEL(cell), -1);
            gtk_label_set_yalign(GTK_LABEL(cell), 0.0f);
            if (at == 0)
                gtk_widget_add_css_class(cell, "ns-head");
            gtk_grid_attach(GTK_GRID(grid), cell, c, at, 1, 1);
        }
        g_strfreev(cells);
        at++;
    }
    g_strfreev(rows);
    return grid;
}

static GtkWidget *
item_widget(Answer *a, Block *b)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_margin_start(row, ns_ui_px(16) * b->indent);
    GtkWidget *marker = gtk_label_new(b->marker);
    gtk_label_set_xalign(GTK_LABEL(marker), 0.0f);
    gtk_widget_set_valign(marker, GTK_ALIGN_START);
    gtk_widget_add_css_class(marker, "ns-agent-bullet");
    b->label = rich_label(a, b->text->str, "ns-agent-text");
    gtk_box_append(GTK_BOX(row), marker);
    gtk_box_append(GTK_BOX(row), b->label);
    return row;
}

static void
block_build(Answer *a, Block *b)
{
    switch (b->kind) {
    case BLOCK_CODE:
        b->widget = code_widget(b);
        break;
    case BLOCK_TABLE:
        b->widget = table_widget(a, b);
        break;
    case BLOCK_ITEM:
        b->widget = item_widget(a, b);
        break;
    case BLOCK_RULE:
        b->widget = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_add_css_class(b->widget, "ns-agent-rule");
        break;
    case BLOCK_HEADING:
    case BLOCK_QUOTE:
    case BLOCK_TEXT:
        b->label = b->widget = rich_label(
            a, b->text->str, b->kind == BLOCK_HEADING ? "ns-agent-heading"
                             : b->kind == BLOCK_QUOTE ? "ns-agent-answer-quote"
                                                      : "ns-agent-text");
        break;
    }
}

static gboolean
block_adopt(Block *b, Block *old)
{
    if (old->kind != b->kind || old->indent != b->indent ||
        g_strcmp0(old->marker, b->marker) != 0)
        return FALSE;
    gboolean same = g_string_equal(old->text, b->text);
    if (!same && (b->kind == BLOCK_CODE || b->kind == BLOCK_TABLE))
        return FALSE;
    b->widget = old->widget;
    b->label = old->label;
    if (!same && b->label)
        label_set_inline(b->label, b->text->str);
    return TRUE;
}

GtkWidget *
ns_agent_answer_new(NsAgentOpenFn open, gpointer user_data)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, ns_ui_px(9));
    Answer *a = g_new0(Answer, 1);
    a->open = open;
    a->user_data = user_data;
    a->blocks = g_ptr_array_new_with_free_func(block_free);
    g_object_set_data_full(G_OBJECT(box), "ns-agent-answer", a, answer_free);
    return box;
}

void
ns_agent_answer_set(GtkWidget *answer, const char *markdown)
{
    Answer *a = g_object_get_data(G_OBJECT(answer), "ns-agent-answer");
    GPtrArray *blocks = parse_blocks(markdown);
    GtkWidget *before = NULL;
    for (guint i = 0; i < MAX(blocks->len, a->blocks->len); i++) {
        Block *old = i < a->blocks->len ? g_ptr_array_index(a->blocks, i) : NULL;
        Block *b = i < blocks->len ? g_ptr_array_index(blocks, i) : NULL;
        if (!b || !old || !block_adopt(b, old)) {
            if (old)
                gtk_box_remove(GTK_BOX(answer), old->widget);
            if (!b)
                continue;
            block_build(a, b);
            gtk_box_insert_child_after(GTK_BOX(answer), b->widget, before);
        }
        before = b->widget;
    }
    g_ptr_array_unref(a->blocks);
    a->blocks = blocks;
}
