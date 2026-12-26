/* Nordstjernen: the agent side panel: the conversation, the questions the agent needs answered and the message box. */

#include "agentpanel.h"

#include <string.h>

#include "agentactivity.h"
#include "agentanswer.h"
#include "agentchat.h"
#include "agentfx.h"
#include "agentmarks.h"
#include "agentproc.h"
#include "agentsession.h"
#include "agentsteps.h"
#include "config.h"
#include "i18n.h"
#include "icons.h"
#include "procview.h"
#include "procwindow.h"
#include "remotectl.h"
#include "uiscale.h"

#define AGENT_CSS_PATH      "/org/nordstjernen/WebBrowser/agent-panel.css"
#define AGENT_WIDTH_MIN     320
#define AGENT_WIDTH_MAX     640
#define AGENT_RENDER_MS     40
#define AGENT_QUOTE_SHOWN   140
#define AGENT_TITLE_SHOWN   60
#define AGENT_CODE_HEIGHT   190

typedef struct {
    guint          id;
    NsAgentAskKind kind;
    char          *site;
    char          *detail;
} Question;

typedef struct {
    NsAgentPanel *panel;
} SelectionProbe;

typedef struct {
    const char *job;
    const char *icon;
    const char *title;
    const char *text;
    const char *button;
    const char *busy;
    const char *failed;
} SetupStep;

static const SetupStep setup_install = {
    NS_AGENT_JOB_INSTALL, "nordstjernen-downloads-symbolic", "Set up %s",
    "The agent is %s, working with your own account. The browser can install "
    "it for you from its official site. It takes about a minute.",
    "Install", "Installing %s",
    "The installation did not finish. Check your internet connection and try "
    "again."
};

static const SetupStep setup_sign_in = {
    NS_AGENT_JOB_SIGN_IN, "nordstjernen-agent-you-symbolic", "Sign in to %s",
    "The agent works with your own account. The sign-in page opens in your "
    "browser.",
    "Sign in", "Finish the sign-in on the page that opened",
    "The sign-in did not finish."
};

static const SetupStep setup_update = {
    NS_AGENT_JOB_UPDATE, "nordstjernen-reload-symbolic", "Update %s",
    "The version on this computer did not start with the browser. An update "
    "usually fixes that.",
    "Update", "Updating %s",
    "The update did not finish. Check your internet connection and try again."
};

struct NsAgentPanel {
    NsAgentHost     host;
    gpointer        host_data;
    GtkWidget      *root;
    GtkWidget      *body;
    GtkWidget      *title;
    GtkWidget      *stack;
    GtkWidget      *intro;
    GtkWidget      *intro_box;
    GtkWidget      *scroller;
    GtkWidget      *log;
    GtkWidget      *status;
    GtkWidget      *status_time;
    guint           status_timer;
    gint64          turn_started_us;
    GtkWidget      *dock;
    GtkWidget      *dock_card;
    GtkWidget      *text;
    GtkWidget      *placeholder;
    GtkWidget      *chips;
    GtkWidget      *send;
    GtkWidget      *stop;
    GtkWidget      *model_button;
    GtkWidget      *mode_button;
    NsAgentSession *session;
    NsAgentChat    *chat;
    NsAgentMarks   *marks;
    NsAgentState    state;
    int             state_tab;
    gboolean        handed_off;
    gboolean        taken_over;
    GQueue          questions;
    guint           dock_question;
    gboolean        dock_handoff;
    GPtrArray      *turn_steps;
    NsAgentSteps   *steps;
    GtkWidget      *answer;
    GString        *answer_text;
    guint           render_timer;
    GtkWidget      *retry;
    GtkWidget      *failure_card;
    char           *last_request;
    char           *next_request;
    char           *selection;
    SelectionProbe *probe;
    char           *program;
    GtkWidget      *request;
    NsAgentProc    *setup;
    const SetupStep *setup_step;
    char           *sign_in_url;
    gboolean        send_when_ready;
    int             marked_tab;
    double          drag_width;
    gboolean        follow;
    guint           follow_idle;
    double          scrolled_to;
};

static void panel_start(NsAgentPanel *p);
static void panel_reset(NsAgentPanel *p);
static void panel_set_state(NsAgentPanel *p, NsAgentState state, int tab);
static void panel_send(NsAgentPanel *p, const char *raw);
static void chips_sync(NsAgentPanel *p);
static void panel_drop_session(NsAgentPanel *p);
static void intro_sync(NsAgentPanel *p);
static void ask_to_always_accept(NsAgentPanel *p);
static void composer_submit(NsAgentPanel *p);
static void composer_put(NsAgentPanel *p, const char *text);
static char *composer_text(NsAgentPanel *p);
static void use_program(NsAgentPanel *p, const char *program);

static void
install_agent_css(void)
{
    static gboolean installed;
    GdkDisplay *display = gdk_display_get_default();
    GBytes *sheet = installed || !display ? NULL
        : g_resources_lookup_data(AGENT_CSS_PATH, G_RESOURCE_LOOKUP_FLAGS_NONE,
                                  NULL);
    if (!sheet)
        return;
    installed = TRUE;
    char *text = g_strndup(g_bytes_get_data(sheet, NULL),
                           g_bytes_get_size(sheet));
    char *css = ns_ui_scale_css(text);
    GtkCssProvider *provider = gtk_css_provider_new();
    gtk_css_provider_load_from_string(provider, css);
    gtk_style_context_add_provider_for_display(
        display, GTK_STYLE_PROVIDER(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
    g_free(css);
    g_free(text);
    g_bytes_unref(sheet);
}

gboolean
ns_agent_enabled(void)
{
    ns_config_lock();
    const ns_config *cfg = ns_config_get();
    gboolean on = cfg && cfg->agent_enabled && !cfg->private_mode;
    ns_config_unlock();
    return on;
}

static char *
config_copy(gsize offset)
{
    ns_config_lock();
    ns_config *cfg = ns_config_mut();
    char *value = g_strdup(G_STRUCT_MEMBER(char *, cfg, offset));
    ns_config_unlock();
    return value ? value : g_strdup("");
}

static void
config_store(gsize offset, const char *value)
{
    ns_config_lock();
    char **slot = G_STRUCT_MEMBER_P(ns_config_mut(), offset);
    g_free(*slot);
    *slot = g_strdup(value);
    ns_config_save(NULL);
    ns_config_unlock();
}

static int
config_width(void)
{
    ns_config_lock();
    const ns_config *cfg = ns_config_get();
    int width = cfg ? cfg->agent_panel_width : 400;
    ns_config_unlock();
    return CLAMP(width, AGENT_WIDTH_MIN, AGENT_WIDTH_MAX);
}

static void
config_store_width(int width)
{
    ns_config_lock();
    ns_config_mut()->agent_panel_width = width;
    ns_config_save(NULL);
    ns_config_unlock();
}

static gboolean
config_always_accept(void)
{
    ns_config_lock();
    const ns_config *cfg = ns_config_get();
    gboolean on = cfg && cfg->agent_always_accept;
    ns_config_unlock();
    return on;
}

static void
config_store_always_accept(gboolean on)
{
    ns_config_lock();
    ns_config_mut()->agent_always_accept = on;
    ns_config_save(NULL);
    ns_config_unlock();
}

static void
question_free(gpointer data)
{
    Question *q = data;
    g_free(q->site);
    g_free(q->detail);
    g_free(q);
}

static void
announce(NsAgentPanel *p, const char *text)
{
#if GTK_CHECK_VERSION(4, 14, 0)
    gtk_accessible_announce(GTK_ACCESSIBLE(p->root), text,
                            GTK_ACCESSIBLE_ANNOUNCEMENT_PRIORITY_MEDIUM);
#else
    (void)p; (void)text;
#endif
}

static void
weak_clear(gpointer *slot)
{
    if (*slot)
        g_object_remove_weak_pointer(G_OBJECT(*slot), slot);
    *slot = NULL;
}

static void
weak_set(gpointer *slot, gpointer object)
{
    *slot = object;
    g_object_add_weak_pointer(G_OBJECT(object), slot);
}

static gboolean
log_follow(gpointer data)
{
    NsAgentPanel *p = data;
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(
        GTK_SCROLLED_WINDOW(p->scroller));
    p->follow_idle = 0;
    if (p->follow)
        gtk_adjustment_set_value(adj, gtk_adjustment_get_upper(adj) -
                                      gtk_adjustment_get_page_size(adj));
    return G_SOURCE_REMOVE;
}

static void
on_log_resized(GtkAdjustment *adj, gpointer data)
{
    (void)adj;
    NsAgentPanel *p = data;
    if (p->follow && !p->follow_idle)
        p->follow_idle = g_idle_add(log_follow, p);
}

static void
on_log_scrolled(GtkAdjustment *adj, gpointer data)
{
    NsAgentPanel *p = data;
    double value = gtk_adjustment_get_value(adj);
    if (value + 4 >= gtk_adjustment_get_upper(adj) -
                     gtk_adjustment_get_page_size(adj))
        p->follow = TRUE;
    else if (value < p->scrolled_to - 1)
        p->follow = FALSE;
    p->scrolled_to = value;
}

static void
log_scroll(NsAgentPanel *p)
{
    p->follow = TRUE;
    on_log_resized(NULL, p);
}

static void
log_add(NsAgentPanel *p, GtkWidget *w)
{
    gtk_widget_add_css_class(w, "ns-agent-in");
    gtk_box_append(GTK_BOX(p->log), w);
    gtk_stack_set_visible_child(GTK_STACK(p->stack), p->scroller);
    log_scroll(p);
}

static void
status_sync(NsAgentPanel *p)
{
    gboolean live = p->steps && ns_agent_steps_live(p->steps);
    gtk_widget_set_visible(p->status,
                           p->state == NS_AGENT_WORKING && !p->answer &&
                           g_queue_is_empty(&p->questions) && !live);
}

static gboolean
on_status_second(gpointer data)
{
    NsAgentPanel *p = data;
    gint64 secs = (g_get_monotonic_time() - p->turn_started_us +
                   G_USEC_PER_SEC / 2) / G_USEC_PER_SEC;
    char *elapsed = g_strdup_printf("%" G_GINT64_FORMAT " s", secs);
    gtk_label_set_text(GTK_LABEL(p->status_time), elapsed);
    g_free(elapsed);
    return G_SOURCE_CONTINUE;
}

static GtkWidget *
icon_button(const char *icon, const char *tooltip, GCallback cb, gpointer data)
{
    GtkWidget *b = ns_icon_button_new(icon);
    gtk_button_set_has_frame(GTK_BUTTON(b), FALSE);
    gtk_widget_add_css_class(b, "ns-agent-icon");
    gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(b, tooltip);
    gtk_accessible_update_property(GTK_ACCESSIBLE(b),
                                   GTK_ACCESSIBLE_PROPERTY_LABEL, tooltip, -1);
    g_signal_connect(b, "clicked", cb, data);
    return b;
}

static GtkWidget *
wrapping_button(const char *text)
{
    GtkWidget *b = gtk_button_new_with_label(text);
    GtkLabel *label = GTK_LABEL(gtk_button_get_child(GTK_BUTTON(b)));
    gtk_label_set_wrap(label, TRUE);
    gtk_label_set_justify(label, GTK_JUSTIFY_CENTER);
    return b;
}

static GtkWidget *
action_button(const char *label, gboolean primary, GCallback cb, gpointer data)
{
    GtkWidget *b = wrapping_button(label);
    gtk_widget_add_css_class(b, "ns-agent-action");
    if (primary)
        gtk_widget_add_css_class(b, "ns-primary");
    g_signal_connect(b, "clicked", cb, data);
    return b;
}

static GtkWidget *
glyph_row(const char *css_class, const char *icon, const char *text,
          const char *text_class)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(row, css_class);
    GtkWidget *glyph = ns_icon_image_new(icon);
    gtk_widget_set_valign(glyph, GTK_ALIGN_START);
    GtkWidget *label = ns_agent_label(text, text_class);
    gtk_widget_set_hexpand(label, TRUE);
    gtk_box_append(GTK_BOX(row), glyph);
    gtk_box_append(GTK_BOX(row), label);
    return row;
}

static GtkWidget *
card_new(const char *icon, const char *title, const char *text)
{
    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, ns_ui_px(8));
    gtk_widget_add_css_class(card, "ns-agent-card");
    gtk_box_append(GTK_BOX(card), glyph_row("ns-agent-card-head", icon, title,
                                            "ns-agent-card-title"));
    if (text)
        gtk_box_append(GTK_BOX(card),
                       ns_agent_label(text, "ns-agent-card-text"));
    return card;
}

