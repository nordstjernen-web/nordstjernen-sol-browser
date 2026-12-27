/* Nordstjernen: starts the agent program outside the shell sandbox, carries its lines and runs its installer and sign-in. */

#ifndef NORDSTJERNEN_GTK_AGENTPROC_H
#define NORDSTJERNEN_GTK_AGENTPROC_H

#include <glib.h>

G_BEGIN_DECLS

#define NS_AGENT_ENABLE_FLAG  "--enable-agent"
#define NS_AGENT_BROKER_FLAG  "--agent-broker"
#define NS_AGENT_EXIT_MISSING "missing"
#define NS_AGENT_EXIT_FAILED  "failed"
#define NS_AGENT_EXIT_DONE    "done"

#define NS_AGENT_JOB_INSTALL "install"
#define NS_AGENT_JOB_SIGN_IN "sign-in"
#define NS_AGENT_JOB_UPDATE  "update"

#define NS_AGENT_PROGRAM_CLAUDE "claude"
#define NS_AGENT_PROGRAM_CODEX  "codex"

typedef struct NsAgentProc NsAgentProc;

typedef void (*NsAgentLineFn)(char kind, const char *line, gpointer user_data);
typedef void (*NsAgentExitFn)(const char *reason, gpointer user_data);

#ifdef NS_HAVE_AGENT
void         ns_agent_broker_start(const char *self_exe);
int          ns_agent_broker_main(const char *self_exe);
gboolean     ns_agent_broker_ready(void);

const char  *ns_agent_program_label(const char *id);
const char  *ns_agent_program_page(const char *id);

NsAgentProc *ns_agent_proc_spawn(const char *start, NsAgentLineFn on_line,
                                 NsAgentExitFn on_exit, gpointer user_data);
NsAgentProc *ns_agent_proc_run_job(const char *what, NsAgentLineFn on_line,
                                   NsAgentExitFn on_exit, gpointer user_data);
void         ns_agent_proc_command(NsAgentProc *proc, const char *command);
void         ns_agent_proc_close(NsAgentProc *proc);

#else
static inline void ns_agent_broker_start(const char *self_exe) { (void)self_exe; }
static inline int ns_agent_broker_main(const char *self_exe) { (void)self_exe; return 1; }
#endif

G_END_DECLS

#endif
