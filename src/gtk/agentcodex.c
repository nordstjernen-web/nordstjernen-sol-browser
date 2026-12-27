/* Nordstjernen: speaks the app-server protocol of Codex for the agent panel, with every tool of its own switched off. */

#include <math.h>
#include <string.h>

#include "agentprogram.h"
#include "version.h"

#define CODEX_LIST_MAX     500
#define CODEX_MODELS_FIRST 4

typedef enum {
    CODEX_INITIALIZE = 1,
    CODEX_ACCOUNT,
    CODEX_FEATURES,
    CODEX_CONFIG,
    CODEX_THREAD,
    CODEX_SERVERS,
    CODEX_FEATURES_LEFT,
    CODEX_MODELS,
    CODEX_FIRST_TURN
} CodexRequest;

static char *
quoted(const char *text)
{
    GString *out = g_string_new(NULL);
    rj_append_str(out, text);
    return g_string_free(out, FALSE);
}

static char **
codex_argv(NsAgentLink *link, const char *program)
{
    g_autofree char *exe = quoted(link->self_exe);
    g_autofree char *server = g_strdup_printf(
        "mcp_servers." NS_AGENT_TOOL_SERVER "={command=%s,args=[\"--mcp\"],"
        "env_vars=[\"NS_AGENT_PORT\",\"NS_AGENT_TOKEN\"],required=true,"
        "tool_timeout_sec=180,default_tools_approval_mode=\"approve\"}", exe);
    const char *const argv[] = {
        program, "app-server",
        "-c", server,
        "-c", "web_search=\"disabled\"",
        "-c", "skills.include_instructions=false",
        "-c", "project_doc_max_bytes=0", NULL
    };
    return g_strdupv((char **)argv);
}

static void
codex_request(NsAgentLink *link, int id, const char *method, RjValue *params)
{
    RjValue *msg = rj_new_obj();
    rj_obj_set(msg, "id", rj_new_num(id));
    rj_obj_set(msg, "method", rj_new_str(method));
    rj_obj_set(msg, "params", params);
    ns_agent_link_write(link, msg);
}

static void
codex_begin(NsAgentLink *link)
{
    RjValue *info = rj_new_obj();
    rj_obj_set(info, "name", rj_new_str("nordstjernen"));
    rj_obj_set(info, "title", rj_new_str("Nordstjernen"));
    rj_obj_set(info, "version", rj_new_str(NS_VERSION));
    RjValue *abilities = rj_new_obj();
    rj_obj_set(abilities, "experimentalApi", rj_new_bool(TRUE));
    RjValue *params = rj_new_obj();
    rj_obj_set(params, "clientInfo", info);
    rj_obj_set(params, "capabilities", abilities);
    link->next_id = CODEX_FIRST_TURN;
    codex_request(link, CODEX_INITIALIZE, "initialize", params);
}

static void
codex_set_model(NsAgentLink *link, const char *model)
{
    char *chosen = g_strdup(model);
    g_free(link->model);
    link->model = chosen;
}

static void
codex_prompt(NsAgentLink *link, const char *context, const char *text)
{
    if (!link->thread_id)
        return;
    RjValue *input = rj_new_arr();
    rj_arr_add(input, ns_agent_text_block(context));
    rj_arr_add(input, ns_agent_text_block(text));
    RjValue *params = rj_new_obj();
    rj_obj_set(params, "threadId", rj_new_str(link->thread_id));
    rj_obj_set(params, "input", input);
    if (link->model && g_hash_table_contains(link->models, link->model))
        rj_obj_set(params, "model", rj_new_str(link->model));
    g_clear_pointer(&link->turn_id, g_free);
    codex_request(link, link->next_id++, "turn/start", params);
}

static void
codex_cancel(NsAgentLink *link)
{
    if (!link->turn_id || !link->thread_id)
        return;
    RjValue *params = rj_new_obj();
    rj_obj_set(params, "threadId", rj_new_str(link->thread_id));
    rj_obj_set(params, "turnId", rj_new_str(link->turn_id));
    codex_request(link, link->next_id++, "turn/interrupt", params);
}

