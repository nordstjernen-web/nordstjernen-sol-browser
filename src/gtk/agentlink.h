/* Nordstjernen: the trusted end of an agent conversation: it alone starts and writes to the agent program and checks which tools it has. */

#ifndef NORDSTJERNEN_GTK_AGENTLINK_H
#define NORDSTJERNEN_GTK_AGENTLINK_H

#include <glib.h>

G_BEGIN_DECLS

#define NS_AGENT_TOOL_SERVER "nordstjernen"

#define NS_AGENT_LINE_PROGRAM 'n'
#define NS_AGENT_LINE_SESSION 's'
#define NS_AGENT_LINE_CHECKED 'c'
#define NS_AGENT_LINE_REFUSED 'r'
#define NS_AGENT_LINE_TEXT    't'
#define NS_AGENT_LINE_TOOL    'b'
#define NS_AGENT_LINE_DONE    'p'

typedef struct NsAgentLink NsAgentLink;

typedef struct {
    void (*to_program)(const char *line, gpointer user_data);
    void (*to_panel)(char kind, const char *line, gpointer user_data);
} NsAgentLinkHost;

char        *ns_agent_link_wanted_program(const char *start);
NsAgentLink *ns_agent_link_new(const char *program, const char *self_exe,
                               const char *start, const NsAgentLinkHost *host);
void         ns_agent_link_set_user_data(NsAgentLink *link, gpointer user_data);
char       **ns_agent_link_argv(NsAgentLink *link, const char *program);
char       **ns_agent_link_environ(NsAgentLink *link, char **envp);
void         ns_agent_link_begin(NsAgentLink *link);
void         ns_agent_link_program_line(NsAgentLink *link, const char *line);
void         ns_agent_link_command(NsAgentLink *link, const char *command);
void         ns_agent_link_free(NsAgentLink *link);

G_END_DECLS

#endif
