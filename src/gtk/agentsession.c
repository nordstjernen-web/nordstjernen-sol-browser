/* Nordstjernen: one built-in agent conversation: its control token, tab scope and the rules its commands must pass. */

#include "agentsession.h"

#include <gdk/gdk.h>
#include <glib/gstdio.h>
#include <math.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <string.h>

#include "agentproc.h"
#include "capability.h"
#include "config.h"
#include "permissions.h"
#include "procview.h"
#include "procwindow.h"
#include "remotectl.h"

#define AGENT_ASK_TIMEOUT_S   120
#define AGENT_SCRIPT_MAX      16000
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
    int                 user_tab;
    guint               turn;
    guint               call;
    guint               call_turn;
    GHashTable         *tabs;
    GHashTable         *sites;
    GHashTable         *asked_from;
    GHashTable         *script_sites;
    GHashTable         *asks;
    GPtrArray          *probes;
    guint               next_ask;
    gboolean            paused;
    gboolean            program_checked;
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

static char *
log_field(const char *text)
{
    char *field = g_strdup(text ? text : "");
    for (char *c = field; *c; c++)
        if ((guchar)*c < 0x20 || *c == 0x7f)
            *c = ' ';
    return field;
}

static void
log_line(const char *what, const char *detail, const char *site)
{
    g_autofree char *safe_detail = log_field(detail);
    g_autofree char *safe_site = log_field(site);
    char *path = ns_agent_log_path();
    char *dir = g_path_get_dirname(path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    log_trim(path);
    GDateTime *now = g_date_time_new_now_local();
    char *stamp = now ? g_date_time_format(now, "%Y-%m-%d %H:%M:%S") : NULL;
    if (now)
        g_date_time_unref(now);
    char *line = g_strdup_printf("%s\t%s\t%s\t%s\n", stamp ? stamp : "", what,
                                 safe_detail, safe_site);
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
    s->paused = TRUE;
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

static void
session_set_tab(NsAgentSession *s, int tab)
{
    if (s->current_tab == tab)
        return;
    s->current_tab = tab;
    if (s->hooks.tab_changed)
        s->hooks.tab_changed(s, tab, s->user_data);
}

void
ns_agent_session_use_tab(NsAgentSession *s, int tab)
{
    if (tab <= 0)
        return;
    if (!g_hash_table_contains(s->tabs, GINT_TO_POINTER(tab)))
        g_hash_table_insert(s->tabs, GINT_TO_POINTER(tab),
                            GINT_TO_POINTER(AGENT_TAB_USER));
    s->current_tab = s->user_tab = tab;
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
ns_agent_session_accept_pending(NsAgentSession *s)
{
    GList *ids = g_hash_table_get_keys(s->asks);
    for (GList *l = ids; l; l = l->next)
        ns_agent_session_answer(s, GPOINTER_TO_UINT(l->data),
                                NS_AGENT_ANSWER_ONCE);
    g_list_free(ids);
}

void
ns_agent_session_begin_turn(NsAgentSession *s)
{
    s->turn++;
    s->paused = FALSE;
}

void
ns_agent_session_end_turn(NsAgentSession *s)
{
    s->paused = TRUE;
}

void
ns_agent_session_program_checked(NsAgentSession *s)
{
    s->program_checked = TRUE;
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
    session_set_tab(s, tab);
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
address_is_plain(const char *url)
{
    for (const guchar *c = (const guchar *)url; *c; c++)
        if (*c <= 0x20 || *c == 0x7f || *c == '\\')
            return FALSE;
    const char *authority = strstr(url, "://");
    if (!authority)
        return FALSE;
    authority += 3;
    gsize len = strcspn(authority, "/?#");
    return len > 0 && !memchr(authority, '@', len) &&
           !memchr(authority, '%', len);
}

static gboolean
has_repeated_key(const RjValue *obj)
{
    if (!obj || obj->type != RJ_OBJ)
        return FALSE;
    for (guint i = 0; i < obj->keys->len; i++)
        for (guint k = i + 1; k < obj->keys->len; k++)
            if (!strcmp(g_ptr_array_index(obj->keys, i),
                        g_ptr_array_index(obj->keys, k)))
                return TRUE;
    return FALSE;
}

static gboolean
key_writes_text(const char *combo)
{
    const char *plus = strrchr(combo, '+');
    const char *key = plus && plus != combo && plus[1] ? plus + 1 : combo;
    if (!g_ascii_strcasecmp(key, "insert"))
        return TRUE;
    if (g_utf8_strlen(key, -1) != 1) {
        gunichar typed = gdk_keyval_to_unicode(ns_remote_control_keyval(key));
        return typed >= 0x20 && typed != 0x7f;
    }
    g_autofree char *mods = g_ascii_strdown(combo, key - combo);
    gboolean command = strstr(mods, "ctrl") || strstr(mods, "control") ||
                       strstr(mods, "cmd") || strstr(mods, "meta");
    return !command || !strchr("acxz", g_ascii_tolower(*key));
}

static gboolean
typing_can_change_field(const RjValue *req, const char *cmd)
{
    if (!strcmp(cmd, "text")) {
        const char *text = rj_get_str(req, "text");
        gsize body = text ? strlen(text) : 0;
        while (body > 0 && (text[body - 1] == '\n' || text[body - 1] == '\r'))
            body--;
        return body > 0 && memchr(text, '\n', body) != NULL;
    }
    const char *keys = rj_get_str(req, "keys");
    char **combos = g_strsplit(keys ? keys : "", " ", -1);
    guint count = 0;
    gboolean writes = FALSE;
    for (int i = 0; combos[i]; i++) {
        if (!*combos[i])
            continue;
        count++;
        writes = writes || key_writes_text(combos[i]);
    }
    g_strfreev(combos);
    return writes && count > 1;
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
            !strcmp(fn, "poll") || !strcmp(fn, "highlight") ||
            !strcmp(fn, "present"))
            cls = CMD_READ;
        else if (!strcmp(fn, "setValue"))
            cls = CMD_ACT;
        else if (!strcmp(fn, "run"))
            cls = CMD_SCRIPT;
    }
    if (has_repeated_key(call))
        cls = CMD_UNKNOWN;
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
        !strcmp(cmd, "scroll") || !strcmp(cmd, "console") ||
        !strcmp(cmd, "network") || !strcmp(cmd, "refresh"))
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

static void
answer_same_question(NsAgentSession *s, NsAgentAskKind kind, const char *origin,
                     NsAgentAnswer answer)
{
    GHashTableIter it;
    gpointer value;
    g_hash_table_iter_init(&it, s->asks);
    while (g_hash_table_iter_next(&it, NULL, &value)) {
        const Ask *a = value;
        if (a->kind == kind && g_strcmp0(a->origin, origin) == 0) {
            ns_agent_session_answer(s, a->id, answer);
            return;
        }
    }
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
    gboolean covers_rest = a->kind == NS_AGENT_ASK_SITE ||
                           answer == NS_AGENT_ANSWER_ALWAYS;
    NsAgentAskKind kind = a->kind;
    char *origin = g_strdup(a->origin);
    ask_free(a);
    resume(answer != NS_AGENT_ANSWER_DENY, script_once ? "script" : error, op);
    g_free(error);
    if (covers_rest)
        answer_same_question(s, kind, origin, answer);
    g_free(origin);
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

typedef struct {
    gboolean enabled;
    gboolean always_accept;
    gboolean script;
} AgentRules;

static AgentRules
rules_now(void)
{
    AgentRules rules = { FALSE, FALSE, FALSE };
    ns_config_lock();
    const ns_config *cfg = ns_config_get();
    if (cfg) {
        rules.enabled = ns_agent_broker_ready() && !cfg->private_mode;
        rules.always_accept = cfg->agent_always_accept;
        rules.script = cfg->agent_javascript;
    }
    ns_config_unlock();
    return rules;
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
    if (rules_now().always_accept || stored == NS_PERM_ALLOW ||
        g_hash_table_contains(s->sites, origin))
        return NS_AGENT_GO;
    return hold_for_answer(s, NS_AGENT_ASK_SITE, origin, NULL, resume, op);
}

static char *
script_source(const RjValue *req)
{
    if (!g_strcmp0(rj_get_str(req, "cmd"), "eval"))
        return g_strdup(rj_get_str(req, "js"));
    const char *request = rj_get_str(req, "request");
    RjValue *call = request ? rj_parse(request, strlen(request)) : NULL;
    const RjValue *args = rj_get(call, "args");
    const RjValue *first = args && args->type == RJ_ARR && args->items->len > 0
        ? g_ptr_array_index(args->items, 0) : NULL;
    char *source = first && first->type == RJ_STR ? g_strdup(first->str) : NULL;
    rj_free(call);
    return source;
}

static NsAgentVerdict
script_grant(NsAgentSession *s, const RjValue *req, const char *origin,
             char **error, NsAgentResume resume, gpointer op)
{
    char *source = script_source(req);
    NsAgentVerdict verdict = NS_AGENT_REFUSE;
    if (!source || !*source)
        *error = g_strdup("the script is empty");
    else if (strlen(source) > AGENT_SCRIPT_MAX)
        *error = g_strdup_printf("the script is longer than %d characters, too "
                                 "long for the user to review. Split it into "
                                 "smaller steps", AGENT_SCRIPT_MAX);
    else
        verdict = hold_for_answer(s, NS_AGENT_ASK_SCRIPT, origin, source,
                                  resume, op);
    g_free(source);
    return verdict;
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
        result &&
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
    if (!address_is_plain(resolved)) {
        g_free(resolved);
        *error = g_strdup("that address has a user name, a backslash or another "
                          "character that can hide which site it opens. Use "
                          "the plain address of the site");
        return NS_AGENT_REFUSE;
    }
    char *origin = ns_proc_url_origin(resolved);
    rj_obj_set(req, "url", rj_new_str_take(resolved));
    NsAgentVerdict verdict = site_grant(s, origin, error, resume, op);
    g_free(origin);
    return verdict;
}

static NsAgentVerdict session_check(NsAgentSession *s, RjValue *req,
                                    NsAgentPass *pass, char **error,
                                    NsAgentResume resume, gpointer op);

static gboolean
command_is_logged(const char *cmd, const char *fn)
{
    if (!cmd || !strcmp(cmd, "hello") || !strcmp(cmd, "state") ||
        !strcmp(cmd, "wait_load") || !strcmp(cmd, "tabs") ||
        !strcmp(cmd, "refresh"))
        return FALSE;
    return !fn || (strcmp(fn, "point") && strcmp(fn, "poll") &&
                   strcmp(fn, "present"));
}

NsAgentVerdict
ns_agent_session_check(NsAgentSession *s, RjValue *req, NsAgentPass *pass,
                       char **error, NsAgentResume resume, gpointer op)
{
    char *cmd = g_strdup(rj_get_str(req, "cmd"));
    const char *request = rj_get_str(req, "request");
    RjValue *call = request ? rj_parse(request, strlen(request)) : NULL;
    char *fn = g_strdup(rj_get_str(call, "fn"));
    rj_free(call);
    guint before = pass->flags;
    NsAgentVerdict verdict = session_check(s, req, pass, error, resume, op);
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
session_check(NsAgentSession *s, RjValue *req, NsAgentPass *pass, char **error,
              NsAgentResume resume, gpointer op)
{
    const char *cmd = rj_get_str(req, "cmd");
    if (!cmd) {
        *error = g_strdup("missing cmd");
        return NS_AGENT_REFUSE;
    }
    if (has_repeated_key(req)) {
        *error = g_strdup("malformed command");
        return NS_AGENT_REFUSE;
    }
    double call = 0;
    if (rj_get_num(req, "call", &call) && isfinite(call) && call >= 0 &&
        call <= (double)G_MAXUINT && (guint)call != s->call) {
        s->call = (guint)call;
        s->call_turn = s->turn;
    }
    if (!rules_now().enabled) {
        *error = g_strdup("the agent is off in this browser");
        return NS_AGENT_REFUSE;
    }
    if (s->paused || (call > 0 && s->call_turn != s->turn)) {
        *error = g_strdup("the user stopped this turn or took over the page. "
                          "Stop and wait for the user");
        return NS_AGENT_REFUSE;
    }
    CmdClass cls = classify(req, cmd);
    if (cls == CMD_UNKNOWN) {
        *error = g_strdup("that command is not available to the agent");
        return NS_AGENT_REFUSE;
    }
    if (!strcmp(cmd, "hello"))
        return NS_AGENT_GO;
    if (!s->program_checked) {
        *error = g_strdup("the browser has not checked the tools of the agent "
                          "program yet, so nothing was done");
        return NS_AGENT_REFUSE;
    }
    if (!strcmp(cmd, "tabs"))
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
        if (s->current_tab == tab)
            session_set_tab(s, s->user_tab);
        return NS_AGENT_GO;
    }
    if (cls != CMD_META || !strcmp(cmd, "tab_select"))
        session_set_tab(s, tab);
    if (cls == CMD_META)
        return NS_AGENT_GO;
    if (cls == CMD_OPEN)
        return check_open(s, req, cmd, error, resume, op);

    if (ns_proc_view_is_loading(v)) {
        *error = g_strdup("the page is still loading, so nothing was done. Use "
                          "wait, then try again");
        return NS_AGENT_REFUSE;
    }
    const char *url = ns_proc_view_url(v);
    if (!url_is_web(url)) {
        *error = g_strdup("this tab shows a browser page, not a website, so "
                          "the agent cannot read or use it. Navigate to a "
                          "website first");
        return NS_AGENT_REFUSE;
    }
    if (cls == CMD_TYPE && typing_can_change_field(req, cmd)) {
        *error = g_strdup("send one line or one key at a time: the browser "
                          "checks which field has the focus before each step");
        return NS_AGENT_REFUSE;
    }
    char *origin = ns_proc_url_origin(url);
    if (g_strcmp0(origin, pass->origin) != 0) {
        pass->flags = 0;
        g_free(pass->origin);
        pass->origin = g_strdup(origin);
    }
    NsAgentVerdict verdict = NS_AGENT_GO;
    if (origin && ns_perm_get(origin, NS_CAP_AGENT) == NS_PERM_DENY) {
        *error = g_strdup_printf("the user has blocked the agent on %s",
                                 origin);
        verdict = NS_AGENT_REFUSE;
    } else if (cls == CMD_READ) {
        if (!origin || !g_hash_table_contains(s->asked_from, origin))
            verdict = site_grant(s, origin, error, resume, op);
    } else if (cls == CMD_SCRIPT) {
        if (!rules_now().script) {
            *error = g_strdup("running JavaScript is turned off for the agent "
                              "in Settings");
            verdict = NS_AGENT_REFUSE;
        } else if (!rules_now().always_accept &&
                   !(pass->flags & NS_AGENT_PASSED_SCRIPT) &&
                   !g_hash_table_contains(s->script_sites, origin)) {
            verdict = script_grant(s, req, origin, error, resume, op);
        }
    } else {
        verdict = site_grant(s, origin, error, resume, op);
        if (verdict == NS_AGENT_GO && cls == CMD_TYPE &&
            !(pass->flags & NS_AGENT_PASSED_FOCUS))
            verdict = probe_focus(s, v, tab, resume, op);
    }
    g_free(origin);
    return verdict;
}

static gboolean
site_is_open(NsAgentSession *s, const char *url)
{
    g_autofree char *origin = url_is_web(url) ? ns_proc_url_origin(url) : NULL;
    if (!origin)
        return FALSE;
    ns_perm_state stored = ns_perm_get(origin, NS_CAP_AGENT);
    return stored != NS_PERM_DENY &&
           (stored == NS_PERM_ALLOW || rules_now().always_accept ||
            g_hash_table_contains(s->sites, origin) ||
            g_hash_table_contains(s->asked_from, origin));
}

gboolean
ns_agent_session_may_see(NsAgentSession *s, int tab)
{
    NsProcView *v = ns_agent_session_owns_tab(s, tab) ? ns_procapp_tab_view(tab)
                                                      : NULL;
    return v && !s->paused && !ns_proc_view_is_loading(v) &&
           site_is_open(s, ns_proc_view_url(v));
}

gboolean
ns_agent_session_may_name(NsAgentSession *s, NsProcView *v)
{
    const char *url = ns_proc_view_url(v);
    const char *shown = ns_proc_view_display_url(v);
    return !ns_proc_view_is_private(v) &&
           (url_is_blank(url) || site_is_open(s, url)) &&
           (url_is_blank(shown) || site_is_open(s, shown));
}

gboolean
ns_agent_session_still_on(NsAgentSession *s, int tab, const char *checked)
{
    NsProcView *v = ns_agent_session_owns_tab(s, tab) ? ns_procapp_tab_view(tab)
                                                      : NULL;
    if (!v || !checked || s->paused || ns_proc_view_is_loading(v))
        return FALSE;
    const char *url = ns_proc_view_url(v);
    g_autofree char *origin = url_is_web(url) ? ns_proc_url_origin(url) : NULL;
    return !g_strcmp0(origin, checked) &&
           ns_perm_get(origin, NS_CAP_AGENT) != NS_PERM_DENY;
}
