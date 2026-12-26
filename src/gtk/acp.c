/* Nordstjernen: the panel's view of a running agent program: what it said, which tool it runs, which models it has. */

#include "acp.h"

#include <string.h>

#include "agentlink.h"
#include "agentproc.h"

#define ACP_STOP_TIMEOUT_S 8

struct NsAcp {
    NsAgentProc *proc;
    NsAcpEvents  events;
    gpointer     user_data;
    char        *model;
    GPtrArray   *models;
    GHashTable  *tools;
    char        *queued;
    guint        stop_timer;
    gboolean     ready;
    gboolean     busy;
    gboolean     stopping;
    gboolean     dead;
};

static void
choice_free(gpointer data)
{
    NsAcpChoice *c = data;
    g_free(c->value);
    g_free(c->name);
    g_free(c);
}

static void
acp_fail(NsAcp *acp, NsAcpFailure why, const char *detail)
{
    if (acp->dead)
        return;
    acp->dead = TRUE;
    acp->busy = FALSE;
    acp->ready = FALSE;
    g_clear_handle_id(&acp->stop_timer, g_source_remove);
    if (acp->events.failed)
        acp->events.failed(acp, why, detail, acp->user_data);
}

static void
acp_add_choice(NsAcp *acp, const RjValue *opt)
{
    const char *value = rj_get_str(opt, "value");
    const char *name = rj_get_str(opt, "name");
    if (!value)
        return;
    NsAcpChoice *c = g_new0(NsAcpChoice, 1);
    c->value = g_strdup(value);
    c->name = g_strdup(name && *name ? name : value);
    g_ptr_array_add(acp->models, c);
}

static const RjValue *
option_by_role(const RjValue *options, const char *role)
{
    for (guint i = 0; options && options->type == RJ_ARR &&
                      i < options->items->len; i++) {
        const RjValue *o = g_ptr_array_index(options->items, i);
        if (g_strcmp0(rj_get_str(o, "category"), role) == 0 ||
            g_strcmp0(rj_get_str(o, "id"), role) == 0)
            return o;
    }
    return NULL;
}

static void
acp_read_options(NsAcp *acp, const RjValue *options)
{
    const RjValue *model = option_by_role(options, "model");
    if (!model)
        return;
    g_ptr_array_set_size(acp->models, 0);
    g_free(acp->model);
    acp->model = g_strdup(rj_get_str(model, "currentValue"));
    const RjValue *opts = rj_get(model, "options");
    for (guint i = 0; opts && opts->type == RJ_ARR && i < opts->items->len; i++) {
        const RjValue *o = g_ptr_array_index(opts->items, i);
        const RjValue *inner = rj_get(o, "options");
        if (inner && inner->type == RJ_ARR) {
            for (guint k = 0; k < inner->items->len; k++)
                acp_add_choice(acp, g_ptr_array_index(inner->items, k));
        } else {
            acp_add_choice(acp, o);
        }
    }
}

static void
acp_command(NsAcp *acp, RjValue *command)
{
    char *text = rj_to_string(command);
    rj_free(command);
    ns_agent_proc_command(acp->proc, text);
    g_free(text);
}

static void
acp_send_queued(NsAcp *acp)
{
    if (!acp->queued || !acp->ready || acp->stopping)
        return;
    if (acp->events.turn_started)
        acp->events.turn_started(acp, acp->user_data);
    ns_agent_proc_command(acp->proc, acp->queued);
    g_clear_pointer(&acp->queued, g_free);
}

static void
acp_session_opened(NsAcp *acp, const RjValue *msg)
{
    const RjValue *result = rj_get(msg, "result");
    const RjValue *error = rj_get(msg, "error");
    double code = 0;
    if (!rj_get_str(result, "sessionId")) {
        gboolean sign_in = rj_get_num(error, "code", &code) &&
                           (int)code == -32000;
        acp_fail(acp, sign_in ? NS_ACP_FAIL_SIGN_IN : NS_ACP_FAIL_PROTOCOL,
                 rj_get_str(error, "message"));
        return;
    }
    acp_read_options(acp, rj_get(result, "configOptions"));
    acp->ready = TRUE;
    if (acp->events.ready)
        acp->events.ready(acp, acp->user_data);
    acp_send_queued(acp);
}

static const char *
tool_short_name(const RjValue *update)
{
    static const char prefix[] = "mcp__" NS_AGENT_TOOL_SERVER "__";
    const char *name = rj_get_str(update, "name");
    if (!name)
        name = rj_get_str(rj_get(rj_get(update, "_meta"), "claudeCode"),
                          "toolName");
    return name && g_str_has_prefix(name, prefix) ? name + strlen(prefix) : NULL;
}

