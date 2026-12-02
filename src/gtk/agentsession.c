/* Nordstjernen: one built-in agent conversation: its control token, tab scope and the rules its commands must pass. */

#include "agentsession.h"

#include <glib/gstdio.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <string.h>

#include "capability.h"
#include "config.h"
#include "permissions.h"
#include "procview.h"
#include "procwindow.h"
#include "remotectl.h"

#define AGENT_ASK_TIMEOUT_S   120
#define AGENT_SCRIPT_SHOWN    4000
#define AGENT_TAB_USER        1
#define AGENT_TAB_OPENED      2
#define AGENT_LOG_FILE        "agent-log.txt"
#define AGENT_LOG_MAX_BYTES   (512 * 1024)

typedef enum {
    CMD_META,
    CMD_READ,
    CMD_ACT,
    CMD_TYPE,
    CMD_SCRIPT,
    CMD_OPEN,
    CMD_UNKNOWN
} CmdClass;

typedef struct {
    guint           id;
    NsAgentSession *session;
    NsAgentAskKind  kind;
    char           *origin;
    NsAgentResume   resume;
    gpointer        op;
    guint           timer;
} Ask;

typedef struct {
    NsAgentSession *session;
    NsAgentResume   resume;
    gpointer        op;
    int             tab;
    gboolean        dropped;
} FocusProbe;

struct NsAgentSession {
    char                token[65];
    int                 current_tab;
    GHashTable         *tabs;
    GHashTable         *sites;
    GHashTable         *asked_from;
    GHashTable         *script_sites;
    GHashTable         *asks;
    GPtrArray          *probes;
    guint               next_ask;
    gboolean            always_accept;
    gboolean            paused;
    NsAgentSessionHooks hooks;
    gpointer            user_data;
};

static GList *sessions;

char *
ns_agent_log_path(void)
{
    return g_build_filename(g_get_user_state_dir(), NS_APP_DIR_NAME,
                            AGENT_LOG_FILE, NULL);
}

static void
log_trim(const char *path)
{
    GStatBuf st;
    char *text = NULL;
    gsize len = 0;
    if (g_stat(path, &st) != 0 || st.st_size <= AGENT_LOG_MAX_BYTES ||
        !g_file_get_contents(path, &text, &len, NULL))
        return;
    const char *half = text + len / 2;
    const char *line = strchr(half, '\n');
    if (line)
        g_file_set_contents_full(path, line + 1, -1,
                                 G_FILE_SET_CONTENTS_CONSISTENT, 0600, NULL);
    g_free(text);
}