static void
log_receipt(NsAgentPanel *p, const char *icon, const char *text)
{
    log_add(p, glyph_row("ns-agent-receipt", icon, text,
                         "ns-agent-receipt-text"));
}

static gboolean
answer_render(gpointer data)
{
    NsAgentPanel *p = data;
    p->render_timer = 0;
    if (p->answer)
        ns_agent_answer_set(p->answer, p->answer_text->str);
    return G_SOURCE_REMOVE;
}

static void
answer_flush(NsAgentPanel *p)
{
    if (!p->render_timer)
        return;
    g_source_remove(p->render_timer);
    answer_render(p);
}

static void
on_answer_link(const char *url, gpointer data)
{
    NsAgentPanel *p = data;
    p->host.open_url(p->host_data, url);
}

static void
on_chat_text(NsAgentChat *chat, const char *chunk, gpointer data)
{
    (void)chat;
    NsAgentPanel *p = data;
    if (!p->answer) {
        p->answer = ns_agent_answer_new(on_answer_link, p);
        g_string_truncate(p->answer_text, 0);
        p->steps = NULL;
        log_add(p, p->answer);
        status_sync(p);
    }
    g_string_append(p->answer_text, chunk);
    if (!p->render_timer)
        p->render_timer = g_timeout_add(AGENT_RENDER_MS, answer_render, p);
}

static NsAgentSteps *
steps_for_call(NsAgentPanel *p, const char *call_id)
{
    for (guint i = 0; i < p->turn_steps->len; i++) {
        NsAgentSteps *steps = g_ptr_array_index(p->turn_steps, i);
        if (ns_agent_steps_has(steps, call_id))
            return steps;
    }
    if (p->steps)
        return p->steps;
    answer_flush(p);
    p->answer = NULL;
    p->steps = ns_agent_steps_new();
    g_ptr_array_add(p->turn_steps, p->steps);
    log_add(p, ns_agent_steps_widget(p->steps));
    return p->steps;
}

static void
on_chat_tool(NsAgentChat *chat, const char *call_id, const char *tool,
            NsAgentChatToolState state, const RjValue *input, const char *output,
            gpointer data)
{
    (void)chat;
    NsAgentPanel *p = data;
    char *now = ns_agent_steps_update(steps_for_call(p, call_id), call_id, tool,
                                      state, input, output);
    if (g_queue_is_empty(&p->questions))
        ns_agent_marks_say(p->marks, now ? now : ns_i18n("Thinking"));
    g_free(now);
    if (!strcmp(tool, "highlight") && state == NS_AGENT_CHAT_TOOL_DONE)
        p->marked_tab = p->state_tab;
    status_sync(p);
}

static void
turn_steps_close(NsAgentPanel *p)
{
    for (guint i = 0; i < p->turn_steps->len; i++) {
        NsAgentSteps *steps = g_ptr_array_index(p->turn_steps, i);
        ns_agent_steps_settle(steps);
        ns_agent_steps_fold(steps);
    }
    g_ptr_array_set_size(p->turn_steps, 0);
    p->steps = NULL;
}

static void
on_retry(GtkButton *b, gpointer data)
{
    (void)b;
    NsAgentPanel *p = data;
    char *text = g_strdup(p->last_request);
    panel_send(p, text);
    g_free(text);
}

static void
answer_add_tools(NsAgentPanel *p)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(row, "ns-agent-tools");
    gtk_box_append(GTK_BOX(row),
                   ns_agent_copy_button(p->answer_text->str,
                                        ns_i18n("Copy the answer")));
    GtkWidget *retry = icon_button("nordstjernen-reload-symbolic",
                                   ns_i18n("Ask again"), G_CALLBACK(on_retry),
                                   p);
    gtk_box_append(GTK_BOX(row), retry);
    weak_clear((gpointer *)&p->retry);
    weak_set((gpointer *)&p->retry, retry);
    log_add(p, row);
}

static void
composer_sync(NsAgentPanel *p)
{
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(p->text));
    gboolean empty = gtk_text_buffer_get_char_count(buf) == 0;
    gboolean busy = p->state == NS_AGENT_WORKING;
    gtk_widget_set_visible(p->placeholder, empty);
    gtk_label_set_text(GTK_LABEL(p->placeholder),
                       busy ? ns_i18n("Write the next message")
                       : p->state == NS_AGENT_YOUR_TURN
                           ? ns_i18n("Tell the agent when you are done")
                           : ns_i18n("Ask about this page or give a task"));
    gtk_widget_set_visible(p->stop, busy);
    gtk_widget_set_visible(p->send, !busy || !empty);
    gtk_widget_set_tooltip_text(p->send, busy ? ns_i18n("Send when the agent "
                                                        "is done")
                                              : ns_i18n("Send"));
    if (empty)
        gtk_widget_remove_css_class(p->send, "ns-armed");
    else
        gtk_widget_add_css_class(p->send, "ns-armed");
}

static char *
composer_text(NsAgentPanel *p)
{
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(p->text));
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(buf, &start, &end);
    return gtk_text_buffer_get_text(buf, &start, &end, FALSE);
}

static void
composer_put(NsAgentPanel *p, const char *text)
{
    g_autofree char *draft = composer_text(p);
    g_autofree char *both = *draft ? g_strjoin("\n\n", text, draft, NULL)
                                   : g_strdup(text);
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(p->text)),
                             both, -1);
}

static void
panel_answer(NsAgentPanel *p, guint ask_id, NsAgentAnswer answer)
{
    if (p->session)
        ns_agent_session_answer(p->session, ask_id, answer);
}

static void
on_question_button(GtkButton *b, gpointer data)
{
    NsAgentPanel *p = data;
    const Question *q = g_queue_peek_head(&p->questions);
    NsAgentAnswer answer = GPOINTER_TO_INT(
        g_object_get_data(G_OBJECT(b), "ns-answer"));
    if (!q)
        return;
    const char *pattern;
    gboolean script = q->kind == NS_AGENT_ASK_SCRIPT;
    if (answer == NS_AGENT_ANSWER_DENY)
        pattern = script ? ns_i18n("Script not run on %s")
                         : ns_i18n("Not allowed on %s");
    else if (answer == NS_AGENT_ANSWER_ALWAYS)
        pattern = script ? ns_i18n("Scripts allowed on %s for this chat")
                         : ns_i18n("Always allowed on %s");
    else
        pattern = script ? ns_i18n("Script run once on %s")
                         : ns_i18n("Allowed on %s for this chat");
    char *receipt = ns_agent_filled(pattern, q->site);
    p->steps = NULL;
    p->answer = NULL;
    log_receipt(p, answer == NS_AGENT_ANSWER_DENY
                       ? "nordstjernen-agent-block-symbolic"
                       : "nordstjernen-agent-check-symbolic", receipt);
    g_free(receipt);
    panel_answer(p, q->id, answer);
    gtk_widget_grab_focus(p->text);
}

static void
dock_add_button(NsAgentPanel *p, GtkWidget *card, const char *label,
                NsAgentAnswer answer)
{
    GtkWidget *b = action_button(label, answer == NS_AGENT_ANSWER_ONCE,
                                 G_CALLBACK(on_question_button), p);
    g_object_set_data(G_OBJECT(b), "ns-answer", GINT_TO_POINTER(answer));
    gtk_box_append(GTK_BOX(card), b);
}

static void
dock_add_always_accept(NsAgentPanel *p, GtkWidget *card)
{
    GtkWidget *b = wrapping_button(ns_i18n("Stop asking on every site"));
    gtk_widget_add_css_class(b, "ns-agent-quiet");
    g_signal_connect_swapped(b, "clicked", G_CALLBACK(ask_to_always_accept), p);
    gtk_box_append(GTK_BOX(card), b);
}

static char *
script_as_it_runs(const char *source)
{
    g_autofree char *valid = g_utf8_make_valid(source, -1);
    GString *out = g_string_new(NULL);
    for (const char *c = valid; *c; c = g_utf8_next_char(c)) {
        gunichar u = g_utf8_get_char(c);
        if (g_unichar_type(u) == G_UNICODE_FORMAT ||
            (g_unichar_iscntrl(u) && u != '\n' && u != '\t'))
            g_string_append_printf(out, "\\u{%X}", u);
        else
            g_string_append_unichar(out, u);
    }
    return g_string_free(out, FALSE);
}