static char *
tool_output_text(const RjValue *update)
{
    const RjValue *content = rj_get(update, "content");
    if (!content)
        content = rj_get(rj_get(rj_get(update, "rawOutput"), "result"),
                         "content");
    GString *out = g_string_new(NULL);
    for (guint i = 0; content && content->type == RJ_ARR &&
                      i < content->items->len; i++) {
        const RjValue *item = g_ptr_array_index(content->items, i);
        const char *text = rj_get_str(rj_get(item, "content"), "text");
        if (!text)
            text = rj_get_str(item, "text");
        if (text) {
            if (out->len)
                g_string_append_c(out, '\n');
            g_string_append(out, text);
        }
    }
    return g_string_free(out, out->len == 0);
}

static void
acp_tool_update(NsAcp *acp, const RjValue *update)
{
    const char *call_id = rj_get_str(update, "toolCallId");
    if (!call_id)
        return;
    const char *named = tool_short_name(update);
    if (named)
        g_hash_table_insert(acp->tools, g_strdup(call_id), g_strdup(named));
    const char *known = g_hash_table_lookup(acp->tools, call_id);
    if (!known)
        return;
    const char *status = rj_get_str(update, "status");
    NsAcpToolState state = g_strcmp0(status, "completed") == 0 ? NS_ACP_TOOL_DONE
        : g_strcmp0(status, "failed") == 0 ? NS_ACP_TOOL_FAILED
        : NS_ACP_TOOL_PENDING;
    char *output = tool_output_text(update);
    char *tool = g_strdup(known);
    if (acp->events.tool)
        acp->events.tool(acp, call_id, tool, state, rj_get(update, "rawInput"),
                         output, acp->user_data);
    g_free(tool);
    g_free(output);
}

static void
acp_session_update(NsAcp *acp, const RjValue *update)
{
    const char *kind = rj_get_str(update, "sessionUpdate");
    if (!kind || (acp->stopping && strcmp(kind, "config_option_update") != 0))
        return;
    if (!strcmp(kind, "agent_message_chunk")) {
        const char *text = rj_get_str(rj_get(update, "content"), "text");
        if (text && *text && acp->events.text)
            acp->events.text(acp, text, acp->user_data);
    } else if (!strcmp(kind, "tool_call") || !strcmp(kind, "tool_call_update")) {
        acp_tool_update(acp, update);
    } else if (!strcmp(kind, "config_option_update")) {
        acp_read_options(acp, rj_get(update, "configOptions"));
        if (acp->events.ready)
            acp->events.ready(acp, acp->user_data);
    }
}

static void
acp_turn_done(NsAcp *acp, const RjValue *msg)
{
    if (acp->stopping) {
        acp->stopping = FALSE;
        g_clear_handle_id(&acp->stop_timer, g_source_remove);
        acp_send_queued(acp);
        return;
    }
    const char *reason = rj_get_str(rj_get(msg, "result"), "stopReason");
    if (!reason)
        reason = rj_get_str(rj_get(msg, "error"), "message");
    acp->busy = FALSE;
    if (acp->events.turn_done)
        acp->events.turn_done(acp, reason ? reason : "error", acp->user_data);
}

static void
acp_on_line(char kind, const char *line, gpointer data)
{
    NsAcp *acp = data;
    if (acp->dead)
        return;
    if (kind == NS_AGENT_LINE_REFUSED) {
        acp_fail(acp, NS_ACP_FAIL_OWN_TOOLS, line);
        return;
    }
    if (kind == NS_AGENT_LINE_CHECKED) {
        if (acp->events.checked)
            acp->events.checked(acp, acp->user_data);
        return;
    }
    RjValue *msg = rj_parse(line, strlen(line));
    if (!msg)
        return;
    if (kind == NS_AGENT_LINE_SESSION) {
        acp_session_opened(acp, msg);
    } else if (kind == NS_AGENT_LINE_UPDATE) {
        acp_session_update(acp, rj_get(rj_get(msg, "params"), "update"));
    } else if (kind == NS_AGENT_LINE_PROMPT) {
        acp_turn_done(acp, msg);
    } else if (kind == NS_AGENT_LINE_OPTION) {
        acp_read_options(acp, rj_get(rj_get(msg, "result"), "configOptions"));
        if (acp->events.ready)
            acp->events.ready(acp, acp->user_data);
    }
    rj_free(msg);
}

