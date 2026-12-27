/* Nordstjernen: the panel's view of a running agent program: what it says, which tool it runs, which models it offers. */

#include "agentchat.h"

#include <string.h>

#include "agentlink.h"
#include "agentproc.h"

#define CHAT_STOP_TIMEOUT_S 8

struct NsAgentChat {
    NsAgentProc      *proc;
    NsAgentChatEvents events;
    gpointer          user_data;
    char             *model;
    GPtrArray        *models;
    char             *queued;
    guint             stop_timer;
    gboolean          ready;
    gboolean          busy;
    gboolean          stopping;
    gboolean          dead;
    gboolean          said_text;
};

static void
choice_free(gpointer data)
{
    NsAgentChatChoice *c = data;
    g_free(c->value);
    g_free(c->name);
    g_free(c->stands_for);
    g_free(c->note);
    g_free(c);
}

static void
chat_fail(NsAgentChat *chat, NsAgentChatFailure why, const char *detail)
{
    if (chat->dead)
        return;
    chat->dead = TRUE;
    chat->busy = FALSE;
    chat->ready = FALSE;
    g_clear_handle_id(&chat->stop_timer, g_source_remove);
    if (chat->events.failed)
        chat->events.failed(chat, why, detail, chat->user_data);
}

static void
chat_command(NsAgentChat *chat, RjValue *command)
{
    char *text = rj_to_string(command);
    rj_free(command);
    ns_agent_proc_command(chat->proc, text);
    g_free(text);
}

static void
chat_send_queued(NsAgentChat *chat)
{
    if (!chat->queued || !chat->ready || chat->stopping)
        return;
    if (chat->events.turn_started)
        chat->events.turn_started(chat, chat->user_data);
    ns_agent_proc_command(chat->proc, chat->queued);
    g_clear_pointer(&chat->queued, g_free);
}

static void
chat_session_opened(NsAgentChat *chat, const RjValue *session)
{
    if (rj_get_bool(session, "signed_out", FALSE)) {
        chat_fail(chat, NS_AGENT_CHAT_FAIL_SIGN_IN, NULL);
        return;
    }
    if (rj_get_bool(session, "failed", FALSE)) {
        chat_fail(chat, NS_AGENT_CHAT_FAIL_NOT_STARTED, NULL);
        return;
    }
    const RjValue *models = rj_get(session, "models");
    g_ptr_array_set_size(chat->models, 0);
    for (guint i = 0; models && models->type == RJ_ARR &&
                      i < models->items->len; i++) {
        const RjValue *one = g_ptr_array_index(models->items, i);
        NsAgentChatChoice *choice = g_new0(NsAgentChatChoice, 1);
        choice->value = g_strdup(rj_get_str(one, "value"));
        choice->name = g_strdup(rj_get_str(one, "name"));
        choice->stands_for = g_strdup(rj_get_str(one, "stands_for"));
        choice->note = g_strdup(rj_get_str(one, "note"));
        choice->older = rj_get_bool(one, "older", FALSE);
        g_ptr_array_add(chat->models, choice);
    }
    g_free(chat->model);
    chat->model = g_strdup(rj_get_str(session, "model"));
    chat->ready = TRUE;
    if (chat->events.ready)
        chat->events.ready(chat, chat->user_data);
    chat_send_queued(chat);
}

static void
chat_tool(NsAgentChat *chat, const RjValue *what)
{
    const char *id = rj_get_str(what, "id");
    const char *tool = rj_get_str(what, "tool");
    const char *state = rj_get_str(what, "state");
    chat->said_text = FALSE;
    if (id && tool && chat->events.tool)
        chat->events.tool(chat, id, tool,
                          !g_strcmp0(state, "done") ? NS_AGENT_CHAT_TOOL_DONE
                          : !g_strcmp0(state, "failed")
                              ? NS_AGENT_CHAT_TOOL_FAILED
                              : NS_AGENT_CHAT_TOOL_PENDING,
                          rj_get(what, "input"), rj_get_str(what, "output"),
                          chat->user_data);
}

