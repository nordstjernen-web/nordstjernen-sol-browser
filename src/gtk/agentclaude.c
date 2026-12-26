/* Nordstjernen: speaks the JSON mode of Claude Code for the agent panel. */

#include <string.h>

#include "agentprogram.h"

#define CLAUDE_TOOL_PREFIX   "mcp__" NS_AGENT_TOOL_SERVER "__"
#define CLAUDE_REQUEST_START "start"

static char *
claude_server_config(NsAgentLink *link)
{
    RjValue *env = rj_new_obj();
    rj_obj_set(env, "NS_AGENT_PORT", rj_new_str("${NS_AGENT_PORT}"));
    rj_obj_set(env, "NS_AGENT_TOKEN", rj_new_str("${NS_AGENT_TOKEN}"));
    RjValue *args = rj_new_arr();
    rj_arr_add(args, rj_new_str("--mcp"));
    RjValue *server = rj_new_obj();
    rj_obj_set(server, "command", rj_new_str(link->self_exe));
    rj_obj_set(server, "args", args);
    rj_obj_set(server, "env", env);
    RjValue *servers = rj_new_obj();
    rj_obj_set(servers, NS_AGENT_TOOL_SERVER, server);
    RjValue *config = rj_new_obj();
    rj_obj_set(config, "mcpServers", servers);
    char *text = rj_to_string(config);
    rj_free(config);
    return text;
}

static char **
claude_argv(NsAgentLink *link, const char *program)
{
    g_autofree char *config = claude_server_config(link);
    const char *const argv[] = {
        program, "--print",
        "--input-format", "stream-json",
        "--output-format", "stream-json",
        "--include-partial-messages", "--verbose",
        "--restricted", "--disable-slash-commands",
        "--tools", "",
        "--allowedTools", CLAUDE_TOOL_PREFIX "*",
        "--strict-mcp-config", "--mcp-config", config,
        "--setting-sources", "",
        "--no-session-persistence",
        "--system-prompt", ns_agent_link_instructions, NULL
    };
    return g_strdupv((char **)argv);
}

static void
claude_control(NsAgentLink *link, const char *id, RjValue *request)
{
    g_autofree char *next = id ? g_strdup(id)
                               : g_strdup_printf("r%d", ++link->next_id);
    RjValue *msg = rj_new_obj();
    rj_obj_set(msg, "type", rj_new_str("control_request"));
    rj_obj_set(msg, "request_id", rj_new_str(next));
    rj_obj_set(msg, "request", request);
    ns_agent_link_write(link, msg);
}

static RjValue *
claude_request(const char *subtype)
{
    RjValue *request = rj_new_obj();
    rj_obj_set(request, "subtype", rj_new_str(subtype));
    return request;
}

static void
claude_begin(NsAgentLink *link)
{
    claude_control(link, CLAUDE_REQUEST_START, claude_request("initialize"));
}

static void
claude_set_model(NsAgentLink *link, const char *model)
{
    RjValue *request = claude_request("set_model");
    rj_obj_set(request, "model", rj_new_str(model));
    claude_control(link, NULL, request);
}

static void
claude_cancel(NsAgentLink *link)
{
    claude_control(link, NULL, claude_request("interrupt"));
}

static void
claude_prompt(NsAgentLink *link, const char *context, const char *text)
{
    RjValue *content = rj_new_arr();
    rj_arr_add(content, ns_agent_text_block(context));
    rj_arr_add(content, ns_agent_text_block(text));
    RjValue *message = rj_new_obj();
    rj_obj_set(message, "role", rj_new_str("user"));
    rj_obj_set(message, "content", content);
    RjValue *msg = rj_new_obj();
    rj_obj_set(msg, "type", rj_new_str("user"));
    rj_obj_set(msg, "message", message);
    ns_agent_link_write(link, msg);
}

static gboolean
account_is_signed_out(const RjValue *account)
{
    const char *key = rj_get_str(account, "apiKeySource");
    return g_strcmp0(rj_get_str(account, "tokenSource"), "none") == 0 &&
           g_strcmp0(rj_get_str(account, "apiProvider"), "firstParty") == 0 &&
           (!key || !strcmp(key, "none"));
}

static const char *
claude_model_behind(const RjValue *offered, const RjValue *alias)
{
    const char *behind = rj_get_str(alias, "resolvedModel");
    for (guint i = 0; behind && i < offered->items->len; i++) {
        const RjValue *one = g_ptr_array_index(offered->items, i);
        if (one != alias && !g_strcmp0(rj_get_str(one, "value"), behind))
            return rj_get_str(one, "displayName");
    }
    return NULL;
}

static void
claude_answered(NsAgentLink *link, const RjValue *response)
{
    if (link->ready || g_strcmp0(rj_get_str(response, "request_id"),
                                 CLAUDE_REQUEST_START) != 0)
        return;
    const RjValue *answer = rj_get(response, "response");
    gboolean ok = !g_strcmp0(rj_get_str(response, "subtype"), "success");
    gboolean signed_out = account_is_signed_out(rj_get(answer, "account"));
    if (!ok || signed_out) {
        ns_agent_link_not_opened(link, signed_out);
        return;
    }
    const RjValue *offered = rj_get(answer, "models");
    RjValue *models = rj_new_arr();
    for (guint i = 0; offered && offered->type == RJ_ARR &&
                      i < offered->items->len; i++) {
        const RjValue *one = g_ptr_array_index(offered->items, i);
        const NsAgentModel model = {
            .value = rj_get_str(one, "value"),
            .name = rj_get_str(one, "displayName"),
            .stands_for = claude_model_behind(offered, one),
            .note = rj_get_str(one, "description"),
            .older = rj_get_bool(one, "overflow", FALSE),
        };
        ns_agent_link_add_model(link, models, &model);
    }
    ns_agent_link_opened(link, models, "default");
}