static void
codex_ask_features(NsAgentLink *link, int id)
{
    RjValue *params = rj_new_obj();
    rj_obj_set(params, "limit", rj_new_num(CODEX_LIST_MAX));
    if (link->thread_id)
        rj_obj_set(params, "threadId", rj_new_str(link->thread_id));
    codex_request(link, id, "experimentalFeature/list", params);
}

static const RjValue *
codex_list(const RjValue *result)
{
    const RjValue *data = rj_get(result, "data");
    return data && data->type == RJ_ARR ? data : NULL;
}

static void
codex_switch_off(NsAgentLink *link, const char *group, const char *name,
                 const char *suffix)
{
    g_autofree char *key = g_strconcat(group, ".", name, suffix, NULL);
    rj_obj_set(link->thread_config, key, rj_new_bool(FALSE));
}

static void
codex_got_features(NsAgentLink *link, const RjValue *result)
{
    const RjValue *data = codex_list(result);
    if (!data || rj_get_str(result, "nextCursor")) {
        ns_agent_link_not_opened(link, FALSE);
        return;
    }
    rj_free(link->thread_config);
    link->thread_config = rj_new_obj();
    for (guint i = 0; i < data->items->len; i++) {
        const RjValue *feature = g_ptr_array_index(data->items, i);
        const char *name = rj_get_str(feature, "name");
        if (name && rj_get_bool(feature, "enabled", TRUE))
            codex_switch_off(link, "features", name, "");
    }
    codex_request(link, CODEX_CONFIG, "config/read", rj_new_obj());
}

static void
codex_got_config(NsAgentLink *link, const RjValue *result)
{
    const RjValue *servers = rj_get(rj_get(result, "config"), "mcp_servers");
    if (!servers || servers->type != RJ_OBJ || !link->thread_config) {
        ns_agent_link_not_opened(link, FALSE);
        return;
    }
    for (guint i = 0; i < servers->keys->len; i++) {
        const char *name = g_ptr_array_index(servers->keys, i);
        if (strcmp(name, NS_AGENT_TOOL_SERVER) != 0)
            codex_switch_off(link, "mcp_servers", name, ".enabled");
    }
    RjValue *params = rj_new_obj();
    rj_obj_set(params, "cwd", rj_new_str("/"));
    rj_obj_set(params, "sandbox", rj_new_str("read-only"));
    rj_obj_set(params, "approvalPolicy", rj_new_str("untrusted"));
    rj_obj_set(params, "ephemeral", rj_new_bool(TRUE));
    rj_obj_set(params, "baseInstructions",
               rj_new_str(ns_agent_link_instructions));
    rj_obj_set(params, "config", g_steal_pointer(&link->thread_config));
    codex_request(link, CODEX_THREAD, "thread/start", params);
}

static void
codex_got_thread(NsAgentLink *link, const RjValue *result)
{
    const char *id = rj_get_str(rj_get(result, "thread"), "id");
    if (!id) {
        ns_agent_link_not_opened(link, FALSE);
        return;
    }
    g_free(link->thread_id);
    link->thread_id = g_strdup(id);
    if (!link->model)
        link->model = g_strdup(rj_get_str(result, "model"));
    RjValue *params = rj_new_obj();
    rj_obj_set(params, "threadId", rj_new_str(id));
    codex_request(link, CODEX_SERVERS, "mcpServerStatus/list", params);
}

static void
codex_got_servers(NsAgentLink *link, const RjValue *result)
{
    const RjValue *data = codex_list(result);
    if (!data || rj_get_str(result, "nextCursor")) {
        ns_agent_link_refuse(link, NULL);
        return;
    }
    for (guint i = 0; i < data->items->len; i++) {
        const RjValue *server = g_ptr_array_index(data->items, i);
        const RjValue *tools = rj_get(server, "tools");
        const char *name = rj_get_str(server, "name");
        gboolean has_tools = !tools || tools->type != RJ_OBJ ||
                             tools->keys->len > 0;
        if (has_tools && g_strcmp0(name, NS_AGENT_TOOL_SERVER) != 0) {
            ns_agent_link_refuse(link, name);
            return;
        }
    }
    codex_ask_features(link, CODEX_FEATURES_LEFT);
}