static GtkWidget *
script_view(const char *source)
{
    g_autofree char *shown = script_as_it_runs(source);
    GtkWidget *view = gtk_label_new(shown);
    gtk_label_set_xalign(GTK_LABEL(view), 0.0f);
    gtk_label_set_yalign(GTK_LABEL(view), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(view), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(view), PANGO_WRAP_WORD_CHAR);
    gtk_widget_add_css_class(view, "ns-agent-code-text");
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(
        GTK_SCROLLED_WINDOW(scroll), TRUE);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll),
                                               ns_ui_px(AGENT_CODE_HEIGHT));
    gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(scroll),
                                              FALSE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), view);
    gtk_widget_add_css_class(scroll, "ns-agent-code");
    return scroll;
}

static GtkWidget *
site_question_card(NsAgentPanel *p, const Question *q)
{
    char *title = ns_agent_filled(ns_i18n("Let the agent work on %s?"), q->site);
    GtkWidget *card = card_new(
        "nordstjernen-shield-symbolic", title,
        ns_i18n("It can read pages, press buttons and fill in forms there, "
                "with the accounts you are signed in to."));
    g_free(title);
    dock_add_button(p, card, ns_i18n("Allow in this chat"),
                    NS_AGENT_ANSWER_ONCE);
    dock_add_button(p, card, ns_i18n("Always allow on this site"),
                    NS_AGENT_ANSWER_ALWAYS);
    dock_add_button(p, card, ns_i18n("Don\u2019t allow"), NS_AGENT_ANSWER_DENY);
    dock_add_always_accept(p, card);
    return card;
}

static GtkWidget *
script_question_card(NsAgentPanel *p, const Question *q)
{
    char *title = ns_agent_filled(ns_i18n("Run this script on %s?"), q->site);
    GtkWidget *card = card_new(
        "nordstjernen-agent-script-symbolic", title,
        ns_i18n("A script can read everything on this page, also passwords "
                "you typed. This is the whole script."));
    g_free(title);
    gtk_box_append(GTK_BOX(card), script_view(q->detail));
    dock_add_button(p, card, ns_i18n("Run once"), NS_AGENT_ANSWER_ONCE);
    dock_add_button(p, card,
                    ns_i18n("Run every script on this site in this chat"),
                    NS_AGENT_ANSWER_ALWAYS);
    dock_add_button(p, card, ns_i18n("Don\u2019t run"), NS_AGENT_ANSWER_DENY);
    dock_add_always_accept(p, card);
    return card;
}

static void
on_handoff_done(GtkButton *b, gpointer data)
{
    (void)b;
    panel_send(data, ns_i18n("I did that step. Go on."));
}

static GtkWidget *
handoff_card(NsAgentPanel *p)
{
    GtkWidget *card = card_new(
        "nordstjernen-agent-you-symbolic", ns_i18n("Your turn"),
        ns_i18n("This step needs a password or payment field, and the agent "
                "does not fill those in. Do the step in the page, then let "
                "the agent go on."));
    gtk_box_append(GTK_BOX(card),
                   action_button(ns_i18n("I did it, go on"), TRUE,
                                 G_CALLBACK(on_handoff_done), p));
    return card;
}

static void
dock_sync(NsAgentPanel *p)
{
    const Question *q = g_queue_peek_head(&p->questions);
    gboolean handoff = !q && p->state == NS_AGENT_YOUR_TURN;
    if ((q ? q->id : 0) == p->dock_question && handoff == p->dock_handoff)
        return;
    p->dock_question = q ? q->id : 0;
    p->dock_handoff = handoff;
    if (p->dock_card)
        gtk_box_remove(GTK_BOX(p->dock), p->dock_card);
    p->dock_card = !q ? (handoff ? handoff_card(p) : NULL)
        : q->kind == NS_AGENT_ASK_SITE ? site_question_card(p, q)
                                       : script_question_card(p, q);
    gtk_widget_set_visible(p->dock, p->dock_card != NULL);
    if (!p->dock_card)
        return;
    gtk_widget_add_css_class(p->dock_card, "ns-agent-in");
    gtk_box_append(GTK_BOX(p->dock), p->dock_card);
    announce(p, q ? ns_i18n("The agent needs your answer")
                  : ns_i18n("Your turn"));
}

static void
on_session_ask(NsAgentSession *session, guint ask_id, NsAgentAskKind kind,
               const char *origin, const char *detail, gpointer data)
{
    (void)session;
    NsAgentPanel *p = data;
    char *host = ns_proc_url_host(origin);
    Question *q = g_new0(Question, 1);
    q->id = ask_id;
    q->kind = kind;
    q->site = host && *host ? g_strdup(host) : g_strdup(origin);
    q->detail = g_strdup(detail ? detail : "");
    g_free(host);
    g_queue_push_tail(&p->questions, q);
    dock_sync(p);
    status_sync(p);
    ns_agent_marks_say(p->marks, ns_i18n("Waiting for your answer"));
    p->host.show(p->host_data);
}

static void
on_session_ask_closed(NsAgentSession *session, guint ask_id, gpointer data)
{
    (void)session;
    NsAgentPanel *p = data;
    for (GList *l = p->questions.head; l; l = l->next) {
        Question *q = l->data;
        if (q->id != ask_id)
            continue;
        g_queue_delete_link(&p->questions, l);
        question_free(q);
        break;
    }
    if (g_queue_is_empty(&p->questions))
        ns_agent_marks_say(p->marks, ns_i18n("Thinking"));
    dock_sync(p);
    status_sync(p);
}

static void
on_session_tab_changed(NsAgentSession *session, int tab, gpointer data)
{
    (void)session;
    NsAgentPanel *p = data;
    if (p->state == NS_AGENT_WORKING && tab != p->state_tab)
        panel_set_state(p, NS_AGENT_WORKING, tab);
}

static void
on_session_acted(NsAgentSession *session, int tab, gpointer data)
{
    NsAgentPanel *p = data;
    on_session_tab_changed(session, tab, p);
    if (p->state == NS_AGENT_WORKING)
        ns_agent_marks_point(p->marks);
}

static void
on_session_handoff(NsAgentSession *session, int tab, gpointer data)
{
    (void)session; (void)tab;
    NsAgentPanel *p = data;
    p->handed_off = TRUE;
}

static void
turn_close(NsAgentPanel *p)
{
    answer_flush(p);
    turn_steps_close(p);
    if (!p->session)
        return;
    ns_agent_session_end_turn(p->session);
    ns_agent_session_close_asks(p->session);
}

static void
on_chat_turn_done(NsAgentChat *chat, const char *stop_reason, gpointer data)
{
    (void)chat;
    NsAgentPanel *p = data;
    turn_close(p);
    gboolean stopped = p->taken_over || !strcmp(stop_reason, "cancelled");
    gboolean early = !stopped && strcmp(stop_reason, "end_turn") != 0;
    if (p->answer && !stopped)
        answer_add_tools(p);
    p->answer = NULL;
    if (p->taken_over) {
        log_receipt(p, "nordstjernen-agent-you-symbolic",
                    ns_i18n("You took over. The agent stopped."));
    } else if (stopped) {
        log_receipt(p, "nordstjernen-halt-symbolic", ns_i18n("Stopped"));
    } else if (early) {
        char *msg = g_strdup_printf("%s (%s)",
                                    ns_i18n("The agent stopped early."),
                                    stop_reason);
        log_receipt(p, "nordstjernen-warning-symbolic", msg);
        g_free(msg);
    }
    panel_set_state(p, p->handed_off && !stopped ? NS_AGENT_YOUR_TURN
                                                 : NS_AGENT_IDLE,
                    p->state_tab);
    p->taken_over = FALSE;
    if (!p->next_request) {
        if (!stopped && !p->handed_off)
            announce(p, ns_i18n("The agent is done"));
        return;
    }
    char *next = g_steal_pointer(&p->next_request);
    chips_sync(p);
    if (stopped || early || p->handed_off)
        composer_put(p, next);
    else
        panel_send(p, next);
    g_free(next);
}

static void
on_new_chat(GtkButton *b, gpointer data)
{
    (void)b;
    NsAgentPanel *p = data;
    panel_reset(p);
    panel_start(p);
    gtk_widget_grab_focus(p->text);
}

static void
on_reconnect(GtkButton *b, gpointer data)
{
    NsAgentPanel *p = data;
    if (p->failure_card)
        gtk_box_remove(GTK_BOX(p->log), p->failure_card);
    weak_clear((gpointer *)&p->failure_card);
    panel_drop_session(p);
    panel_start(p);
    intro_sync(p);
    if (b)
        gtk_widget_grab_focus(p->text);
}

static void
setup_drop(NsAgentPanel *p)
{
    if (p->setup)
        ns_agent_proc_close(g_steal_pointer(&p->setup));
    g_clear_pointer(&p->sign_in_url, g_free);
}

static void
show_card(NsAgentPanel *p, GtkWidget *card)
{
    if (p->failure_card)
        gtk_box_remove(GTK_BOX(p->log), p->failure_card);
    weak_clear((gpointer *)&p->failure_card);
    weak_set((gpointer *)&p->failure_card, card);
    log_add(p, card);
}

static void setup_show(NsAgentPanel *p, const SetupStep *step, gboolean failed);
static void setup_show_busy(NsAgentPanel *p);

static void
on_setup_line(char kind, const char *line, gpointer data)
{
    NsAgentPanel *p = data;
    if (p->sign_in_url)
        return;
    p->sign_in_url = g_strdup_printf("%c%s", kind, line);
    setup_show_busy(p);
}

static void
on_setup_exit(const char *reason, gpointer data)
{
    NsAgentPanel *p = data;
    gboolean done = !strcmp(reason, NS_AGENT_EXIT_DONE);
    setup_drop(p);
    if (done)
        on_reconnect(NULL, p);
    else
        setup_show(p, p->setup_step, TRUE);
}

static void
on_setup_start(GtkButton *b, gpointer data)
{
    (void)b;
    NsAgentPanel *p = data;
    setup_drop(p);
    g_autofree char *what = g_strdup_printf("%s %s", p->setup_step->job,
                                            p->program);
    p->setup = ns_agent_proc_run_job(what, on_setup_line, on_setup_exit, p);
    setup_show_busy(p);
}

static void
on_setup_cancel(GtkButton *b, gpointer data)
{
    (void)b;
    NsAgentPanel *p = data;
    setup_drop(p);
    setup_show(p, p->setup_step, FALSE);
}

static void
on_setup_page(GtkButton *b, gpointer data)
{
    (void)b;
    NsAgentPanel *p = data;
    p->host.open_url(p->host_data, p->sign_in_url
                                       ? p->sign_in_url
                                       : ns_agent_program_page(p->program));
}

