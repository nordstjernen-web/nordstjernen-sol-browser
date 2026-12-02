/* Nordstjernen: one built-in agent conversation: its control token, tab scope and the rules its commands must pass. */

#ifndef NORDSTJERNEN_GTK_AGENTSESSION_H
#define NORDSTJERNEN_GTK_AGENTSESSION_H

#include <glib.h>

#include "rjson.h"

G_BEGIN_DECLS

typedef struct NsAgentSession NsAgentSession;

typedef enum {
    NS_AGENT_ASK_SITE,
    NS_AGENT_ASK_SCRIPT
} NsAgentAskKind;

typedef enum {
    NS_AGENT_ANSWER_DENY,
    NS_AGENT_ANSWER_ONCE,
    NS_AGENT_ANSWER_ALWAYS
} NsAgentAnswer;

typedef struct {
    void (*ask)(NsAgentSession *session, guint ask_id, NsAgentAskKind kind,
                const char *origin, const char *detail, gpointer user_data);
    void (*ask_closed)(NsAgentSession *session, guint ask_id,
                       gpointer user_data);
    void (*acted)(NsAgentSession *session, int tab, gpointer user_data);
    void (*handoff)(NsAgentSession *session, int tab, gpointer user_data);
} NsAgentSessionHooks;

NsAgentSession *ns_agent_session_new(const NsAgentSessionHooks *hooks,
                                     gpointer user_data);
void            ns_agent_session_free(NsAgentSession *session);
const char     *ns_agent_session_token(NsAgentSession *session);
void            ns_agent_session_use_tab(NsAgentSession *session, int tab);
int             ns_agent_session_tab(NsAgentSession *session);
void            ns_agent_session_set_always_accept(NsAgentSession *session,
                                                   gboolean always);
void            ns_agent_session_set_paused(NsAgentSession *session,
                                            gboolean paused);
void            ns_agent_session_answer(NsAgentSession *session, guint ask_id,
                                        NsAgentAnswer answer);
void            ns_agent_session_close_asks(NsAgentSession *session);

typedef enum {
    NS_AGENT_GO,
    NS_AGENT_REFUSE,
    NS_AGENT_HOLD
} NsAgentVerdict;

enum {
    NS_AGENT_PASSED_SCRIPT = 1 << 0,
    NS_AGENT_PASSED_FOCUS  = 1 << 1
};

typedef void (*NsAgentResume)(gboolean allowed, const char *error,
                              gpointer op);

char           *ns_agent_log_path(void);

NsAgentSession *ns_agent_session_for_token(const char *token);
guint           ns_agent_session_count(void);
NsAgentVerdict  ns_agent_session_check(NsAgentSession *session, RjValue *req,
                                       guint *passed, char **error,
                                       NsAgentResume resume, gpointer op);
gboolean        ns_agent_session_owns_tab(NsAgentSession *session, int tab);
void            ns_agent_session_tab_opened(NsAgentSession *session, int tab);
void            ns_agent_session_acted(NsAgentSession *session, int tab);
void            ns_agent_session_call_done(NsAgentSession *session,
                                           const RjValue *req, int tab,
                                           const char *result);

G_END_DECLS

#endif