static void
chat_text(NsAgentChat *chat, const RjValue *what)
{
    const char *text = rj_get_bool(what, "new_paragraph", FALSE)
        ? (chat->said_text ? "\n\n" : NULL) : rj_get_str(what, "text");
    if (!text)
        return;
    chat->said_text = TRUE;
    if (chat->events.text)
        chat->events.text(chat, text, chat->user_data);
}

static void
chat_turn_done(NsAgentChat *chat, const RjValue *result)
{
    if (chat->stopping) {
        chat->stopping = FALSE;
        g_clear_handle_id(&chat->stop_timer, g_source_remove);
        chat_send_queued(chat);
        return;
    }
    if (rj_get_bool(result, "signed_out", FALSE)) {
        chat_fail(chat, NS_AGENT_CHAT_FAIL_SIGN_IN, NULL);
        return;
    }
    const char *error = rj_get_str(result, "error");
    chat->busy = FALSE;
    chat->said_text = FALSE;
    if (chat->events.turn_done)
        chat->events.turn_done(chat, error ? error : "end_turn",
                               chat->user_data);
}

static void
chat_on_line(char kind, const char *line, gpointer data)
{
    NsAgentChat *chat = data;
    if (chat->dead || !line)
        return;
    if (kind == NS_AGENT_LINE_REFUSED) {
        chat_fail(chat, NS_AGENT_CHAT_FAIL_OWN_TOOLS, line);
        return;
    }
    if (kind == NS_AGENT_LINE_PROGRAM) {
        if (chat->events.program)
            chat->events.program(chat, line, chat->user_data);
        return;
    }
    if (kind == NS_AGENT_LINE_CHECKED) {
        if (chat->events.checked)
            chat->events.checked(chat, chat->user_data);
        return;
    }
    RjValue *msg = rj_parse(line, strlen(line));
    if (!msg)
        return;
    if (kind == NS_AGENT_LINE_SESSION)
        chat_session_opened(chat, msg);
    else if (kind == NS_AGENT_LINE_DONE)
        chat_turn_done(chat, msg);
    else if (kind == NS_AGENT_LINE_TEXT && !chat->stopping)
        chat_text(chat, msg);
    else if (kind == NS_AGENT_LINE_TOOL && !chat->stopping)
        chat_tool(chat, msg);
    rj_free(msg);
}

static void
chat_on_exit(const char *reason, gpointer data)
{
    NsAgentChat *chat = data;
    chat_fail(chat, !g_strcmp0(reason, NS_AGENT_EXIT_MISSING)
                        ? NS_AGENT_CHAT_FAIL_MISSING
                    : chat->ready ? NS_AGENT_CHAT_FAIL_EXITED
                                  : NS_AGENT_CHAT_FAIL_NOT_STARTED, NULL);
}

NsAgentChat *
ns_agent_chat_new(const NsAgentChatStart *start, const NsAgentChatEvents *events,
                  gpointer user_data)
{
    NsAgentChat *chat = g_new0(NsAgentChat, 1);
    chat->events = *events;
    chat->user_data = user_data;
    chat->models = g_ptr_array_new_with_free_func(choice_free);
    RjValue *models = rj_new_obj();
    rj_obj_set(models, NS_AGENT_PROGRAM_CLAUDE, rj_new_str(start->claude_model));
    rj_obj_set(models, NS_AGENT_PROGRAM_CODEX, rj_new_str(start->codex_model));
    RjValue *what = rj_new_obj();
    rj_obj_set(what, "program", rj_new_str(start->program));
    rj_obj_set(what, "port", rj_new_num(start->port));
    rj_obj_set(what, "token", rj_new_str(start->token));
    rj_obj_set(what, "models", models);
    char *text = rj_to_string(what);
    rj_free(what);
    chat->proc = ns_agent_proc_spawn(text, chat_on_line, chat_on_exit, chat);
    memset(text, 0, strlen(text));
    g_free(text);
    return chat;
}