static GtkWidget *
quiet_button(const char *label, GCallback cb, gpointer data)
{
    GtkWidget *b = wrapping_button(label);
    gtk_widget_add_css_class(b, "ns-agent-quiet");
    g_signal_connect(b, "clicked", cb, data);
    return b;
}

static const char *
other_program(NsAgentPanel *p)
{
    return !g_strcmp0(p->program, NS_AGENT_PROGRAM_CODEX)
        ? NS_AGENT_PROGRAM_CLAUDE : NS_AGENT_PROGRAM_CODEX;
}

static void
on_use_other(GtkButton *b, gpointer data)
{
    (void)b;
    NsAgentPanel *p = data;
    gboolean send = p->send_when_ready;
    g_autofree char *asked = composer_text(p);
    use_program(p, other_program(p));
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(p->text)),
                             "", 0);
    if (*asked)
        composer_put(p, asked);
    p->send_when_ready = send;
}

static void
setup_show(NsAgentPanel *p, const SetupStep *step, gboolean failed)
{
    p->setup_step = step;
    const char *label = ns_agent_program_label(p->program);
    g_autofree char *title = ns_agent_filled(ns_i18n(step->title), label);
    g_autofree char *text = ns_agent_filled(
        ns_i18n(failed ? step->failed : step->text), label);
    GtkWidget *card = card_new(step->icon, title, text);
    gtk_box_append(GTK_BOX(card),
                   action_button(failed ? ns_i18n("Try again")
                                        : ns_i18n(step->button), TRUE,
                                 G_CALLBACK(on_setup_start), p));
    if (failed && step == &setup_install)
        gtk_box_append(GTK_BOX(card),
                       quiet_button(ns_i18n("Open the download page"),
                                    G_CALLBACK(on_setup_page), p));
    g_autofree char *other = ns_agent_filled(
        ns_i18n("Use %s instead"), ns_agent_program_label(other_program(p)));
    gtk_box_append(GTK_BOX(card),
                   quiet_button(other, G_CALLBACK(on_use_other), p));
    show_card(p, card);
}

static void
setup_show_busy(NsAgentPanel *p)
{
    const char *label = ns_agent_program_label(p->program);
    g_autofree char *title = ns_agent_filled(ns_i18n(p->setup_step->title),
                                             label);
    g_autofree char *doing = ns_agent_filled(ns_i18n(p->setup_step->busy),
                                             label);
    GtkWidget *card = card_new(p->setup_step->icon, title, NULL);
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, ns_ui_px(10));
    GtkWidget *ring = ns_agent_mark_new(NS_AGENT_MARK_RING, ns_ui_px(14));
    gtk_widget_add_css_class(ring, "ns-agent-ring");
    GtkWidget *busy = ns_agent_label(doing, "ns-agent-card-text");
    gtk_widget_set_hexpand(busy, TRUE);
    gtk_box_append(GTK_BOX(row), ring);
    gtk_box_append(GTK_BOX(row), busy);
    gtk_box_append(GTK_BOX(card), row);
    if (p->sign_in_url)
        gtk_box_append(GTK_BOX(card),
                       action_button(ns_i18n("Open the sign-in page"), FALSE,
                                     G_CALLBACK(on_setup_page), p));
    gtk_box_append(GTK_BOX(card),
                   quiet_button(ns_i18n("Cancel"), G_CALLBACK(on_setup_cancel),
                                p));
    show_card(p, card);
}

static GtkWidget *
failure_card_new(NsAgentPanel *p, NsAgentChatFailure why, const char *detail)
{
    const char *label = ns_agent_program_label(p->program);
    g_autofree char *stopped = ns_agent_filled(ns_i18n("%s stopped"), label);
    g_autofree char *closed = ns_agent_filled(
        ns_i18n("The browser starts the agent with only the browser tools. %s "
                "did not follow that, so the browser closed it."), label);
    gboolean own_tools = why == NS_AGENT_CHAT_FAIL_OWN_TOOLS;
    const char *title = !own_tools ? stopped
        : detail && *detail ? ns_i18n("Stopped: the agent has tools of its own")
                            : ns_i18n("Stopped: the agent did not list its tools");
    GtkWidget *card = card_new(
        "nordstjernen-warning-symbolic", title,
        own_tools
            ? closed
            : ns_i18n("The agent program ended. Your chat is still here, but "
                      "the agent no longer remembers it."));
    gtk_box_append(GTK_BOX(card), action_button(ns_i18n("Try again"), TRUE,
                                                G_CALLBACK(on_reconnect), p));
    return card;
}

static void
on_chat_failed(NsAgentChat *chat, NsAgentChatFailure why, const char *detail,
               gpointer data)
{
    (void)chat;
    NsAgentPanel *p = data;
    turn_close(p);
    p->answer = NULL;
    gboolean setup = why == NS_AGENT_CHAT_FAIL_MISSING ||
                     why == NS_AGENT_CHAT_FAIL_SIGN_IN ||
                     why == NS_AGENT_CHAT_FAIL_NOT_STARTED;
    if (setup)
        setup_show(p, why == NS_AGENT_CHAT_FAIL_MISSING ? &setup_install
                      : why == NS_AGENT_CHAT_FAIL_SIGN_IN ? &setup_sign_in
                                                          : &setup_update,
                   FALSE);
    else
        show_card(p, failure_card_new(p, why, detail));
    gboolean unanswered = p->state == NS_AGENT_WORKING;
    panel_set_state(p, NS_AGENT_IDLE, p->state_tab);
    char *next = g_steal_pointer(&p->next_request);
    char *again = next;
    if (unanswered)
        again = next ? g_strconcat(p->last_request, "\n\n", next, NULL)
                     : g_strdup(p->last_request);
    if (again != next)
        g_free(next);
    p->send_when_ready = setup && unanswered;
    if (p->send_when_ready && p->request)
        gtk_box_remove(GTK_BOX(p->log), p->request);
    if (again) {
        chips_sync(p);
        composer_put(p, again);
    }
    g_free(again);
}

static void
model_button_sync(NsAgentPanel *p)
{
    const char *name = p->chat ? ns_agent_chat_model_name(p->chat) : NULL;
    gtk_menu_button_set_label(GTK_MENU_BUTTON(p->model_button),
                              name && *name
                                  ? name : ns_agent_program_label(p->program));
}

static void
mode_button_sync(NsAgentPanel *p)
{
    gboolean always = config_always_accept();
    gtk_menu_button_set_label(GTK_MENU_BUTTON(p->mode_button),
                              always ? ns_i18n("Always accept")
                                     : ns_i18n("Ask first"));
    if (always)
        gtk_widget_add_css_class(p->mode_button, "ns-always");
    else
        gtk_widget_remove_css_class(p->mode_button, "ns-always");
}

static void
on_chat_program(NsAgentChat *chat, const char *id, gpointer data)
{
    (void)chat;
    NsAgentPanel *p = data;
    g_free(p->program);
    p->program = g_strdup(id);
    model_button_sync(p);
}

static void
on_chat_ready(NsAgentChat *chat, gpointer data)
{
    (void)chat;
    NsAgentPanel *p = data;
    model_button_sync(p);
    if (p->send_when_ready && p->state == NS_AGENT_IDLE)
        composer_submit(p);
    p->send_when_ready = FALSE;
}

static void
on_chat_turn_started(NsAgentChat *chat, gpointer data)
{
    (void)chat;
    NsAgentPanel *p = data;
    if (p->session)
        ns_agent_session_begin_turn(p->session);
}

static void
on_chat_checked(NsAgentChat *chat, gpointer data)
{
    (void)chat;
    NsAgentPanel *p = data;
    if (p->session)
        ns_agent_session_program_checked(p->session);
}

static GtkWidget *
menu_option(const char *label, const char *note, gboolean current,
            GCallback cb, gpointer data)
{
    GtkWidget *b = gtk_button_new();
    gtk_widget_add_css_class(b, "ns-agent-option");
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *lines = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_hexpand(lines, TRUE);
    gtk_widget_set_valign(lines, GTK_ALIGN_CENTER);
    GtkWidget *text = gtk_label_new(label);
    gtk_label_set_xalign(GTK_LABEL(text), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(text), PANGO_ELLIPSIZE_END);
    gtk_box_append(GTK_BOX(lines), text);
    if (note && *note) {
        GtkWidget *more = gtk_label_new(note);
        gtk_label_set_xalign(GTK_LABEL(more), 0.0f);
        gtk_label_set_ellipsize(GTK_LABEL(more), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(more), 46);
        gtk_widget_add_css_class(more, "ns-agent-option-note");
        gtk_box_append(GTK_BOX(lines), more);
    }
    gtk_box_append(GTK_BOX(row), lines);
    if (current) {
        gtk_widget_add_css_class(b, "ns-current");
        gtk_box_append(GTK_BOX(row),
                       ns_icon_image_new("nordstjernen-agent-check-symbolic"));
    }
    gtk_button_set_child(GTK_BUTTON(b), row);
    g_signal_connect(b, "clicked", cb, data);
    return b;
}

static GtkWidget *
menu_label(const char *text, const char *css_class)
{
    GtkWidget *l = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(l), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_width_chars(GTK_LABEL(l), 30);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 30);
    gtk_widget_add_css_class(l, css_class);
    return l;
}

static GtkWidget *
menu_popover(GtkWidget *content)
{
    GtkWidget *pop = gtk_popover_new();
    gtk_widget_add_css_class(pop, "ns-agent-menu");
    gtk_popover_set_has_arrow(GTK_POPOVER(pop), FALSE);
    gtk_popover_set_position(GTK_POPOVER(pop), GTK_POS_TOP);
    gtk_popover_set_child(GTK_POPOVER(pop), content);
    return pop;
}

static void
on_model_picked(GtkButton *b, gpointer data)
{
    NsAgentPanel *p = data;
    const char *value = g_object_get_data(G_OBJECT(b), "ns-agent-value");
    gtk_menu_button_popdown(GTK_MENU_BUTTON(p->model_button));
    if (!p->chat)
        return;
    ns_agent_chat_set_model(p->chat, value);
    config_store(!g_strcmp0(p->program, NS_AGENT_PROGRAM_CODEX)
                     ? G_STRUCT_OFFSET(ns_config, agent_codex_model)
                     : G_STRUCT_OFFSET(ns_config, agent_model), value);
    model_button_sync(p);
}

static void
use_program(NsAgentPanel *p, const char *program)
{
    config_store(G_STRUCT_OFFSET(ns_config, agent_program), program);
    g_free(p->program);
    p->program = g_strdup(program);
    panel_reset(p);
    panel_start(p);
}