static void
codex_got_features_left(NsAgentLink *link, const RjValue *result)
{
    static const char *const may_stay_on[] = {
        "unified_exec", "daemon_updates", NULL
    };
    gboolean shell_listed = FALSE;
    const RjValue *data = codex_list(result);
    if (!data || rj_get_str(result, "nextCursor")) {
        ns_agent_link_refuse(link, NULL);
        return;
    }
    for (guint i = 0; i < data->items->len; i++) {
        const RjValue *feature = g_ptr_array_index(data->items, i);
        const char *name = rj_get_str(feature, "name");
        shell_listed |= !g_strcmp0(name, "shell_tool");
        gboolean retired = !g_strcmp0(rj_get_str(feature, "stage"), "removed");
        if (rj_get_bool(feature, "enabled", TRUE) && !retired &&
            !(name && g_strv_contains(may_stay_on, name))) {
            ns_agent_link_refuse(link, name);
            return;
        }
    }
    if (!shell_listed) {
        ns_agent_link_refuse(link, "shell_tool");
        return;
    }
    ns_agent_link_checked(link);
    codex_request(link, CODEX_MODELS, "model/list", rj_new_obj());
}

static void
codex_got_models(NsAgentLink *link, const RjValue *result)
{
    const RjValue *data = codex_list(result);
    RjValue *models = rj_new_arr();
    for (guint i = 0; data && i < data->items->len; i++) {
        const RjValue *one = g_ptr_array_index(data->items, i);
        if (rj_get_bool(one, "hidden", FALSE))
            continue;
        const NsAgentModel model = {
            .value = rj_get_str(one, "id"),
            .name = rj_get_str(one, "displayName"),
            .note = rj_get_str(one, "description"),
            .older = models->items->len >= CODEX_MODELS_FIRST,
        };
        ns_agent_link_add_model(link, models, &model);
    }
    ns_agent_link_opened(link, models, link->model ? link->model : "");
}

static void
codex_got_account(NsAgentLink *link, const RjValue *result)
{
    const RjValue *account = rj_get(result, "account");
    gboolean nobody = !account || account->type != RJ_OBJ;
    if (nobody && rj_get_bool(result, "requiresOpenaiAuth", TRUE))
        ns_agent_link_not_opened(link, TRUE);
    else
        codex_ask_features(link, CODEX_FEATURES);
}

static void
codex_answered(NsAgentLink *link, int id, const RjValue *msg)
{
    const RjValue *result = rj_get(msg, "result");
    if (!result && id < CODEX_FIRST_TURN) {
        ns_agent_link_not_opened(link, FALSE);
        return;
    }
    switch (id) {
    case CODEX_INITIALIZE: {
        RjValue *note = rj_new_obj();
        rj_obj_set(note, "method", rj_new_str("initialized"));
        ns_agent_link_write(link, note);
        codex_request(link, CODEX_ACCOUNT, "account/read", rj_new_obj());
        break;
    }
    case CODEX_ACCOUNT:       codex_got_account(link, result); break;
    case CODEX_FEATURES:      codex_got_features(link, result); break;
    case CODEX_CONFIG:        codex_got_config(link, result); break;
    case CODEX_THREAD:        codex_got_thread(link, result); break;
    case CODEX_SERVERS:       codex_got_servers(link, result); break;
    case CODEX_FEATURES_LEFT: codex_got_features_left(link, result); break;
    case CODEX_MODELS:        codex_got_models(link, result); break;
    default: {
        const char *error = rj_get_str(rj_get(msg, "error"), "message");
        if (error && !link->turn_id)
            ns_agent_link_turn_done(link, error, FALSE);
        break;
    }
    }
}