static void
claude_check_tools(NsAgentLink *link, const RjValue *report)
{
    const RjValue *tools = rj_get(report, "tools");
    if (!tools || tools->type != RJ_ARR) {
        ns_agent_link_refuse(link, NULL);
        return;
    }
    for (guint i = 0; i < tools->items->len; i++) {
        const RjValue *tool = g_ptr_array_index(tools->items, i);
        const char *name = tool->type == RJ_STR ? tool->str : NULL;
        if (!name || !g_str_has_prefix(name, CLAUDE_TOOL_PREFIX)) {
            ns_agent_link_refuse(link, name);
            return;
        }
    }
    ns_agent_link_checked(link);
}

static const char *
claude_tool_name(NsAgentLink *link, const char *name)
{
    if (link->tools_checked && name && g_str_has_prefix(name, CLAUDE_TOOL_PREFIX))
        return name + strlen(CLAUDE_TOOL_PREFIX);
    ns_agent_link_refuse(link, name);
    return NULL;
}

static void
claude_part(NsAgentLink *link, const RjValue *part)
{
    const char *type = rj_get_str(part, "type");
    if (!type)
        return;
    if (!strcmp(type, "tool_result")) {
        g_autofree char *output = ns_agent_content_text(rj_get(part, "content"));
        ns_agent_link_tool(link, rj_get_str(part, "tool_use_id"), NULL,
                           rj_get_bool(part, "is_error", FALSE) ? "failed"
                                                                : "done",
                           NULL, output);
    } else if (strstr(type, "tool_use")) {
        const char *tool = claude_tool_name(link, rj_get_str(part, "name"));
        if (tool)
            ns_agent_link_tool(link, rj_get_str(part, "id"), tool, "pending",
                               rj_get(part, "input"), NULL);
    }
}

static void
claude_stream(NsAgentLink *link, const RjValue *event)
{
    const char *type = rj_get_str(event, "type");
    const RjValue *block = rj_get(event, "content_block");
    if (!g_strcmp0(type, "content_block_delta"))
        ns_agent_link_say(link, rj_get_str(rj_get(event, "delta"), "text"));
    else if (!g_strcmp0(type, "content_block_start") &&
             !g_strcmp0(rj_get_str(block, "type"), "text"))
        ns_agent_link_new_paragraph(link);
    else if (!g_strcmp0(type, "content_block_start"))
        claude_part(link, block);
}

static void
claude_message(NsAgentLink *link, const RjValue *msg)
{
    const RjValue *content = rj_get(rj_get(msg, "message"), "content");
    for (guint i = 0; content && content->type == RJ_ARR &&
                      i < content->items->len && !link->refused; i++)
        claude_part(link, g_ptr_array_index(content->items, i));
}

static void
claude_result(NsAgentLink *link, const RjValue *result)
{
    const char *told = rj_get_str(result, "result");
    const char *kind = rj_get_str(result, "subtype");
    gboolean failed = rj_get_bool(result, "is_error", FALSE);
    gboolean signed_out = failed && told && strstr(told, "/login");
    ns_agent_link_turn_done(link, !failed ? NULL : told && *told ? told
                                  : kind ? kind : "error", signed_out);
}

static void
claude_refuse_request(NsAgentLink *link, const char *id)
{
    RjValue *response = rj_new_obj();
    rj_obj_set(response, "subtype", rj_new_str("error"));
    rj_obj_set(response, "request_id", rj_new_str(id));
    rj_obj_set(response, "error", rj_new_str("not supported by the browser"));
    RjValue *msg = rj_new_obj();
    rj_obj_set(msg, "type", rj_new_str("control_response"));
    rj_obj_set(msg, "response", response);
    ns_agent_link_write(link, msg);
}

static void
claude_line(NsAgentLink *link, const RjValue *msg)
{
    const char *type = rj_get_str(msg, "type");
    const char *id = rj_get_str(msg, "request_id");
    if (!type)
        return;
    if (!strcmp(type, "control_response"))
        claude_answered(link, rj_get(msg, "response"));
    else if (!strcmp(type, "control_request") && id)
        claude_refuse_request(link, id);
    else if (!strcmp(type, "system") &&
             !g_strcmp0(rj_get_str(msg, "subtype"), "init"))
        claude_check_tools(link, msg);
    else if (!strcmp(type, "stream_event"))
        claude_stream(link, rj_get(msg, "event"));
    else if (!strcmp(type, "assistant") || !strcmp(type, "user"))
        claude_message(link, msg);
    else if (!strcmp(type, "result"))
        claude_result(link, msg);
}

const NsAgentProgram ns_agent_claude = {
    .id = "claude",
    .label = "Claude Code",
    .binary = "claude",
    .override_env = "NS_AGENT_CLAUDE_COMMAND",
    .installer = "https://claude.ai/install",
    .install_page = "https://code.claude.com/docs/en/setup",
    .sign_in = { "auth", "login" },
    .update = "update",
    .argv = claude_argv,
    .begin = claude_begin,
    .line = claude_line,
    .prompt = claude_prompt,
    .cancel = claude_cancel,
    .set_model = claude_set_model,
};