static void
acp_on_exit(const char *reason, gpointer data)
{
    NsAcp *acp = data;
    gboolean missing = g_strcmp0(reason, NS_AGENT_EXIT_MISSING) == 0;
    acp_fail(acp, missing ? NS_ACP_FAIL_MISSING : NS_ACP_FAIL_EXITED, NULL);
}

NsAcp *
ns_acp_new(guint16 port, const char *token, const char *model,
           const NsAcpEvents *events, gpointer user_data)
{
    NsAcp *acp = g_new0(NsAcp, 1);
    acp->events = *events;
    acp->user_data = user_data;
    acp->models = g_ptr_array_new_with_free_func(choice_free);
    acp->tools = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    RjValue *start = rj_new_obj();
    rj_obj_set(start, "port", rj_new_num(port));
    rj_obj_set(start, "token", rj_new_str(token));
    rj_obj_set(start, "model", rj_new_str(model ? model : ""));
    char *text = rj_to_string(start);
    rj_free(start);
    acp->proc = ns_agent_proc_spawn(text, acp_on_line, acp_on_exit, acp);
    memset(text, 0, strlen(text));
    g_free(text);
    return acp;
}

void
ns_acp_free(NsAcp *acp)
{
    if (!acp)
        return;
    acp->dead = TRUE;
    g_clear_handle_id(&acp->stop_timer, g_source_remove);
    ns_agent_proc_close(acp->proc);
    g_ptr_array_unref(acp->models);
    g_hash_table_unref(acp->tools);
    g_free(acp->model);
    g_free(acp->queued);
    g_free(acp);
}

gboolean
ns_acp_failed(NsAcp *acp)
{
    return acp && acp->dead;
}

gboolean
ns_acp_busy(NsAcp *acp)
{
    return acp && acp->busy;
}

void
ns_acp_prompt(NsAcp *acp, const NsAcpPrompt *prompt)
{
    if (!acp || acp->dead || acp->busy)
        return;
    acp->busy = TRUE;
    RjValue *command = rj_new_obj();
    rj_obj_set(command, "op", rj_new_str("prompt"));
    rj_obj_set(command, "tab", rj_new_num(prompt->tab));
    rj_obj_set(command, "url", rj_new_str(prompt->url ? prompt->url : ""));
    rj_obj_set(command, "title", rj_new_str(prompt->title ? prompt->title : ""));
    rj_obj_set(command, "selection",
               rj_new_str(prompt->selection ? prompt->selection : ""));
    rj_obj_set(command, "text", rj_new_str(prompt->text));
    rj_obj_set(command, "on_its_own", rj_new_bool(prompt->on_its_own));
    g_free(acp->queued);
    acp->queued = rj_to_string(command);
    rj_free(command);
    acp_send_queued(acp);
}

static gboolean
acp_stop_expired(gpointer data)
{
    NsAcp *acp = data;
    acp->stop_timer = 0;
    acp_fail(acp, NS_ACP_FAIL_EXITED, NULL);
    return G_SOURCE_REMOVE;
}

void
ns_acp_cancel(NsAcp *acp)
{
    if (!acp || acp->dead || !acp->busy)
        return;
    gboolean sent = !acp->queued;
    g_clear_pointer(&acp->queued, g_free);
    acp->busy = FALSE;
    if (sent) {
        RjValue *command = rj_new_obj();
        rj_obj_set(command, "op", rj_new_str("cancel"));
        acp_command(acp, command);
        acp->stopping = TRUE;
        acp->stop_timer = g_timeout_add_seconds(ACP_STOP_TIMEOUT_S,
                                                acp_stop_expired, acp);
    }
    if (acp->events.turn_done)
        acp->events.turn_done(acp, "cancelled", acp->user_data);
}

const GPtrArray *
ns_acp_models(NsAcp *acp)
{
    return acp ? acp->models : NULL;
}

const char *
ns_acp_model(NsAcp *acp)
{
    return acp ? acp->model : NULL;
}

const char *
ns_acp_model_name(NsAcp *acp)
{
    for (guint i = 0; acp && i < acp->models->len; i++) {
        NsAcpChoice *c = g_ptr_array_index(acp->models, i);
        if (g_strcmp0(c->value, acp->model) == 0)
            return c->name;
    }
    return NULL;
}

void
ns_acp_set_model(NsAcp *acp, const char *value)
{
    if (!acp || !value || !acp->ready)
        return;
    g_free(acp->model);
    acp->model = g_strdup(value);
    RjValue *command = rj_new_obj();
    rj_obj_set(command, "op", rj_new_str("model"));
    rj_obj_set(command, "model", rj_new_str(value));
    acp_command(acp, command);
}