static void
on_program_picked(GtkButton *b, gpointer data)
{
    NsAgentPanel *p = data;
    const char *program = g_object_get_data(G_OBJECT(b), "ns-agent-value");
    gtk_menu_button_popdown(GTK_MENU_BUTTON(p->model_button));
    if (g_strcmp0(program, p->program) != 0)
        use_program(p, program);
}

static void
on_more_models(GtkButton *b, gpointer data)
{
    gtk_widget_set_visible(GTK_WIDGET(b), FALSE);
    gtk_widget_set_visible(GTK_WIDGET(data), TRUE);
}

static GtkWidget *
model_list_new(NsAgentPanel *p, const GPtrArray *models, const char *current)
{
    GtkWidget *list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    GtkWidget *older = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    for (guint i = 0; i < models->len; i++) {
        NsAgentChatChoice *c = g_ptr_array_index(models, i);
        gboolean chosen = !g_strcmp0(c->value, current);
        const char *note = c->stands_for ? c->stands_for
                           : c->note && *c->note ? ns_i18n(c->note) : NULL;
        GtkWidget *opt = menu_option(c->name, note, chosen,
                                     G_CALLBACK(on_model_picked), p);
        g_object_set_data_full(G_OBJECT(opt), "ns-agent-value",
                               g_strdup(c->value), g_free);
        gtk_box_append(GTK_BOX(c->older && !chosen ? older : list), opt);
    }
    if (gtk_widget_get_first_child(older)) {
        gtk_widget_set_visible(older, FALSE);
        gtk_box_append(GTK_BOX(list),
                       menu_option(ns_i18n("More models"), NULL, FALSE,
                                   G_CALLBACK(on_more_models), older));
    }
    gtk_box_append(GTK_BOX(list), older);
    return list;
}

static void
build_model_menu(GtkMenuButton *button, gpointer data)
{
    NsAgentPanel *p = data;
    static const char *const programs[] = { NS_AGENT_PROGRAM_CLAUDE,
                                            NS_AGENT_PROGRAM_CODEX };
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_box_append(GTK_BOX(box),
                   menu_label(ns_i18n("Agent"), "ns-agent-menu-head"));
    for (gsize i = 0; i < G_N_ELEMENTS(programs); i++) {
        GtkWidget *opt = menu_option(ns_agent_program_label(programs[i]), NULL,
                                     !g_strcmp0(p->program, programs[i]),
                                     G_CALLBACK(on_program_picked), p);
        g_object_set_data(G_OBJECT(opt), "ns-agent-value",
                          (gpointer)programs[i]);
        gtk_box_append(GTK_BOX(box), opt);
    }
    gtk_box_append(GTK_BOX(box),
                   menu_label(ns_i18n("Model"), "ns-agent-menu-head"));
    const GPtrArray *models = p->chat ? ns_agent_chat_models(p->chat) : NULL;
    const char *current = p->chat ? ns_agent_chat_model(p->chat) : NULL;
    if (!models || models->len == 0) {
        gtk_box_append(GTK_BOX(box),
                       menu_label(ns_i18n("The models appear here when the "
                                          "agent program has started."),
                                  "ns-agent-menu-hint"));
        gtk_menu_button_set_popover(button, menu_popover(box));
        return;
    }
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_width(
        GTK_SCROLLED_WINDOW(scroll), TRUE);
    gtk_scrolled_window_set_propagate_natural_height(
        GTK_SCROLLED_WINDOW(scroll), TRUE);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll),
                                               ns_ui_px(330));
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll),
                                  model_list_new(p, models, current));
    gtk_box_append(GTK_BOX(box), scroll);
    gtk_menu_button_set_popover(button, menu_popover(box));
}

static void
mode_apply(NsAgentPanel *p, gboolean always)
{
    config_store_always_accept(always);
    if (always && !g_queue_is_empty(&p->questions)) {
        p->steps = NULL;
        p->answer = NULL;
        log_receipt(p, "nordstjernen-agent-check-symbolic",
                    ns_i18n("Always accept"));
    }
    if (always && p->session)
        ns_agent_session_accept_pending(p->session);
    mode_button_sync(p);
}

static void
on_always_confirmed(GObject *src, GAsyncResult *res, gpointer data)
{
    if (gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(src), res, NULL) == 1)
        mode_apply(data, TRUE);
}

static void
ask_to_always_accept(NsAgentPanel *p)
{
    GtkAlertDialog *dialog = gtk_alert_dialog_new(
        "%s", ns_i18n("Let the agent act without asking?"));
    gtk_alert_dialog_set_detail(
        dialog,
        ns_i18n("The agent will click, type, open sites and run scripts on "
                "any site without asking. Text on a page can give the agent "
                "instructions you did not write, and nothing will stop to ask "
                "you. Use this only for tasks you watch. Password and payment "
                "fields stay off limits."));
    const char *buttons[] = { ns_i18n("Cancel"), ns_i18n("Always accept"),
                              NULL };
    gtk_alert_dialog_set_buttons(dialog, buttons);
    gtk_alert_dialog_set_cancel_button(dialog, 0);
    gtk_alert_dialog_set_default_button(dialog, 0);
    gtk_alert_dialog_set_modal(dialog, TRUE);
    GtkRoot *root = gtk_widget_get_root(p->root);
    gtk_alert_dialog_choose(dialog, GTK_IS_WINDOW(root) ? GTK_WINDOW(root)
                                                        : NULL,
                            NULL, on_always_confirmed, p);
    g_object_unref(dialog);
}

static void
on_mode_picked(GtkButton *b, gpointer data)
{
    NsAgentPanel *p = data;
    gboolean always = g_object_get_data(G_OBJECT(b), "ns-agent-value") != NULL;
    gtk_menu_button_popdown(GTK_MENU_BUTTON(p->mode_button));
    if (!always || config_always_accept()) {
        mode_apply(p, always);
        return;
    }
    ask_to_always_accept(p);
}

static void
build_mode_menu(GtkMenuButton *button, gpointer data)
{
    NsAgentPanel *p = data;
    gboolean always = config_always_accept();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    GtkWidget *ask = menu_option(ns_i18n("Ask first"), NULL, !always,
                                 G_CALLBACK(on_mode_picked), p);
    gtk_box_append(GTK_BOX(box), ask);
    gtk_box_append(GTK_BOX(box),
                   menu_label(ns_i18n("Asks before the agent works on a new "
                                      "site or runs a script."),
                              "ns-agent-menu-hint"));
    GtkWidget *go = menu_option(ns_i18n("Always accept"), NULL, always,
                                G_CALLBACK(on_mode_picked), p);
    g_object_set_data(G_OBJECT(go), "ns-agent-value", GINT_TO_POINTER(1));
    gtk_box_append(GTK_BOX(box), go);
    gtk_box_append(GTK_BOX(box),
                   menu_label(ns_i18n("The agent acts without asking. "
                                      "Password and payment fields stay off "
                                      "limits."),
                              "ns-agent-menu-hint"));
    gtk_menu_button_set_popover(button, menu_popover(box));
}

static gboolean
panel_usable(NsAgentPanel *p, gboolean explain)
{
    if (ns_agent_enabled() && ns_agent_broker_ready())
        return TRUE;
    if (!explain)
        return FALSE;
    ns_config_lock();
    const ns_config *cfg = ns_config_get();
    gboolean private_mode = cfg && cfg->private_mode;
    gboolean enabled = cfg && cfg->agent_enabled;
    ns_config_unlock();
    GtkWidget *card;
    if (private_mode) {
        card = card_new("nordstjernen-private-symbolic",
                        ns_i18n("Not available in private windows"),
                        ns_i18n("The agent sends what it reads to its "
                                "provider, so it stays out of private "
                                "windows and tabs."));
    } else if (!enabled) {
        card = card_new("nordstjernen-agent-symbolic",
                        ns_i18n("The agent is off"),
                        ns_i18n("Turn it on in Settings. It works with your "
                                "own Claude or ChatGPT account, and nothing is "
                                "sent until you ask."));
        GtkWidget *open = action_button(ns_i18n("Open Settings"), TRUE,
                                        NULL, NULL);
        g_signal_connect_swapped(open, "clicked",
                                 G_CALLBACK(p->host.open_settings),
                                 p->host_data);
        gtk_box_append(GTK_BOX(card), open);
    } else {
        card = card_new("nordstjernen-reload-symbolic",
                        ns_i18n("Restart the browser to finish"),
                        ns_i18n("The agent was turned on after the browser "
                                "started. It starts with the browser, before "
                                "the browser locks itself in its sandbox."));
    }
    show_card(p, card);
    return FALSE;
}

static void
panel_start(NsAgentPanel *p)
{
    if (p->chat || !panel_usable(p, FALSE))
        return;
    static const NsAgentSessionHooks hooks = {
        .ask = on_session_ask,
        .ask_closed = on_session_ask_closed,
        .tab_changed = on_session_tab_changed,
        .acted = on_session_acted,
        .handoff = on_session_handoff,
    };
    static const NsAgentChatEvents events = {
        .program = on_chat_program,
        .ready = on_chat_ready,
        .checked = on_chat_checked,
        .turn_started = on_chat_turn_started,
        .text = on_chat_text,
        .tool = on_chat_tool,
        .turn_done = on_chat_turn_done,
        .failed = on_chat_failed,
    };
    p->session = ns_agent_session_new(&hooks, p);
    guint16 port = ns_remote_control_agent_port();
    if (!p->session || !port) {
        log_receipt(p, "nordstjernen-warning-symbolic",
                    ns_i18n("The agent could not open its channel to the "
                            "browser."));
        if (p->session)
            ns_agent_session_free(g_steal_pointer(&p->session));
        return;
    }
    g_autofree char *program =
        config_copy(G_STRUCT_OFFSET(ns_config, agent_program));
    g_autofree char *claude_model =
        config_copy(G_STRUCT_OFFSET(ns_config, agent_model));
    g_autofree char *codex_model =
        config_copy(G_STRUCT_OFFSET(ns_config, agent_codex_model));
    const NsAgentChatStart start = {
        .program = program,
        .port = port,
        .token = ns_agent_session_token(p->session),
        .claude_model = claude_model,
        .codex_model = codex_model,
    };
    p->chat = ns_agent_chat_new(&start, &events, p);
    model_button_sync(p);
}

static void
panel_drop_session(NsAgentPanel *p)
{
    g_clear_pointer(&p->chat, ns_agent_chat_free);
    if (p->session)
        ns_agent_session_free(g_steal_pointer(&p->session));
    g_queue_clear_full(&p->questions, question_free);
    dock_sync(p);
}