static void
codex_tool(NsAgentLink *link, const RjValue *item, gboolean ended)
{
    const RjValue *result = rj_get(item, "result");
    g_autofree char *told = ns_agent_content_text(rj_get(result, "content"));
    const char *error = rj_get_str(rj_get(item, "error"), "message");
    gboolean failed = ended && g_strcmp0(rj_get_str(item, "status"),
                                         "completed") != 0;
    ns_agent_link_tool(link, rj_get_str(item, "id"), rj_get_str(item, "tool"),
                       !ended ? "pending" : failed ? "failed" : "done",
                       rj_get(item, "arguments"),
                       !ended ? NULL : error ? error : told);
}

static void
codex_item(NsAgentLink *link, const RjValue *item, gboolean ended)
{
    static const char *const harmless[] = {
        "userMessage", "reasoning", "plan", "contextCompaction",
    };
    const char *type = rj_get_str(item, "type");
    if (!g_strcmp0(type, "mcpToolCall") &&
        !g_strcmp0(rj_get_str(item, "server"), NS_AGENT_TOOL_SERVER)) {
        codex_tool(link, item, ended);
        return;
    }
    if (!g_strcmp0(type, "agentMessage")) {
        if (!ended)
            ns_agent_link_new_paragraph(link);
        return;
    }
    for (gsize i = 0; i < G_N_ELEMENTS(harmless); i++)
        if (!g_strcmp0(type, harmless[i]))
            return;
    ns_agent_link_refuse(link, type);
}

static void
codex_turn_ended(NsAgentLink *link, const RjValue *turn)
{
    const RjValue *error = rj_get(turn, "error");
    const char *status = rj_get_str(turn, "status");
    const char *told = rj_get_str(error, "message");
    gboolean signed_out = !g_strcmp0(rj_get_str(error, "codexErrorInfo"),
                                     "unauthorized");
    gboolean ok = !g_strcmp0(status, "completed");
    g_clear_pointer(&link->turn_id, g_free);
    ns_agent_link_turn_done(link, ok ? NULL : told ? told
                                  : status ? status : "error", signed_out);
}

static void
codex_noted(NsAgentLink *link, const char *method, const RjValue *params)
{
    if (!strcmp(method, "turn/started")) {
        g_free(link->turn_id);
        link->turn_id = g_strdup(rj_get_str(rj_get(params, "turn"), "id"));
    } else if (!strcmp(method, "item/agentMessage/delta")) {
        ns_agent_link_say(link, rj_get_str(params, "delta"));
    } else if (!strcmp(method, "item/started")) {
        codex_item(link, rj_get(params, "item"), FALSE);
    } else if (!strcmp(method, "item/completed")) {
        codex_item(link, rj_get(params, "item"), TRUE);
    } else if (!strcmp(method, "turn/completed")) {
        codex_turn_ended(link, rj_get(params, "turn"));
    }
}

static void
codex_line(NsAgentLink *link, const RjValue *msg)
{
    const RjValue *id = rj_get(msg, "id");
    const char *method = rj_get_str(msg, "method");
    if (method && id) {
        RjValue *error = rj_new_obj();
        rj_obj_set(error, "code", rj_new_num(-32601));
        rj_obj_set(error, "message", rj_new_str("not supported by the browser"));
        RjValue *answer = rj_new_obj();
        rj_obj_set(answer, "id", rj_copy(id));
        rj_obj_set(answer, "error", error);
        ns_agent_link_write(link, answer);
    } else if (method) {
        codex_noted(link, method, rj_get(msg, "params"));
    } else if (id && id->type == RJ_NUM && isfinite(id->num) &&
               id->num >= G_MININT && id->num <= G_MAXINT) {
        codex_answered(link, (int)id->num, msg);
    }
}

const NsAgentProgram ns_agent_codex = {
    .id = "codex",
    .label = "Codex",
    .binary = "codex",
    .override_env = "NS_AGENT_CODEX_COMMAND",
    .inside_app = "/Applications/ChatGPT.app/Contents/Resources/codex-cli/bin",
    .installer = "https://chatgpt.com/codex/install",
    .install_page = "https://developers.openai.com/codex/cli",
    .sign_in = { "login", NULL },
    .update = "update",
    .argv = codex_argv,
    .begin = codex_begin,
    .line = codex_line,
    .prompt = codex_prompt,
    .cancel = codex_cancel,
    .set_model = codex_set_model,
};
