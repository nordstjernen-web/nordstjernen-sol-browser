/* Nordstjernen: Agent Client Protocol client that talks to the user's agent program. */

#include "acp.h"

#include <string.h>

#include "agentproc.h"
#include "version.h"

#define ACP_SERVER_NAME "nordstjernen"

typedef enum {
    ACP_REQ_INITIALIZE = 1,
    ACP_REQ_SESSION,
    ACP_REQ_OPTION,
    ACP_REQ_PROMPT
} AcpRequest;

struct NsAcp {
    NsAgentProc *proc;
    NsAcpEvents  events;
    gpointer     user_data;
    char        *program;
    char        *mcp_command;
    char        *mcp_token;
    guint16      mcp_port;
    char        *instructions;
    char        *wanted_model;
    char        *session_id;
    char        *model_option;
    char        *model;
    GPtrArray   *models;
    GHashTable  *requests;
    GHashTable  *tools;
    long         next_id;
    gboolean     ready;
    gboolean     busy;
    gboolean     dead;
    gboolean     instructions_sent;
    char        *queued_context;
    char        *queued_text;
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
acp_send_value(NsAcp *acp, RjValue *msg)
{
    char *line = rj_to_string(msg);
    rj_free(msg);
    if (!acp->dead)
        ns_agent_proc_send(acp->proc, line);
    g_free(line);
}

static void
acp_request(NsAcp *acp, AcpRequest kind, const char *method, RjValue *params)
{
    long id = ++acp->next_id;
    g_hash_table_insert(acp->requests, GINT_TO_POINTER((int)id),
                        GINT_TO_POINTER(kind));
    RjValue *msg = rj_new_obj();
    rj_obj_set(msg, "jsonrpc", rj_new_str("2.0"));
    rj_obj_set(msg, "id", rj_new_num((double)id));
    rj_obj_set(msg, "method", rj_new_str(method));
    rj_obj_set(msg, "params", params);
    acp_send_value(acp, msg);
}

static void
acp_notify(NsAcp *acp, const char *method, RjValue *params)
{
    RjValue *msg = rj_new_obj();
    rj_obj_set(msg, "jsonrpc", rj_new_str("2.0"));
    rj_obj_set(msg, "method", rj_new_str(method));
    rj_obj_set(msg, "params", params);
    acp_send_value(acp, msg);
}

static void
acp_reply(NsAcp *acp, const RjValue *id, RjValue *result)
{
    RjValue *msg = rj_new_obj();
    rj_obj_set(msg, "jsonrpc", rj_new_str("2.0"));
    rj_obj_set(msg, "id", rj_copy(id));
    rj_obj_set(msg, "result", result);
    acp_send_value(acp, msg);
}

static void
acp_reply_unsupported(NsAcp *acp, const RjValue *id)
{
    RjValue *err = rj_new_obj();
    rj_obj_set(err, "code", rj_new_num(-32601));
    rj_obj_set(err, "message", rj_new_str("not supported by this client"));
    RjValue *msg = rj_new_obj();
    rj_obj_set(msg, "jsonrpc", rj_new_str("2.0"));
    rj_obj_set(msg, "id", rj_copy(id));
    rj_obj_set(msg, "error", err);
    acp_send_value(acp, msg);
}

static void
acp_fail(NsAcp *acp, NsAcpFailure why, const char *detail)
{
    if (acp->dead)
        return;
    acp->dead = TRUE;
    acp->busy = FALSE;
    acp->ready = FALSE;
    if (acp->events.failed)
        acp->events.failed(acp, why, detail, acp->user_data);
}

static RjValue *
text_block(const char *text)
{
    RjValue *b = rj_new_obj();
    rj_obj_set(b, "type", rj_new_str("text"));
    rj_obj_set(b, "text", rj_new_str(text));
    return b;
}

static RjValue *
env_pair(const char *name, const char *value)
{
    RjValue *e = rj_new_obj();
    rj_obj_set(e, "name", rj_new_str(name));
    rj_obj_set(e, "value", rj_new_str(value));
    return e;
}

static RjValue *
claude_lockdown(void)
{
    RjValue *options = rj_new_obj();
    rj_obj_set(options, "settingSources", rj_new_arr());
    rj_obj_set(options, "skills", rj_new_arr());
    rj_obj_set(options, "plugins", rj_new_arr());
    rj_obj_set(options, "strictMcpConfig", rj_new_bool(TRUE));
    rj_obj_set(options, "persistSession", rj_new_bool(FALSE));
    rj_obj_set(options, "allowDangerouslySkipPermissions", rj_new_bool(FALSE));
    RjValue *claude = rj_new_obj();
    rj_obj_set(claude, "options", options);
    RjValue *meta = rj_new_obj();
    rj_obj_set(meta, "disableBuiltInTools", rj_new_bool(TRUE));
    rj_obj_set(meta, "claudeCode", claude);
    return meta;
}

static void
acp_send_initialize(NsAcp *acp)
{
    RjValue *fs = rj_new_obj();
    rj_obj_set(fs, "readTextFile", rj_new_bool(FALSE));
    rj_obj_set(fs, "writeTextFile", rj_new_bool(FALSE));
    RjValue *caps = rj_new_obj();
    rj_obj_set(caps, "fs", fs);
    rj_obj_set(caps, "terminal", rj_new_bool(FALSE));
    RjValue *info = rj_new_obj();
    rj_obj_set(info, "name", rj_new_str("nordstjernen"));
    rj_obj_set(info, "title", rj_new_str("Nordstjernen"));
    rj_obj_set(info, "version", rj_new_str(NS_VERSION));
    RjValue *params = rj_new_obj();
    rj_obj_set(params, "protocolVersion", rj_new_num(1));
    rj_obj_set(params, "clientCapabilities", caps);
    rj_obj_set(params, "clientInfo", info);
    acp_request(acp, ACP_REQ_INITIALIZE, "initialize", params);
}

static void
acp_send_session(NsAcp *acp, const RjValue *init)
{
    char *cwd = g_build_filename(g_get_user_cache_dir(), "nordstjernen",
                                 "agent", NULL);
    g_mkdir_with_parents(cwd, 0700);
    char port[16];
    g_snprintf(port, sizeof port, "%u", (unsigned)acp->mcp_port);
    RjValue *env = rj_new_arr();
    rj_arr_add(env, env_pair("NS_AGENT_PORT", port));
    rj_arr_add(env, env_pair("NS_AGENT_TOKEN", acp->mcp_token));
    RjValue *args = rj_new_arr();
    rj_arr_add(args, rj_new_str("--mcp"));
    RjValue *server = rj_new_obj();
    rj_obj_set(server, "name", rj_new_str(ACP_SERVER_NAME));
    rj_obj_set(server, "command", rj_new_str(acp->mcp_command));
    rj_obj_set(server, "args", args);
    rj_obj_set(server, "env", env);
    RjValue *servers = rj_new_arr();
    rj_arr_add(servers, server);
    RjValue *params = rj_new_obj();
    rj_obj_set(params, "cwd", rj_new_str(cwd));
    rj_obj_set(params, "mcpServers", servers);
    g_free(cwd);

    const RjValue *prompt_caps = rj_get(
        rj_get(rj_get(init, "agentCapabilities"), "sessionCapabilities"),
        "systemPrompt");
    if (prompt_caps && acp->instructions) {
        gboolean override = rj_get(rj_get(prompt_caps, "mode"), "override") != NULL;
        RjValue *content = rj_new_arr();
        rj_arr_add(content, text_block(acp->instructions));
        RjValue *sp = rj_new_obj();
        rj_obj_set(sp, "mode", rj_new_str(override ? "override" : "append"));
        rj_obj_set(sp, "content", content);
        rj_obj_set(params, "systemPrompt", sp);
        acp->instructions_sent = TRUE;
    }
    if (g_strcmp0(acp->program, "claude") == 0)
        rj_obj_set(params, "_meta", claude_lockdown());
    acp_request(acp, ACP_REQ_SESSION, "session/new", params);
}

static void
acp_set_option(NsAcp *acp, const char *option, const char *value)
{
    RjValue *params = rj_new_obj();
    rj_obj_set(params, "sessionId", rj_new_str(acp->session_id));
    rj_obj_set(params, "configId", rj_new_str(option));
    rj_obj_set(params, "value", rj_new_str(value));
    acp_request(acp, ACP_REQ_OPTION, "session/set_config_option", params);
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

static gboolean
option_has_value(const RjValue *option, const char *value)
{
    const RjValue *opts = rj_get(option, "options");
    for (guint i = 0; opts && opts->type == RJ_ARR && i < opts->items->len; i++) {
        const RjValue *o = g_ptr_array_index(opts->items, i);
        if (g_strcmp0(rj_get_str(o, "value"), value) == 0)
            return TRUE;
        const RjValue *inner = rj_get(o, "options");
        for (guint k = 0; inner && inner->type == RJ_ARR &&
                          k < inner->items->len; k++)
            if (g_strcmp0(rj_get_str(g_ptr_array_index(inner->items, k),
                                     "value"), value) == 0)
                return TRUE;
    }
    return FALSE;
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
    g_free(acp->model_option);
    acp->model_option = g_strdup(rj_get_str(model, "id"));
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

static void acp_send_prompt(NsAcp *acp, const char *context, const char *text);

static void
acp_session_started(NsAcp *acp, const RjValue *result)
{
    const char *sid = rj_get_str(result, "sessionId");
    if (!sid) {
        acp_fail(acp, NS_ACP_FAIL_PROTOCOL, "the agent did not open a session");
        return;
    }
    acp->session_id = g_strdup(sid);
    const RjValue *options = rj_get(result, "configOptions");
    acp_read_options(acp, options);
    const RjValue *model = option_by_role(options, "model");
    if (acp->wanted_model && acp->model_option && model &&
        g_strcmp0(acp->wanted_model, acp->model) != 0 &&
        option_has_value(model, acp->wanted_model))
        acp_set_option(acp, acp->model_option, acp->wanted_model);
    const RjValue *mode = option_by_role(options, "mode");
    const char *mode_id = rj_get_str(mode, "id");
    if (mode_id && g_strcmp0(acp->program, "claude") == 0 &&
        option_has_value(mode, "default") &&
        g_strcmp0(rj_get_str(mode, "currentValue"), "default") != 0)
        acp_set_option(acp, mode_id, "default");
    acp->ready = TRUE;
    if (acp->events.ready)
        acp->events.ready(acp, acp->user_data);
    if (acp->queued_text) {
        char *context = g_steal_pointer(&acp->queued_context);
        char *text = g_steal_pointer(&acp->queued_text);
        acp_send_prompt(acp, context, text);
        g_free(context);
        g_free(text);
    }
}

static const char *
tool_short_name(const char *name)
{
    if (!name)
        return NULL;
    const char *p = strstr(name, ACP_SERVER_NAME);
    if (!p)
        return NULL;
    p += strlen(ACP_SERVER_NAME);
    while (*p == '_' || *p == '.' || *p == ':' || *p == '/' || *p == ' ')
        p++;
    return *p ? p : NULL;
}

static gboolean
tool_is_ours(const RjValue *call)
{
    const RjValue *raw = rj_get(call, "rawInput");
    if (rj_get_str(raw, "tool") &&
        g_strcmp0(rj_get_str(raw, "server"), ACP_SERVER_NAME) == 0)
        return TRUE;
    const char *kind = rj_get_str(call, "kind");
    if (kind && (!strcmp(kind, "execute") || !strcmp(kind, "edit") ||
                 !strcmp(kind, "delete") || !strcmp(kind, "move")))
        return FALSE;
    const char *name = rj_get_str(call, "name");
    if (name)
        return g_str_has_prefix(name, "mcp__" ACP_SERVER_NAME "__") ||
               g_str_has_prefix(name, ACP_SERVER_NAME "__") ||
               g_str_has_prefix(name, ACP_SERVER_NAME ".") ||
               g_str_has_prefix(name, ACP_SERVER_NAME "/");
    const char *title = rj_get_str(call, "title");
    return title && (g_str_has_prefix(title, ACP_SERVER_NAME ": ") ||
                     g_str_has_prefix(title, ACP_SERVER_NAME "."));
}

static void
acp_answer_permission(NsAcp *acp, const RjValue *id, const RjValue *params)
{
    const RjValue *call = rj_get(params, "toolCall");
    gboolean allow = tool_is_ours(call);
    const RjValue *options = rj_get(params, "options");
    const char *chosen = NULL;
    for (guint i = 0; options && options->type == RJ_ARR &&
                      i < options->items->len && !chosen; i++) {
        const RjValue *o = g_ptr_array_index(options->items, i);
        const char *kind = rj_get_str(o, "kind");
        if (g_strcmp0(kind, allow ? "allow_once" : "reject_once") == 0)
            chosen = rj_get_str(o, "optionId");
    }
    RjValue *outcome = rj_new_obj();
    if (chosen) {
        rj_obj_set(outcome, "outcome", rj_new_str("selected"));
        rj_obj_set(outcome, "optionId", rj_new_str(chosen));
    } else {
        rj_obj_set(outcome, "outcome", rj_new_str("cancelled"));
    }
    RjValue *result = rj_new_obj();
    rj_obj_set(result, "outcome", outcome);
    acp_reply(acp, id, result);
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
    const char *name = rj_get_str(update, "name");
    if (!name)
        name = rj_get_str(update, "title");
    const char *tool = tool_short_name(name);
    if (tool)
        g_hash_table_insert(acp->tools, g_strdup(call_id), g_strdup(tool));
    else
        tool = g_hash_table_lookup(acp->tools, call_id);
    if (!tool)
        return;
    const char *status = rj_get_str(update, "status");
    NsAcpToolState state = g_strcmp0(status, "completed") == 0 ? NS_ACP_TOOL_DONE
        : g_strcmp0(status, "failed") == 0 ? NS_ACP_TOOL_FAILED
        : NS_ACP_TOOL_PENDING;
    char *output = tool_output_text(update);
    char *tool_copy = g_strdup(tool);
    const RjValue *input = rj_get(update, "rawInput");
    const RjValue *nested = rj_get(input, "arguments");
    if (nested && nested->type == RJ_OBJ && rj_get_str(input, "tool"))
        input = nested;
    if (acp->events.tool)
        acp->events.tool(acp, call_id, tool_copy, state, input, output,
                         acp->user_data);
    g_free(tool_copy);
    g_free(output);
}

static void
acp_session_update(NsAcp *acp, const RjValue *params)
{
    const RjValue *update = rj_get(params, "update");
    const char *kind = rj_get_str(update, "sessionUpdate");
    if (!kind)
        return;
    if (!strcmp(kind, "agent_message_chunk")) {
        const char *text = rj_get_str(rj_get(update, "content"), "text");
        if (text && *text && acp->events.text)
            acp->events.text(acp, text, acp->user_data);
    } else if (!strcmp(kind, "tool_call") || !strcmp(kind, "tool_call_update")) {
        acp_tool_update(acp, update);
    } else if (!strcmp(kind, "config_option_update")) {
        acp_read_options(acp, rj_get(update, "configOptions"));
    }
}

static void
acp_response(NsAcp *acp, AcpRequest kind, const RjValue *msg)
{
    const RjValue *result = rj_get(msg, "result");
    const RjValue *error = rj_get(msg, "error");
    const char *error_text = rj_get_str(error, "message");
    switch (kind) {
    case ACP_REQ_INITIALIZE:
        if (!result)
            acp_fail(acp, NS_ACP_FAIL_PROTOCOL, error_text);
        else
            acp_send_session(acp, result);
        break;
    case ACP_REQ_SESSION: {
        double code = 0;
        if (result)
            acp_session_started(acp, result);
        else if (rj_get_num(error, "code", &code) && (int)code == -32000)
            acp_fail(acp, NS_ACP_FAIL_SIGN_IN, error_text);
        else
            acp_fail(acp, NS_ACP_FAIL_PROTOCOL, error_text);
        break;
    }
    case ACP_REQ_OPTION:
        if (result) {
            acp_read_options(acp, rj_get(result, "configOptions"));
            if (acp->events.ready)
                acp->events.ready(acp, acp->user_data);
        }
        break;
    case ACP_REQ_PROMPT:
        acp->busy = FALSE;
        if (acp->events.turn_done)
            acp->events.turn_done(acp, result ? rj_get_str(result, "stopReason")
                                              : (error_text ? error_text : "error"),
                                  acp->user_data);
        break;
    }
}

static void
acp_on_line(const char *line, gpointer data)
{
    NsAcp *acp = data;
    if (acp->dead || line[0] != '{')
        return;
    RjValue *msg = rj_parse(line, strlen(line));
    if (!msg || msg->type != RJ_OBJ) {
        rj_free(msg);
        return;
    }
    const RjValue *id = rj_get(msg, "id");
    const char *method = rj_get_str(msg, "method");
    if (method && id) {
        if (!strcmp(method, "session/request_permission"))
            acp_answer_permission(acp, id, rj_get(msg, "params"));
        else
            acp_reply_unsupported(acp, id);
    } else if (method) {
        if (!strcmp(method, "session/update"))
            acp_session_update(acp, rj_get(msg, "params"));
    } else if (id && id->type == RJ_NUM) {
        gpointer key = GINT_TO_POINTER((int)id->num);
        AcpRequest kind = GPOINTER_TO_INT(g_hash_table_lookup(acp->requests, key));
        g_hash_table_remove(acp->requests, key);
        if (kind)
            acp_response(acp, kind, msg);
    }
    rj_free(msg);
}

static void
acp_on_exit(const char *reason, gpointer data)
{
    NsAcp *acp = data;
    if (g_strcmp0(reason, NS_AGENT_EXIT_MISSING) == 0)
        acp_fail(acp, NS_ACP_FAIL_MISSING, NULL);
    else
        acp_fail(acp, NS_ACP_FAIL_EXITED, reason);
}

NsAcp *
ns_acp_new(const NsAcpConfig *config, const NsAcpEvents *events,
           gpointer user_data)
{
    NsAcp *acp = g_new0(NsAcp, 1);
    acp->events = *events;
    acp->user_data = user_data;
    acp->program = g_strdup(config->program);
    acp->mcp_command = g_strdup(config->mcp_command);
    acp->mcp_token = g_strdup(config->mcp_token);
    acp->mcp_port = config->mcp_port;
    acp->instructions = g_strdup(config->instructions);
    acp->wanted_model = config->model && *config->model
        ? g_strdup(config->model) : NULL;
    acp->models = g_ptr_array_new_with_free_func(choice_free);
    acp->requests = g_hash_table_new(NULL, NULL);
    acp->tools = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    acp->proc = ns_agent_proc_spawn(config->program, acp_on_line, acp_on_exit,
                                    acp);
    acp_send_initialize(acp);
    return acp;
}

void
ns_acp_free(NsAcp *acp)
{
    if (!acp)
        return;
    acp->dead = TRUE;
    ns_agent_proc_close(acp->proc);
    g_ptr_array_unref(acp->models);
    g_hash_table_unref(acp->requests);
    g_hash_table_unref(acp->tools);
    g_free(acp->program);
    g_free(acp->mcp_command);
    if (acp->mcp_token)
        memset(acp->mcp_token, 0, strlen(acp->mcp_token));
    g_free(acp->mcp_token);
    g_free(acp->instructions);
    g_free(acp->wanted_model);
    g_free(acp->session_id);
    g_free(acp->model_option);
    g_free(acp->model);
    g_free(acp->queued_context);
    g_free(acp->queued_text);
    g_free(acp);
}

gboolean
ns_acp_ready(NsAcp *acp)
{
    return acp && acp->ready && !acp->dead;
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

static void
acp_send_prompt(NsAcp *acp, const char *context, const char *text)
{
    RjValue *prompt = rj_new_arr();
    if (!acp->instructions_sent && acp->instructions) {
        rj_arr_add(prompt, text_block(acp->instructions));
        acp->instructions_sent = TRUE;
    }
    if (context && *context)
        rj_arr_add(prompt, text_block(context));
    rj_arr_add(prompt, text_block(text));
    RjValue *params = rj_new_obj();
    rj_obj_set(params, "sessionId", rj_new_str(acp->session_id));
    rj_obj_set(params, "prompt", prompt);
    acp_request(acp, ACP_REQ_PROMPT, "session/prompt", params);
}

void
ns_acp_prompt(NsAcp *acp, const char *context, const char *text)
{
    if (!acp || acp->dead || acp->busy || !text)
        return;
    acp->busy = TRUE;
    if (!acp->ready) {
        g_free(acp->queued_context);
        g_free(acp->queued_text);
        acp->queued_context = g_strdup(context);
        acp->queued_text = g_strdup(text);
        return;
    }
    acp_send_prompt(acp, context, text);
}

void
ns_acp_cancel(NsAcp *acp)
{
    if (!acp || acp->dead || !acp->busy)
        return;
    if (!acp->ready) {
        g_clear_pointer(&acp->queued_context, g_free);
        g_clear_pointer(&acp->queued_text, g_free);
        acp->busy = FALSE;
        if (acp->events.turn_done)
            acp->events.turn_done(acp, "cancelled", acp->user_data);
        return;
    }
    RjValue *params = rj_new_obj();
    rj_obj_set(params, "sessionId", rj_new_str(acp->session_id));
    acp_notify(acp, "session/cancel", params);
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
    if (!acp || !value)
        return;
    g_free(acp->wanted_model);
    acp->wanted_model = g_strdup(value);
    if (!acp->ready || !acp->model_option)
        return;
    g_free(acp->model);
    acp->model = g_strdup(value);
    acp_set_option(acp, acp->model_option, value);
}