static void
box_clear(GtkWidget *box)
{
    GtkWidget *c;
    while ((c = gtk_widget_get_first_child(box)))
        gtk_box_remove(GTK_BOX(box), c);
}

static NsProcView *
current_web_view(NsAgentPanel *p)
{
    NsProcView *v = ns_procapp_tab_view(p->host.current_tab(p->host_data));
    const char *url = v && !ns_proc_view_is_private(v) ? ns_proc_view_url(v)
                                                       : NULL;
    return url && (g_str_has_prefix(url, "http://") ||
                   g_str_has_prefix(url, "https://")) ? v : NULL;
}

static GtkWidget *
site_icon(NsProcView *v)
{
    GdkPaintable *icon = ns_proc_view_favicon(v);
    return icon ? gtk_image_new_from_paintable(icon)
                : ns_icon_image_new("nordstjernen-globe-symbolic");
}

static void
on_starter(GtkButton *b, gpointer data)
{
    NsAgentPanel *p = data;
    const char *ask = g_object_get_data(G_OBJECT(b), "ns-ask");
    if (!g_object_get_data(G_OBJECT(b), "ns-finish-first")) {
        panel_send(p, ask);
        return;
    }
    char *opening = g_strconcat(ask, " ", NULL);
    composer_put(p, opening);
    gtk_widget_grab_focus(p->text);
    g_free(opening);
}

static void
intro_add_starter(NsAgentPanel *p, GtkWidget *list, const char *icon,
                  const char *label, const char *opening)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_append(GTK_BOX(row), ns_icon_image_new(icon));
    gtk_box_append(GTK_BOX(row), gtk_label_new(label));
    GtkWidget *b = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(b), row);
    gtk_widget_add_css_class(b, "ns-agent-starter");
    g_object_set_data_full(G_OBJECT(b), "ns-ask",
                           g_strdup(opening ? opening : label), g_free);
    if (opening)
        g_object_set_data(G_OBJECT(b), "ns-finish-first", GINT_TO_POINTER(1));
    g_signal_connect(b, "clicked", G_CALLBACK(on_starter), p);
    gtk_box_append(GTK_BOX(list), b);
}

static GtkWidget *
intro_site_row(NsProcView *v)
{
    const char *title = ns_proc_view_title(v);
    char *host = ns_proc_url_host(ns_proc_view_url(v));
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(row, "ns-agent-site");
    GtkWidget *names = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    const char *const lines[] = { title && *title ? title : host, host };
    const char *const styles[] = { "ns-agent-site-title", "ns-agent-site-host" };
    for (gsize i = 0; i < G_N_ELEMENTS(lines); i++) {
        GtkWidget *l = gtk_label_new(lines[i]);
        gtk_label_set_xalign(GTK_LABEL(l), 0.0f);
        gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
        gtk_widget_add_css_class(l, styles[i]);
        gtk_box_append(GTK_BOX(names), l);
    }
    gtk_box_append(GTK_BOX(row), site_icon(v));
    gtk_box_append(GTK_BOX(row), names);
    g_free(host);
    return row;
}

static void
intro_fill(NsAgentPanel *p)
{
    NsProcView *v = current_web_view(p);
    box_clear(p->intro_box);
    if (v)
        gtk_box_append(GTK_BOX(p->intro_box), intro_site_row(v));
    GtkWidget *title = ns_agent_label(
        v ? ns_i18n("What do you want from this page?")
          : ns_i18n("What should the agent do?"), "ns-agent-intro-title");
    gtk_box_append(GTK_BOX(p->intro_box), title);
    gtk_box_append(
        GTK_BOX(p->intro_box),
        ns_agent_label(ns_i18n("Ask a question or give a task. The agent reads "
                               "when you ask, and asks you before it clicks or "
                               "types on a site."), "ns-agent-intro-text"));
    GtkWidget *list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(list, "ns-agent-starters");
    if (v) {
        intro_add_starter(p, list, "nordstjernen-agent-read-symbolic",
                          ns_i18n("Summarise this page"), NULL);
        intro_add_starter(p, list, "nordstjernen-agent-log-symbolic",
                          ns_i18n("List the key facts"), NULL);
        intro_add_starter(p, list, "nordstjernen-agent-find-symbolic",
                          ns_i18n("Find something on this page"),
                          ns_i18n("Find on this page:"));
        intro_add_starter(p, list, "nordstjernen-agent-fill-symbolic",
                          ns_i18n("Fill in a form with me"),
                          ns_i18n("Fill in the form on this page with:"));
    } else {
        intro_add_starter(p, list, "nordstjernen-agent-find-symbolic",
                          ns_i18n("Look something up"),
                          ns_i18n("Look up:"));
        intro_add_starter(p, list, "nordstjernen-globe-symbolic",
                          ns_i18n("Open a site and do a task"),
                          ns_i18n("Open this site and"));
    }
    gtk_box_append(GTK_BOX(p->intro_box), list);
}

static void
intro_sync(NsAgentPanel *p)
{
    if (gtk_widget_get_first_child(p->log) || !panel_usable(p, TRUE))
        return;
    intro_fill(p);
    gtk_stack_set_visible_child(GTK_STACK(p->stack), p->intro);
}

static void
on_chip_clear(GtkButton *b, gpointer data)
{
    NsAgentPanel *p = data;
    char **slot = g_object_get_data(G_OBJECT(b), "ns-slot");
    g_clear_pointer(slot, g_free);
    chips_sync(p);
}

static void
chips_add(NsAgentPanel *p, GtkWidget *icon, const char *text, char **slot,
          const char *tooltip)
{
    GtkWidget *chip = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, ns_ui_px(6));
    gtk_widget_add_css_class(chip, "ns-agent-tag");
    gtk_widget_set_halign(chip, GTK_ALIGN_START);
    gtk_widget_set_tooltip_text(chip, tooltip);
    GtkWidget *label = gtk_label_new(NULL);
    char *line = g_strdelimit(ns_agent_shorten(text, AGENT_QUOTE_SHOWN), "\n\t",
                              ' ');
    gtk_label_set_text(GTK_LABEL(label), line);
    g_free(line);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(label), 36);
    gtk_box_append(GTK_BOX(chip), icon);
    gtk_box_append(GTK_BOX(chip), label);
    if (slot) {
        GtkWidget *clear = icon_button("nordstjernen-close-symbolic",
                                       ns_i18n("Remove"),
                                       G_CALLBACK(on_chip_clear), p);
        g_object_set_data(G_OBJECT(clear), "ns-slot", slot);
        gtk_widget_add_css_class(chip, "ns-removable");
        gtk_box_append(GTK_BOX(chip), clear);
    }
    gtk_box_append(GTK_BOX(p->chips), chip);
}

static void
chips_sync(NsAgentPanel *p)
{
    box_clear(p->chips);
    NsProcView *v = current_web_view(p);
    char *host = v ? ns_proc_url_host(ns_proc_view_url(v)) : NULL;
    if (host && *host && p->state != NS_AGENT_WORKING)
        chips_add(p, site_icon(v), host, NULL,
                  ns_i18n("The agent reads this tab when you send a message"));
    if (p->selection)
        chips_add(p, ns_icon_image_new("nordstjernen-agent-quote-symbolic"),
                  p->selection, &p->selection,
                  ns_i18n("The text you selected goes with your message"));
    if (p->next_request)
        chips_add(p, ns_icon_image_new("nordstjernen-agent-wait-symbolic"),
                  p->next_request, &p->next_request,
                  ns_i18n("Sent when the agent is done"));
    gtk_widget_set_visible(p->chips, gtk_widget_get_first_child(p->chips) != NULL);
    g_free(host);
}

static void
on_selection_read(const char *text, gpointer data)
{
    SelectionProbe *probe = data;
    NsAgentPanel *p = probe->panel;
    g_free(probe);
    if (!p)
        return;
    p->probe = NULL;
    g_clear_pointer(&p->selection, g_free);
    if (text && *text && !g_str_has_prefix(text, "error: "))
        p->selection = g_strdup(text);
    chips_sync(p);
}

static void
on_composer_focus(GtkEventControllerFocus *focus, gpointer data)
{
    (void)focus;
    NsAgentPanel *p = data;
    NsProcView *v = current_web_view(p);
    if (p->probe || !v || !ns_proc_view_has_selection(v))
        return;
    p->probe = g_new0(SelectionProbe, 1);
    p->probe->panel = p;
    ns_proc_view_remote_call(v, "{\"fn\":\"selection\",\"args\":[]}",
                             on_selection_read, p->probe);
}

static void
on_marks_removed(const char *text, gpointer data)
{
    (void)text;
    (void)data;
}

static void
page_marks_remove(NsAgentPanel *p)
{
    NsProcView *v = p->marked_tab ? ns_procapp_tab_view(p->marked_tab) : NULL;
    p->marked_tab = 0;
    if (v)
        ns_proc_view_remote_call(v, "{\"fn\":\"highlight\",\"args\":[[]]}",
                                 on_marks_removed, NULL);
}

static void
panel_reset(NsAgentPanel *p)
{
    page_marks_remove(p);
    if (p->render_timer)
        g_source_remove(p->render_timer);
    p->render_timer = 0;
    p->answer = NULL;
    p->steps = NULL;
    g_ptr_array_set_size(p->turn_steps, 0);
    g_clear_pointer(&p->next_request, g_free);
    g_clear_pointer(&p->last_request, g_free);
    g_clear_pointer(&p->selection, g_free);
    weak_clear((gpointer *)&p->retry);
    weak_clear((gpointer *)&p->failure_card);
    weak_clear((gpointer *)&p->request);
    box_clear(p->log);
    p->handed_off = FALSE;
    p->taken_over = FALSE;
    setup_drop(p);
    p->send_when_ready = FALSE;
    panel_drop_session(p);
    gtk_label_set_text(GTK_LABEL(p->title), ns_i18n("Agent"));
    panel_set_state(p, NS_AGENT_IDLE, 0);
    model_button_sync(p);
    intro_sync(p);
}

