/* Nordstjernen: the panel's view of a running agent program: what it says, which tool it runs, which models it offers. */

#ifndef NORDSTJERNEN_GTK_AGENTCHAT_H
#define NORDSTJERNEN_GTK_AGENTCHAT_H

#include <glib.h>

#include "rjson.h"

G_BEGIN_DECLS

typedef struct NsAgentChat NsAgentChat;

typedef struct {
    char    *value;
    char    *name;
    char    *stands_for;
    char    *note;
    gboolean older;
} NsAgentChatChoice;

typedef enum {
    NS_AGENT_CHAT_FAIL_MISSING,
    NS_AGENT_CHAT_FAIL_SIGN_IN,
    NS_AGENT_CHAT_FAIL_OWN_TOOLS,
    NS_AGENT_CHAT_FAIL_NOT_STARTED,
    NS_AGENT_CHAT_FAIL_EXITED
} NsAgentChatFailure;

typedef enum {
    NS_AGENT_CHAT_TOOL_PENDING,
    NS_AGENT_CHAT_TOOL_DONE,
    NS_AGENT_CHAT_TOOL_FAILED
} NsAgentChatToolState;

typedef struct {
    void (*program)(NsAgentChat *chat, const char *id, gpointer user_data);
    void (*ready)(NsAgentChat *chat, gpointer user_data);
    void (*checked)(NsAgentChat *chat, gpointer user_data);
    void (*turn_started)(NsAgentChat *chat, gpointer user_data);
    void (*text)(NsAgentChat *chat, const char *chunk, gpointer user_data);
    void (*tool)(NsAgentChat *chat, const char *call_id, const char *tool,
                 NsAgentChatToolState state, const RjValue *input,
                 const char *output, gpointer user_data);
    void (*turn_done)(NsAgentChat *chat, const char *stop_reason, gpointer user_data);
    void (*failed)(NsAgentChat *chat, NsAgentChatFailure why, const char *detail,
                   gpointer user_data);
} NsAgentChatEvents;

typedef struct {
    const char *program;
    guint16     port;
    const char *token;
    const char *claude_model;
    const char *codex_model;
} NsAgentChatStart;

typedef struct {
    int         tab;
    const char *url;
    const char *title;
    const char *selection;
    const char *text;
    gboolean    on_its_own;
} NsAgentChatPrompt;

NsAgentChat     *ns_agent_chat_new(const NsAgentChatStart *start,
                                   const NsAgentChatEvents *events,
                                   gpointer user_data);
void             ns_agent_chat_free(NsAgentChat *chat);

gboolean         ns_agent_chat_failed(NsAgentChat *chat);
gboolean         ns_agent_chat_busy(NsAgentChat *chat);

void             ns_agent_chat_prompt(NsAgentChat *chat, const NsAgentChatPrompt *prompt);
void             ns_agent_chat_cancel(NsAgentChat *chat);

const GPtrArray *ns_agent_chat_models(NsAgentChat *chat);
const char      *ns_agent_chat_model(NsAgentChat *chat);
const char      *ns_agent_chat_model_name(NsAgentChat *chat);
void             ns_agent_chat_set_model(NsAgentChat *chat, const char *value);

G_END_DECLS

#endif