void
ns_agent_chat_free(NsAgentChat *chat)
{
    if (!chat)
        return;
    chat->dead = TRUE;
    g_clear_handle_id(&chat->stop_timer, g_source_remove);
    ns_agent_proc_close(chat->proc);
    g_ptr_array_unref(chat->models);
    g_free(chat->model);
    g_free(chat->queued);
    g_free(chat);
}

gboolean
ns_agent_chat_failed(NsAgentChat *chat)
{
    return chat && chat->dead;
}

gboolean
ns_agent_chat_busy(NsAgentChat *chat)
{
    return chat && chat->busy;
}

void
ns_agent_chat_prompt(NsAgentChat *chat, const NsAgentChatPrompt *prompt)
{
    if (!chat || !prompt || !prompt->text || chat->dead || chat->busy)
        return;
    chat->busy = TRUE;
    RjValue *command = rj_new_obj();
    rj_obj_set(command, "op", rj_new_str("prompt"));
    rj_obj_set(command, "tab", rj_new_num(prompt->tab));
    rj_obj_set(command, "url", rj_new_str(prompt->url ? prompt->url : ""));
    rj_obj_set(command, "title", rj_new_str(prompt->title ? prompt->title : ""));
    rj_obj_set(command, "selection",
               rj_new_str(prompt->selection ? prompt->selection : ""));
    rj_obj_set(command, "text", rj_new_str(prompt->text));
    rj_obj_set(command, "on_its_own", rj_new_bool(prompt->on_its_own));
    g_free(chat->queued);
    chat->queued = rj_to_string(command);
    rj_free(command);
    chat_send_queued(chat);
}

static gboolean
chat_stop_expired(gpointer data)
{
    NsAgentChat *chat = data;
    chat->stop_timer = 0;
    chat_fail(chat, NS_AGENT_CHAT_FAIL_EXITED, NULL);
    return G_SOURCE_REMOVE;
}

void
ns_agent_chat_cancel(NsAgentChat *chat)
{
    if (!chat || chat->dead || !chat->busy)
        return;
    gboolean sent = !chat->queued;
    g_clear_pointer(&chat->queued, g_free);
    chat->busy = FALSE;
    if (sent) {
        RjValue *command = rj_new_obj();
        rj_obj_set(command, "op", rj_new_str("cancel"));
        chat_command(chat, command);
        chat->stopping = TRUE;
        g_clear_handle_id(&chat->stop_timer, g_source_remove);
        chat->stop_timer = g_timeout_add_seconds(CHAT_STOP_TIMEOUT_S,
                                                chat_stop_expired, chat);
    }
    if (chat->events.turn_done)
        chat->events.turn_done(chat, "cancelled", chat->user_data);
}

const GPtrArray *
ns_agent_chat_models(NsAgentChat *chat)
{
    return chat ? chat->models : NULL;
}

const char *
ns_agent_chat_model(NsAgentChat *chat)
{
    return chat ? chat->model : NULL;
}

const char *
ns_agent_chat_model_name(NsAgentChat *chat)
{
    for (guint i = 0; chat && i < chat->models->len; i++) {
        NsAgentChatChoice *c = g_ptr_array_index(chat->models, i);
        if (g_strcmp0(c->value, chat->model) == 0)
            return c->stands_for ? c->stands_for : c->name;
    }
    return NULL;
}

void
ns_agent_chat_set_model(NsAgentChat *chat, const char *value)
{
    if (!chat || !value || !chat->ready)
        return;
    g_free(chat->model);
    chat->model = g_strdup(value);
    RjValue *command = rj_new_obj();
    rj_obj_set(command, "op", rj_new_str("model"));
    rj_obj_set(command, "model", rj_new_str(value));
    chat_command(chat, command);
}