static void
log_add_request(NsAgentPanel *p, const char *text, const char *selection)
{
    GtkWidget *bubble = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(bubble, "ns-agent-req");
    gtk_widget_set_halign(bubble, GTK_ALIGN_END);
    if (selection) {
        char *quote = ns_agent_shorten(selection, AGENT_QUOTE_SHOWN);
        char *marked = g_strdup_printf("\u201c%s\u201d", quote);
        gtk_box_append(GTK_BOX(bubble),
                       ns_agent_label(marked, "ns-agent-quote"));
        g_free(marked);
        g_free(quote);
    }
    GtkWidget *label = ns_agent_label(text, "ns-agent-req-text");
    gtk_label_set_max_width_chars(GTK_LABEL(label), 38);
    gtk_box_append(GTK_BOX(bubble), label);
    if (gtk_widget_get_first_child(p->log)) {
        gtk_widget_set_margin_top(bubble, ns_ui_px(12));
    } else {
        char *title = g_strdelimit(ns_agent_shorten(text, AGENT_TITLE_SHOWN),
                                   "\n", ' ');
        gtk_label_set_text(GTK_LABEL(p->title), title);
        g_free(title);
    }
    weak_clear((gpointer *)&p->request);
    weak_set((gpointer *)&p->request, bubble);
    log_add(p, bubble);
}

static void
panel_send(NsAgentPanel *p, const char *raw)
{
    g_autofree char *text = g_strstrip(g_strdup(raw ? raw : ""));
    if (!*text)
        return;
    if (p->state == NS_AGENT_WORKING) {
        char *waiting = p->next_request;
        p->next_request = waiting ? g_strjoin("\n\n", waiting, text, NULL)
                                  : g_strdup(text);
        g_free(waiting);
        chips_sync(p);
        return;
    }
    if (!panel_usable(p, TRUE))
        return;
    int tab = p->host.current_tab(p->host_data);
    NsProcView *v = ns_procapp_tab_view(tab);
    if (!v || ns_proc_view_is_private(v)) {
        log_receipt(p, "nordstjernen-private-symbolic",
                    ns_i18n("The agent is not available in private tabs."));
        composer_put(p, text);
        return;
    }
    if (ns_agent_chat_failed(p->chat))
        panel_drop_session(p);
    panel_start(p);
    if (!p->chat || !p->session) {
        composer_put(p, text);
        return;
    }
    page_marks_remove(p);
    ns_agent_session_use_tab(p->session, tab);
    if (p->failure_card)
        gtk_box_remove(GTK_BOX(p->log), p->failure_card);
    weak_clear((gpointer *)&p->failure_card);
    if (p->retry)
        gtk_widget_set_visible(p->retry, FALSE);
    weak_clear((gpointer *)&p->retry);
    p->steps = NULL;
    p->answer = NULL;
    log_add_request(p, text, p->selection);
    p->handed_off = FALSE;
    p->taken_over = FALSE;
    const NsAgentChatPrompt prompt = {
        .tab = tab,
        .url = ns_proc_view_url(v),
        .title = ns_proc_view_title(v),
        .selection = p->selection,
        .text = text,
        .on_its_own = config_always_accept(),
    };
    ns_agent_chat_prompt(p->chat, &prompt);
    g_clear_pointer(&p->selection, g_free);
    g_free(p->last_request);
    p->last_request = g_steal_pointer(&text);
    panel_set_state(p, NS_AGENT_WORKING, tab);
}

static void
panel_set_state(NsAgentPanel *p, NsAgentState state, int tab)
{
    p->state = state;
    p->state_tab = tab;
    if (state == NS_AGENT_WORKING)
        ns_agent_marks_attach(p->marks, tab);
    else
        ns_agent_marks_detach(p->marks);
    if (state == NS_AGENT_WORKING && !p->status_timer) {
        p->turn_started_us = g_get_monotonic_time();
        gtk_label_set_text(GTK_LABEL(p->status_time), "");
        p->status_timer = g_timeout_add_seconds(1, on_status_second, p);
    } else if (state != NS_AGENT_WORKING) {
        g_clear_handle_id(&p->status_timer, g_source_remove);
    }
    dock_sync(p);
    status_sync(p);
    composer_sync(p);
    chips_sync(p);
    p->host.state_changed(p->host_data, state, tab);
}

static void
composer_submit(NsAgentPanel *p)
{
    char *text = composer_text(p);
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(p->text)),
                             "", 0);
    panel_send(p, text);
    g_free(text);
}

static void
on_send_clicked(GtkButton *b, gpointer data)
{
    (void)b;
    composer_submit(data);
}

static void
on_stop_clicked(GtkButton *b, gpointer data)
{
    (void)b;
    ns_agent_panel_stop(data);
}

static void
on_marks_stop(gboolean taken_over, gpointer data)
{
    NsAgentPanel *p = data;
    if (p->state != NS_AGENT_WORKING || p->taken_over)
        return;
    p->taken_over = taken_over;
    ns_agent_panel_stop(p);
}

static gboolean
on_text_key(GtkEventControllerKey *controller, guint keyval, guint keycode,
            GdkModifierType state, gpointer data)
{
    (void)keycode;
    NsAgentPanel *p = data;
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(p->text));
    gboolean enter = keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter;
    if (enter && !(state & GDK_SHIFT_MASK)) {
        GdkEvent *event = gtk_event_controller_get_current_event(
            GTK_EVENT_CONTROLLER(controller));
        if (gtk_text_view_im_context_filter_keypress(GTK_TEXT_VIEW(p->text),
                                                     event))
            return TRUE;
        composer_submit(p);
        return TRUE;
    }
    if (keyval == GDK_KEY_Escape) {
        if (p->state == NS_AGENT_WORKING)
            ns_agent_panel_stop(p);
        else
            p->host.close(p->host_data);
        return TRUE;
    }
    if (keyval == GDK_KEY_Up && p->last_request &&
        gtk_text_buffer_get_char_count(buf) == 0) {
        composer_put(p, p->last_request);
        return TRUE;
    }
    return FALSE;
}

static void
on_text_changed(GtkTextBuffer *buf, gpointer data)
{
    (void)buf;
    composer_sync(data);
}

static void
on_close_clicked(GtkButton *b, gpointer data)
{
    (void)b;
    NsAgentPanel *p = data;
    p->host.close(p->host_data);
}

static void
on_show_activity(GtkButton *b, gpointer data)
{
    (void)b;
    NsAgentPanel *p = data;
    GtkRoot *root = gtk_widget_get_root(p->root);
    ns_agent_activity_show(GTK_IS_WINDOW(root) ? GTK_WINDOW(root) : NULL);
}

static void
on_grip_begin(GtkGestureDrag *drag, double x, double y, gpointer data)
{
    (void)x; (void)y;
    NsAgentPanel *p = data;
    p->drag_width = gtk_widget_get_width(p->root);
    gtk_widget_add_css_class(
        gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(drag)),
        "ns-dragging");
}

static int
grip_width(NsAgentPanel *p, GtkGestureDrag *drag)
{
    double start_x = 0, start_y = 0, dx = 0, dy = 0;
    GtkWidget *grip = gtk_event_controller_get_widget(
        GTK_EVENT_CONTROLLER(drag));
    GtkWidget *window = GTK_WIDGET(gtk_widget_get_root(p->root));
    graphene_point_t from, at;
    if (!gtk_gesture_drag_get_start_point(drag, &start_x, &start_y) ||
        !gtk_gesture_drag_get_offset(drag, &dx, &dy))
        return gtk_widget_get_width(p->root);
    graphene_point_init(&from, (float)(start_x + dx), 0);
    if (!gtk_widget_compute_point(grip, window, &from, &at))
        return gtk_widget_get_width(p->root);
    int width = gtk_widget_get_width(window) - (int)at.x;
    return CLAMP(width, ns_ui_px(AGENT_WIDTH_MIN), ns_ui_px(AGENT_WIDTH_MAX));
}

static void
on_grip_update(GtkGestureDrag *drag, double dx, double dy, gpointer data)
{
    (void)dx; (void)dy;
    NsAgentPanel *p = data;
    gtk_widget_set_size_request(p->root, grip_width(p, drag), -1);
}

static void
on_grip_end(GtkGestureDrag *drag, double dx, double dy, gpointer data)
{
    (void)dy;
    NsAgentPanel *p = data;
    gtk_widget_remove_css_class(
        gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(drag)),
        "ns-dragging");
    int width = gtk_widget_get_width(p->root);
    if (dx != 0 && width != (int)p->drag_width)
        config_store_width((int)(width / ns_ui_scale()));
}

static GtkWidget *
build_grip(NsAgentPanel *p)
{
    GtkWidget *grip = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(grip, "ns-agent-grip");
    gtk_widget_set_cursor_from_name(grip, "col-resize");
    GtkGesture *drag = gtk_gesture_drag_new();
    g_signal_connect(drag, "drag-begin", G_CALLBACK(on_grip_begin), p);
    g_signal_connect(drag, "drag-update", G_CALLBACK(on_grip_update), p);
    g_signal_connect(drag, "drag-end", G_CALLBACK(on_grip_end), p);
    gtk_widget_add_controller(grip, GTK_EVENT_CONTROLLER(drag));
    return grip;
}

static GtkWidget *
build_head(NsAgentPanel *p)
{
    GtkWidget *head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, ns_ui_px(9));
    gtk_widget_add_css_class(head, "ns-agent-head");
    p->title = gtk_label_new(ns_i18n("Agent"));
    gtk_label_set_xalign(GTK_LABEL(p->title), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(p->title), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(p->title), 12);
    gtk_widget_set_hexpand(p->title, TRUE);
    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_box_append(GTK_BOX(buttons),
                   icon_button("nordstjernen-agent-log-symbolic",
                               ns_i18n("Agent activity"),
                               G_CALLBACK(on_show_activity), p));
    gtk_box_append(GTK_BOX(buttons),
                   icon_button("nordstjernen-agent-compose-symbolic",
                               ns_i18n("New chat"), G_CALLBACK(on_new_chat), p));
    gtk_box_append(GTK_BOX(buttons),
                   icon_button("nordstjernen-close-symbolic",
                               ns_i18n("Close the agent panel"),
                               G_CALLBACK(on_close_clicked), p));
    gtk_box_append(GTK_BOX(head),
                   ns_icon_image_new("nordstjernen-agent-symbolic"));
    gtk_box_append(GTK_BOX(head), p->title);
    gtk_box_append(GTK_BOX(head), buttons);
    return head;
}

static GtkWidget *
build_status(NsAgentPanel *p)
{
    p->status = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_margin_top(p->status, ns_ui_px(6));
    GtkWidget *spark = ns_agent_mark_new(NS_AGENT_MARK_STAR, ns_ui_px(15));
    gtk_widget_add_css_class(spark, "ns-agent-glyph");
    gtk_widget_add_css_class(spark, "ns-busy");
    GtkWidget *thinking = ns_agent_shimmer_new(ns_i18n("Thinking"));
    gtk_widget_add_css_class(thinking, "ns-agent-step");
    gtk_widget_add_css_class(thinking, "ns-live");
    gtk_widget_set_hexpand(thinking, TRUE);
    gtk_widget_set_valign(thinking, GTK_ALIGN_CENTER);
    p->status_time = gtk_label_new("");
    gtk_widget_add_css_class(p->status_time, "ns-agent-time");
    gtk_box_append(GTK_BOX(p->status), spark);
    gtk_box_append(GTK_BOX(p->status), thinking);
    gtk_box_append(GTK_BOX(p->status), p->status_time);
    gtk_widget_set_visible(p->status, FALSE);
    return p->status;
}

