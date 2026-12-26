/* Nordstjernen: starts the user's agent program outside the shell sandbox and carries its stdio lines. */

#ifndef NORDSTJERNEN_GTK_AGENTPROC_H
#define NORDSTJERNEN_GTK_AGENTPROC_H

#include <glib.h>

G_BEGIN_DECLS

#define NS_AGENT_BROKER_FLAG  "--agent-broker"
#define NS_AGENT_EXIT_MISSING "missing"

#define NS_AGENT_PROGRAM_NAME    "Claude Code"
#define NS_AGENT_INSTALL_COMMAND "npm install -g @agentclientprotocol/claude-agent-acp"
#define NS_AGENT_SIGN_IN_COMMAND "claude"

typedef struct NsAgentProc NsAgentProc;

typedef void (*NsAgentLineFn)(char kind, const char *line, gpointer user_data);
typedef void (*NsAgentExitFn)(const char *reason, gpointer user_data);

#ifdef NS_HAVE_AGENT
void         ns_agent_broker_start(const char *self_exe);
int          ns_agent_broker_main(const char *self_exe);
gboolean     ns_agent_broker_ready(void);

NsAgentProc *ns_agent_proc_spawn(const char *start, NsAgentLineFn on_line,
                                 NsAgentExitFn on_exit, gpointer user_data);
void         ns_agent_proc_command(NsAgentProc *proc, const char *command);
void         ns_agent_proc_close(NsAgentProc *proc);

#else
static inline void ns_agent_broker_start(const char *self_exe) { (void)self_exe; }
static inline int ns_agent_broker_main(const char *self_exe) { (void)self_exe; return 1; }
#endif

G_END_DECLS

#endif
