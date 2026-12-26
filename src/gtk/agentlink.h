/* Nordstjernen: the trusted end of an agent conversation: it alone writes to the agent program and checks which tools the program has. */

#ifndef NORDSTJERNEN_GTK_AGENTLINK_H
#define NORDSTJERNEN_GTK_AGENTLINK_H

#include <glib.h>

G_BEGIN_DECLS

#define NS_AGENT_TOOL_SERVER "nordstjernen"

#define NS_AGENT_LINE_SESSION 's'
#define NS_AGENT_LINE_OPTION  'o'
#define NS_AGENT_LINE_PROMPT  'p'
#define NS_AGENT_LINE_UPDATE  'u'
#define NS_AGENT_LINE_CHECKED 'c'
#define NS_AGENT_LINE_REFUSED 'r'

typedef struct NsAgentLink NsAgentLink;

typedef struct {
    void (*to_program)(const char *line, gpointer user_data);
    void (*to_panel)(char kind, const char *line, gpointer user_data);
} NsAgentLinkHost;

NsAgentLink *ns_agent_link_new(const char *self_exe, const char *work_dir,
                               const char *start, const NsAgentLinkHost *host,
                               gpointer user_data);
void         ns_agent_link_begin(NsAgentLink *link);
void         ns_agent_link_program_line(NsAgentLink *link, const char *line);
void         ns_agent_link_command(NsAgentLink *link, const char *command);
void         ns_agent_link_free(NsAgentLink *link);

G_END_DECLS

#endif