static GtkWidget *
build_log(NsAgentPanel *p)
{
    p->log = gtk_box_new(GTK_ORIENTATION_VERTICAL, ns_ui_px(14));
    GtkWidget *body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(body, "ns-agent-log");
    gtk_widget_set_valign(body, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(body), p->log);
    gtk_box_append(GTK_BOX(body), build_status(p));
    p->scroller = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(p->scroller),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(p->scroller), body);
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(
        GTK_SCROLLED_WINDOW(p->scroller));
    g_signal_connect(adj, "changed", G_CALLBACK(on_log_resized), p);
    g_signal_connect(adj, "value-changed", G_CALLBACK(on_log_scrolled), p);
    p->follow = TRUE;
    return p->scroller;
}

static GtkWidget *
build_intro(NsAgentPanel *p)
{
    p->intro_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(p->intro_box, "ns-agent-intro");
    p->intro = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(p->intro),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(p->intro), p->intro_box);
    return p->intro;
}

static GtkWidget *
choice_button(GtkMenuButtonCreatePopupFunc build, const char *tooltip,
              NsAgentPanel *p)
{
    GtkWidget *b = gtk_menu_button_new();
    gtk_widget_add_css_class(b, "ns-agent-choice");
    gtk_menu_button_set_direction(GTK_MENU_BUTTON(b), GTK_ARROW_UP);
    gtk_menu_button_set_create_popup_func(GTK_MENU_BUTTON(b), build, p, NULL);
    gtk_widget_set_tooltip_text(b, tooltip);
    return b;
}

static GtkWidget *
send_button(const char *icon, const char *tooltip, GCallback cb, gpointer data)
{
    GtkWidget *b = ns_icon_button_new(icon);
    gtk_widget_add_css_class(b, "ns-agent-send");
    gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(b, tooltip);
    gtk_accessible_update_property(GTK_ACCESSIBLE(b),
                                   GTK_ACCESSIBLE_PROPERTY_LABEL, tooltip, -1);
    g_signal_connect(b, "clicked", cb, data);
    return b;
}

static GtkWidget *
build_entry(NsAgentPanel *p)
{
    p->text = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(p->text), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_accepts_tab(GTK_TEXT_VIEW(p->text), FALSE);
    gtk_accessible_update_property(GTK_ACCESSIBLE(p->text),
                                   GTK_ACCESSIBLE_PROPERTY_LABEL,
                                   ns_i18n("Message to the agent"), -1);
    GtkEventController *keys = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
    g_signal_connect(keys, "key-pressed", G_CALLBACK(on_text_key), p);
    gtk_widget_add_controller(p->text, keys);
    GtkEventController *focus = gtk_event_controller_focus_new();
    g_signal_connect(focus, "enter", G_CALLBACK(on_composer_focus), p);
    gtk_widget_add_controller(p->text, focus);
    g_signal_connect(gtk_text_view_get_buffer(GTK_TEXT_VIEW(p->text)),
                     "changed", G_CALLBACK(on_text_changed), p);
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(
        GTK_SCROLLED_WINDOW(scroll), TRUE);
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(scroll),
                                               ns_ui_px(38));
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll),
                                               ns_ui_px(160));
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), p->text);
    p->placeholder = gtk_label_new("");
    gtk_widget_add_css_class(p->placeholder, "ns-agent-placeholder");
    gtk_widget_set_halign(p->placeholder, GTK_ALIGN_START);
    gtk_widget_set_valign(p->placeholder, GTK_ALIGN_START);
    gtk_widget_set_can_target(p->placeholder, FALSE);
    GtkWidget *entry = gtk_overlay_new();
    gtk_overlay_set_child(GTK_OVERLAY(entry), scroll);
    gtk_overlay_add_overlay(GTK_OVERLAY(entry), p->placeholder);
    return entry;
}

static GtkWidget *
build_foot(NsAgentPanel *p)
{
    p->chips = gtk_box_new(GTK_ORIENTATION_VERTICAL, ns_ui_px(5));
    gtk_widget_add_css_class(p->chips, "ns-agent-tags");
    p->model_button = choice_button(build_model_menu, ns_i18n("Model"), p);
    p->mode_button = choice_button(
        build_mode_menu, ns_i18n("When the agent asks before it acts"), p);
    GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(spacer, TRUE);
    p->stop = send_button("nordstjernen-halt-symbolic", ns_i18n("Stop"),
                          G_CALLBACK(on_stop_clicked), p);
    gtk_widget_add_css_class(p->stop, "ns-armed");
    p->send = send_button("nordstjernen-send-symbolic", ns_i18n("Send"),
                          G_CALLBACK(on_send_clicked), p);
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, ns_ui_px(2));
    gtk_widget_set_margin_top(row, ns_ui_px(6));
    GtkWidget *parts[] = { p->model_button, p->mode_button, spacer, p->stop,
                           p->send };
    for (gsize i = 0; i < G_N_ELEMENTS(parts); i++)
        gtk_box_append(GTK_BOX(row), parts[i]);
    gtk_widget_set_margin_start(p->send, ns_ui_px(4));

    GtkWidget *comp = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(comp, "ns-agent-comp");
    gtk_box_append(GTK_BOX(comp), p->chips);
    gtk_box_append(GTK_BOX(comp), build_entry(p));
    gtk_box_append(GTK_BOX(comp), row);

    p->dock = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_visible(p->dock, FALSE);
    GtkWidget *foot = gtk_box_new(GTK_ORIENTATION_VERTICAL, ns_ui_px(8));
    gtk_widget_add_css_class(foot, "ns-agent-foot");
    gtk_box_append(GTK_BOX(foot), p->dock);
    gtk_box_append(GTK_BOX(foot), comp);
    return foot;
}

NsAgentPanel *
ns_agent_panel_new(const NsAgentHost *host, gpointer host_data)
{
    install_agent_css();
    NsAgentPanel *p = g_new0(NsAgentPanel, 1);
    p->host = *host;
    p->host_data = host_data;
    p->answer_text = g_string_new(NULL);
    p->turn_steps = g_ptr_array_new_with_free_func(
        (GDestroyNotify)ns_agent_steps_free);
    p->marks = ns_agent_marks_new(on_marks_stop, p);
    g_queue_init(&p->questions);

    p->root = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(p->root, FALSE);
    gtk_widget_add_css_class(p->root, "ns-agent");
    gtk_widget_set_size_request(p->root, ns_ui_px(config_width()), -1);
    p->stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(p->stack),
                                  GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_stack_set_transition_duration(GTK_STACK(p->stack), 140);
    gtk_widget_set_vexpand(p->stack, TRUE);
    gtk_stack_add_child(GTK_STACK(p->stack), build_log(p));
    gtk_stack_add_child(GTK_STACK(p->stack), build_intro(p));
    p->body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_hexpand(p->body, TRUE);
    gtk_box_append(GTK_BOX(p->body), build_head(p));
    gtk_box_append(GTK_BOX(p->body), p->stack);
    gtk_box_append(GTK_BOX(p->body), build_foot(p));
    gtk_box_append(GTK_BOX(p->root), build_grip(p));
    gtk_box_append(GTK_BOX(p->root), p->body);

    model_button_sync(p);
    mode_button_sync(p);
    composer_sync(p);
    chips_sync(p);
    return p;
}

void
ns_agent_panel_free(NsAgentPanel *p)
{
    if (!p)
        return;
    if (p->probe)
        p->probe->panel = NULL;
    setup_drop(p);
    g_clear_pointer(&p->chat, ns_agent_chat_free);
    ns_agent_session_free(p->session);
    ns_agent_marks_free(p->marks);
    weak_clear((gpointer *)&p->retry);
    weak_clear((gpointer *)&p->failure_card);
    weak_clear((gpointer *)&p->request);
    g_clear_handle_id(&p->status_timer, g_source_remove);
    g_clear_handle_id(&p->follow_idle, g_source_remove);
    g_clear_handle_id(&p->render_timer, g_source_remove);
    g_queue_clear_full(&p->questions, question_free);
    g_ptr_array_unref(p->turn_steps);
    g_string_free(p->answer_text, TRUE);
    g_free(p->last_request);
    g_free(p->next_request);
    g_free(p->selection);
    g_free(p->program);
    g_free(p);
}

GtkWidget *
ns_agent_panel_widget(NsAgentPanel *p)
{
    return p->root;
}

void
ns_agent_panel_opened(NsAgentPanel *p, gboolean by_user)
{
    mode_button_sync(p);
    chips_sync(p);
    intro_sync(p);
    panel_start(p);
    if (by_user)
        gtk_widget_grab_focus(p->text);
}

void
ns_agent_panel_page_changed(NsAgentPanel *p)
{
    if (p->state == NS_AGENT_WORKING && !ns_agent_enabled()) {
        ns_agent_panel_stop(p);
        return;
    }
    mode_button_sync(p);
    chips_sync(p);
    if (gtk_stack_get_visible_child(GTK_STACK(p->stack)) == p->intro)
        intro_fill(p);
}

void
ns_agent_panel_prompt(NsAgentPanel *p, const char *text)
{
    panel_send(p, text);
}

void
ns_agent_panel_stop(NsAgentPanel *p)
{
    if (p->state != NS_AGENT_WORKING)
        return;
    if (p->session)
        ns_agent_session_end_turn(p->session);
    if (p->chat && ns_agent_chat_busy(p->chat))
        ns_agent_chat_cancel(p->chat);
    else
        panel_set_state(p, NS_AGENT_IDLE, p->state_tab);
}

void
ns_agent_panel_tab_closed(NsAgentPanel *p, int tab)
{
    if (p->state_tab != tab)
        return;
    ns_agent_marks_detach(p->marks);
    if (p->state == NS_AGENT_WORKING)
        ns_agent_panel_stop(p);
    else if (p->state == NS_AGENT_YOUR_TURN)
        panel_set_state(p, NS_AGENT_IDLE, 0);
}

void
ns_agent_panel_tab_moved(NsAgentPanel *p, int tab)
{
    if (p->state == NS_AGENT_YOUR_TURN && p->state_tab == tab)
        panel_set_state(p, NS_AGENT_IDLE, tab);
}
