/* Nordstjernen: starts the user's agent program outside the shell sandbox and carries its stdio lines. */

#ifndef NORDSTJERNEN_GTK_AGENTPROC_H
#define NORDSTJERNEN_GTK_AGENTPROC_H

#include <glib.h>

G_BEGIN_DECLS

#define NS_AGENT_BROKER_FLAG  "--agent-broker"
#define NS_AGENT_EXIT_MISSING "missing"

typedef struct NsAgentProc NsAgentProc;

typedef void (*NsAgentLineFn)(const char *line, gpointer user_data);
typedef void (*NsAgentExitFn)(const char *reason, gpointer user_data);

void         ns_agent_broker_start(const char *self_exe);
int          ns_agent_broker_main(void);
gboolean     ns_agent_broker_ready(void);

const char  *ns_agent_program_label(const char *program);
const char  *ns_agent_program_install(const char *program);
const char  *ns_agent_program_sign_in(const char *program);
gboolean     ns_agent_program_known(const char *program);

NsAgentProc *ns_agent_proc_spawn(const char *program, NsAgentLineFn on_line,
                                 NsAgentExitFn on_exit, gpointer user_data);
void         ns_agent_proc_send(NsAgentProc *proc, const char *line);
void         ns_agent_proc_close(NsAgentProc *proc);

G_END_DECLS

#endif