static void
log_line(const char *what, const char *detail, const char *site)
{
    char *path = ns_agent_log_path();
    char *dir = g_path_get_dirname(path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    log_trim(path);
    GDateTime *now = g_date_time_new_now_local();
    char *stamp = g_date_time_format(now, "%Y-%m-%d %H:%M:%S");
    g_date_time_unref(now);
    char *line = g_strdup_printf("%s  %-8s %-14s %s\n", stamp, what,
                                 detail ? detail : "", site ? site : "");
    FILE *f = g_fopen(path, "a");
    if (f) {
        g_chmod(path, 0600);
        fputs(line, f);
        fclose(f);
    }
    g_free(line);
    g_free(stamp);
    g_free(path);
}

static void
ask_free(gpointer data)
{
    Ask *a = data;
    if (a->timer)
        g_source_remove(a->timer);
    g_free(a->origin);
    g_free(a);
}

NsAgentSession *
ns_agent_session_new(const NsAgentSessionHooks *hooks, gpointer user_data)
{
    unsigned char raw[32];
    if (RAND_bytes(raw, sizeof raw) != 1)
        return NULL;
    NsAgentSession *s = g_new0(NsAgentSession, 1);
    for (gsize i = 0; i < sizeof raw; i++)
        g_snprintf(s->token + i * 2, 3, "%02x", raw[i]);
    s->tabs = g_hash_table_new(NULL, NULL);
    s->sites = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    s->asked_from = g_hash_table_new_full(g_str_hash, g_str_equal, g_free,
                                          NULL);
    s->script_sites = g_hash_table_new_full(g_str_hash, g_str_equal, g_free,
                                            NULL);
    s->asks = g_hash_table_new_full(NULL, NULL, NULL, ask_free);
    s->probes = g_ptr_array_new();
    s->hooks = *hooks;
    s->user_data = user_data;
    sessions = g_list_prepend(sessions, s);
    return s;
}

void
ns_agent_session_free(NsAgentSession *s)
{
    if (!s)
        return;
    sessions = g_list_remove(sessions, s);
    ns_remote_control_agent_closed(s);
    GList *pending = g_hash_table_get_values(s->asks);
    for (GList *l = pending; l; l = l->next) {
        Ask *a = l->data;
        a->resume(FALSE, "the conversation was closed", a->op);
    }
    g_list_free(pending);
    for (guint i = 0; i < s->probes->len; i++) {
        FocusProbe *p = g_ptr_array_index(s->probes, i);
        p->session = NULL;
        if (!p->dropped)
            p->resume(FALSE, "the conversation was closed", p->op);
        p->dropped = TRUE;
    }
    g_ptr_array_unref(s->probes);
    g_hash_table_unref(s->asks);
    g_hash_table_unref(s->tabs);
    g_hash_table_unref(s->sites);
    g_hash_table_unref(s->asked_from);
    g_hash_table_unref(s->script_sites);
    memset(s->token, 0, sizeof s->token);
    g_free(s);
}

const char *
ns_agent_session_token(NsAgentSession *s)
{
    return s->token;
}

guint
ns_agent_session_count(void)
{
    return g_list_length(sessions);
}

static gboolean
token_equal(const char *a, const char *b)
{
    size_t la = strlen(a), lb = strlen(b);
    unsigned char diff = la != lb;
    for (size_t i = 0; i < lb; i++)
        diff |= (unsigned char)(b[i] ^ (i < la ? a[i] : 0));
    return diff == 0;
}

NsAgentSession *
ns_agent_session_for_token(const char *token)
{
    NsAgentSession *found = NULL;
    for (GList *l = sessions; token && l; l = l->next) {
        NsAgentSession *s = l->data;
        if (token_equal(token, s->token))
            found = s;
    }
    return found;
}

void
ns_agent_session_use_tab(NsAgentSession *s, int tab)
{
    if (tab <= 0)
        return;
    if (!g_hash_table_contains(s->tabs, GINT_TO_POINTER(tab)))
        g_hash_table_insert(s->tabs, GINT_TO_POINTER(tab),
                            GINT_TO_POINTER(AGENT_TAB_USER));
    s->current_tab = tab;
    NsProcView *v = ns_procapp_tab_view(tab);
    const char *url = v ? ns_proc_view_url(v) : NULL;
    char *origin = url ? ns_proc_url_origin(url) : NULL;
    if (origin && *origin)
        g_hash_table_add(s->asked_from, origin);
    else
        g_free(origin);
}

int
ns_agent_session_tab(NsAgentSession *s)
{
    return s->current_tab;
}

void
ns_agent_session_set_always_accept(NsAgentSession *s, gboolean always)
{
    s->always_accept = always;
    if (!always)
        return;
    GList *ids = g_hash_table_get_keys(s->asks);
    for (GList *l = ids; l; l = l->next)
        ns_agent_session_answer(s, GPOINTER_TO_UINT(l->data),
                                NS_AGENT_ANSWER_ONCE);
    g_list_free(ids);
}

void
ns_agent_session_set_paused(NsAgentSession *s, gboolean paused)
{
    s->paused = paused;
}

gboolean
ns_agent_session_owns_tab(NsAgentSession *s, int tab)
{
    return g_hash_table_contains(s->tabs, GINT_TO_POINTER(tab));
}

void
ns_agent_session_tab_opened(NsAgentSession *s, int tab)
{
    if (tab <= 0)
        return;
    g_hash_table_insert(s->tabs, GINT_TO_POINTER(tab),
                        GINT_TO_POINTER(AGENT_TAB_OPENED));
    s->current_tab = tab;
}

void
ns_agent_session_acted(NsAgentSession *s, int tab)
{
    if (s->hooks.acted)
        s->hooks.acted(s, tab, s->user_data);
}

static gboolean
url_is_web(const char *url)
{
    return url && (g_str_has_prefix(url, "http://") ||
                   g_str_has_prefix(url, "https://"));
}

static gboolean
url_is_blank(const char *url)
{
    return !url || !*url || !strcmp(url, "about:blank");
}

static CmdClass
classify_remote_call(RjValue *req)
{
    const char *request = rj_get_str(req, "request");
    RjValue *call = request ? rj_parse(request, strlen(request)) : NULL;
    const char *fn = rj_get_str(call, "fn");
    CmdClass cls = CMD_UNKNOWN;
    if (fn) {
        if (!strcmp(fn, "readPage") || !strcmp(fn, "find") ||
            !strcmp(fn, "point") || !strcmp(fn, "pageText") ||
            !strcmp(fn, "poll") || !strcmp(fn, "highlight"))
            cls = CMD_READ;
        else if (!strcmp(fn, "setValue"))
            cls = CMD_ACT;
        else if (!strcmp(fn, "run"))
            cls = CMD_SCRIPT;
    }
    if (cls != CMD_UNKNOWN) {
        rj_obj_set(call, "agent", rj_new_bool(TRUE));
        rj_obj_set(req, "request", rj_new_str_take(rj_to_string(call)));
    }
    rj_free(call);
    return cls;
}

static CmdClass
classify(RjValue *req, const char *cmd)
{
    if (!strcmp(cmd, "hello") || !strcmp(cmd, "tabs") || !strcmp(cmd, "state") ||
        !strcmp(cmd, "wait_load") || !strcmp(cmd, "tab_select") ||
        !strcmp(cmd, "tab_close"))
        return CMD_META;
    if (!strcmp(cmd, "screenshot") || !strcmp(cmd, "hover") ||
        !strcmp(cmd, "scroll") || !strcmp(cmd, "console"))
        return CMD_READ;
    if (!strcmp(cmd, "click"))
        return CMD_ACT;
    if (!strcmp(cmd, "text") || !strcmp(cmd, "key"))
        return CMD_TYPE;
    if (!strcmp(cmd, "eval"))
        return CMD_SCRIPT;
    if (!strcmp(cmd, "tab_new"))
        return CMD_OPEN;
    if (!strcmp(cmd, "navigate")) {
        const char *url = rj_get_str(req, "url");
        if (url && (!g_ascii_strcasecmp(url, "back") ||
                    !g_ascii_strcasecmp(url, "forward") ||
                    !g_ascii_strcasecmp(url, "reload")))
            return CMD_ACT;
        return CMD_OPEN;
    }
    if (!strcmp(cmd, "remote_call"))
        return classify_remote_call(req);
    return CMD_UNKNOWN;
}

static gboolean
ask_expired(gpointer data)
{
    Ask *a = data;
    a->timer = 0;
    ns_agent_session_answer(a->session, a->id, NS_AGENT_ANSWER_DENY);
    return G_SOURCE_REMOVE;
}

static NsAgentVerdict
hold_for_answer(NsAgentSession *s, NsAgentAskKind kind, const char *origin,
                const char *detail, NsAgentResume resume, gpointer op)
{
    Ask *a = g_new0(Ask, 1);
    a->id = ++s->next_ask;
    a->session = s;
    a->kind = kind;
    a->origin = g_strdup(origin);
    a->resume = resume;
    a->op = op;
    a->timer = g_timeout_add_seconds(AGENT_ASK_TIMEOUT_S, ask_expired, a);
    g_hash_table_insert(s->asks, GUINT_TO_POINTER(a->id), a);
    if (s->hooks.ask)
        s->hooks.ask(s, a->id, kind, origin, detail, s->user_data);
    return NS_AGENT_HOLD;
}

void
ns_agent_session_answer(NsAgentSession *s, guint ask_id, NsAgentAnswer answer)
{
    Ask *a = g_hash_table_lookup(s->asks, GUINT_TO_POINTER(ask_id));
    if (!a)
        return;
    g_hash_table_steal(s->asks, GUINT_TO_POINTER(ask_id));
    if (answer != NS_AGENT_ANSWER_DENY) {
        GHashTable *granted = a->kind == NS_AGENT_ASK_SITE ? s->sites
                                                           : s->script_sites;
        if (a->kind == NS_AGENT_ASK_SITE || answer == NS_AGENT_ANSWER_ALWAYS)
            g_hash_table_add(granted, g_strdup(a->origin));
        if (a->kind == NS_AGENT_ASK_SITE && answer == NS_AGENT_ANSWER_ALWAYS)
            ns_perm_set(a->origin, NS_CAP_AGENT, NS_PERM_ALLOW);
    }
    if (s->hooks.ask_closed)
        s->hooks.ask_closed(s, ask_id, s->user_data);
    log_line(answer == NS_AGENT_ANSWER_DENY ? "denied"
             : answer == NS_AGENT_ANSWER_ALWAYS ? "always" : "allowed",
             a->kind == NS_AGENT_ASK_SCRIPT ? "script" : "site", a->origin);
    NsAgentResume resume = a->resume;
    gpointer op = a->op;
    gboolean script_once = a->kind == NS_AGENT_ASK_SCRIPT &&
                           answer == NS_AGENT_ANSWER_ONCE;
    char *error = answer != NS_AGENT_ANSWER_DENY ? NULL
        : a->kind == NS_AGENT_ASK_SCRIPT
            ? g_strdup("the user did not allow this script to run. Do not "
                       "retry; continue without it or tell the user")
            : g_strdup_printf("the user did not allow the agent on %s. Do not "
                              "retry; tell the user", a->origin);
    ask_free(a);
    resume(answer != NS_AGENT_ANSWER_DENY, script_once ? "script" : error, op);
    g_free(error);
}

void
ns_agent_session_close_asks(NsAgentSession *s)
{
    GList *ids = g_hash_table_get_keys(s->asks);
    for (GList *l = ids; l; l = l->next)
        ns_agent_session_answer(s, GPOINTER_TO_UINT(l->data),
                                NS_AGENT_ANSWER_DENY);
    g_list_free(ids);
}

static NsAgentVerdict
site_grant(NsAgentSession *s, const char *origin, char **error,
           NsAgentResume resume, gpointer op)
{
    if (!origin || !*origin) {
        *error = g_strdup("this page has no site the agent could be allowed on");
        return NS_AGENT_REFUSE;
    }
    ns_perm_state stored = ns_perm_get(origin, NS_CAP_AGENT);
    if (stored == NS_PERM_DENY) {
        *error = g_strdup_printf("the user has blocked the agent on %s", origin);
        return NS_AGENT_REFUSE;
    }
    if (s->always_accept || stored == NS_PERM_ALLOW ||
        g_hash_table_contains(s->sites, origin))
        return NS_AGENT_GO;
    return hold_for_answer(s, NS_AGENT_ASK_SITE, origin, NULL, resume, op);
}

static void
focus_probe_done(const char *text, gpointer data)
{
    FocusProbe *p = data;
    NsAgentSession *s = p->session;
    if (s)
        g_ptr_array_remove(s->probes, p);
    if (!p->dropped) {
        gboolean sensitive = text && (strstr(text, "sensitive") ||
                                      strstr(text, "frame"));
        gboolean plain = text && !sensitive && strstr(text, "plain");
        if (sensitive && s && s->hooks.handoff)
            s->hooks.handoff(s, p->tab, s->user_data);
        log_line(plain ? "run" : "refused", "typing",
                 sensitive ? "password or payment field" : NULL);
        p->resume(plain,
                  plain ? "focus"
                  : sensitive ? "the focused field is a password or payment "
                                "field, or sits in a frame from another site. "
                                "The agent may not type there. Ask the user "
                                "to fill it in"
                              : "the page did not answer, so nothing was "
                                "typed. Read the page again and retry",
                  p->op);
    }
    g_free(p);
}

void
ns_agent_session_call_done(NsAgentSession *s, const RjValue *req, int tab,
                           const char *result)
{
    const char *request = rj_get_str(req, "request");
    RjValue *call = request ? rj_parse(request, strlen(request)) : NULL;
    gboolean refused_field =
        g_strcmp0(rj_get_str(call, "fn"), "setValue") == 0 &&
        strstr(result, "is a password or payment field. The agent may not "
                       "fill it in");
    rj_free(call);
    if (!refused_field)
        return;
    log_line("refused", "form_input", "password or payment field");
    if (s->hooks.handoff)
        s->hooks.handoff(s, tab, s->user_data);
}

static NsAgentVerdict
probe_focus(NsAgentSession *s, NsProcView *v, int tab, NsAgentResume resume,
            gpointer op)
{
    FocusProbe *p = g_new0(FocusProbe, 1);
    p->session = s;
    p->resume = resume;
    p->op = op;
    p->tab = tab;
    g_ptr_array_add(s->probes, p);
    ns_proc_view_remote_call(v, "{\"agent\":true,\"fn\":\"focusKind\","
                                "\"args\":[]}", focus_probe_done, p);
    return NS_AGENT_HOLD;
}

static gboolean
script_enabled(void)
{
    ns_config_lock();
    const ns_config *cfg = ns_config_get();
    gboolean on = cfg && cfg->agent_javascript;
    ns_config_unlock();
    return on;
}

static NsAgentVerdict
check_open(NsAgentSession *s, RjValue *req, const char *cmd, char **error,
           NsAgentResume resume, gpointer op)
{
    const char *url = rj_get_str(req, "url");
    if (!strcmp(cmd, "tab_new") && url_is_blank(url))
        return NS_AGENT_GO;
    char *resolved = ns_procapp_resolve_url(url);
    if (!url_is_web(resolved)) {
        g_free(resolved);
        *error = g_strdup("the agent can only open http and https addresses");
        return NS_AGENT_REFUSE;
    }
    char *origin = ns_proc_url_origin(resolved);
    rj_obj_set(req, "url", rj_new_str_take(resolved));
    NsAgentVerdict verdict = site_grant(s, origin, error, resume, op);
    g_free(origin);
    return verdict;
}

static NsAgentVerdict session_check(NsAgentSession *s, RjValue *req,
                                    guint *passed, char **error,
                                    NsAgentResume resume, gpointer op);

static gboolean
command_is_logged(const char *cmd, const char *fn)
{
    if (!cmd || !strcmp(cmd, "hello") || !strcmp(cmd, "state") ||
        !strcmp(cmd, "wait_load") || !strcmp(cmd, "tabs"))
        return FALSE;
    return !fn || (strcmp(fn, "point") && strcmp(fn, "poll"));
}

NsAgentVerdict
ns_agent_session_check(NsAgentSession *s, RjValue *req, guint *passed,
                       char **error, NsAgentResume resume, gpointer op)
{
    char *cmd = g_strdup(rj_get_str(req, "cmd"));
    const char *request = rj_get_str(req, "request");
    RjValue *call = request ? rj_parse(request, strlen(request)) : NULL;
    char *fn = g_strdup(rj_get_str(call, "fn"));
    rj_free(call);
    guint before = *passed;
    NsAgentVerdict verdict = session_check(s, req, passed, error, resume, op);
    if (command_is_logged(cmd, fn) && !(verdict == NS_AGENT_GO && before)) {
        const char *target = rj_get_str(req, "url");
        NsProcView *v = ns_procapp_tab_view(s->current_tab);
        const char *url = target && *target ? target
                                            : v ? ns_proc_view_url(v) : NULL;
        char *origin = url ? ns_proc_url_origin(url) : NULL;
        log_line(verdict == NS_AGENT_GO ? "run"
                 : verdict == NS_AGENT_HOLD ? "waiting" : "refused",
                 fn ? fn : cmd, origin);
        g_free(origin);
    }
    g_free(fn);
    g_free(cmd);
    return verdict;
}

static NsAgentVerdict
session_check(NsAgentSession *s, RjValue *req, guint *passed, char **error,
              NsAgentResume resume, gpointer op)
{
    const char *cmd = rj_get_str(req, "cmd");
    if (!cmd) {
        *error = g_strdup("missing cmd");
        return NS_AGENT_REFUSE;
    }
    if (s->paused) {
        *error = g_strdup("the user took over the page. Stop and wait for "
                          "the user");
        return NS_AGENT_REFUSE;
    }
    CmdClass cls = classify(req, cmd);
    if (cls == CMD_UNKNOWN) {
        *error = g_strdup("that command is not available to the agent");
        return NS_AGENT_REFUSE;
    }
    if (!strcmp(cmd, "hello") || !strcmp(cmd, "tabs"))
        return NS_AGENT_GO;
    if (!strcmp(cmd, "tab_new"))
        return check_open(s, req, cmd, error, resume, op);

    double num = 0;
    int tab = rj_get_num(req, "tab", &num) && num > 0 ? (int)num
                                                      : s->current_tab;
    NsProcView *v = tab > 0 && ns_agent_session_owns_tab(s, tab)
        ? ns_procapp_tab_view(tab) : NULL;
    if (!v || ns_proc_view_is_private(v)) {
        *error = g_strdup("that tab is not open to the agent. tabs_list shows "
                          "the tabs it may use");
        return NS_AGENT_REFUSE;
    }
    rj_obj_set(req, "tab", rj_new_num(tab));
    if (!strcmp(cmd, "tab_close")) {
        if (GPOINTER_TO_INT(g_hash_table_lookup(
                s->tabs, GINT_TO_POINTER(tab))) != AGENT_TAB_OPENED) {
            *error = g_strdup("the agent may only close tabs it opened");
            return NS_AGENT_REFUSE;
        }
        g_hash_table_remove(s->tabs, GINT_TO_POINTER(tab));
        return NS_AGENT_GO;
    }
    if (cls != CMD_META)
        s->current_tab = tab;
    if (cls == CMD_META)
        return NS_AGENT_GO;
    if (cls == CMD_OPEN)
        return check_open(s, req, cmd, error, resume, op);

    const char *url = ns_proc_view_url(v);
    if (!url_is_web(url)) {
        *error = g_strdup("this tab shows a browser page, not a website, so "
                          "the agent cannot read or use it. Navigate to a "
                          "website first");
        return NS_AGENT_REFUSE;
    }
    char *origin = ns_proc_url_origin(url);
    NsAgentVerdict verdict = NS_AGENT_GO;
    if (origin && ns_perm_get(origin, NS_CAP_AGENT) == NS_PERM_DENY) {
        *error = g_strdup_printf("the user has blocked the agent on %s",
                                 origin);
        verdict = NS_AGENT_REFUSE;
    } else if (cls == CMD_READ) {
        if (!origin || !g_hash_table_contains(s->asked_from, origin))
            verdict = site_grant(s, origin, error, resume, op);
    } else if (cls == CMD_SCRIPT) {
        if (!script_enabled()) {
            *error = g_strdup("running JavaScript is turned off for the agent "
                              "in Settings");
            verdict = NS_AGENT_REFUSE;
        } else if (!s->always_accept && !(*passed & NS_AGENT_PASSED_SCRIPT) &&
                   !g_hash_table_contains(s->script_sites, origin)) {
            const char *code = rj_get_str(req, "js");
            char *shown = NULL;
            if (!code) {
                const char *request = rj_get_str(req, "request");
                RjValue *call = request ? rj_parse(request, strlen(request))
                                        : NULL;
                const RjValue *args = rj_get(call, "args");
                if (args && args->type == RJ_ARR && args->items->len > 0) {
                    const RjValue *first = g_ptr_array_index(args->items, 0);
                    if (first->type == RJ_STR)
                        shown = g_strndup(first->str, AGENT_SCRIPT_SHOWN);
                }
                rj_free(call);
            } else {
                shown = g_strndup(code, AGENT_SCRIPT_SHOWN);
            }
            verdict = hold_for_answer(s, NS_AGENT_ASK_SCRIPT, origin,
                                      shown ? shown : "", resume, op);
            g_free(shown);
        }
    } else {
        verdict = site_grant(s, origin, error, resume, op);
        if (verdict == NS_AGENT_GO && cls == CMD_TYPE &&
            !(*passed & NS_AGENT_PASSED_FOCUS))
            verdict = probe_focus(s, v, tab, resume, op);
    }
    g_free(origin);
    return verdict;
}
